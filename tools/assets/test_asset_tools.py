"""Independent synthetic project tests: python -B tools/assets/test_asset_tools.py."""

from copy import deepcopy
import json
import math
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
CLI = HERE / "asset_tool.py"
BUILD = HERE.parents[1] / "build" / "T3-round3"
sys.path.insert(0, str(HERE.parent))

from assets import AssetError
from assets.gltf_rig import load_glb_json, measure_node_origins
from assets.level_manifest import load_strict, require_clear_spawns, validate_level_manifest


def make_glb(doc):
    chunk = json.dumps(doc).encode("utf-8")
    chunk += b" " * (-len(chunk) % 4)
    chunks = struct.pack("<I4s", len(chunk), b"JSON") + chunk + struct.pack("<I4s", 4, b"BIN\x00") + b"\x00" * 4
    return struct.pack("<4sII", b"glTF", 2, 12 + len(chunks)) + chunks


def synthetic_rig():
    root_rotation = math.sqrt(0.5)
    return {
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0, 2]}],
        "nodes": [
            {
                "name": "boom",
                "translation": [2, 3, 4],
                "rotation": [0, 0, root_rotation, root_rotation],
                "scale": [2, 1, 1],
                "children": [1],
            },
            {
                "name": "tip",
                "matrix": [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 1, 2, 1],
            },
            {"name": "tip", "translation": [-5, 0, 1]},
        ],
        "skins": [{"joints": [1]}],
        "buffers": [{"byteLength": 4}],
    }


class AssetTools(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        BUILD.mkdir(parents=True, exist_ok=True)
        cls.project = Path(tempfile.mkdtemp(prefix="synthetic-project-", dir=BUILD))
        (cls.project / "geo").mkdir()
        cls.level_path = cls.project / "workshop.json"
        cls.level_path.write_bytes((HERE / "fixtures" / "workshop.json").read_bytes())
        cls.glb_path = cls.project / "geo" / "workshop.glb"
        cls.glb_path.write_bytes(make_glb(synthetic_rig()))
        print(f"SYNTHETIC_PROJECT {cls.project}", flush=True)

    def _level(self):
        return load_strict(self.level_path)

    def _invoke(self, *args):
        return subprocess.run([sys.executable, "-B", str(CLI), *args],
                              cwd=self.project, capture_output=True, text=True, encoding="utf-8")

    def test_level_cli_from_independent_project(self):
        result = self._invoke("level", "--clear-spawns", "workshop.json")
        self.assertEqual(result.returncode, 0, result.stderr)
        level = json.loads(result.stdout)["levels"][0]
        self.assertEqual(level["spawns"], {"service_entry": [0, 0, 3]})
        self.assertEqual(level["colliders"]["toolbench"], [[3, 0, 3], [6, 2, 6]])

    def test_level_geometry_is_inclusive_and_optional_policies(self):
        sample = self._level()
        sample.pop("colliders")
        sample["spawns"][0]["position"] = [-10, 0, 10]
        self.assertEqual(validate_level_manifest(sample).spawns["service_entry"], (-10, 0, 10))
        sample["spawns"][0]["position"] = [-11, 0, 10]
        with self.assertRaisesRegex(AssetError, "spawn_outside_level_bounds"):
            validate_level_manifest(sample)
        sample = self._level()
        sample["spawns"][0]["position"] = [3, 0, 3]
        level = validate_level_manifest(sample)
        with self.assertRaisesRegex(AssetError, "spawn_inside_toolbench"):
            require_clear_spawns(level)

    def test_unsafe_paths_and_malformed_fields(self):
        sample = self._level()
        for path in ("/world", "\\world", "C:drive", "../world", "foo\\..\\world", "foo/../world", ""):
            with self.subTest(path=path), self.assertRaisesRegex(AssetError, "unsafe"):
                validate_level_manifest(dict(sample, asset_path=path))
        cases = [
            ({"spawns": [{"id": "new", "position": [False, 0, 0], "facing": 1}]}, "expected_integer"),
            ({"spawns": [{"id": "new", "position": [0, 0, 0], "facing": 0}]}, "facing_must_be"),
            ({"spawns": [sample["spawns"][0]] * 2}, "duplicate_spawn_id"),
            ({"colliders": [sample["colliders"][0]] * 2}, "duplicate_collider_id"),
            ({"bounds": {"min": [0, 0, 0], "max": [-1, 0, 0]}}, "inverted_aabb_bounds"),
            ({"bounds": {"min": [0, 0, 0], "max": [24_576_001, 0, 0]}}, "integer_out_of_range"),
            ({"colliders": [dict(sample["colliders"][0], layer_mask=4294967296)]}, "integer_out_of_range"),
            ({"colliders": None}, "expected_array"),
            ({"schema_version": True}, "must_be_1"),
        ]
        for patch, diagnostic in cases:
            with self.subTest(patch=patch), self.assertRaisesRegex(AssetError, diagnostic):
                validate_level_manifest(dict(sample, **patch))

    def test_strict_json_lexical_checks(self):
        inp = self.project / "lexical.json"
        cases = {
            '[]': "expected_root_object",
            '{"meta": {"k": 1, "k": 2}}': "duplicate_json_key",
            '{"value": 0.0}': "float_literal_rejected",
            '{"value": NaN}': "not_a_json_number",
            '{"value": 9223372036854775808}': "integer_overflow",
            r'{"value": "\u263a"}': "unsupported_escape_sequence",
            '{"value": ' + '[' * 32 + '0' + ']' * 32 + '}': "max_nesting_exceeded",
        }
        for text, diagnostic in cases.items():
            inp.write_text(text, encoding="utf-8")
            with self.subTest(text=text), self.assertRaisesRegex(AssetError, diagnostic):
                load_strict(inp)
        inp.write_text(r'{"value": "\\u263a"}', encoding="utf-8")
        self.assertEqual(load_strict(inp)["value"], r"\u263a")

    def test_rig_cli_measures_matrix_trs_and_duplicate_names(self):
        result = self._invoke("rig", "geo/workshop.glb")
        self.assertEqual(result.returncode, 0, result.stderr)
        nodes = json.loads(result.stdout)["nodes"]
        self.assertEqual([(node["index"], node["name"]) for node in nodes],
                         [(0, "boom"), (1, "tip"), (2, "tip")])
        for actual, expected in zip(nodes[1]["position"], (1, 5, 6)):
            self.assertAlmostEqual(actual, expected)
        self.assertEqual(nodes[2]["position"], [-5, 0, 1])
        filtered = self._invoke("rig", "--joints-only", "geo/workshop.glb")
        self.assertEqual(filtered.returncode, 0, filtered.stderr)
        self.assertEqual(json.loads(filtered.stdout)["nodes"], [nodes[1]])

    def test_invalid_rig_graph_and_transform(self):
        for nodes, diagnostic in (
            ([{}, {"children": [2]}, {"children": [1]}], "cyclic_hierarchy"),
            ([{"children": [2]}, {"children": [2]}, {}], "multiple_parent_edges"),
            ([{"children": [True]}], "invalid_node_index"),
            ([{"translation": [1, 2, 3, 4]}], "expected_3_numbers"),
            ([{"scale": [1.0, float("inf"), 1.0]}], "expected_finite_number"),
            ([{"rotation": [0, 0, 0, 0]}], "expected_unit_quaternion"),
        ):
            with self.subTest(nodes=nodes), self.assertRaisesRegex(AssetError, diagnostic):
                measure_node_origins({"nodes": nodes})
        doc = deepcopy(synthetic_rig())
        doc["skins"][0]["joints"].append(10)
        with self.assertRaisesRegex(AssetError, "invalid_node_index"):
            measure_node_origins(doc, joints_only=True)

    def test_invalid_glb_container_cli(self):
        good = self.glb_path.read_bytes()
        bad = self.project / "bad.glb"
        for payload, expected in (
            (b"glTF", "truncated_glb_header"),
            (b"xxxx" + good[4:], "expected_glb_2_header"),
            (good[:-1], "glb_length_mismatch"),
            (good[:16] + b"BIN\x00" + good[20:], "invalid_glb_json_chunk"),
            (make_glb({"asset": {"version": "1.0"}}), "expected_gltf_2_0"),
        ):
            with self.subTest(expected=expected):
                bad.write_bytes(payload)
                result = self._invoke("rig", "bad.glb")
                self.assertEqual(result.returncode, 1, result.stderr)
                self.assertFalse(result.stdout)
                self.assertIn(expected, result.stderr)
                self.assertNotIn("Traceback", result.stderr)

    def test_cli_rejects_invalid_level(self):
        bad = self.project / "invalid_level.json"
        bad.write_text('{"id":"north","id":"south"}', encoding="utf-8")
        result = self._invoke("level", "invalid_level.json")
        self.assertEqual(result.returncode, 1, result.stderr)
        self.assertFalse(result.stdout)
        self.assertIn("duplicate_json_key:id", result.stderr)
        self.assertNotIn("Traceback", result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
