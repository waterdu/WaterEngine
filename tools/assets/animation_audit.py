"""Compare final GLB timelines with an existing Blender exporter report."""

from collections import Counter
import hashlib
import json
import math
import re

from . import AssetError
from .gltf_rig import load_glb_json


def _array(doc, key):
    value = doc.get(key, [])
    if not isinstance(value, list) or any(not isinstance(v, dict) for v in value):
        raise AssetError(f"{key}:expected_object_array")
    return value


def _time(value):
    if type(value) not in (float, int) or not 0 <= value <= 1e12 or not math.isfinite(value):
        raise AssetError("animation_input:invalid_time")
    return float(value)


def _bound(acc, key):
    value = acc.get(key)
    if not isinstance(value, list) or len(value) != 1:
        raise AssetError(f"animation_input:missing_scalar_{key}")
    return _time(value[0])


def sha256_file(path):
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def scan_animations(doc):
    accessors = _array(doc, "accessors")
    skins = _array(doc, "skins")
    result = []
    for i, animation in enumerate(_array(doc, "animations")):
        name = animation.get("name")
        if name is not None and not isinstance(name, str):
            raise AssetError(f"animation[{i}]:invalid_name")
        timelines = []
        samplers = _array(animation, "samplers")
        channels = _array(animation, "channels")
        used = set()
        for channel in channels:
            idx = channel.get("sampler")
            if type(idx) is not int or not 0 <= idx < len(samplers):
                raise AssetError(f"animation[{i}]:invalid_sampler_index")
            used.add(idx)
        inputs = set()
        for idx in sorted(used):
            index = samplers[idx].get("input")
            if type(index) is not int or not 0 <= index < len(accessors):
                raise AssetError(f"animation[{i}]:invalid_input_index")
            if index in inputs:
                continue
            inputs.add(index)
            acc = accessors[index]
            count = acc.get("count")
            if (acc.get("type") != "SCALAR" or acc.get("componentType") != 5126 or
                    type(count) is not int or count < 1):
                raise AssetError(f"animation[{i}]:invalid_time_accessor")
            lo, hi = _bound(acc, "min"), _bound(acc, "max")
            if hi < lo or (count == 1 and lo != hi) or (count > 1 and lo == hi):
                raise AssetError(f"animation[{i}]:invalid_timeline_range")
            timelines.append({"start_seconds": lo, "end_seconds": hi, "keys": count,
                              "average_keys_hz": round((count - 1) / (hi - lo), 5) if hi > lo else None})
        if not timelines:
            raise AssetError(f"animation[{i}]:missing_timeline")
        start = min(a["start_seconds"] for a in timelines)
        end = max(a["end_seconds"] for a in timelines)
        result.append({"index": i, "name": name, "start_seconds": start, "end_seconds": end,
                       "span_seconds": round(end - start, 7), "channels": len(channels),
                       "timeline_ranges": timelines})
    skin_joint_counts = []
    for skin in skins:
        joints = skin.get("joints")
        if not isinstance(joints, list):
            raise AssetError("skins:expected_joints_array")
        skin_joint_counts.append(len(joints))
    return result, skin_joint_counts


def audit_animation(path, report_path=None, clips=(), expected_seconds=None, expected_source_sha=None):
    rows, joint_counts = scan_animations(load_glb_json(path))
    sha = sha256_file(path)
    size = path.stat().st_size
    errors = []
    names = Counter(r["name"] for r in rows if r["name"] is not None)
    errors.extend(f"duplicate_glb_name:{name}" for name, n in names.items() if n > 1)
    errors.extend(f"missing_exact_clip:{name}" for name in clips if not names[name])
    wanted = [r for r in rows if not clips or r["name"] in clips]
    output = {"name": path.name, "bytes": size, "sha256": sha,
              "skin_joint_counts": joint_counts, "clips": wanted, "errors": errors}
    bake = []
    trusted = False
    if report_path:
        report = json.loads(report_path.read_text(encoding="utf-8"))
        if not isinstance(report, dict):
            raise AssetError("report:expected_object")
        reported = _array(report, "animations")
        reported_sha = report.get("exported_character_glb_sha256")
        if (report.get("exported_character_glb_bytes") != size or len(reported) != len(rows)
                or any(a.get("index") != b["index"] or a.get("name") != b["name"] or
                       (a.get("channels") is not None and a["channels"] != b["channels"]) or
                       (a.get("duration_seconds") is not None and
                        abs(_time(a["duration_seconds"]) - b["end_seconds"]) > 0.0001)
                       for a, b in zip(reported, rows))
                or (reported_sha is not None and (not isinstance(reported_sha, str)
                                                  or reported_sha.lower() != sha))):
            errors.append("report_does_not_match_glb")
            status = "different_glb"
        else:
            trusted = reported_sha is not None
            status = "verified_sha256" if trusted else "legacy_inventory_match_not_verified"
        character = report.get("character", {})
        if not isinstance(character, dict):
            raise AssetError("report.character:expected_object")
        output["blender_report"] = {"status": status, "reported_bytes": report.get("exported_character_glb_bytes"),
                                    "reported_source_model": report.get("source_model"),
                                    "reported_armatures": [
                                        {k: a.get(k) for k in ("name", "bone_count", "hierarchy_sha256")}
                                        for a in _array(character, "armatures")]}
        bake = _array(report, "retargeted_animations")
        sources = {}
        for entry in bake:
            name = entry.get("exported_clip", entry.get("baked_action"))
            if not isinstance(name, str):
                raise AssetError("report.retargeted_animations:expected_clip_name")
            sources.setdefault(name, []).append(entry)
        for row in wanted:
            matches = sources.get(row["name"], [])
            if len(matches) > 1:
                errors.append(f"ambiguous_report_clip:{row['name']}")
            elif matches:
                entry = matches[0]
                row["reported_bake"] = {
                    k: entry.get(k) for k in ("source_file", "source_sha256", "source_action", "baked_action",
                                              "frame_start", "frame_end", "fps", "fps_base",
                                              "duration_sec", "matched_bone_count")
                }
                if status != "different_glb" and entry.get("duration_sec") is not None:
                    delta = round(row["span_seconds"] - _time(entry["duration_sec"]), 7)
                    row["glb_minus_bake_seconds"] = delta
                    if abs(delta) > 0.001:
                        errors.append(f"bake_span_mismatch:{row['name']}")
    if expected_seconds is not None and len(wanted) == 1:
        if abs(wanted[0]["span_seconds"] - _time(expected_seconds)) > 0.001:
            errors.append(f"expected_span_mismatch:{wanted[0]['name']}")
    if expected_source_sha is not None and len(wanted) == 1:
        if not re.fullmatch("[a-f0-9A-F]{64}", expected_source_sha):
            raise AssetError("expected_source_sha256:invalid_digest")
        source = wanted[0].get("reported_bake", {}).get("source_sha256")
        if not trusted or not isinstance(source, str):
            errors.append(f"source_unverified:{wanted[0]['name']}")
        elif source.lower() != expected_source_sha.lower():
            errors.append(f"source_sha256_mismatch:{wanted[0]['name']}")
    return output
