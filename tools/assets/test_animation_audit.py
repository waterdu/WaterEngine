"""Offline clip and provenance checks without Blender or proprietary assets."""

import json
from pathlib import Path
import struct
import tempfile
import unittest

from . import AssetError
from .animation_audit import audit_animation, scan_animations, sha256_file


def fixture():
    return {
        "asset": {"version": "2.0"},
        "accessors": [{"min": [0.25], "max": [0.75], "count": 31, "type": "SCALAR", "componentType": 5126}],
        "skins": [{"joints": [0, 1]}],
        "animations": [{"name": "Turn", "samplers": [{"input": 0}],
                        "channels": [{"sampler": 0}, {"sampler": 0}]}],
    }


class AnimationAuditTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix="we-animation-audit-")
        self.addCleanup(self.tmp.cleanup)
        self.glb = Path(self.tmp.name) / "character.glb"
        self.report = Path(self.tmp.name) / "report.json"
        chunk = json.dumps(fixture()).encode()
        chunk += b" " * (-len(chunk) % 4)
        self.glb.write_bytes(struct.pack("<4sIII4s", b"glTF", 2, 20 + len(chunk), len(chunk), b"JSON") + chunk)
        self.report_doc = {
            "exported_character_glb_bytes": self.glb.stat().st_size,
            "exported_character_glb_sha256": sha256_file(self.glb),
            "animations": [{"index": 0, "name": "Turn", "duration_seconds": .75, "channels": 2}],
            "retargeted_animations": [{"exported_clip": "Turn", "source_sha256": "1" * 64, "duration_sec": .5}],
            "character": {"armatures": [{"name": "Rig", "bone_count": 2}]},
        }

    def audit(self, **kwargs):
        self.report.write_text(json.dumps(self.report_doc), encoding="utf-8")
        return audit_animation(self.glb, self.report, **kwargs)

    def test_exact_crop_and_source(self):
        result = self.audit(clips=["Turn"], expected_seconds=.5, expected_source_sha="1" * 64)
        self.assertEqual(result["errors"], [])
        self.assertEqual(result["skin_joint_counts"], [2])
        self.assertEqual(result["blender_report"]["status"], "verified_sha256")
        self.assertEqual(result["clips"][0]["span_seconds"], .5)
        self.assertEqual(result["clips"][0]["timeline_ranges"][0]["average_keys_hz"], 60)

    def test_same_name_distinct_source_and_duration(self):
        self.report_doc["retargeted_animations"][0]["duration_sec"] = .7
        result = self.audit(clips=["Turn"], expected_seconds=.75, expected_source_sha="2" * 64)
        self.assertEqual(result["errors"], ["bake_span_mismatch:Turn", "expected_span_mismatch:Turn",
                                            "source_sha256_mismatch:Turn"])

    def test_no_fuzzy_match_or_legacy_proof(self):
        del self.report_doc["exported_character_glb_sha256"]
        result = self.audit(clips=["turn"])
        self.assertEqual(result["errors"], ["missing_exact_clip:turn"])
        self.assertEqual(result["clips"], [])
        result = self.audit(clips=["Turn"], expected_source_sha="1" * 64)
        self.assertEqual(result["errors"], ["source_unverified:Turn"])
        self.assertEqual(result["blender_report"]["status"], "legacy_inventory_match_not_verified")

    def test_wrong_glb_hash_even_with_same_inventory(self):
        self.report_doc["exported_character_glb_sha256"] = "0" * 64
        result = self.audit(clips=["Turn"], expected_source_sha="1" * 64)
        self.assertEqual(result["errors"], ["report_does_not_match_glb", "source_unverified:Turn"])

    def test_invalid_time_accessor_rejected(self):
        doc = fixture()
        doc["accessors"][0]["max"] = [-.5]
        with self.assertRaisesRegex(AssetError, "invalid_time"):
            scan_animations(doc)

    def test_duplicate_report_rows(self):
        self.report_doc["retargeted_animations"] *= 2
        self.assertEqual(self.audit(clips=["Turn"])["errors"], ["ambiguous_report_clip:Turn"])


if __name__ == "__main__":
    unittest.main()
