"""Build and validate MPFB's existing neutral human through its public scripting API."""

import argparse
import hashlib
import importlib
import json
import math
from pathlib import Path
import sys

import addon_utils
import bpy
from mathutils import Quaternion


def require(ok, message):
    if not ok:
        raise ValueError(message)


def evaluate_mesh(obj):
    bpy.context.view_layer.update()
    dep = bpy.context.evaluated_depsgraph_get()
    return bpy.data.meshes.new_from_object(obj.evaluated_get(dep), preserve_all_data_layers=True,
                                          depsgraph=dep)


def stats(mesh, obj, deform_names):
    key_names = {group.index: group.name for group in obj.vertex_groups}
    rows = []
    for vert in mesh.vertices:
        weights = [g.weight for g in vert.groups if key_names.get(g.group) in deform_names and g.weight > 1e-8]
        rows.append(weights)
    return {
        "vertices": len(rows),
        "unweighted": sum(not weights for weights in rows),
        "non_unit_sums": sum(bool(weights) and abs(sum(weights) - 1) > .001 for weights in rows),
        "max_influences": max(map(len, rows), default=0),
    }


def main(argv):
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--out-dir", type=Path, required=True)
    cli.add_argument("--module", default="bl_ext.user_default.mpfb",
                     help="exact installed MPFB add-on module name")
    args = cli.parse_args(argv)
    path = args.out_dir.resolve()
    require(not path.exists(), f"use a new output directory: {path}")
    require(args.module in ("bl_ext.user_default.mpfb", "mpfb"),
            "select the supported official extension or the official source package")
    require(bpy.app.version[:2] == (4, 5), "workbench target is Blender 4.5 LTS")
    plugin = (importlib.import_module(args.module) if addon_utils.check(args.module)[1]
              else addon_utils.enable(args.module, default_set=True, persistent=False))
    require(plugin is not None, f"MPFB is not enabled: {args.module}")
    hs = importlib.import_module(f"{args.module}.services.humanservice").HumanService

    # This loads the existing MPFB/MakeHuman neutral basemesh. It does not generate new geometry.
    obj = hs.create_human()
    require(obj is not None and obj.type == "MESH", "MPFB did not provide a body mesh")
    raw_vertices = len(obj.data.vertices)
    require(raw_vertices > 0 and obj.parent is None and
            not any(m.type == "ARMATURE" for m in obj.modifiers), "expected an unbound basemesh")
    rig = hs.add_builtin_rig(obj, "game_engine", import_weights=True)
    require(rig is not None and rig.type == "ARMATURE" and obj.parent == rig,
            "MPFB game_engine rig construction failed")
    skinner = [m for m in obj.modifiers if m.type == "ARMATURE" and m.object == rig]
    require(len(skinner) == 1, "expected one armature modifier from MPFB")

    # Keep the real body; MPFB masks helper geometry used to fit landmarks. Bake the existing
    # non-skin modifiers through Blender before export, leaving an editable skinned mesh.
    skinner[0].show_viewport = False
    body = evaluate_mesh(obj)
    require(0 < len(body.vertices) <= raw_vertices, "MPFB visible body mesh is empty or grew")
    for modifier in tuple(obj.modifiers):
        if modifier != skinner[0]:
            obj.modifiers.remove(modifier)
    obj.data = body
    skinner[0].show_viewport = True
    obj.name = "NeutralBody"
    rig.name = "MPFBGameRig"
    deform_names = {b.name for b in rig.data.bones if b.use_deform}
    weight_stats = stats(body, obj, deform_names)
    require(weight_stats["unweighted"] == 0 and weight_stats["non_unit_sums"] == 0,
            f"visible body has invalid weights: {weight_stats}")

    # Deformation sanity check: all vertices remain finite and a deterministic elbow
    # rotation clearly moves the right wrist region without translating the whole mesh.
    bone = rig.pose.bones.get("lowerarm_r")
    require(bone is not None, "expected right forearm on game_engine rig")
    before_mesh = evaluate_mesh(obj)
    before = [v.co.copy() for v in before_mesh.vertices]
    bpy.data.meshes.remove(before_mesh)
    old_mode, old_quat = bone.rotation_mode, bone.rotation_quaternion.copy()
    bone.rotation_mode = "QUATERNION"
    bone.rotation_quaternion = Quaternion((0, 0, 1), math.radians(35))
    after_mesh = evaluate_mesh(obj)
    require(len(after_mesh.vertices) == len(before), "test pose changed mesh topology")
    distances = [(v.co - start).length for v, start in zip(after_mesh.vertices, before)]
    bpy.data.meshes.remove(after_mesh)
    bone.rotation_quaternion = old_quat
    bone.rotation_mode = old_mode
    bpy.context.view_layer.update()
    moved = sum(delta > .001 for delta in distances)
    require(all(map(math.isfinite, distances)) and 0 < moved < len(before) and max(distances) > .015,
            "forearm test did not produce a localized finite deformation")

    # Neutral mannequin material; no third-party textures, contact or shape retarget claims.
    material = bpy.data.materials.new("Neutral mannequin")
    material.diffuse_color = (.125, .28, .43, 1)
    obj.data.materials.clear()
    obj.data.materials.append(material)
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    path.mkdir(parents=True, exist_ok=False)
    fbx = path / "model.fbx"
    require("FINISHED" in bpy.ops.export_scene.fbx(filepath=str(fbx), use_selection=True,
                                                   add_leaf_bones=False, bake_anim=False,
                                                   object_types={"ARMATURE","MESH"}), "FBX export failed")
    bpy.ops.wm.save_as_mainfile(filepath=str(path / "rigged.blend"))
    result = {"blender": bpy.app.version_string, "plugin_module": args.module, "rig": "game_engine",
              "unbound_base_vertices": raw_vertices, "weights": weight_stats,
              "bones": [{"name": b.name, "parent": b.parent.name if b.parent else None} for b in rig.data.bones],
              "probe": {"bone": bone.name, "angle_degrees": 35, "moved_gt_1mm": moved,
                        "max_displacement_m": max(distances)},
              "model_sha256": hashlib.sha256(fbx.read_bytes()).hexdigest()}
    (path / "rig_report.json").write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(f"WE_AUTORIG_OK vertices={len(before)} bones={len(rig.data.bones)} moved={moved}", flush=True)


if __name__ == "__main__":
    main(sys.argv[sys.argv.index("--") + 1:])
