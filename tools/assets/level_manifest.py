"""Offline schema-v1 checks for WaterEngine integer level geometry."""

from __future__ import annotations

from dataclasses import dataclass
import json
from pathlib import Path
import re

from . import AssetError

SCHEMA_VERSION = 1
MAX_COORD = 24_576_000
_MAX_JSON_DEPTH = 32
# The runtime strict parser accepts raw UTF-8 but not the JSON \u escape.
_ESCAPES = re.compile(r'\\(?:\\|u)')


def _unique_object(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise AssetError(f"duplicate_json_key:{key}")
        result[key] = value
    return result


def _integer(token):
    # Runtime storage is a signed 64-bit integer, even in unknown metadata.
    if len(token.lstrip("-")) > 19:
        raise AssetError("integer_overflow")
    value = int(token)
    if not -(1 << 63) <= value < (1 << 63):
        raise AssetError("integer_overflow")
    return value


def _reject_float(_):
    raise AssetError("float_literal_rejected:strict_json_requires_integers")


def _reject_constant(token):
    raise AssetError(f"not_a_json_number:{token}")


def load_strict(path: Path, *, max_bytes: int | None = None) -> dict:
    """Read a UTF-8, integer-only level document without losing duplicate keys."""
    try:
        if max_bytes is None:
            text = Path(path).read_text(encoding="utf-8")
        else:
            with Path(path).open("rb") as stream:
                raw = stream.read(max_bytes + 1)
            if len(raw) > max_bytes:
                raise AssetError(f"file_too_large:{max_bytes}_bytes")
            text = raw.decode("utf-8")
        if any(match[0] == r"\u" for match in _ESCAPES.finditer(text)):
            raise AssetError("unsupported_escape_sequence")
        doc = json.loads(
            text,
            object_pairs_hook=_unique_object,
            parse_int=_integer,
            parse_float=_reject_float,
            parse_constant=_reject_constant,
        )
        if not isinstance(doc, dict):
            raise AssetError("$:expected_root_object")
        stack = [(doc, 1)]
        while stack:
            container, depth = stack.pop()
            if depth > _MAX_JSON_DEPTH:
                raise AssetError("max_nesting_exceeded")
            values = container.values() if isinstance(container, dict) else container
            stack.extend((child, depth + 1) for child in values if isinstance(child, (dict, list)))
        return doc
    except (AssetError, json.JSONDecodeError, UnicodeError, RecursionError, OSError) as exc:
        raise AssetError(f"{Path(path).name}:{exc}") from exc


Point3 = tuple[int, int, int]
Aabb = tuple[Point3, Point3]


@dataclass
class LevelGeometry:
    id: str
    bounds: Aabb
    spawns: dict[str, Point3]
    colliders: dict[str, Aabb]
    asset_path: str


def _require(ok, field, reason):
    if not ok:
        raise AssetError(f"{field}:{reason}")


def _read_int(value, field: str, lo: int, hi: int) -> int:
    _require(type(value) is int, field, "expected_integer")
    _require(lo <= value <= hi, field, f"integer_out_of_range({value})")
    return value


def _read_point(value, field: str) -> Point3:
    _require(isinstance(value, list) and len(value) == 3, field, "expected_int3_array")
    x, y, z = [_read_int(v, f"{field}[{i}]", -MAX_COORD, MAX_COORD) for i, v in enumerate(value)]
    return x, y, z


def _read_aabb(value, field: str) -> Aabb:
    _require(isinstance(value, dict), field, "expected_aabb_object")
    _require("min" in value and "max" in value, field, "missing_aabb_min_or_max")
    lo = _read_point(value["min"], f"{field}.min")
    hi = _read_point(value["max"], f"{field}.max")
    _require(all(a <= b for a, b in zip(lo, hi)), field, "inverted_aabb_bounds")
    return lo, hi


def _safe_relative_path(path: str) -> bool:
    return bool(path) and path[0] not in "/\\" and path[1:2] != ":" and ".." not in re.split(r"[\\/]", path)


def point_in_aabb(point: Point3, box: Aabb) -> bool:
    """Inclusive containment, including points on the face."""
    lo, hi = box
    return all(a <= coordinate <= b for coordinate, a, b in zip(point, lo, hi))


def validate_level_manifest(doc: dict) -> LevelGeometry:
    """Validate runtime level fields, leaving project naming/policy untouched."""
    _require(isinstance(doc, dict), "$", "expected_root_object")
    _require(type(doc.get("schema_version")) is int and doc["schema_version"] == SCHEMA_VERSION,
             "$.schema_version", "must_be_1")
    level_id = doc.get("id")
    _require(isinstance(level_id, str) and level_id, "$.id", "missing_or_empty_id")
    asset_path = doc.get("asset_path")
    _require(isinstance(asset_path, str) and _safe_relative_path(asset_path),
             "$.asset_path", "invalid_or_unsafe")
    _require("bounds" in doc, "$.bounds", "missing_required_field")
    bounds = _read_aabb(doc["bounds"], "$.bounds")

    spawns = doc.get("spawns")
    _require(isinstance(spawns, list) and spawns, "$.spawns", "missing_or_empty_spawns")
    positions: dict[str, Point3] = {}
    for index, spawn in enumerate(spawns):
        path = f"$.spawns[{index}]"
        _require(isinstance(spawn, dict), path, "expected_spawn_object")
        sid = spawn.get("id")
        _require(isinstance(sid, str) and sid, f"{path}.id", "missing_or_empty_spawn_id")
        _require(sid not in positions, f"{path}.id", f"duplicate_spawn_id({sid})")
        _require("position" in spawn, f"{path}.position", "missing_required_field")
        position = _read_point(spawn["position"], f"{path}.position")
        _require(point_in_aabb(position, bounds), f"{path}.position", "spawn_outside_level_bounds")
        facing = _read_int(spawn.get("facing"), f"{path}.facing", -1, 1)
        _require(facing != 0, f"{path}.facing", "facing_must_be_pos1_or_neg1")
        positions[sid] = position

    colliders = doc.get("colliders", [])
    _require(isinstance(colliders, list), "$.colliders", "expected_array")
    boxes: dict[str, Aabb] = {}
    for index, collider in enumerate(colliders):
        path = f"$.colliders[{index}]"
        _require(isinstance(collider, dict), path, "expected_collider_object")
        cid = collider.get("id")
        _require(isinstance(cid, str) and cid, f"{path}.id", "missing_or_empty_collider_id")
        _require(cid not in boxes, f"{path}.id", f"duplicate_collider_id({cid})")
        _require("box" in collider, f"{path}.box", "missing_required_field")
        boxes[cid] = _read_aabb(collider["box"], f"{path}.box")
        _read_int(collider.get("layer_mask", 1), f"{path}.layer_mask", 0, 0xFFFFFFFF)

    return LevelGeometry(level_id, bounds, positions, boxes, asset_path)


def require_clear_spawns(level: LevelGeometry) -> None:
    """Optional art-pipeline policy: disallow spawn points in any static AABB."""
    for sid, position in level.spawns.items():
        for cid, box in level.colliders.items():
            _require(not point_in_aabb(position, box), f"$.spawns.{sid}", f"spawn_inside_{cid}")
