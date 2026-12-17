"""Compile a bounded, inert scenery recipe to a self-contained glTF 2.0 GLB."""

from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
import math
from pathlib import Path
import re
import struct

from . import AssetError
from .level_manifest import load_strict

MAX_SOURCE_BYTES = 128 * 1024
MAX_OBJECTS = 128
MAX_MATERIALS = 32
MAX_CENTER_CM = 100_000
MAX_SIZE_CM = 20_000
_ID = re.compile(r"[a-z][a-z0-9_-]{0,47}")
_HALF = 0.7071067811865476
_YAW = {0: [0, 0, 0, 1], 90: [0, _HALF, 0, _HALF],
        180: [0, 1, 0, 0], 270: [0, -_HALF, 0, _HALF]}


@dataclass(frozen=True)
class SceneArtifact:
    glb: bytes
    report: dict


def _check(value, field, reason):
    if not value:
        raise AssetError(f"{field}:{reason}")


def _fields(obj, field, required, optional=()):
    _check(isinstance(obj, dict), field, "expected_object")
    for name in sorted(set(required) - obj.keys()):
        raise AssetError(f"{field}.{name}:required")
    for name in sorted(obj.keys() - set(required) - set(optional)):
        raise AssetError(f"{field}.{name}:unknown_field")


def _int(value, field, low, high):
    _check(type(value) is int, field, "expected_integer")
    _check(low <= value <= high, field, f"expected_{low}_through_{high}")
    return value


def _vec3(value, field, low, high):
    _check(isinstance(value, list) and len(value) == 3, field, "expected_int3")
    return tuple(_int(v, f"{field}[{i}]", low, high) for i, v in enumerate(value))


def _id(value, field):
    _check(isinstance(value, str) and _ID.fullmatch(value), field, "invalid_id")
    return value


def _linear_rgb(rgb):
    def decode(component):
        channel = component / 255
        linear = channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4
        return round(linear, 8)
    return [decode((rgb >> shift) & 255) for shift in (16, 8, 0)]


def _material(name, entry):
    field = f"$.materials.{name}"
    _fields(entry, field, ("base_rgb",), ("metallic_permille", "roughness_permille", "emissive_rgb"))
    rgb = _int(entry["base_rgb"], field + ".base_rgb", 0, 0xffffff)
    metal = _int(entry.get("metallic_permille", 0), field + ".metallic_permille", 0, 1000)
    rough = _int(entry.get("roughness_permille", 700), field + ".roughness_permille", 0, 1000)
    result = {"name": name, "pbrMetallicRoughness": {
        "baseColorFactor": _linear_rgb(rgb) + [1.0],
        "metallicFactor": metal / 1000,
        "roughnessFactor": rough / 1000,
    }}
    if "emissive_rgb" in entry:
        result["emissiveFactor"] = _linear_rgb(_int(entry["emissive_rgb"], field + ".emissive_rgb", 0, 0xffffff))
    return result


def _unit_box():
    # Face basis: tangent x bitangent == outward normal. Separate face vertices for hard normals.
    bases = (
        ((1, 0, 0), (0, 1, 0), (0, 0, 1)), ((-1, 0, 0), (0, -1, 0), (0, 0, 1)),
        ((0, 1, 0), (0, 0, 1), (1, 0, 0)), ((0, -1, 0), (0, 0, -1), (1, 0, 0)),
        ((0, 0, 1), (1, 0, 0), (0, 1, 0)), ((0, 0, -1), (-1, 0, 0), (0, 1, 0)),
    )
    positions, normals, indices = [], [], []
    for normal, tangent, bitangent in bases:
        base = len(positions) // 3
        for s, t in ((-1, -1), (1, -1), (1, 1), (-1, 1)):
            positions.extend((n + s*u + t*v) * 0.5 for n, u, v in zip(normal, tangent, bitangent))
            normals.extend(normal)
        indices.extend((base, base+1, base+2, base, base+2, base+3))
    pos, normal, idx = (struct.pack("<72f", *positions), struct.pack("<72f", *normals),
                         struct.pack("<36H", *indices))
    views = [
        {"buffer": 0, "byteOffset": 0, "byteLength": len(pos), "target": 34962},
        {"buffer": 0, "byteOffset": len(pos), "byteLength": len(normal), "target": 34962},
        {"buffer": 0, "byteOffset": len(pos)+len(normal), "byteLength": len(idx), "target": 34963},
    ]
    accessors = [
        {"bufferView": 0, "componentType": 5126, "count": 24, "type": "VEC3",
         "min": [-0.5]*3, "max": [0.5]*3},
        {"bufferView": 1, "componentType": 5126, "count": 24, "type": "VEC3"},
        {"bufferView": 2, "componentType": 5123, "count": 36, "type": "SCALAR"},
    ]
    return pos + normal + idx, views, accessors


def _pack_mesh(vertices, normals, indices):
    def floats(points):
        return struct.pack(f"<{len(points)*3}f", *(v for point in points for v in point))

    pos, normal = floats(vertices), floats(normals)
    idx = struct.pack(f"<{len(indices)}H", *indices)
    views = [
        {"buffer": 0, "byteOffset": 0, "byteLength": len(pos), "target": 34962},
        {"buffer": 0, "byteOffset": len(pos), "byteLength": len(normal), "target": 34962},
        {"buffer": 0, "byteOffset": len(pos)+len(normal), "byteLength": len(idx), "target": 34963},
    ]
    accessors = [
        {"bufferView": 0, "componentType": 5126, "count": len(vertices), "type": "VEC3",
         "min": [min(axis) for axis in zip(*vertices)], "max": [max(axis) for axis in zip(*vertices)]},
        {"bufferView": 1, "componentType": 5126, "count": len(normals), "type": "VEC3"},
        {"bufferView": 2, "componentType": 5123, "count": len(indices), "type": "SCALAR"},
    ]
    data = pos + normal + idx
    return data + b"\0" * (-len(data) % 4), views, accessors


def _unit_ramp():
    # High edge on -Z, low edge on +Z; Y is up. A solid prism, not a double-sided sheet.
    bl, br = (-.5, -.5, -.5), (.5, -.5, -.5)
    fl, fr = (-.5, -.5, .5), (.5, -.5, .5)
    tl, tr = (-.5, .5, -.5), (.5, .5, -.5)
    inside = (0, -1/6, -1/6)
    vertices, normals, indices = [], [], []
    faces = ((bl, br, fr, fl), (bl, br, tr, tl), (fl, fr, tr, tl), (bl, fl, tl), (br, fr, tr))
    for face in faces:
        p, q, r = face[:3]
        u, v = [b-a for a, b in zip(p,q)], [b-a for a, b in zip(p,r)]
        n = tuple(u[(i+1)%3]*v[(i+2)%3]-u[(i+2)%3]*v[(i+1)%3] for i in range(3))
        if sum(a*(b-c) for a,b,c in zip(n,p,inside)) < 0:
            face, n = tuple(reversed(face)), tuple(-a for a in n)
        length = math.sqrt(sum(a*a for a in n))
        first = len(vertices)
        vertices.extend(face)
        normals.extend([tuple(a/length for a in n)]*len(face))
        for i in range(1, len(face)-1):
            indices.extend((first, first+i, first+i+1))
    return _pack_mesh(vertices, normals, indices)


def _unit_cylinder():
    # 24 smooth side segments; caps have hard separate normals. Centers prevent degeneracy.
    count = 24
    ring = [(round(math.cos(2*math.pi*i/count), 9), round(math.sin(2*math.pi*i/count), 9))
            for i in range(count)]
    vertices, normals, indices = [], [], []
    for y in (-.5,.5):
        vertices.extend((x*.5, y, z*.5) for x,z in ring)
        normals.extend((x,0,z) for x,z in ring)
    for i in range(count):
        j = (i+1) % count
        indices.extend((i,count+i,count+j,i,count+j,j))
    for y, up in ((-.5,-1),(.5,1)):
        center = len(vertices)
        vertices.append((0,y,0))
        vertices.extend((x*.5,y,z*.5) for x,z in ring)
        normals.extend([(0,up,0)]*(count+1))
        for i in range(count):
            p, q = center+1+i, center+1+(i+1)%count
            indices.extend((center,q,p) if up == 1 else (center,p,q))
    return _pack_mesh(vertices, normals, indices)


_SHAPES = {"box": _unit_box, "ramp": _unit_ramp, "cylinder": _unit_cylinder}


def _geometry(used_shapes):
    binary, views, accessors, primitives = b"", [], [], {}
    for shape, build in _SHAPES.items():
        if shape not in used_shapes:
            continue
        blob, local_views, local_accessors = build()
        offset, next_view, next_accessor = len(binary), len(views), len(accessors)
        binary += blob
        views.extend(dict(v,byteOffset=v["byteOffset"]+offset) for v in local_views)
        accessors.extend(dict(a,bufferView=a["bufferView"]+next_view) for a in local_accessors)
        primitives[shape] = {
            "attributes": {"POSITION": next_accessor, "NORMAL": next_accessor+1}, "indices": next_accessor+2,
        }
    return binary, views, accessors, primitives


def compile_scene(doc: dict) -> SceneArtifact:
    """Validate a strict schema-v1 recipe and return GLB bytes plus stable audit data."""
    _fields(doc, "$", ("schema", "materials", "objects"))
    _int(doc["schema"], "$.schema", 1, 1)
    materials, objects = doc["materials"], doc["objects"]
    _check(isinstance(materials, dict) and 1 <= len(materials) <= MAX_MATERIALS,
           "$.materials", f"expected_1_through_{MAX_MATERIALS}_entries")
    _check(isinstance(objects, list) and 1 <= len(objects) <= MAX_OBJECTS,
           "$.objects", f"expected_1_through_{MAX_OBJECTS}_entries")
    names = sorted(_id(key, "$.materials") for key in materials)
    mat_index = {name: i for i, name in enumerate(names)}
    pbr = [_material(name, materials[name]) for name in names]
    nodes, seen, used = [], set(), set()
    bounds_min, bounds_max = [None]*3, [None]*3
    for i, obj in enumerate(objects):
        field = f"$.objects[{i}]"
        _fields(obj, field, ("id", "shape", "material", "center_cm", "size_cm"), ("yaw_deg","repeat"))
        stem = _id(obj["id"], field + ".id")
        shape = obj["shape"]
        _check(isinstance(shape,str) and shape in _SHAPES, field + ".shape", "expected_box_ramp_or_cylinder")
        material = _id(obj["material"], field + ".material")
        _check(material in mat_index, field + ".material", "unknown_material")
        center = _vec3(obj["center_cm"], field + ".center_cm", -MAX_CENTER_CM, MAX_CENTER_CM)
        size = _vec3(obj["size_cm"], field + ".size_cm", 1, MAX_SIZE_CM)
        yaw = _int(obj.get("yaw_deg", 0), field + ".yaw_deg", 0, 270)
        _check(yaw in _YAW, field + ".yaw_deg", "expected_0_90_180_or_270")
        count, step = 1, (0,0,0)
        if "repeat" in obj:
            r = obj["repeat"]
            _fields(r, field + ".repeat", ("count","step_cm"))
            count = _int(r["count"], field + ".repeat.count", 1, 64)
            step = _vec3(r["step_cm"], field + ".repeat.step_cm", -MAX_CENTER_CM, MAX_CENTER_CM)
            _check(count == 1 or any(step), field + ".repeat.step_cm", "zero_step_overlaps")
        _check(len(nodes) + count <= MAX_OBJECTS, field + ".repeat.count", "expanded_object_limit_128")
        extents = (size[2], size[1], size[0]) if yaw in (90, 270) else size
        used.add((shape,material))
        for copy in range(count):
            relative = f"{field}.repeat[{copy+1}]" if copy else field
            name = stem if copy == 0 else _id(f"{stem}_{copy+1}", relative + ".id")
            _check(name not in seen, relative + ".id", "duplicate_id")
            seen.add(name)
            where = tuple(_int(c+copy*d, f"{relative}.center_cm[{j}]", -MAX_CENTER_CM, MAX_CENTER_CM)
                          for j,(c,d) in enumerate(zip(center,step)))
            nodes.append((shape,material,{"name": name, "translation": [x/100 for x in where],
                          "scale": [x/100 for x in size], "rotation": _YAW[yaw]}))
            for j,(c,full) in enumerate(zip(where,extents)):
                lo, hi = 2*c-full, 2*c+full
                bounds_min[j] = lo if bounds_min[j] is None else min(lo, bounds_min[j])
                bounds_max[j] = hi if bounds_max[j] is None else max(hi, bounds_max[j])
    by_shape = {shape for shape,_ in used}
    binary, views, accessors, primitives = _geometry(by_shape)
    # Keep all box material slots in their original order for byte-identical box-only assets.
    combinations = [(shape,mat) for shape in _SHAPES if shape in by_shape
                    for mat in names if shape == "box" or (shape,mat) in used]
    index = {key:i for i,key in enumerate(combinations)}
    gltf = {
        "asset": {"version": "2.0", "generator": "WaterEngine scene compiler/1"},
        "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}],
        "nodes": [dict(node,mesh=index[shape,material]) for shape,material,node in nodes],
        "materials": pbr,
        "meshes": [{"primitives": [dict(primitives[shape],material=mat_index[material])]}
                   for shape,material in combinations],
        "buffers": [{"byteLength": len(binary)}],
        "bufferViews": views, "accessors": accessors,
    }
    metadata = json.dumps(gltf, separators=(",", ":"), sort_keys=True, allow_nan=False).encode("ascii")
    metadata += b" " * (-len(metadata) % 4)
    chunks = struct.pack("<I4s", len(metadata), b"JSON") + metadata
    chunks += struct.pack("<I4s", len(binary), b"BIN\x00") + binary
    glb = struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks
    triangles = {shape: accessors[p["indices"]]["count"]//3 for shape,p in primitives.items()}
    return SceneArtifact(glb, {
        "schema": 1, "source_objects": len(objects), "objects": len(nodes), "materials": len(pbr),
        "triangles_per_box": 12, "triangles_per_shape": triangles,
        "triangles_total": sum(triangles[shape] for shape,_,_ in nodes),
        "bounds_cm": {"min": [v/2 for v in bounds_min], "max": [v/2 for v in bounds_max]},
        "bytes": len(glb), "sha256": hashlib.sha256(glb).hexdigest(),
    })



def compile_scene_file(source: Path) -> SceneArtifact:
    return compile_scene(load_strict(source, max_bytes=MAX_SOURCE_BYTES))


def write_scene(source: Path, target: Path) -> dict:
    _check(target.suffix.lower() == ".glb", "out", "expected_glb_extension")
    artifact = compile_scene_file(source)
    # Exact output file is selected by the author, never by the recipe. Refuse clobber.
    with target.open("xb") as stream:
        stream.write(artifact.glb)
    return artifact.report

