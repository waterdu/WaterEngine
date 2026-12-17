"""Scene compiler validity, determinism, and failure atomicity before output opens."""

from copy import deepcopy
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))

from assets import AssetError
from assets.gltf_rig import load_glb_json, measure_node_origins
from assets.level_manifest import load_strict
from assets.scene_compiler import MAX_SOURCE_BYTES, compile_scene, write_scene

TEMPLATE = HERE.parents[1] / "templates/lua-game/examples/procedural_scenery/scene.json"


class SceneTests(unittest.TestCase):
    def setUp(self):
        self.doc = load_strict(TEMPLATE)

    def test_chunks_normals_winding_and_material_factors(self):
        buf = compile_scene(self.doc).glb
        self.assertEqual(struct.unpack_from("<4sII", buf), (b"glTF", 2, len(buf)))
        length, kind = struct.unpack_from("<I4s", buf, 12)
        self.assertEqual((kind, length % 4), (b"JSON", 0))
        doc = json.loads(buf[20:20+length])
        size, kind = struct.unpack_from("<I4s", buf, 20+length)
        self.assertEqual((kind, size, size % 4), (b"BIN\x00", doc["buffers"][0]["byteLength"], 0))
        self.assertEqual(28+length+size, len(buf))
        start = 28 + length
        positions = struct.unpack_from("<72f", buf, start)
        normals = struct.unpack_from("<72f", buf, start+288)
        indices = struct.unpack_from("<36H", buf, start+576)
        self.assertEqual(len(indices), 36)
        self.assertEqual(max(indices), 23)
        for i in range(0, len(indices), 3):
            a,b,c = indices[i:i+3]
            v = [positions[b*3+j]-positions[a*3+j] for j in range(3)]
            w = [positions[c*3+j]-positions[a*3+j] for j in range(3)]
            cross = [v[(j+1)%3]*w[(j+2)%3]-v[(j+2)%3]*w[(j+1)%3] for j in range(3)]
            self.assertEqual(cross, list(normals[a*3:a*3+3]))
        material = next(x for x in doc["materials"] if x["name"] == "copper")
        pbr = material["pbrMetallicRoughness"]
        self.assertEqual(pbr["metallicFactor"], .45)
        self.assertEqual(pbr["roughnessFactor"], .36)
        self.assertAlmostEqual(pbr["baseColorFactor"][0], .79910274)
        self.assertEqual(len({node["mesh"] for node in doc["nodes"]}), len(doc["materials"]))
        self.assertNotIn("uri", doc["buffers"][0])

    def test_stable_output_and_roundtrip(self):
        first = compile_scene(self.doc)
        self.assertEqual(first.report["sha256"], "96fbb480b3f1eabad4c8939cc26a675152e57df5356b239d491316698f4e2a56")
        self.doc["materials"] = dict(reversed(list(self.doc["materials"].items())))
        self.assertEqual(first, compile_scene(self.doc))
        self.assertEqual(first.report["bounds_cm"]["min"], [-1100, -20, -1030])
        self.assertEqual(first.report["bounds_cm"]["max"], [300, 390, 170])
        with tempfile.TemporaryDirectory() as root:
            dst = Path(root) / "scene.glb"
            self.assertEqual(write_scene(TEMPLATE, dst), first.report)
            nodes = measure_node_origins(load_glb_json(dst))
            self.assertEqual(len(nodes), len(self.doc["objects"]))
            self.assertEqual(nodes[0].name, "floor")
            with self.assertRaises(FileExistsError):
                write_scene(TEMPLATE, dst)
            self.assertEqual(dst.read_bytes(), first.glb)

    def test_recipe_rejects_invalid_geometry(self):
        bad_recipes = (
            ("shape", "sphere", "expected_box"),
            ("yaw_deg", 45, "expected_0_90_180_or_270"),
            ("center_cm", [0, False, 0], "expected_integer"),
            ("size_cm", [100, 0, 100], "expected_1_through"),
            ("material", "missing", "unknown_material"),
            ("model", "other.glb", "unknown_field"),
        )
        for key, value, diagnostic in bad_recipes:
            with self.subTest(key=key):
                invalid = deepcopy(self.doc)
                invalid["objects"][0][key] = value
                with self.assertRaisesRegex(AssetError, diagnostic):
                    compile_scene(invalid)
        invalid = deepcopy(self.doc)
        invalid["objects"].append(invalid["objects"][0])
        with self.assertRaisesRegex(AssetError, "duplicate_id"):
            compile_scene(invalid)
        with self.assertRaisesRegex(AssetError, "expected_1_through_128_entries"):
            compile_scene({**self.doc, "objects": self.doc["objects"] * 32})

    def test_extended_geometry_and_expanded_nodes(self):
        doc = load_strict(TEMPLATE.with_name("layered_scene.json"))
        artifact = compile_scene(doc)
        self.assertEqual(artifact, compile_scene(deepcopy(doc)))
        self.assertEqual(artifact.report["triangles_per_shape"], {"box":12,"ramp":8,"cylinder":96})
        self.assertEqual(artifact.report["source_objects"], 17)
        self.assertEqual(artifact.report["objects"], 33)
        blob = artifact.glb
        n = struct.unpack_from("<I", blob, 12)[0]
        parsed = json.loads(blob[20:20+n])
        bin_start = 28+n
        names = {node["name"]: node for node in parsed["nodes"]}
        self.assertEqual(names["middle_column_2"]["translation"], [-2.04,2.26,-6.05])
        self.assertEqual(names["middle_column"]["mesh"], names["middle_column_2"]["mesh"])
        self.assertEqual(names["far_side_ramp"]["scale"], [1.4,.66,2.12])
        self.assertEqual(len(names),len(parsed["nodes"]))

        def read(index, format, width):
            acc = parsed["accessors"][index]
            view = parsed["bufferViews"][acc["bufferView"]]
            return list(struct.iter_unpack("<" + format*width,
                        blob[bin_start+view["byteOffset"]:bin_start+view["byteOffset"]+view["byteLength"]]))

        def sub(a,b):
            return tuple(x-y for x,y in zip(a,b))

        def dot(a,b):
            return sum(x*y for x,y in zip(a,b))

        self.assertTrue(all(view["byteOffset"] % 4 == 0 for view in parsed["bufferViews"]))
        for name, n_tri in (("ascending_ramp",8),("middle_column",96)):
            node = names[name]
            prim = parsed["meshes"][node["mesh"]]["primitives"][0]
            positions = read(prim["attributes"]["POSITION"], "f", 3)
            normals = read(prim["attributes"]["NORMAL"], "f", 3)
            indices = [v[0] for v in read(prim["indices"], "H", 1)]
            self.assertEqual(len(indices),n_tri*3)
            self.assertLess(max(indices),len(positions))
            self.assertEqual([min(axis) for axis in zip(*positions)],[-.5]*3)
            self.assertEqual([max(axis) for axis in zip(*positions)],[.5]*3)
            for i in range(0,len(indices),3):
                a,b,c = indices[i:i+3]
                u,v = sub(positions[b],positions[a]),sub(positions[c],positions[a])
                cross = tuple(u[(j+1)%3]*v[(j+2)%3]-u[(j+2)%3]*v[(j+1)%3] for j in range(3))
                for vert in (a,b,c):
                    self.assertAlmostEqual(dot(normals[vert],normals[vert]),1.0,places=6)
                    self.assertGreater(dot(cross,normals[vert]),0.0)

    def test_repeat_rejects_precise_field_and_expansion_limits(self):
        d = deepcopy(self.doc)
        d["objects"][0]["repeat"] = {"count":2,"step_cm":[0,0,0]}
        with self.assertRaisesRegex(AssetError, r"objects\[0\]\.repeat\.step_cm:zero_step"):
            compile_scene(d)
        d["objects"][0]["repeat"]["step_cm"] = [-100000,0,0]
        with self.assertRaisesRegex(AssetError, r"objects\[0\]\.repeat\[2\]\.center_cm\[0\]"):
            compile_scene(d)
        d["objects"][0]["repeat"]["step_cm"] = [100,0,0]
        d["objects"][1]["id"] = "floor_2"
        with self.assertRaisesRegex(AssetError, r"objects\[1\]\.id:duplicate"):
            compile_scene(d)
        d["objects"][1]["id"] = "stage"
        d["objects"][0]["repeat"]["count"] = 65
        with self.assertRaisesRegex(AssetError, r"objects\[0\]\.repeat\.count"):
            compile_scene(d)
        d["objects"] = d["objects"][:3]
        for row in d["objects"]:
            row["repeat"] = {"count":64,"step_cm":[100,0,0]}
        with self.assertRaisesRegex(AssetError, "expanded_object_limit_128"):
            compile_scene(d)
        d = deepcopy(self.doc)
        d["materials"]["jade"]["metallic_permille"] = True
        with self.assertRaisesRegex(AssetError, r"materials\.jade\.metallic_permille:expected_integer"):
            compile_scene(d)

    def test_cli_failure_does_not_create_output(self):
        with tempfile.TemporaryDirectory() as root:
            src, dst = Path(root) / "bad.json", Path(root) / "bad.glb"
            cli = [sys.executable, "-B", str(HERE/"asset_tool.py"), "scene", str(src), "--out", str(dst)]
            src.write_text('{"schema":1,"schema":1}', encoding="ascii")
            result = subprocess.run(cli, capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 1)
            self.assertIn("duplicate_json_key", result.stderr)
            self.assertFalse(dst.exists())
            src.write_bytes(b" " * (MAX_SOURCE_BYTES + 1))
            replay = subprocess.run(cli, capture_output=True, text=True, check=False)
            self.assertEqual(replay.returncode, 1)
            self.assertIn("file_too_large", replay.stderr)
            self.assertFalse(dst.exists())
            src.write_text('{"schema":1.0}', encoding="ascii")
            result = subprocess.run(cli, capture_output=True, text=True, check=False)
            self.assertEqual(result.returncode, 1)
            self.assertIn("float_literal_rejected", result.stderr)
            self.assertFalse(dst.exists())


if __name__ == "__main__":
    unittest.main()

