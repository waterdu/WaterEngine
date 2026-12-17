"""Synthetic pose-edit template and selected-rig FBX bridge for Blender 4.5 LTS."""

import math
from pathlib import Path
import sys

import bpy
from mathutils import Quaternion


def object_mode():
    if bpy.context.object and bpy.context.object.mode != "OBJECT":
        bpy.ops.object.mode_set(mode="OBJECT")


def select(objects, active):
    object_mode()
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = active


def bound_rig(rig_name, action_name):
    rig = bpy.context.view_layer.objects.get(rig_name)
    action = bpy.data.actions.get(action_name)
    if not rig or rig.type != "ARMATURE":
        raise ValueError(f"required armature is missing from active scene: {rig_name}")
    if not action or not action.slots:
        raise ValueError(f"required slotted Action is missing: {action_name}")
    anim = rig.animation_data
    if not anim or anim.action != action or anim.action_slot is None:
        raise ValueError("activate the requested Action and its rig slot in the Action Editor, then save")
    return rig, action


def aim_views(screen):
    for area in screen.areas:
        if area.type == "VIEW_3D":
            space = area.spaces.active
            space.region_3d.view_perspective = "ORTHO"
            space.region_3d.view_rotation = Quaternion((math.sqrt(.5), math.sqrt(.5), 0, 0))
            space.region_3d.view_location = (0, 0, 1.02)
            space.region_3d.view_distance = 3.0
            space.overlay.show_floor = False
            space.overlay.show_axis_x = False
            space.overlay.show_axis_y = False
        elif area.type == "DOPESHEET_EDITOR" and area.ui_type != "TIMELINE":
            area.spaces.active.mode = "ACTION"


def focus(rig_name, action_name, hand):
    rig, _ = bound_rig(rig_name, action_name)
    if hand not in rig.data.bones:
        raise ValueError(f"focus bone is missing: {hand}")
    def select_hand():
        if bpy.context.object != rig or rig.mode != "POSE":
            select([rig], rig)
            bpy.ops.object.mode_set(mode="POSE")
        for bone in rig.data.bones:
            bone.select = bone.name == hand
        rig.data.bones.active = rig.data.bones[hand]

    select_hand()
    windows = tuple(bpy.context.window_manager.windows)
    workspace = bpy.data.workspaces.get("Animation")
    for win in windows:
        if workspace is not None and not bpy.app.background:
            win.workspace = workspace
        aim_views(win.screen)

    if not bpy.app.background:
        def after_workspace_switch():
            select_hand()
            for win in windows:
                screen = win.screen
                aim_views(screen)
                for area in screen.areas:
                    if area.type != "DOPESHEET_EDITOR":
                        continue
                    region = next((r for r in area.regions if r.type == "WINDOW"), None)
                    if region is not None:
                        with bpy.context.temp_override(window=win, area=area, region=region):
                            if bpy.ops.action.view_all.poll():
                                bpy.ops.action.view_all()
            return None
        bpy.app.timers.register(after_workspace_switch, first_interval=.2)

    print(f"WORKBENCH_FOCUS rig={rig_name} action={action_name} bone={hand} "
          f"frame={bpy.context.scene.frame_current}", flush=True)


def create_template(path):
    if path.exists():
        raise FileExistsError(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    scene.render.fps = 24
    scene.frame_start, scene.frame_end = 1, 25
    bpy.ops.object.armature_add(enter_editmode=True)
    rig = bpy.context.object
    rig.name = "WorkbenchRig"
    rig.show_in_front = True
    rig.data.display_type = "OCTAHEDRAL"
    bones = rig.data.edit_bones
    bones.remove(bones[0])

    def bone(name, head, tail, parent=None):
        b = bones.new(name)
        b.head, b.tail = head, tail
        if parent:
            b.parent = bones[parent]
        return b

    bone("hips", (0, 0, .89), (0, 0, 1.08))
    bone("spine", (0, 0, 1.08), (0, 0, 1.54), "hips")
    bone("head", (0, 0, 1.57), (0, 0, 1.95), "spine")
    for suffix, sign in (("L", 1), ("R", -1)):
        bone("upper_arm."+suffix, (sign*.23, 0, 1.47), (sign*.52, 0, 1.45), "spine")
        bone("forearm."+suffix, (sign*.52, 0, 1.45), (sign*.78, 0, 1.43), "upper_arm."+suffix)
        bone("hand."+suffix, (sign*.78, 0, 1.43), (sign*.94, 0, 1.42), "forearm."+suffix)
        bone("thigh."+suffix, (sign*.13, 0, .94), (sign*.15, 0, .52), "hips")
        bone("shin."+suffix, (sign*.15, 0, .52), (sign*.15, 0, .11), "thigh."+suffix)
        bone("foot."+suffix, (sign*.15, 0, .11), (sign*.15, -.16, .075), "shin."+suffix)
    object_mode()
    for b in rig.data.bones:
        x, y, z = (b.head_local + b.tail_local) / 2
        length = b.length
        dims = {"hips": (.40, .30, .20), "spine": (.44, .26, .45), "head": (.29, .26, .34)}
        if b.name in dims:
            size = dims[b.name]
        elif "arm" in b.name or "hand" in b.name:
            size = (length*.92, .15, .14)
        elif b.name.startswith("foot"):
            size = (.17, .24, .11)
        else:
            size = (.19, .22, length*.96)
        bpy.ops.mesh.primitive_cube_add(size=1, location=(x,y,z))
        obj = bpy.context.object
        obj.name = "Body_" + b.name
        obj.scale = size
        bpy.ops.object.transform_apply(location=False, rotation=False, scale=True)
        obj.parent = rig
        obj.modifiers.new("Workbench Skin", "ARMATURE").object = rig
        obj.vertex_groups.new(name=b.name).add(list(range(len(obj.data.vertices))), 1.0, "REPLACE")
        mat = bpy.data.materials.get("Sample Cyan")
        if mat is None:
            mat = bpy.data.materials.new("Sample Cyan")
            mat.diffuse_color = (.14,.45,.65,1)
        obj.data.materials.append(mat)

    # One active Action. The synthetic avatar has no external asset or add-on.
    rig.animation_data_create()
    action = bpy.data.actions.new("reach")
    action.use_fake_user = True
    rig.animation_data.action = action
    for name, degrees in (("upper_arm.R", -28), ("forearm.R", -24), ("hand.R", 12)):
        pb = rig.pose.bones[name]
        pb.rotation_mode = "XYZ"
        for frame, deg in ((1,0),(13,degrees),(25,0)):
            pb.rotation_euler = (0, math.radians(deg) if name == "hand.R" else 0,
                                 math.radians(deg) if name != "hand.R" else 0)
            pb.keyframe_insert(data_path="rotation_euler", frame=frame, group=name)
    scene.frame_set(13)
    focus(rig.name, action.name, "hand.R")
    bpy.ops.wm.save_as_mainfile(filepath=str(path))
    print(f"WORKBENCH_CREATED {path}", flush=True)


def write_clip(path, rig, start, end):
    if path.exists() or path.suffix.lower() != ".fbx":
        raise ValueError("clip output must be a new .fbx file")
    if not -1048574 <= start < end <= 1048574:
        raise ValueError("invalid single-action export frame range")
    path.parent.mkdir(parents=True, exist_ok=True)
    select([rig], rig)
    rig.animation_data.use_nla = False
    scene = bpy.context.scene
    scene.frame_start, scene.frame_end = start, end
    result = bpy.ops.export_scene.fbx(filepath=str(path), use_selection=True,
                                      object_types={"ARMATURE"}, add_leaf_bones=False,
                                      bake_anim=True, bake_anim_use_all_actions=False,
                                      bake_anim_use_nla_strips=False, bake_anim_step=1,
                                      bake_anim_simplify_factor=0)
    if "FINISHED" not in result:
        raise RuntimeError("active Action FBX export did not finish")


def clip(path, rig_name, action_name, start, end):
    # Motion-only scene from a capture add-on: no mesh is required on the source rig.
    rig, _ = bound_rig(rig_name, action_name)
    write_clip(path, rig, int(start), int(end))


def stage(path, rig_name, action_name):
    rig, _ = bound_rig(rig_name, action_name)
    meshes = [o for o in bpy.context.view_layer.objects if o.type == "MESH" and
              any(m.type == "ARMATURE" and m.object == rig for m in o.modifiers)]
    if not meshes:
        raise ValueError("no meshes skinned to requested rig")
    path.mkdir(parents=True, exist_ok=False)
    select([rig, *meshes], rig)
    rig.animation_data.use_nla = False
    common = dict(use_selection=True, add_leaf_bones=False, bake_anim_use_all_actions=False,
                  bake_anim_use_nla_strips=False, bake_anim_step=1, bake_anim_simplify_factor=0)
    result = bpy.ops.export_scene.fbx(filepath=str(path/"model.fbx"), object_types={"ARMATURE","MESH"},
                                      bake_anim=False, **common)
    if "FINISHED" not in result:
        raise RuntimeError("rest model FBX export did not finish")
    scene = bpy.context.scene
    write_clip(path/(action_name+".fbx"), rig, scene.frame_start, scene.frame_end)


if __name__ == "__main__":
    mode, *args = sys.argv[sys.argv.index("--") + 1:]
    if mode == "create":
        create_template(Path(*args))
    elif mode == "focus":
        focus(*args)
    elif mode == "clip":
        filename, *args = args
        clip(Path(filename), *args)
    elif mode == "stage":
        directory, *args = args
        stage(Path(directory), *args)
    else:
        raise ValueError(f"unknown workbench command: {mode}")
