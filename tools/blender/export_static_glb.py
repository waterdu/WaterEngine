"""
Minimal headless Blender FBX -> static glTF (.glb) exporter for weapons & props.
Binds an optional base-color texture cleanly into Principled BSDF so Filament's
ToonMaterialProvider loads it automatically.
"""

import argparse
import json
import os
import sys
import bpy
from mathutils import Vector


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser(allow_abbrev=False)
    p.add_argument("--model", required=True)
    p.add_argument("--texture", default="")
    p.add_argument("--scale", type=float, default=1.0)
    p.add_argument("--out-glb", required=True)
    return p.parse_args(argv)


def main():
    args = parse_args()
    os.makedirs(os.path.dirname(os.path.abspath(args.out_glb)), exist_ok=True)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    if "FINISHED" not in bpy.ops.import_scene.fbx(filepath=args.model, global_scale=args.scale):
        raise ValueError(f"FBX import failed: {args.model}")

    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    if not meshes:
        raise ValueError("No mesh objects found in FBX")

    tex_img = bpy.data.images.load(args.texture, check_existing=True) if args.texture else None
    bbox_min = Vector((1e9, 1e9, 1e9))
    bbox_max = Vector((-1e9, -1e9, -1e9))

    for obj in meshes:
        for corner in obj.bound_box:
            wc = obj.matrix_world @ Vector(corner)
            for axis in range(3):
                bbox_min[axis] = min(bbox_min[axis], wc[axis])
                bbox_max[axis] = max(bbox_max[axis], wc[axis])

        if tex_img:
            if not obj.data.materials:
                obj.data.materials.append(bpy.data.materials.new("WeaponMat"))
            for slot in obj.material_slots:
                mat = slot.material
                if not mat:
                    mat = bpy.data.materials.new("WeaponMat")
                    slot.material = mat
                mat.use_nodes = True
                nt = mat.node_tree
                nt.nodes.clear()
                out = nt.nodes.new("ShaderNodeOutputMaterial")
                bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
                bsdf.inputs["Roughness"].default_value = 0.7
                tex_node = nt.nodes.new("ShaderNodeTexImage")
                tex_node.image = tex_img
                nt.links.new(tex_node.outputs["Color"], bsdf.inputs["Base Color"])
                nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])

    bpy.ops.export_scene.gltf(
        filepath=args.out_glb,
        export_format="GLB",
        export_yup=True,
        export_materials="EXPORT",
        export_animations=False,
    )

    size = bbox_max - bbox_min
    info = {
        "source": os.path.basename(args.model),
        "out_glb": os.path.basename(args.out_glb),
        "bytes": os.path.getsize(args.out_glb),
        "meshes": len(meshes),
        "bbox_min": [round(float(x), 4) for x in bbox_min],
        "bbox_max": [round(float(x), 4) for x in bbox_max],
        "bbox_size": [round(float(x), 4) for x in size],
    }
    print("STATIC_GLB_OK", json.dumps(info, ensure_ascii=False))


if __name__ == "__main__":
    main()
