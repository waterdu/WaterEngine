"""Offline audio inventory. PCM uses the standard library, other codecs use optional ffprobe."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import wave

AUDIO_SUFFIXES = (".wav", ".mp3", ".ogg", ".flac", ".m4a", ".opus")


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def format_spec(info: dict) -> str:
    if info["container"].startswith("wav"):
        bits = f"{info['bits']}-bit" if info["bits"] else "bit?"
        channels = {1: "mono", 2: "stereo"}.get(info["channels"], f"{info['channels']}ch")
        rate = info["sample_rate"]
        rate_text = f"{rate / 1000:.1f}kHz".replace(".0kHz", "kHz") if rate else "?kHz"
        return f"WAV {rate_text} {channels} {bits}"
    if info["container"] == "mp3":
        rate = info["sample_rate"]
        rate_text = f"{rate / 1000:.1f}kHz".replace(".0kHz", "kHz") if rate else "?kHz"
        return f"MP3 {rate_text}"
    return info["container"].upper()


def probe_audio(path: Path, root: Path) -> dict:
    info = dict(rel=path.relative_to(root).as_posix(), bytes=path.stat().st_size,
                sha256=sha256_file(path), container="unknown", sample_rate=None,
                channels=None, bits=None, duration_sec=None)
    try:
        with wave.open(str(path), "rb") as stream:
            rate = stream.getframerate()
            info.update(container="wav", sample_rate=rate, channels=stream.getnchannels(),
                        bits=stream.getsampwidth() * 8,
                        duration_sec=round(stream.getnframes() / rate, 3) if rate else None)
    except (wave.Error, EOFError):
        probe = shutil.which("ffprobe")
        if probe:
            result = subprocess.run([
                probe, "-v", "error", "-select_streams", "a:0", "-show_entries",
                "stream=sample_rate,channels,bits_per_sample:format=format_name,duration",
                "-of", "json", str(path.resolve())
            ], capture_output=True, encoding="utf8", errors="replace")
            if result.returncode == 0:
                data = json.loads(result.stdout)
                if data.get("streams"):
                    stream = data["streams"][0]
                    meta = data["format"]
                    info.update(container=meta["format_name"].split(",")[0],
                                channels=stream.get("channels"), bits=stream.get("bits_per_sample") or None,
                                sample_rate=int(stream.get("sample_rate", 0)) or None,
                                duration_sec=round(float(meta["duration"]), 3) if "duration" in meta else None)
    info["format"] = format_spec(info)
    return info


def inventory(root: Path, suffixes=AUDIO_SUFFIXES) -> list[dict]:
    if not root.is_dir():
        raise ValueError(f"missing audio directory: {root}")
    return [probe_audio(p, root) for p in sorted(root.rglob("*"))
            if p.suffix.lower() in suffixes and p.is_file() and p.resolve().is_relative_to(root.resolve())]


def group_by_hash(items: list[dict]) -> dict[str, list[str]]:
    groups = {}
    for item in items:
        groups.setdefault(item["sha256"], []).append(item["rel"])
    return groups


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, type=Path, help="Directory to scan recursively")
    parser.add_argument("--output", required=True, type=Path, help="JSON report")
    args = parser.parse_args()
    if args.output.suffix.lower() != ".json":
        parser.error("output must be a JSON file")
    items = inventory(args.input)
    duplicates = {k: v for k, v in group_by_hash(items).items() if len(v) > 1}
    report = {"schema": 1, "inventory": items, "duplicates": duplicates}
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf8")
    print(f"AUDIO INVENTORY OK: files={len(items)} duplicate_groups={len(duplicates)}")


if __name__ == "__main__":
    main()
