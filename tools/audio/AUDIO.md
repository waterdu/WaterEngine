# Offline audio tools

Run these commands from the engine root with Python 3.10 or newer. The tools operate on local files and do not run in the game.

## Inventory

~~~sh
python -B tools/audio/audio_inventory.py --input raw --output build/inventory.json
~~~

The report contains sorted relative paths, byte sizes, SHA-256 hashes, container and stream metadata, and groups of byte-identical files. The scanner includes WAV, MP3, OGG, FLAC, M4A and Opus extensions. PCM WAV uses Python's wave reader. Install ffprobe on PATH for other formats. Unreadable formats retain their hashes with unknown container and null measurements.

## Conversion and verification

Use a schema 1 JSON file such as `batch.json` with relative paths under the source and output directories.

~~~json
{"schema":1,"files":[{"source":"input.ogg","output":"music/track.wav"}]}
~~~

~~~sh
python -B tools/audio/convert_wav48k.py --manifest batch.json --source-dir raw --out-dir build/wav
python -B tools/audio/convert_wav48k.py --manifest batch.json --out-dir build/wav --check
python -B tools/audio/convert_wav48k.py --input raw/input.ogg --output build/single.wav
python -B tools/audio/convert_wav48k.py --output build/single.wav --check
~~~

Conversion requires ffmpeg on PATH. Each output is verified as nonempty mono 48 kHz PCM16 WAV before replacement. A later failure leaves earlier successful outputs in place. Check mode reads only outputs and the requested manifest. Legacy schema 1 `slots` entries with required `loop` and optional `intro` WAV paths remain supported. Their source lookup tries .ogg, .mp3, .wav and .flac in that order.

Run `python -B tools/audio/test_audio.py -v` for synthetic tests.
