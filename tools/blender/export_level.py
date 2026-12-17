"""WaterEngine generic headless Blender static level exporter (FBX/GLB -> GLB + report.json).

Offline asset pipeline tool only (never enters runtime). Zero game-specific assumptions.
Usage:
  blender --background --factory-startup --python tools/blender/export_level.py -- ^
    --model input.fbx --out-dir build/level-out --scale 1.0 --max-triangles 150000
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import sys


def validate_report(report: dict, max_triangles: int = 200000, max_materials: int = 64) -> list[str]:
    """Validate an exported level report dict without requiring Blender."""
    errors: list[str] = []
    if report.get("schema_version") != 1:
        errors.append("schema_version must be 1")
    for key in ("source_name", "output_glb", "sha256"):
        val = report.get(key)
        if not isinstance(val, str) or not val:
            errors.append(f"missing or empty {key}")
        elif ":" in val or val.startswith("/") or val.startswith("\\") or ".." in val:
            errors.append(f"unsafe or absolute path in {key}")
    meshes = report.get("mesh_count", 0)
    tris = report.get("triangle_count", -1)
    mats = report.get("material_count", -1)
    if not isinstance(meshes, int) or meshes <= 0:
        errors.append("mesh_count must be > 0")
    if not isinstance(tris, int) or tris <= 0 or tris > max_triangles:
        errors.append(f"triangle_count out of budget (1..{max_triangles}): {tris}")
    if not isinstance(mats, int) or mats < 0 or mats > max_materials:
        errors.append(f"material_count out of budget (0..{max_materials}): {mats}")
    bmin = report.get("bbox_min")
    bmax = report.get("bbox_max")
    if (not isinstance(bmin, list) or not isinstance(bmax, list) or
            len(bmin) != 3 or len(bmax) != 3 or
            any(bmin[i] > bmax[i] for i in range(3))):
        errors.append("invalid bbox_min/bbox_max")
    return errors


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def parse_args(argv: list[str]) -> argparse.Namespace:
    p = argparse.ArgumentParser(allow_abbrev=False)
    p.add_argument("--model", required=True, help="Source static level mesh (.fbx / .glb / .gltf)")
    p.add_argument("--out-dir", required=True, help="Output directory for level.glb and report.json")
    p.add_argument("--scale", type=float, default=1.0)
    p.add_argument("--max-triangles", type=int, default=200000)
    p.add_argument("--max-materials", type=int, default=64)
    return p.parse_args(argv)


def main() -> int:
    import bpy  # type: ignore
    from mathutils import Vector  # type: ignore

    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    args = parse_args(argv)

    src = Path(args.model)
    if not src.is_file():
        raise SystemExit(f"missing source level model: {src}")

    out_dir = Path(args.out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)
    out_glb = out_dir / "level.glb"
    out_report = out_dir / "report.json"

    bpy.ops.wm.read_factory_settings(use_empty=True)
    ext = src.suffix.lower()
    if ext == ".fbx":
        res = bpy.ops.import_scene.fbx(filepath=str(src), global_scale=args.scale)
    elif ext in (".glb", ".gltf"):
        res = bpy.ops.import_scene.gltf(filepath=str(src))
    else:
        raise SystemExit(f"unsupported level format: {ext}")
    if "FINISHED" not in res:
        raise SystemExit(f"Blender import failed: {src}")

    # Strip non-mesh scene clutter (cameras, lights, armatures) for static level export.
    for obj in list(bpy.data.objects):
        if obj.type != "MESH":
            bpy.data.objects.remove(obj, do_unlink=True)

    meshes = [o for o in bpy.data.objects if o.type == "MESH"]
    if not meshes:
        raise SystemExit("no mesh objects found in level source")

    bbox_min = Vector((1e9, 1e9, 1e9))
    bbox_max = Vector((-1e9, -1e9, -1e9))
    tri_count = 0
    mat_names: set[str] = set()

    for obj in meshes:
        obj.data.calc_loop_triangles()
        tri_count += len(obj.data.loop_triangles)
        for slot in obj.material_slots:
            if slot.material:
                mat_names.add(slot.material.name)
        for corner in obj.bound_box:
            wc = obj.matrix_world @ Vector(corner)
            for axis in range(3):
                bbox_min[axis] = min(bbox_min[axis], wc[axis])
                bbox_max[axis] = max(bbox_max[axis], wc[axis])

    bpy.ops.export_scene.gltf(
        filepath=str(out_glb),
        export_format="GLB",
        export_yup=True,
        export_materials="EXPORT",
        export_animations=False,
    )

    report = {
        "schema_version": 1,
        "source_name": src.name,
        "output_glb": out_glb.name,
        "bytes": os.path.getsize(out_glb),
        "sha256": _sha256_file(out_glb),
        "mesh_count": len(meshes),
        "triangle_count": tri_count,
        "material_count": len(mat_names),
        "bbox_min": [round(float(x), 4) for x in bbox_min],
        "bbox_max": [round(float(x), 4) for x in bbox_max],
    }

    errors = validate_report(report, args.max_triangles, args.max_materials)
    if errors:
        raise SystemExit("LEVEL EXPORT BUDGET/VALIDATION FAIL: " + "; ".join(errors))

    out_report.write_text(json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")
    print(f"WE_LEVEL_EXPORT_OK meshes={len(meshes)} tris={tri_count} mats={len(mat_names)} bytes={report['bytes']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
