"""Generate synthetic multi-animation FBX inputs (model + idle + attack) in Blender background mode."""
from pathlib import Path
import sys
import bpy


def main(out: Path):
    out.mkdir(parents=True, exist_ok=False)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.context.scene.render.fps = 24

    bpy.ops.object.armature_add(enter_editmode=True)
    rig = bpy.context.object
    bones = rig.data.edit_bones
    root = bones[0]
    root.name = "Base"
    for i in range(1, 5):
        bone = bones.new(f"Joint{i}")
        bone.parent = root
        bone.head = (0, 0, 1)
        bone.tail = (i / 8, 0, 2)
    bpy.ops.object.mode_set(mode="OBJECT")

    bpy.ops.mesh.primitive_cube_add(location=(0, 0, 1))
    mesh = bpy.context.object
    mesh.data.materials.append(bpy.data.materials.new("Sample"))
    mesh.parent = rig
    mesh.modifiers.new("Skin", "ARMATURE").object = rig
    # 5 influences on upper vertices to verify 4-weight truncation & normalization.
    for i, bone in enumerate(rig.data.bones):
        group = mesh.vertex_groups.new(name=bone.name)
        for v in mesh.data.vertices:
            if v.co.z > 0:
                group.add([v.index], (i + 1) / 15.0, "REPLACE")
            elif i == 0:
                group.add([v.index], 1.0, "REPLACE")

    def export_fbx(name: str, animated: bool):
        res = bpy.ops.export_scene.fbx(
            filepath=str(out / name),
            add_leaf_bones=False,
            bake_anim=animated,
            bake_anim_use_all_actions=False,
            bake_anim_use_nla_strips=False,
            object_types={"ARMATURE"} if animated else {"ARMATURE", "MESH"},
        )
        if "FINISHED" not in res:
            raise RuntimeError(f"FBX export failed: {name}")

    # 1. Base skinned character model (no embedded animation).
    export_fbx("model.fbx", False)

    # 2. Clip A: idle (frames 1..13 -> 0.5s @ 24fps, gentle Joint1 sway).
    rig.animation_data_create()
    act_idle = bpy.data.actions.new(name="idle")
    rig.animation_data.action = act_idle
    j1 = rig.pose.bones["Joint1"]
    j1.rotation_mode = "XYZ"
    bpy.context.scene.frame_start = 1
    bpy.context.scene.frame_end = 13
    for frame, angle in [(1, 0.0), (7, 0.25), (13, 0.0)]:
        j1.rotation_euler.x = angle
        j1.keyframe_insert(data_path="rotation_euler", frame=frame)
    export_fbx("idle.fbx", True)

    # 3. Clip B: attack (frames 1..25 -> 1.0s @ 24fps, Joint2 swing + Base forward shift).
    act_attack = bpy.data.actions.new(name="attack")
    rig.animation_data.action = act_attack
    for pb in rig.pose.bones:
        pb.rotation_mode = "XYZ"
        pb.rotation_euler = (0.0, 0.0, 0.0)
        pb.location = (0.0, 0.0, 0.0)
    base_pb = rig.pose.bones["Base"]
    j2 = rig.pose.bones["Joint2"]
    bpy.context.scene.frame_start = 1
    bpy.context.scene.frame_end = 25
    for frame, angle, dy in [(1, 0.0, 0.0), (13, 1.1, 0.2), (25, 0.0, 0.0)]:
        j2.rotation_euler.y = angle
        j2.keyframe_insert(data_path="rotation_euler", frame=frame)
        base_pb.location.y = dy
        base_pb.keyframe_insert(data_path="location", frame=frame)
    export_fbx("attack.fbx", True)


if __name__ == "__main__":
    main(Path(sys.argv[sys.argv.index("--") + 1]).resolve())
