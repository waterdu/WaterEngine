"""Synthetic offline checks. No external audio assets required."""
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
import wave

import audio_inventory
import convert_wav48k as wav


class AudioTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.source = self.root / "source"
        self.source.mkdir()
        self.output = self.root / "output"
        self.track = self.source / "tone.v1.wav"
        with wave.open(str(self.track), "wb") as stream:
            stream.setparams((2, 2, 44100, 0, "NONE", ""))
            stream.writeframes(b"\x01\x00\x02\x00" * 4410)
        self.item = {"source": self.track.name, "output": "mix/test.wav"}

    def cli(self, tool, *args):
        subprocess.run([sys.executable, "-B", Path(__file__).with_name(tool), *args], check=True)

    def test_inventory(self):
        shutil.copyfile(self.track, self.source / "duplicate.WAV")
        report = self.root / "report.json"
        self.cli("audio_inventory.py", "--input", self.source, "--output", report)
        data = json.loads(report.read_bytes())
        digest = hashlib.sha256(self.track.read_bytes()).hexdigest()
        self.assertEqual(data["duplicates"], {digest: ["duplicate.WAV", self.track.name]})
        info = data["inventory"][0]
        self.assertEqual(info["format"], "WAV 44.1kHz stereo 16-bit")
        self.assertEqual(info["duration_sec"], 0.1)
        self.assertEqual(data["inventory"], audio_inventory.inventory(self.source))
        with self.assertRaises(ValueError):
            wav.verify_wav(self.track)

    def test_reject_before_writing(self):
        for override in [{"source": "../bad.wav"}, {"output": r"..\bad.wav"},
                         {"output": "/bad.wav"}, {"output": "bad.mp3"},
                         {"source": "missing.wav"}, {}]:
            with self.subTest(override=override), self.assertRaises(ValueError):
                wav.convert_manifest({"schema": 1, "files": [self.item, self.item | override]},
                                     self.source, self.output)
        self.assertFalse(self.output.exists())

    @unittest.skipUnless(shutil.which("ffmpeg"), "requires ffmpeg")
    def test_conversion(self):
        config = self.root / "batch.json"
        files = [self.item, self.item | {"output": "other.wav"}]
        config.write_text(json.dumps({"schema": 1, "files": files}), encoding="utf8")
        args = ("--manifest", config, "--out-dir", self.output)
        self.cli("convert_wav48k.py", *args, "--source-dir", self.source)
        self.cli("convert_wav48k.py", *args, "--check")
        dest = self.output / self.item["output"]
        self.assertEqual(wav.verify_wav(dest)["frames"], 4800)
        dest.write_bytes(dest.read_bytes()[:-10])
        with self.assertRaises(ValueError):
            wav.verify_wav(dest)
        legacy = {"schema": 1, "slots": {"music": {"loop": self.track.name}}}
        self.assertEqual(wav.convert_manifest(legacy, self.source, self.output), 1)
        self.assertEqual(wav.verify_manifest_wavs(legacy, self.output), (0, 1))


if __name__ == "__main__":
    unittest.main()
