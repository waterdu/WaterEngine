"""
WaterEngine C01/C02 headless Blender FBX -> glTF (.glb) exporter and semantic inspector.
Solves Filament mobile skinning constraints during offline export:
  1. Splits multi-material skinned meshes by material slot and prunes unused vertex groups
     so every single mesh stays strictly within Filament's 256-bone UBO joint limit.
  2. Limits per-vertex bone influences to 4 and re-normalizes skinning weights.
  3. Optionally binds a base color texture and configures translucent slots (e.g. 'transport').

Usage:
  blender --background --factory-startup --python tools/blender/export_character.py -- \
    --model <model.fbx> [--anim <anim.fbx>] [--texture <atlas.png>] --out-dir <dir>
"""

import argparse
import hashlib
import json
import os
import re
import sys
import bpy
from mathutils import Quaternion, Vector


def file_sha256(path):
    digest = hashlib.sha256()
    with open(path, "rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(block)
    return digest.hexdigest()


def parse_args():
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []
    parser = argparse.ArgumentParser(description="WaterEngine C01/C02 Blender FBX exporter", allow_abbrev=False)
    parser.add_argument("--model", required=True, help="Path to source character FBX (read-only)")
    parser.add_argument("--anim", action="append", default=[],
                        help="Optional path to source animation FBX (repeatable; 2+ merges into character.glb)")
    parser.add_argument("--anim-clips", nargs="+", action="extend", default=[],
                        help="Optional list of animation FBX clips to merge and bake into character.glb")
    parser.add_argument("--retarget-anim", action="append", default=[],
                        help="Optional source animation FBX to retarget and bake onto the character armature (repeatable)")
    parser.add_argument("--retarget-map", default="",
                        help="Optional custom JSON bone mapping {src_bone: dst_bone} for --retarget-anim")
    parser.add_argument("--texture", default="", help="Optional single fallback base color PNG (read-only)")
    parser.add_argument("--unity-materials-dir", default="", help="Optional Unity Materials directory (read-only)")
    parser.add_argument("--unity-textures-dir", default="", help="Optional Unity Textures directory (read-only)")
    parser.add_argument("--out-dir", required=True, help="New directory for .glb and report.json")
    args = parser.parse_args(argv)
    for key in ("model", "retarget_map", "texture", "unity_materials_dir", "unity_textures_dir"):
        path = getattr(args, key)
        flag = "--" + key.replace("_", "-")
        if not path and not any(a == flag or a.startswith(flag + "=") for a in argv):
            continue
        valid = os.path.isdir if key.endswith("_dir") else os.path.isfile
        if not valid(path):
            parser.error(f"invalid {flag}: {path!r}")
    expanded_clips = []
    for raw in args.anim_clips:
        for part in raw.split(","):
            p = part.strip()
            if not p or not os.path.isfile(p):
                parser.error(f"invalid --anim-clips: {raw!r}")
            expanded_clips.append(p)
    args.anim_clips = expanded_clips
    for ap in args.anim:
        if not ap or not os.path.isfile(ap):
            parser.error(f"invalid --anim: {ap!r}")
    for ap in args.retarget_anim:
        if not os.path.isfile(ap):
            parser.error(f"invalid --retarget-anim: {ap!r}")
    return args


def load_unity_material_map(materials_dir, textures_dir):
    tex_by_guid = {}
    if textures_dir and os.path.isdir(textures_dir):
        for fn in sorted(os.listdir(textures_dir)):
            if not fn.endswith(".meta"):
                continue
            tex_name = fn[:-5]
            tex_path = os.path.join(textures_dir, tex_name)
            if not os.path.isfile(tex_path):
                continue
            with open(os.path.join(textures_dir, fn), "r", encoding="utf-8", errors="ignore") as f:
                m = re.search(r"^guid:\s*([0-9a-fA-F]+)", f.read(), re.MULTILINE)
                if m:
                    tex_by_guid[m.group(1).lower()] = tex_path

    if textures_dir and not tex_by_guid:
        raise ValueError("No texture with GUID metadata in --unity-textures-dir")
    mat_map = {}
    if materials_dir and os.path.isdir(materials_dir):
        for fn in sorted(os.listdir(materials_dir)):
            if not fn.endswith(".mat"):
                continue
            mat_name = fn[:-4]
            with open(os.path.join(materials_dir, fn), "r", encoding="utf-8", errors="ignore") as f:
                raw = f.read()
            tex_path = ""
            m_tex = re.search(r"_MainTex:\s*\r?\n\s*m_Texture:[^\r\n]*guid:\s*([0-9a-fA-F]+)", raw)
            if m_tex:
                tex_path = tex_by_guid.get(m_tex.group(1).lower(), "")
                if textures_dir and not tex_path:
                    raise ValueError(f"Unresolved _MainTex for {fn}")
            color = [1.0, 1.0, 1.0, 1.0]
            m_col = re.search(r"_Color:\s*\{r:\s*([^,]+),\s*g:\s*([^,]+),\s*b:\s*([^,]+),\s*a:\s*([^}]+)\}", raw)
            if m_col:
                color = [float(m_col.group(i)) for i in range(1, 5)]
            mat_map[mat_name] = {
                "texture_path": tex_path,
                "texture_name": os.path.basename(tex_path) if tex_path else "",
                "color": [round(c, 5) for c in color],
            }
    if materials_dir and not mat_map:
        raise ValueError("No .mat files in --unity-materials-dir")
    return mat_map


def round_vec(v, ndigits=5):
    return [round(float(x), ndigits) for x in v]


def load_texture(path):
    image = bpy.data.images.load(path, check_existing=True)
    if not all(image.size):
        raise ValueError(f"Unreadable texture: {path}")
    return image


def prepare_meshes_for_filament(texture_path, unity_mat_map):
    # 0. Identify hidden zero-alpha layers.
    hidden_materials = sorted([name for name, info in unity_mat_map.items() if info["color"][3] <= 0.01])
    hidden_set = set(hidden_materials)

    # 1. Split multi-material meshes by material slot so skinned bone count per mesh stays <= 256.
    initial_meshes = sorted([o for o in bpy.data.objects if o.type == "MESH"], key=lambda o: o.name)
    for obj in initial_meshes:
        if len(obj.material_slots) <= 1:
            continue
        bpy.ops.object.select_all(action="DESELECT")
        obj.select_set(True)
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode="EDIT")
        bpy.ops.mesh.select_all(action="SELECT")
        bpy.ops.mesh.separate(type="MATERIAL")
        bpy.ops.object.mode_set(mode="OBJECT")

    # 2. Drop zero-alpha tear/overlay parts, rename split meshes deterministically, prune unused
    #    slots/groups, and enforce max 4 bone influences per vertex (normalized).
    meshes_all = sorted([o for o in bpy.data.objects if o.type == "MESH"], key=lambda o: o.name)
    for obj in meshes_all:
        mesh = obj.data
        used_mat_indices = {p.material_index for p in mesh.polygons}
        if used_mat_indices:
            bpy.ops.object.select_all(action="DESELECT")
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            bpy.ops.object.material_slot_remove_unused()
        mat_name = obj.material_slots[0].material.name if (obj.material_slots and obj.material_slots[0].material) else ""
        if mat_name in hidden_set or len(mesh.polygons) == 0:
            bpy.data.objects.remove(obj, do_unlink=True)

    meshes = sorted([o for o in bpy.data.objects if o.type == "MESH"], key=lambda o: o.name)
    name_counts = {}
    for obj in meshes:
        mesh = obj.data
        mat_tag = obj.material_slots[0].material.name if (obj.material_slots and obj.material_slots[0].material) else "mesh"
        idx = name_counts.get(mat_tag, 0)
        name_counts[mat_tag] = idx + 1
        obj.name = f"Part_{mat_tag}" if idx == 0 else f"Part_{mat_tag}_{idx}"

        # Enforce max 4 bone weights per vertex directly via API (deterministic, no operator ambiguity).
        used_group_ids = set()
        for v in mesh.vertices:
            weights = [(g.group, float(g.weight)) for g in v.groups if g.weight > 1e-6]
            if len(weights) > 4:
                weights.sort(key=lambda item: (-item[1], item[0]))
                keep = weights[:4]
                drop = weights[4:]
                total = sum(w for _, w in keep)
                for gid, _ in drop:
                    obj.vertex_groups[gid].remove([v.index])
                if total > 1e-8:
                    for gid, w in keep:
                        obj.vertex_groups[gid].add([v.index], w / total, "REPLACE")
                for gid, _ in keep:
                    used_group_ids.add(gid)
            else:
                total = sum(w for _, w in weights)
                if total > 1e-8 and abs(total - 1.0) > 1e-5:
                    for gid, w in weights:
                        obj.vertex_groups[gid].add([v.index], w / total, "REPLACE")
                for gid, _ in weights:
                    used_group_ids.add(gid)

        # Prune vertex groups with zero used vertices on this split part.
        unused_names = [vg.name for vg in obj.vertex_groups if vg.index not in used_group_ids]
        for name in unused_names:
            obj.vertex_groups.remove(obj.vertex_groups[name])

    # 2.5. Enforce Filament's hard 256-joint-per-skin UBO limit deterministically:
    #      mark only actually-skinned bones as deform bones; if unique skinned bones > 256,
    #      re-parent weights from the lowest-influence auxiliary bones to their nearest active parent.
    merged_bones_log = []
    armatures = sorted([o for o in bpy.data.objects if o.type == "ARMATURE"], key=lambda o: o.name)
    if armatures:
        arm = armatures[0]
        bone_map = {b.name: b for b in arm.data.bones}
        bone_weight_sum = {}
        for obj in meshes:
            vg_names = {vg.index: vg.name for vg in obj.vertex_groups}
            for v in obj.data.vertices:
                for g in v.groups:
                    if g.weight > 1e-6 and g.group in vg_names:
                        bn = vg_names[g.group]
                        if bn in bone_map:
                            bone_weight_sum[bn] = bone_weight_sum.get(bn, 0.0) + float(g.weight)

        active_bones = set(bone_weight_sum.keys())
        if len(active_bones) > 256:
            # Sort candidates deterministically by (total_weight ascending, bone_name ascending).
            candidates = sorted(active_bones, key=lambda n: (bone_weight_sum[n], n))
            for bn in candidates:
                if len(active_bones) <= 256:
                    break
                # Find nearest ancestor already in active_bones (or fallback to any ancestor).
                parent = bone_map[bn].parent
                target_parent = None
                while parent is not None:
                    if parent.name in active_bones:
                        target_parent = parent.name
                        break
                    parent = parent.parent
                if target_parent is None:
                    continue
                # Merge vertex weights from bn into target_parent across all split meshes.
                for obj in meshes:
                    src_vg = obj.vertex_groups.get(bn)
                    if src_vg is None:
                        continue
                    dst_vg = obj.vertex_groups.get(target_parent) or obj.vertex_groups.new(name=target_parent)
                    src_idx = src_vg.index
                    for v in obj.data.vertices:
                        w_src = 0.0
                        w_dst = 0.0
                        for g in v.groups:
                            if g.group == src_idx:
                                w_src = float(g.weight)
                            elif g.group == dst_vg.index:
                                w_dst = float(g.weight)
                        if w_src > 1e-6:
                            dst_vg.add([v.index], w_dst + w_src, "REPLACE")
                    obj.vertex_groups.remove(src_vg)
                bone_weight_sum[target_parent] = bone_weight_sum.get(target_parent, 0.0) + bone_weight_sum[bn]
                active_bones.remove(bn)
                merged_bones_log.append({
                    "merged_bone": bn,
                    "into_parent": target_parent,
                    "original_weight_sum": round(bone_weight_sum[bn], 5),
                })

        # Keep only active skinned bones marked use_deform=True so export_def_bones=True stays <= 256.
        for b in arm.data.bones:
            b.use_deform = (b.name in active_bones)

    # 3. Configure materials from Unity .mat/.png mapping (or single fallback --texture).
    fallback_img = None
    if texture_path:
        fallback_img = load_texture(texture_path)

    loaded_images = {}
    material_mapping_report = []
    blend_keywords = ("eyelash", "brow", "nose", "eye shadow", "eyeshadow", "tongue", "transport", "trans", "alpha", "tear")

    for mat in sorted(bpy.data.materials, key=lambda m: m.name):
        if mat.name in hidden_set or mat.users == 0:
            continue
        mat.use_nodes = True
        nt = mat.node_tree
        nt.nodes.clear()
        out_node = nt.nodes.new("ShaderNodeOutputMaterial")
        bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
        nt.links.new(bsdf.outputs["BSDF"], out_node.inputs["Surface"])

        low_name = mat.name.lower()
        is_blend = any(kw in low_name for kw in blend_keywords)
        u_info = unity_mat_map.get(mat.name)

        if u_info is not None:
            col = u_info["color"]
            tpath = u_info["texture_path"]
            if tpath and os.path.isfile(tpath):
                img = loaded_images.get(tpath)
                if img is None:
                    img = load_texture(tpath)
                    loaded_images[tpath] = img
                tex = nt.nodes.new("ShaderNodeTexImage")
                tex.image = img
                if abs(col[0] - 1.0) > 1e-3 or abs(col[1] - 1.0) > 1e-3 or abs(col[2] - 1.0) > 1e-3:
                    mix = nt.nodes.new("ShaderNodeMix")
                    mix.data_type = "RGBA"
                    mix.blend_type = "MULTIPLY"
                    mix.inputs["Factor"].default_value = 1.0
                    mix.inputs[7].default_value = (col[0], col[1], col[2], 1.0)
                    nt.links.new(tex.outputs["Color"], mix.inputs[6])
                    nt.links.new(mix.outputs[2], bsdf.inputs["Base Color"])
                else:
                    nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
                if is_blend:
                    mat.blend_method = "BLEND"
                    nt.links.new(tex.outputs["Alpha"], bsdf.inputs["Alpha"])
            else:
                bsdf.inputs["Base Color"].default_value = (col[0], col[1], col[2], 1.0)
                if is_blend:
                    mat.blend_method = "BLEND"
                    bsdf.inputs["Alpha"].default_value = col[3]
            material_mapping_report.append({
                "material": mat.name,
                "texture": u_info["texture_name"],
                "color": col,
                "blend_mode": "BLEND" if is_blend else "OPAQUE",
            })
        elif fallback_img is not None:
            tex = nt.nodes.new("ShaderNodeTexImage")
            tex.image = fallback_img
            nt.links.new(tex.outputs["Color"], bsdf.inputs["Base Color"])
            if is_blend:
                mat.blend_method = "BLEND"
                bsdf.inputs["Alpha"].default_value = 0.68
        else:
            if "hair" in low_name:
                bsdf.inputs["Base Color"].default_value = (0.78, 0.80, 0.88, 1.0)
            elif is_blend:
                mat.blend_method = "BLEND"
                bsdf.inputs["Base Color"].default_value = (0.28, 0.34, 0.56, 1.0)
                bsdf.inputs["Alpha"].default_value = 0.68
            else:
                bsdf.inputs["Base Color"].default_value = (0.86, 0.82, 0.84, 1.0)
    return merged_bones_log, hidden_materials, material_mapping_report


def inspect_character_scene():
    armatures = sorted([o for o in bpy.data.objects if o.type == "ARMATURE"], key=lambda o: o.name)
    meshes = sorted([o for o in bpy.data.objects if o.type == "MESH"], key=lambda o: o.name)

    armature_reports = []
    all_bone_names = set()
    for arm in armatures:
        bones = list(arm.data.bones)
        bone_names = [b.name for b in bones]
        all_bone_names.update(bone_names)
        parent_pairs = [[b.name, b.parent.name if b.parent else ""] for b in bones]
        armature_reports.append({
            "name": arm.name,
            "bone_count": len(bones),
            "scale": round_vec(arm.scale),
            "rotation_euler": round_vec(arm.rotation_euler),
            "bone_names_sha256": hashlib.sha256("\n".join(bone_names).encode("utf-8")).hexdigest(),
            "hierarchy_sha256": hashlib.sha256(
                json.dumps(parent_pairs, ensure_ascii=False).encode("utf-8")
            ).hexdigest(),
        })

    mesh_reports = []
    total_vertices = 0
    total_polygons = 0
    all_used_bones = set()
    all_shape_keys = []
    bbox_min = Vector((1e9, 1e9, 1e9))
    bbox_max = Vector((-1e9, -1e9, -1e9))

    for obj in meshes:
        mesh = obj.data
        v_count = len(mesh.vertices)
        p_count = len(mesh.polygons)
        total_vertices += v_count
        total_polygons += p_count

        for corner in obj.bound_box:
            wc = obj.matrix_world @ Vector(corner)
            bbox_min.x = min(bbox_min.x, wc.x)
            bbox_min.y = min(bbox_min.y, wc.y)
            bbox_min.z = min(bbox_min.z, wc.z)
            bbox_max.x = max(bbox_max.x, wc.x)
            bbox_max.y = max(bbox_max.y, wc.y)
            bbox_max.z = max(bbox_max.z, wc.z)

        vgroup_names = [vg.name for vg in obj.vertex_groups]
        used_groups = set()
        max_influences = 0
        over_4_influences = 0
        for v in mesh.vertices:
            nonzero = [g for g in v.groups if g.weight > 1e-6]
            if len(nonzero) > max_influences:
                max_influences = len(nonzero)
            if len(nonzero) > 4:
                over_4_influences += 1
            for g in nonzero:
                if 0 <= g.group < len(vgroup_names):
                    used_groups.add(vgroup_names[g.group])

        skinned_bones = sorted(used_groups.intersection(all_bone_names))
        all_used_bones.update(skinned_bones)

        shape_keys = []
        if mesh.shape_keys and mesh.shape_keys.key_blocks:
            shape_keys = [kb.name for kb in mesh.shape_keys.key_blocks if kb.name != "Basis"]
            if not all_shape_keys:
                all_shape_keys = list(shape_keys)

        materials = [slot.material.name if slot.material else "" for slot in obj.material_slots]
        mesh_reports.append({
            "name": obj.name,
            "vertices": v_count,
            "polygons": p_count,
            "vertex_groups": len(vgroup_names),
            "skinned_bone_count": len(skinned_bones),
            "max_weights_per_vertex": max_influences,
            "vertices_over_4_weights": over_4_influences,
            "shape_key_count": len(shape_keys),
            "materials": materials,
            "scale": round_vec(obj.scale),
        })

    bbox_size = [0.0, 0.0, 0.0]
    if total_vertices > 0:
        bbox_size = round_vec(bbox_max - bbox_min)

    actions = []
    fps = bpy.context.scene.render.fps
    fps_base = bpy.context.scene.render.fps_base
    for act in sorted(bpy.data.actions, key=lambda a: a.name):
        f_start, f_end = act.frame_range
        duration = float(max(0.0, f_end - f_start)) * fps_base / fps if fps > 0 else 0.0
        actions.append({
            "name": act.name,
            "frame_start": round(float(f_start), 4),
            "frame_end": round(float(f_end), 4),
            "duration_sec": round(duration, 5),
            "fps": fps,
            "fps_base": fps_base,
        })

    return {
        "armatures": armature_reports,
        "total_bone_count": len(all_bone_names),
        "total_skinned_bone_count": len(all_used_bones),
        "meshes": mesh_reports,
        "total_vertices": total_vertices,
        "total_polygons": total_polygons,
        "shape_key_count": len(all_shape_keys),
        "shape_keys_sha256": hashlib.sha256("\n".join(all_shape_keys).encode("utf-8")).hexdigest(),
        "shape_keys_preview": all_shape_keys[:12],
        "world_bbox_size_xyz_m": bbox_size,
        "embedded_actions": actions,
        "all_bone_names": all_bone_names,
    }


def inspect_animation_fbx(anim_path, char_bone_names, out_glb):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    if "FINISHED" not in bpy.ops.import_scene.fbx(filepath=anim_path, automatic_bone_orientation=False, use_anim=True):
        raise ValueError("Animation FBX import failed")

    fps = bpy.context.scene.render.fps
    fps_base = bpy.context.scene.render.fps_base
    armatures = sorted([o for o in bpy.data.objects if o.type == "ARMATURE"], key=lambda o: o.name)
    anim_bones = set()
    for arm in armatures:
        for b in arm.data.bones:
            anim_bones.add(b.name)

    overlap = sorted(anim_bones.intersection(char_bone_names))
    actions = []
    for act in sorted(bpy.data.actions, key=lambda a: a.name):
        f_start, f_end = act.frame_range
        duration = float(max(0.0, f_end - f_start)) * fps_base / fps if fps > 0 else 0.0
        actions.append({
            "name": act.name,
            "frame_start": round(float(f_start), 4),
            "frame_end": round(float(f_end), 4),
            "duration_sec": round(duration, 5),
            "fps": fps,
            "fps_base": fps_base,
        })

    if not anim_bones or not actions:
        raise ValueError("Expected a skeletal animation in --anim")
    bpy.ops.export_scene.gltf(
        filepath=out_glb,
        export_format="GLB",
        export_yup=True,
        export_skins=True,
        export_morph=True,
        export_animations=True,
        export_materials="NONE",
    )

    return {
        "source_file": os.path.basename(anim_path),
        "armature_count": len(armatures),
        "bone_count": len(anim_bones),
        "direct_bone_name_matches": len(overlap),
        "requires_retarget_map": len(overlap) < len(anim_bones),
        "actions": actions,
        "exported_glb": os.path.basename(out_glb),
        "exported_glb_bytes": os.path.getsize(out_glb),
    }


def _pose_bone_quat(pb):
    if pb.rotation_mode == "QUATERNION":
        return pb.rotation_quaternion.copy().normalized()
    if pb.rotation_mode == "AXIS_ANGLE":
        return Quaternion(pb.rotation_axis_angle[1:4], pb.rotation_axis_angle[0]).normalized()
    return pb.rotation_euler.to_quaternion().normalized()


def _reset_armature_pose(arm):
    for pb in arm.pose.bones:
        pb.rotation_mode = "QUATERNION"
        pb.location = Vector((0.0, 0.0, 0.0))
        pb.rotation_quaternion = Quaternion((1.0, 0.0, 0.0, 0.0))
        pb.scale = Vector((1.0, 1.0, 1.0))


def bake_anim_clip_to_armature(dst_arm, anim_fbx_path, clip_name, retarget_map=""):
    """
    Imports anim_fbx_path, bakes its skeletal animation onto dst_arm as a clean Action
    named clip_name (direct bone match if overlapping bones exist, otherwise humanoid retarget),
    and removes all temporary imported objects/actions.
    """
    existing_objs = set(bpy.data.objects)
    existing_actions = set(bpy.data.actions)

    if "FINISHED" not in bpy.ops.import_scene.fbx(
        filepath=anim_fbx_path, automatic_bone_orientation=False, use_anim=True
    ):
        raise ValueError(f"Animation clip FBX import failed: {anim_fbx_path}")

    new_objs = sorted([o for o in bpy.data.objects if o not in existing_objs], key=lambda o: o.name)
    new_actions = sorted([a for a in bpy.data.actions if a not in existing_actions], key=lambda a: a.name)
    src_arms = [o for o in new_objs if o.type == "ARMATURE"]
    if not src_arms:
        for obj in new_objs:
            bpy.data.objects.remove(obj, do_unlink=True)
        raise ValueError(f"No armature found in animation clip: {anim_fbx_path}")

    src_arm = src_arms[0]
    src_action = None
    if src_arm.animation_data and src_arm.animation_data.action:
        src_action = src_arm.animation_data.action
    elif new_actions:
        preferred = [a for a in new_actions if "Footsteps" not in a.name]
        src_action = preferred[0] if preferred else new_actions[0]
        if not src_arm.animation_data:
            src_arm.animation_data_create()
        src_arm.animation_data.action = src_action

    if not src_action:
        for obj in new_objs:
            bpy.data.objects.remove(obj, do_unlink=True)
        raise ValueError(f"No skeletal action found in animation clip: {anim_fbx_path}")

    source_action = src_action.name
    src_bones = {b.name for b in src_arm.data.bones}
    dst_bones = {b.name for b in dst_arm.data.bones}
    overlap = sorted(src_bones.intersection(dst_bones))

    # An explicit source-to-target map must win even if both rigs share names.
    if retarget_map or not overlap:
        for obj in new_objs:
            bpy.data.objects.remove(obj, do_unlink=True)
        for act in new_actions:
            bpy.data.actions.remove(act, do_unlink=True)
        script_dir = os.path.dirname(os.path.abspath(__file__))
        if script_dir not in sys.path:
            sys.path.insert(0, script_dir)
        from retarget_humanoid import retarget_fbx_animation_to_armature

        rep = retarget_fbx_animation_to_armature(dst_arm, anim_fbx_path, retarget_map, clip_name=clip_name)
        baked = bpy.data.actions.get(rep["baked_action"])
        return baked, int(rep["frame_start"]), int(rep["frame_end"]), rep

    f_start = int(round(src_action.frame_range[0]))
    f_end = int(round(src_action.frame_range[1]))
    if f_end < f_start:
        f_end = f_start

    dst_action = bpy.data.actions.new(name=clip_name)
    if not dst_arm.animation_data:
        dst_arm.animation_data_create()
    dst_arm.animation_data.action = dst_action
    _reset_armature_pose(dst_arm)

    scene = bpy.context.scene
    depsgraph = bpy.context.evaluated_depsgraph_get()
    prev_quats = {}

    for frame in range(f_start, f_end + 1):
        scene.frame_set(frame)
        depsgraph.update()
        for bn in overlap:
            src_pb = src_arm.pose.bones[bn]
            dst_pb = dst_arm.pose.bones[bn]
            q = _pose_bone_quat(src_pb)
            if bn in prev_quats and q.dot(prev_quats[bn]) < 0.0:
                q = -q
            prev_quats[bn] = q.copy()
            dst_pb.location = src_pb.location.copy()
            dst_pb.rotation_quaternion = q
            dst_pb.scale = src_pb.scale.copy()
            dst_pb.keyframe_insert(data_path="location", frame=frame)
            dst_pb.keyframe_insert(data_path="rotation_quaternion", frame=frame)
            dst_pb.keyframe_insert(data_path="scale", frame=frame)

    for obj in new_objs:
        bpy.data.objects.remove(obj, do_unlink=True)
    for act in new_actions:
        if act != dst_action:
            bpy.data.actions.remove(act, do_unlink=True)

    fps = scene.render.fps
    fps_base = scene.render.fps_base
    duration_sec = float(max(0, f_end - f_start)) * fps_base / fps if fps > 0 else 0.0
    rep = {
        "source_file": os.path.basename(anim_fbx_path),
        "source_action": source_action,
        "fps_base": fps_base,
        "baked_action": dst_action.name,
        "matched_bone_count": len(overlap),
        "frame_start": f_start,
        "frame_end": f_end,
        "fps": fps,
        "duration_sec": round(duration_sec, 5),
    }
    return dst_action, f_start, f_end, rep


def extract_glb_animations(gltf_json):
    accessors = gltf_json.get("accessors", [])
    result = []
    for idx, anim in enumerate(gltf_json.get("animations", [])):
        max_t = 0.0
        for sampler in anim.get("samplers", []):
            acc_idx = sampler.get("input")
            if isinstance(acc_idx, int) and 0 <= acc_idx < len(accessors):
                acc_max = accessors[acc_idx].get("max")
                if isinstance(acc_max, list) and acc_max:
                    max_t = max(max_t, float(acc_max[0]))
        result.append({
            "index": idx,
            "name": anim.get("name", f"animation_{idx}"),
            "duration_seconds": round(max_t, 5),
            "channels": len(anim.get("channels", [])),
        })
    return result


def main():
    args = parse_args()
    os.makedirs(args.out_dir, exist_ok=False)

    # Determine legacy single --anim mode vs multi-clip merge-into-character.glb mode.
    legacy_single_anim = args.anim[0] if (len(args.anim) == 1 and not args.anim_clips) else ""
    merge_clip_paths = list(args.anim_clips)
    if len(args.anim) > 1 or (args.anim and args.anim_clips):
        merge_clip_paths.extend(args.anim)
    merge_clip_paths.extend(args.retarget_anim)

    # 1. Load, optimize for Filament (split by material + prune groups + 4-weight cap), and inspect
    unity_mat_map = load_unity_material_map(args.unity_materials_dir, args.unity_textures_dir)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    if "FINISHED" not in bpy.ops.import_scene.fbx(filepath=args.model, automatic_bone_orientation=False, use_anim=True):
        raise ValueError("Model FBX import failed")
    merged_bones_log, hidden_materials, material_mapping_report = prepare_meshes_for_filament(
        args.texture, unity_mat_map
    )

    # 1.5. Optional multi-clip animation merge & bake onto the character armature.
    retarget_reports = []
    baked_clips = []
    if merge_clip_paths:
        armatures = sorted([o for o in bpy.data.objects if o.type == "ARMATURE"], key=lambda o: o.name)
        if not armatures:
            raise ValueError("Cannot merge animation clips: no armature in character model")
        dst_arm = armatures[0]

        # Build deterministic unique clip names sorted by name before baking.
        named_inputs = []
        used_names = {}
        for clip_path in merge_clip_paths:
            stem = os.path.splitext(os.path.basename(clip_path))[0]
            cnt = used_names.get(stem, 0)
            used_names[stem] = cnt + 1
            cname = stem if cnt == 0 else f"{stem}_{cnt}"
            named_inputs.append((cname, clip_path))
        named_inputs.sort(key=lambda item: (item[0], item[1]))

        for cname, clip_path in named_inputs:
            act, f_start, f_end, rep = bake_anim_clip_to_armature(
                dst_arm, clip_path, cname, retarget_map=args.retarget_map
            )
            rep["source_sha256"] = file_sha256(clip_path)
            rep["exported_clip"] = cname
            retarget_reports.append(rep)
            baked_clips.append((cname, act, f_start, f_end))

        # Push baked actions into NLA tracks in deterministic name order and reset rest pose.
        if not dst_arm.animation_data:
            dst_arm.animation_data_create()
        for track in list(dst_arm.animation_data.nla_tracks):
            dst_arm.animation_data.nla_tracks.remove(track)
        dst_arm.animation_data.action = None
        keep_actions = set()
        for cname, act, f_start, _ in baked_clips:
            if act is None:
                continue
            keep_actions.add(act)
            track = dst_arm.animation_data.nla_tracks.new()
            track.name = cname
            strip = track.strips.new(cname, f_start, act)
            strip.name = cname
        # Purge stray actions so only baked clips are exported.
        for act in list(bpy.data.actions):
            if act not in keep_actions:
                bpy.data.actions.remove(act, do_unlink=True)
        _reset_armature_pose(dst_arm)
        bpy.context.scene.frame_set(0)

    char_info = inspect_character_scene()
    char_bone_names = char_info.pop("all_bone_names")

    char_glb = os.path.join(args.out_dir, "character.glb")
    gltf_export_kwargs = dict(
        filepath=char_glb,
        export_format="GLB",
        export_yup=True,
        export_skins=True,
        export_def_bones=True,
        export_all_influences=False,
        export_morph=True,
        export_animations=True,
        export_materials="EXPORT",
    )
    if baked_clips:
        gltf_export_kwargs.update(
            export_animation_mode="NLA_TRACKS",
            export_nla_strips=True,
            export_nla_strips_merged_animation_name="",
            export_force_sampling=True,
        )
    bpy.ops.export_scene.gltf(**gltf_export_kwargs)

    # Read back actual glTF JSON chunk to verify exported skin.joints <= 256 and extract animations.
    with open(char_glb, "rb") as gf:
        hdr = gf.read(20)
        chunk_len = int.from_bytes(hdr[12:16], "little")
        gltf_json = json.loads(gf.read(chunk_len).decode("utf-8"))
    exported_skin_joints = [len(sk.get("joints", [])) for sk in gltf_json.get("skins", [])]
    max_exported_joints = max(exported_skin_joints, default=0)
    if not max_exported_joints or not any(
        "skin" in node and "mesh" in node for node in gltf_json.get("nodes", [])
    ):
        raise ValueError("GLB has no skinned mesh")
    for node in gltf_json["nodes"]:
        if "skin" not in node:
            continue
        for primitive in gltf_json["meshes"][node["mesh"]]["primitives"]:
            attrs = primitive["attributes"]
            if not {"JOINTS_0", "WEIGHTS_0"} <= attrs.keys() or "WEIGHTS_1" in attrs:
                raise ValueError("Expected a single set of skin weights")

    glb_animations = extract_glb_animations(gltf_json)
    if baked_clips and len(glb_animations) < len(baked_clips):
        raise ValueError(
            f"Expected at least {len(baked_clips)} animations in character.glb, got {len(glb_animations)}"
        )

    # 2. Optional legacy single animation FBX inspection & export
    anim_info = None
    if legacy_single_anim:
        anim_glb = os.path.join(args.out_dir, "animation.glb")
        anim_info = inspect_animation_fbx(legacy_single_anim, char_bone_names, anim_glb)

    # 3. Assess Filament mobile skinning risks
    max_mesh_skinned = max((m["skinned_bone_count"] for m in char_info["meshes"]), default=0)
    max_v_weights = max((m["max_weights_per_vertex"] for m in char_info["meshes"]), default=0)
    total_over_4 = sum(m["vertices_over_4_weights"] for m in char_info["meshes"])

    report = {
        "schema_version": 3,
        "blender_version": ".".join(str(x) for x in bpy.app.version),
        "axis_conversion": "Blender Z-up -> glTF 2.0 Y-up (right-handed, meters)",
        "source_model": os.path.basename(args.model),
        "source_texture": os.path.basename(args.texture) if args.texture else "",
        "hidden_alpha_zero_materials": hidden_materials,
        "material_mappings": material_mapping_report,
        "character": char_info,
        "exported_character_glb": os.path.basename(char_glb),
        "exported_character_glb_bytes": os.path.getsize(char_glb),
        "exported_character_glb_sha256": file_sha256(char_glb),
        "animation": anim_info,
        "animations": glb_animations,
        "retargeted_animations": retarget_reports,
        "filament_risk_assessment": {
            "max_skinned_bones_in_single_mesh": max_mesh_skinned,
            "exported_gltf_skin_joints": exported_skin_joints,
            "max_exported_gltf_joints": max_exported_joints,
            "exceeds_256_ubo_joint_limit": (max_mesh_skinned > 256) or (max_exported_joints > 256),
            "merged_bones_for_256_limit": merged_bones_log,
            "max_weights_per_vertex": max_v_weights,
            "vertices_over_4_weights": total_over_4,
        },
    }

    report_path = os.path.join(args.out_dir, "report.json")
    with open(report_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(report, f, indent=2, ensure_ascii=False, sort_keys=True)
        f.write("\n")

    print(f"C01_EXPORT_OK bones={char_info['total_bone_count']} max_mesh_skinned={max_mesh_skinned} "
          f"max_weights={max_v_weights} over4={total_over_4} glb_bytes={report['exported_character_glb_bytes']}")


if __name__ == "__main__":
    main()
