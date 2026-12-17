"""WaterEngine command-line entry for offline geometry authoring and validation."""

import argparse
from dataclasses import asdict
import json
from pathlib import Path
import sys

if not __package__:
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from assets import AssetError
from assets.animation_audit import audit_animation
from assets.gltf_rig import load_glb_json, measure_node_origins
from assets.level_manifest import load_strict, require_clear_spawns, validate_level_manifest
from assets.scene_compiler import write_scene


def main() -> int:
    cli = argparse.ArgumentParser(description=__doc__)
    commands = cli.add_subparsers(dest="command", required=True)
    level = commands.add_parser("level", help="check WaterEngine level schema-v1")
    level.add_argument("files", nargs="+", type=Path)
    level.add_argument("--clear-spawns", action="store_true", help="reject points inside any collider")
    rig = commands.add_parser("rig", help="measure GLB 2.0 node origins in world coordinates")
    rig.add_argument("file", type=Path)
    rig.add_argument("--joints-only", action="store_true", help="only skin joint indices")
    scene = commands.add_parser("scene", help="compile a bounded static geometry recipe to GLB")
    scene.add_argument("file", type=Path)
    scene.add_argument("--out", type=Path, required=True, help="path to create; existing files are not overwritten")
    anim = commands.add_parser("animation", help="audit exact GLB clips against a Blender report")
    anim.add_argument("file", type=Path)
    anim.add_argument("--report", type=Path, help="existing export_character.py report.json")
    anim.add_argument("--clip", action="append", default=[], help="exact exported clip name (repeatable)")
    anim.add_argument("--expect-seconds", type=float, help="expected GLB clip span, with one --clip")
    anim.add_argument("--expect-source-sha256", help="expected source FBX hash, with one --clip and --report")
    args = cli.parse_args()
    if args.command == "animation":
        if args.expect_source_sha256 and args.report is None:
            anim.error("--expect-source-sha256 requires --report")
        if (args.expect_seconds is not None or args.expect_source_sha256) and len(args.clip) != 1:
            anim.error("expectation flags require exactly one --clip")

    path = args.files[0] if args.command == "level" else args.file

    try:
        if args.command == "level":
            levels = []
            for path in args.files:
                geometry = validate_level_manifest(load_strict(path))
                if args.clear_spawns:
                    require_clear_spawns(geometry)
                levels.append(asdict(geometry))
            output = {"levels": levels}
        elif args.command == "rig":
            path = args.file
            output = {"nodes": [asdict(node) for node in measure_node_origins(
                load_glb_json(path), joints_only=args.joints_only)]}
        elif args.command == "animation":
            output = audit_animation(path, args.report, args.clip, args.expect_seconds, args.expect_source_sha256)
        else:
            path = args.file
            output = write_scene(path, args.out)
    except (AssetError, OSError, ValueError) as exc:
        message = str(exc)
        print(message if message.startswith(path.name + ":") else f"{path.name}: {message}", file=sys.stderr)
        return 1
    print(json.dumps(output, indent=2, allow_nan=False))
    return 1 if args.command == "animation" and output["errors"] else 0


if __name__ == "__main__":
    raise SystemExit(main())
