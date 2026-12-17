import json
import sys
import tempfile
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools/blender"))
sys.path.insert(0, str(ROOT / "tools/audio"))

import export_level  # noqa: E402
import convert_wav48k  # noqa: E402


def write_pcm_wav(path: Path, channels: int, rate: int, width: int, frames: int) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with wave.open(str(path), "wb") as w:
        w.setnchannels(channels)
        w.setsampwidth(width)
        w.setframerate(rate)
        w.writeframes(b"\x00" * (frames * channels * width))


class ToolsTest(unittest.TestCase):
    def test_export_level_report_validation(self):
        good = {
            "schema_version": 1,
            "source_name": "stage.fbx",
            "output_glb": "level.glb",
            "sha256": "a" * 64,
            "mesh_count": 3,
            "triangle_count": 12000,
            "material_count": 4,
            "bbox_min": [-20.0, 0.0, -15.0],
            "bbox_max": [20.0, 12.0, 15.0],
        }
        self.assertEqual(export_level.validate_report(good), [])

        # Reject absolute path, budget overflow, inverted bbox, zero meshes.
        bad_abs = dict(good, source_name="D:/abs/stage.fbx")
        self.assertTrue(export_level.validate_report(bad_abs))
        bad_tris = dict(good, triangle_count=999999)
        self.assertTrue(export_level.validate_report(bad_tris, max_triangles=200000))
        bad_bbox = dict(good, bbox_min=[10.0, 0.0, 0.0], bbox_max=[5.0, 1.0, 1.0])
        self.assertTrue(export_level.validate_report(bad_bbox))
        bad_mesh = dict(good, mesh_count=0)
        self.assertTrue(export_level.validate_report(bad_mesh))

    def test_convert_wav48k_verification(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            good_wav = root / "tracks/theme_loop.wav"
            write_pcm_wav(good_wav, 1, 48000, 2, 480)
            info = convert_wav48k.verify_wav(good_wav)
            self.assertEqual(info["frames"], 480)

            # Reject stereo or wrong sample rate.
            bad_stereo = root / "tracks/bad_stereo.wav"
            write_pcm_wav(bad_stereo, 2, 48000, 2, 480)
            with self.assertRaises(ValueError):
                convert_wav48k.verify_wav(bad_stereo)

            bad_rate = root / "tracks/bad_rate.wav"
            write_pcm_wav(bad_rate, 1, 44100, 2, 480)
            with self.assertRaises(ValueError):
                convert_wav48k.verify_wav(bad_rate)

            # Manifest positive + traversal negative.
            manifest = {
                "schema": 1,
                "slots": {"stage.test": {"loop": "tracks/theme_loop.wav"}},
            }
            missing, checked = convert_wav48k.verify_manifest_wavs(manifest, root, require_assets=True)
            self.assertEqual((missing, checked), (0, 1))

            bad_manifest = {
                "schema": 1,
                "slots": {"stage.escape": {"loop": "../outside.wav"}},
            }
            with self.assertRaises(ValueError):
                convert_wav48k.verify_manifest_wavs(bad_manifest, root, require_assets=True)


if __name__ == "__main__":
    unittest.main()
