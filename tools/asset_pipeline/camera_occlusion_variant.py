"""Add a texture-sharing camera-fade material variant to named, solid GLB nodes.

Offline authoring only. Keeps original material/mesh instances and BIN bytes,
doesn't read external assets, doesn't overwrite the source or target.
"""
import argparse
import copy
import json
import struct
from pathlib import Path

EXTENSION = "KHR_materials_variants"
VARIANT = "WaterEngineCameraFade"
LIMIT = 128 * 1024 * 1024


def add_camera_variant(document, names):
    """Return a GLTF document with an additional, strictly scoped variant."""
    if not 1 <= len(names) <= 48 or len(set(names)) != len(names):
        raise ValueError("expected 1..48 unique node names")
    if not all(0 < len(n.encode("utf-8")) <= 80 and not any(ord(ch) < 32 or ord(ch) == 127 for ch in n) for n in names):
        raise ValueError("invalid node name")
    doc = copy.deepcopy(document)
    gltf_nodes, meshes = doc["nodes"], doc["meshes"]
    materials = doc.setdefault("materials", [])
    used = doc.setdefault("extensionsUsed", [])
    if EXTENSION not in used:
        used.append(EXTENSION)
    variants = doc.setdefault("extensions", {}).setdefault(EXTENSION, {}).setdefault("variants", [])
    if any(v.get("name") == VARIANT for v in variants):
        raise ValueError("camera fade variant already exists")
    index = len(variants)
    variants.append({"name": VARIANT})
    via_fade = {}
    targeted = set(names)
    if any(n.get("name") in targeted and "skin" in n for n in gltf_nodes):
        raise ValueError("camera occluders cannot be skin nodes")
    live_meshes = {n.get("mesh") for n in gltf_nodes if n.get("name") not in targeted}
    targets_by_mesh = {}
    for name in names:
        found = [n for n in gltf_nodes if n.get("name") == name]
        if len(found) != 1 or not isinstance(found[0].get("mesh"), int):
            raise ValueError(f"missing, ambiguous or non-renderable node: {name}")
        targets_by_mesh.setdefault(found[0]["mesh"], []).append(found[0])
    for mesh_id, owners in targets_by_mesh.items():
        if not 0 <= mesh_id < len(meshes):
            raise ValueError("invalid mesh index")
        m = meshes[mesh_id]
        if mesh_id in live_meshes:
            # Copy the JSON mesh record only. Both drawables share the same buffer/accessors.
            m = copy.deepcopy(m)
            for n in owners:
                n["mesh"] = len(meshes)
            meshes.append(m)
        if not 1 <= len(m.get("primitives", ())) <= 4:
            raise ValueError("expected 1..4 primitives for the selected mesh")
        for primitive in m["primitives"]:
            slot = primitive.get("material")
            if not isinstance(slot, int) or not 0 <= slot < len(materials):
                raise ValueError("select only primitives with explicit material")
            if materials[slot].get("alphaMode", "OPAQUE") != "OPAQUE":
                raise ValueError("select only opaque materials")
            if slot not in via_fade:
                blended = copy.deepcopy(materials[slot])
                factor = blended.get("pbrMetallicRoughness", {}).get("baseColorFactor", [1., 1., 1., 1.])
                if not (len(factor) == 4 and 0 < factor[3] <= 1):
                    raise ValueError("invalid base color factor")
                if "KHR_materials_transmission" in blended.get("extensions", {}):
                    raise ValueError("transmission material is not supported")
                blended["alphaMode"] = "BLEND"
                if mesh_id in live_meshes:
                    # The material is separate, the original shared mesh is not modified.
                    assert m is not meshes[mesh_id]
                via_fade[slot] = len(materials)
                materials.append(blended)
            primitive.setdefault("extensions", {}).setdefault(EXTENSION, {}).setdefault("mappings", []).append(
                {"material": via_fade[slot], "variants": [index]})
    return doc


def inject(source, target, names):
    if source.resolve() == target.resolve() or target.exists():
        raise FileExistsError("output must be a new file")
    if source.stat().st_size > LIMIT:
        raise ValueError("GLB exceeds 128MiB")
    blob = source.read_bytes()
    if len(blob) < 28:
        raise ValueError("invalid GLB")
    magic, version, size, jlen, jtag = struct.unpack_from("<IIIII", blob)
    if (magic, version, size, jtag) != (0x46546C67, 2, len(blob), 0x4E4F534A) or jlen > size - 28 or jlen % 4:
        raise ValueError("invalid GLB header")
    jend = 20 + jlen
    dlen, dtag = struct.unpack_from("<II", blob, jend)
    if dtag != 0x004E4942 or dlen != size - jend - 8:
        raise ValueError("expected a GLB with one BIN chunk")
    doc = json.loads(blob[20:jend])
    output = add_camera_variant(doc, names)
    raw = json.dumps(output, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    raw += b" " * (-len(raw) % 4)
    merged = struct.pack("<IIIII", magic, version, 20 + len(raw) + len(blob[jend:]), len(raw), jtag) + raw + blob[jend:]
    if len(merged) > LIMIT:
        raise ValueError("result exceeds 128MiB")
    with target.open("xb") as f:
        f.write(merged)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("input", type=Path)
    p.add_argument("output", type=Path)
    p.add_argument("nodes", nargs="+")
    args = p.parse_args()
    try:
        inject(args.input, args.output, args.nodes)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        p.exit(2, f"camera occlusion authoring: {exc}\n")


if __name__ == "__main__":
    main()
