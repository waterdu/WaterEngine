"""WaterEngine generic offline audio transcoder & verifier (48 kHz mono 16-bit PCM WAV).

Offline tool only (never enters runtime). Zero game-specific slot or path assumptions.
Usage:
  python tools/audio/convert_wav48k.py --input src.ogg --output out.wav
  python tools/audio/convert_wav48k.py --manifest manifest.json --source-dir raw/ --out-dir wav/
  python tools/audio/convert_wav48k.py --manifest manifest.json --out-dir wav/ --check
"""

from __future__ import annotations

import argparse
import json
import shutil
import subprocess
import sys
import tempfile
import wave
from pathlib import Path

TARGET_CHANNELS = 1
TARGET_SAMPLE_RATE = 48000
TARGET_SAMPLE_WIDTH = 2  # PCM16


def verify_wav(path: Path) -> dict:
    """Strictly verify a WAV file is 48 kHz mono 16-bit PCM with non-zero frames."""
    if not path.is_file() or path.stat().st_size <= 44:
        raise ValueError(f"missing or empty WAV: {path}")
    with wave.open(str(path), "rb") as w:
        ch = w.getnchannels()
        sr = w.getframerate()
        sw = w.getsampwidth()
        frames = w.getnframes()
        if (ch, sr, sw) != (TARGET_CHANNELS, TARGET_SAMPLE_RATE, TARGET_SAMPLE_WIDTH):
            raise ValueError(f"unexpected WAV format {path}: ch={ch} rate={sr} width={sw}")
        if frames <= 0:
            raise ValueError(f"zero frames in WAV: {path}")
        w.setpos(frames - 1)
        if len(w.readframes(1)) != ch * sw:
            raise ValueError(f"truncated WAV: {path}")
        return {"channels": ch, "sample_rate": sr, "sample_width": sw, "frames": frames}


def find_ffmpeg() -> str:
    exe = shutil.which("ffmpeg")
    if not exe:
        raise RuntimeError("ffmpeg not found on PATH")
    return exe


def convert_file(source: Path, output: Path, ffmpeg: str | None = None) -> dict:
    """Atomically transcode an audio file to 48 kHz mono PCM16 WAV via ffmpeg."""
    if not source.is_file():
        raise ValueError(f"missing source audio: {source}")
    exe = ffmpeg or find_ffmpeg()
    output.parent.mkdir(parents=True, exist_ok=True)
    if source.resolve() == output.resolve():
        raise ValueError("input and output must differ")
    with tempfile.TemporaryDirectory(dir=output.parent) as folder:
        return _convert(source, output, exe, Path(folder) / "result.wav")


def _convert(source: Path, output: Path, exe: str, tmp: Path) -> dict:
    cmd = [
        exe, "-y", "-v", "error", "-i", str(source),
        "-map_metadata", "-1",
        "-ac", str(TARGET_CHANNELS),
        "-ar", str(TARGET_SAMPLE_RATE),
        "-c:a", "pcm_s16le",
        str(tmp),
    ]
    res = subprocess.run(cmd, capture_output=True, encoding="utf8", errors="replace")
    if res.returncode != 0:
        raise RuntimeError(f"ffmpeg failed for {source}: {res.stderr.strip()}")
    info = verify_wav(tmp)
    tmp.replace(output)
    return info


def is_safe_relpath(rel: str) -> bool:
    return (isinstance(rel, str) and bool(rel) and ":" not in rel
            and all(part not in ("", ".", "..") for part in rel.replace("\\", "/").split("/")))


def _under(root: Path, rel: str) -> Path:
    if not is_safe_relpath(rel):
        raise ValueError(f"unsafe path: {rel}")
    path = root / rel.replace("\\", "/")
    if not path.resolve().is_relative_to(root.resolve()):
        raise ValueError(f"path escapes root: {rel}")
    return path


def _tracks(manifest: dict):
    """Yield label, explicit source (None for legacy slots), output."""
    if not isinstance(manifest, dict) or manifest.get("schema") != 1 or ("files" in manifest) == ("slots" in manifest):
        raise ValueError("expected schema 1 with either files or slots")
    if "files" in manifest:
        files = manifest["files"]
        if not isinstance(files, list) or not files:
            raise ValueError("files must be a nonempty array")
        for i, entry in enumerate(files):
            if not isinstance(entry, dict) or not is_safe_relpath(entry.get("source")):
                raise ValueError(f"files[{i}]: invalid source")
            yield f"files[{i}]", entry["source"], entry.get("output")
    else:
        if not isinstance(manifest["slots"], dict):
            raise ValueError("slots must be an object")
        for slot, entry in manifest["slots"].items():
            if not isinstance(entry, dict) or not entry.get("loop"):
                raise ValueError(f"slot {slot}: missing loop track")
            for key in ("intro", "loop"):
                if entry.get(key):
                    yield f"{slot}.{key}", None, entry[key]


def convert_manifest(manifest: dict, source_dir: Path, out_dir: Path) -> int:
    """Resolve the whole batch before starting any writes."""
    jobs = {}
    for label, source, rel in _tracks(manifest):
        output = _under(out_dir, rel)
        if output.suffix.lower() != ".wav":
            raise ValueError(f"{label}: expected .wav output")
        if source is None:
            for ext in (".ogg", ".mp3", ".wav", ".flac"):
                candidate = _under(source_dir, str(Path(rel).with_suffix(ext)))
                if candidate.is_file():
                    source = str(Path(rel).with_suffix(ext))
                    break
        if not source or not (path := _under(source_dir, source)).is_file():
            raise ValueError(f"{label}: missing source for {rel}")
        target = output.resolve()
        if target in jobs and (jobs[target] != path or "files" in manifest):
            raise ValueError(f"{label}: duplicate output {rel}")
        jobs[target] = path
    if set(jobs).intersection(path.resolve() for path in jobs.values()):
        raise ValueError("batch would overwrite a source")
    exe = find_ffmpeg()
    for output, path in jobs.items():
        convert_file(path, output, ffmpeg=exe)
    return len(jobs)


def verify_manifest_wavs(manifest: dict, out_dir: Path, require_assets: bool = True) -> tuple[int, int]:
    checked = missing = 0
    for label, _, rel in _tracks(manifest):
        target = _under(out_dir, rel)
        try:
            verify_wav(target)
            checked += 1
        except (ValueError, wave.Error, EOFError) as exc:
            print(f"{label}: {target}: {exc}", file=sys.stderr)
            if require_assets:
                missing += 1
    return missing, checked


def main() -> int:
    parser = argparse.ArgumentParser(description="WaterEngine 48kHz mono PCM16 WAV converter & verifier")
    parser.add_argument("--input", type=Path, help="Single source audio file")
    parser.add_argument("--output", type=Path, help="Single destination WAV file")
    parser.add_argument("--manifest", type=Path, help="Batch manifest JSON")
    parser.add_argument("--source-dir", type=Path, help="Root directory of raw source files for batch mode")
    parser.add_argument("--out-dir", type=Path, help="Root directory of output WAV files for batch mode")
    parser.add_argument("--check", action="store_true", help="Verify output WAVs without transcoding")
    args = parser.parse_args()

    if args.output and (args.input or args.check):
        if args.check:
            info = verify_wav(args.output)
            print(f"WAV48K CHECK PASS: {args.output.name} frames={info['frames']}")
            return 0
        info = convert_file(args.input, args.output)
        print(f"WAV48K CONVERT PASS: {args.output.name} frames={info['frames']}")
        return 0

    if args.manifest and args.out_dir:
        manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
        if args.check:
            missing, checked = verify_manifest_wavs(manifest, args.out_dir, require_assets=True)
            if missing:
                raise SystemExit(f"WAV48K CHECK FAIL: missing={missing} checked={checked}")
            summary = f"slots={len(manifest['slots'])} " if "slots" in manifest else ""
            print(f"WAV48K MANIFEST PASS: {summary}wavs={checked}")
            return 0
        if not args.source_dir:
            raise SystemExit("batch convert requires --source-dir")
        converted = convert_manifest(manifest, args.source_dir, args.out_dir)
        print(f"WAV48K BATCH PASS: converted={converted}")
        return 0

    raise SystemExit("provide either --input/--output or --manifest/--out-dir")


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError, RuntimeError, wave.Error, EOFError) as exc:
        raise SystemExit(f"WAV48K FAIL: {exc}")
