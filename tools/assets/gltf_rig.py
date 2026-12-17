"""Measure default node origins in a GLB 2.0 hierarchy, without loading mesh data."""

from __future__ import annotations

from dataclasses import dataclass
import json
import math
import os
from pathlib import Path
import struct

from . import AssetError

_HEADER = struct.Struct("<4sII")
_CHUNK = struct.Struct("<I4s")
_MAX_JSON_BYTES = 32 * 1024 * 1024


def _reject_constant(token):
    raise AssetError(f"not_a_json_number:{token}")


def load_glb_json(path: Path) -> dict:
    """Read only the GLB JSON chunk and check the container's chunk boundaries."""
    try:
        with Path(path).open("rb") as stream:
            raw = stream.read(_HEADER.size)
            if len(raw) != _HEADER.size:
                raise AssetError("truncated_glb_header")
            magic, version, total = _HEADER.unpack(raw)
            if magic != b"glTF" or version != 2:
                raise AssetError("expected_glb_2_header")
            if total != os.fstat(stream.fileno()).st_size:
                raise AssetError("glb_length_mismatch")
            raw = stream.read(_CHUNK.size)
            if len(raw) != _CHUNK.size:
                raise AssetError("missing_glb_json_chunk")
            length, kind = _CHUNK.unpack(raw)
            if kind != b"JSON" or length % 4 or not 0 < length <= _MAX_JSON_BYTES:
                raise AssetError("invalid_glb_json_chunk")
            if length > total - stream.tell():
                raise AssetError("truncated_glb_json_chunk")
            doc = json.loads(stream.read(length).decode("utf-8"), parse_constant=_reject_constant)
            while stream.tell() < total:
                raw = stream.read(_CHUNK.size)
                if len(raw) != _CHUNK.size:
                    raise AssetError("truncated_glb_chunk_header")
                length, kind = _CHUNK.unpack(raw)
                if kind == b"JSON" or length % 4 or length > total - stream.tell():
                    raise AssetError("invalid_glb_chunk")
                stream.seek(length, os.SEEK_CUR)
        asset = doc.get("asset") if isinstance(doc, dict) else None
        if (not isinstance(asset, dict) or asset.get("version") != "2.0" or
                asset.get("minVersion", "2.0") != "2.0"):
            raise AssetError("$.asset:expected_gltf_2_0")
        return doc
    except (AssetError, json.JSONDecodeError, UnicodeError, RecursionError, OSError) as exc:
        raise AssetError(f"{Path(path).name}:{exc}") from exc


@dataclass(frozen=True)
class NodeOrigin:
    index: int
    name: str | None
    position: tuple[float, float, float]


def _as_finite(value, path):
    if type(value) not in (int, float):
        raise AssetError(f"{path}:expected_finite_number")
    try:
        number = float(value)
    except OverflowError as exc:
        raise AssetError(f"{path}:expected_finite_number") from exc
    if not math.isfinite(number):
        raise AssetError(f"{path}:expected_finite_number")
    return number


def _vector(values, count, path):
    if not isinstance(values, (list, tuple)) or len(values) != count:
        raise AssetError(f"{path}:expected_{count}_numbers")
    return [_as_finite(value, f"{path}[{i}]") for i, value in enumerate(values)]


def _identity():
    return [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]


def _mul(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def _local_matrix(node, path):
    if "matrix" in node:
        if any(key in node for key in ("translation", "rotation", "scale")):
            raise AssetError(f"{path}:matrix_and_trs_are_mutually_exclusive")
        m = _vector(node["matrix"], 16, f"{path}.matrix")
        if [m[3], m[7], m[11], m[15]] != [0.0, 0.0, 0.0, 1.0]:
            raise AssetError(f"{path}.matrix:expected_affine_matrix")
        return [[m[c * 4 + r] for c in range(4)] for r in range(4)]
    tx, ty, tz = _vector(node.get("translation", (0, 0, 0)), 3, f"{path}.translation")
    x, y, z, w = _vector(node.get("rotation", (0, 0, 0, 1)), 4, f"{path}.rotation")
    if not math.isclose(x*x + y*y + z*z + w*w, 1.0, rel_tol=1e-4):
        raise AssetError(f"{path}.rotation:expected_unit_quaternion")
    sx, sy, sz = _vector(node.get("scale", (1, 1, 1)), 3, f"{path}.scale")
    xx, yy, zz = x * x, y * y, z * z
    xy, xz, yz = x * y, x * z, y * z
    wx, wy, wz = w * x, w * y, w * z
    return [
        [(1 - 2 * (yy + zz)) * sx, 2 * (xy - wz) * sy, 2 * (xz + wy) * sz, tx],
        [2 * (xy + wz) * sx, (1 - 2 * (xx + zz)) * sy, 2 * (yz - wx) * sz, ty],
        [2 * (xz - wy) * sx, 2 * (yz + wx) * sy, (1 - 2 * (xx + yy)) * sz, tz],
        [0.0, 0.0, 0.0, 1.0],
    ]


def _node_index(value, count, path):
    if type(value) is not int or not 0 <= value < count:
        raise AssetError(f"{path}:invalid_node_index")
    return value


def _joint_indices(doc, count):
    skins = doc.get("skins", [])
    if not isinstance(skins, list):
        raise AssetError("$.skins:expected_array")
    joint_set = set()
    for i, skin in enumerate(skins):
        joints = skin.get("joints") if isinstance(skin, dict) else None
        if not isinstance(joints, list) or not joints:
            raise AssetError(f"$.skins[{i}].joints:expected_nonempty_array")
        indices = [_node_index(value, count, f"$.skins[{i}].joints[{j}]") for j, value in enumerate(joints)]
        if len(set(indices)) != len(indices):
            raise AssetError(f"$.skins[{i}].joints:duplicate_joint")
        joint_set.update(indices)
    return joint_set


def measure_node_origins(doc: dict, *, joints_only: bool = False) -> list[NodeOrigin]:
    """Traverse every root in index order and preserve duplicate names by index."""
    nodes = doc.get("nodes", []) if isinstance(doc, dict) else None
    if not isinstance(nodes, list):
        raise AssetError("$.nodes:expected_array")
    parents = [None] * len(nodes)
    for i, node in enumerate(nodes):
        path = f"$.nodes[{i}]"
        if not isinstance(node, dict):
            raise AssetError(f"{path}:expected_node_object")
        if "name" in node and not isinstance(node["name"], str):
            raise AssetError(f"{path}.name:expected_string")
        children = node.get("children", [])
        if not isinstance(children, list):
            raise AssetError(f"{path}.children:expected_array")
        for j, value in enumerate(children):
            child = _node_index(value, len(nodes), f"{path}.children[{j}]")
            if parents[child] is not None:
                raise AssetError(f"{path}.children[{j}]:node_has_multiple_parent_edges")
            parents[child] = i

    selected = _joint_indices(doc, len(nodes)) if joints_only else None
    stack = [(i, _identity()) for i in reversed(range(len(nodes))) if parents[i] is None]
    measured = []
    visited = 0
    while stack:
        index, parent = stack.pop()
        path = f"$.nodes[{index}]"
        node = nodes[index]
        world = _mul(parent, _local_matrix(node, path))
        if not all(math.isfinite(value) for row in world for value in row):
            raise AssetError(f"{path}:non_finite_world_transform")
        position = (world[0][3], world[1][3], world[2][3])
        if selected is None or index in selected:
            measured.append(NodeOrigin(index, node.get("name"), position))
        stack.extend((child, world) for child in reversed(node.get("children", [])))
        visited += 1
    if visited != len(nodes):
        raise AssetError("$.nodes:cyclic_hierarchy")
    return measured
