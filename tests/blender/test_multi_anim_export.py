"""
WE-BLENDER-1 self-test:
Generates a synthetic character + 2 animation clips in build/we-blender-1/, runs
tools/blender/export_character.py twice independently (via --anim-clips), plus
repeated --anim and legacy single --anim compatibility checks, and verifies
report.json equality, .glb SHA-256 byte identity, animations manifest, and
<=256 joints / <=4 weights constraints.
"""

import argparse
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def read_glb_json(path: Path) -> dict:
    with path.open("rb") as f:
        hdr = f.read(20)
        magic, version, total_len, chunk_len, chunk_type = struct.unpack("<5I", hdr)
        assert magic == 0x46546C67 and version == 2 and chunk_type == 0x4E4F534A
        assert total_len == path.stat().st_size
        return json.loads(f.read(chunk_len).decode("utf-8"))


def find_blender(explicit: str) -> str:
    if explicit and os.path.isfile(explicit):
        return explicit
    env_b = os.environ.get("BLENDER_EXE", "")
    if env_b and os.path.isfile(env_b):
        return env_b
    found = shutil.which("blender")
    if found:
        return found
    for variable in ("ProgramFiles", "ProgramW6432"):
        program_files = os.environ.get(variable)
        if not program_files:
            continue
        root = Path(program_files) / "Blender Foundation"
        if root.is_dir():
            hits = sorted(root.rglob("blender.exe"))
            if hits:
                return str(hits[-1])
    raise FileNotFoundError("blender.exe not found; pass --blender or set BLENDER_EXE")


def run_blender(blender: str, script: Path, extra_args: list[str]) -> float:
    t0 = time.perf_counter()
    cmd = [blender, "--background", "--factory-startup", "--python-exit-code", "1", "--python", str(script), "--"] + extra_args
    proc = subprocess.run(cmd, capture_output=True, text=True)
    dt = time.perf_counter() - t0
    if proc.returncode != 0:
        raise RuntimeError(f"Blender failed (code={proc.returncode}): {' '.join(cmd)}\nSTDOUT:\n{proc.stdout}\nSTDERR:\n{proc.stderr}")
    return dt


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--blender", default="")
    parser.add_argument("--out-base", default="build/we-blender-1")
    args = parser.parse_args()

    repo = Path(__file__).resolve().parents[2]
    blender = find_blender(args.blender)
    out_base = (repo / args.out_base).resolve()
    if out_base.exists():
        shutil.rmtree(out_base)
    out_base.mkdir(parents=True, exist_ok=True)

    sample_dir = out_base / "sample"
    gen_script = repo / "tests/blender/generate_multi_anim_sample.py"
    export_script = repo / "tools/blender/export_character.py"

    # 1. Generate synthetic model + 2 clips.
    run_blender(blender, gen_script, [str(sample_dir)])
    model_fbx = sample_dir / "model.fbx"
    idle_fbx = sample_dir / "idle.fbx"
    attack_fbx = sample_dir / "attack.fbx"
    assert model_fbx.is_file() and idle_fbx.is_file() and attack_fbx.is_file()

    # 2. Run 1 & Run 2 via --anim-clips (pass in reverse order on Run 2 to verify deterministic sort!).
    run1 = out_base / "run1"
    run2 = out_base / "run2"
    dt1 = run_blender(blender, export_script, [
        "--model", str(model_fbx),
        "--anim-clips", str(idle_fbx), str(attack_fbx),
        "--out-dir", str(run1),
    ])
    dt2 = run_blender(blender, export_script, [
        "--model", str(model_fbx),
        "--anim-clips", str(attack_fbx), str(idle_fbx),
        "--out-dir", str(run2),
    ])

    rep1_raw = (run1 / "report.json").read_text(encoding="utf-8")
    rep2_raw = (run2 / "report.json").read_text(encoding="utf-8")
    assert rep1_raw == rep2_raw, "report.json mismatch between run1 and run2"

    sha1 = sha256_file(run1 / "character.glb")
    sha2 = sha256_file(run2 / "character.glb")
    assert sha1 == sha2, f"character.glb SHA-256 mismatch: {sha1} != {sha2}"

    rep1 = json.loads(rep1_raw)
    anims = rep1.get("animations", [])
    assert len(anims) == 2, f"expected 2 animations, got {anims}"
    assert [a["index"] for a in anims] == [0, 1]
    assert [a["name"] for a in anims] == ["attack", "idle"], f"unexpected order/names: {anims}"
    assert anims[0]["duration_seconds"] > anims[1]["duration_seconds"] > 0.0
    assert all(a["channels"] > 0 for a in anims)

    risk = rep1["filament_risk_assessment"]
    assert 1 <= risk["max_exported_gltf_joints"] <= 256
    assert 1 <= risk["max_weights_per_vertex"] <= 4
    assert risk["vertices_over_4_weights"] == 0
    assert risk["exceeds_256_ubo_joint_limit"] is False

    glb_json = read_glb_json(run1 / "character.glb")
    assert len(glb_json.get("animations", [])) == 2

    # 3. Verify repeated --anim produces byte-identical character.glb & report.json.
    run_rep = out_base / "run_repeated_anim"
    dt_rep = run_blender(blender, export_script, [
        "--model", str(model_fbx),
        "--anim", str(idle_fbx),
        "--anim", str(attack_fbx),
        "--out-dir", str(run_rep),
    ])
    sha_rep = sha256_file(run_rep / "character.glb")
    assert sha_rep == sha1, f"repeated --anim SHA-256 mismatch: {sha_rep} != {sha1}"
    assert (run_rep / "report.json").read_text(encoding="utf-8") == rep1_raw

    # 4. Verify backward-compatible single --anim mode still emits animation.glb & report["animation"].
    run_legacy = out_base / "run_legacy_single"
    dt_leg = run_blender(blender, export_script, [
        "--model", str(model_fbx),
        "--anim", str(idle_fbx),
        "--out-dir", str(run_legacy),
    ])
    rep_leg = json.loads((run_legacy / "report.json").read_text(encoding="utf-8"))
    assert rep_leg["animation"] is not None and rep_leg["animation"]["source_file"] == "idle.fbx"
    assert (run_legacy / "animation.glb").is_file()

    summary = {
        "blender_version": rep1["blender_version"],
        "character_glb_bytes": rep1["exported_character_glb_bytes"],
        "character_glb_sha256": sha1,
        "run1_sec": round(dt1, 2),
        "run2_sec": round(dt2, 2),
        "repeated_anim_sec": round(dt_rep, 2),
        "legacy_single_sec": round(dt_leg, 2),
        "animations": anims,
        "filament_risk_assessment": risk,
        "repeated_anim_sha256_match": sha_rep == sha1,
        "legacy_single_ok": True,
    }
    (out_base / "summary.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    print(f"WE-BLENDER-1 PASS: glb_bytes={summary['character_glb_bytes']} sha256={sha1} "
          f"anims={len(anims)} run1={dt1:.2f}s run2={dt2:.2f}s")


if __name__ == "__main__":
    main()
