"""Generate synthetic C01 inputs in a new directory (Blender background only)."""
from pathlib import Path
import sys

import bpy


def main(out):
    out.mkdir(parents=True, exist_ok=False)
    bpy.ops.wm.read_factory_settings(use_empty=True)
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
    # Exercise pruning and normalization with five influences on the upper face.
    for i, bone in enumerate(rig.data.bones):
        group = mesh.vertex_groups.new(name=bone.name)
        for v in mesh.data.vertices:
            if v.co.z > 0:
                group.add([v.index], (i + 1) / 15, "REPLACE")
            elif i == 0:
                group.add([v.index], 1.0, "REPLACE")

    def export(name, animated):
        result = bpy.ops.export_scene.fbx(
            filepath=str(out / name), add_leaf_bones=False, bake_anim=animated,
            bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False,
            object_types={"ARMATURE"} if animated else {"ARMATURE", "MESH"})
        if "FINISHED" not in result:
            raise RuntimeError(name)

    export("model.fbx", False)
    joint = rig.pose.bones["Joint1"]
    joint.rotation_mode = "XYZ"
    bpy.context.scene.frame_end = 12
    for frame, angle in [(1, 0.0), (12, 0.4)]:
        joint.rotation_euler.x = angle
        joint.keyframe_insert(data_path="rotation_euler", frame=frame)
    export("motion.fbx", True)

    image = bpy.data.images.new("Swatch", width=4, height=4)
    image.generated_color = (0.2, 0.6, 0.9, 1)
    image.save_render(str(out / "swatch.png"))
    guid = "1234567890abcdef" * 2
    (out / "swatch.png.meta").write_text(f"guid: {guid}\n", encoding="utf-8")
    (out / "Sample.mat").write_text(
        "_MainTex:\n  m_Texture: {guid: " + guid + "}\n"
        "_Color: {r: 1, g: 1, b: 1, a: 1}\n", encoding="utf-8")


if __name__ == "__main__":
    main(Path(sys.argv[sys.argv.index("--") + 1]).resolve())
