# Timed Karaoke Caption Cards (W29)

Author workflow over existing Windows Runner Canvas image commands and
show_audio_v2; no new runtime audio or Lua binding. The provided Python
compiler makes four original bilingual cues, sprites, JSON timing and a
safe-area timing receipt. The Lua flow demonstrates bottom-safe anchors,
muted pending words, a shape underline and an optional less-motion toggle.
No runtime font, TTS, microphone, or external service is needed.

Integer 60 Hz timing: start_tick <= word.tick < word.stop <= end_tick.
A cue accepts 1--10 words with nonoverlapping intervals, in a checked safe
width. For an approved human recording use its own measured offsets; narration,
score and foley belong in the same 48 kHz mono PCM WAV. Use cinema_audio=true
with a show_timeline and show_audio_v2. Holding a tick is silent after its
first block; seek retains the standard 240-sample anti-click fade. W27 muxes
the continuous WAV, not the isolated blocks from image regression readback.

The sample placeholder uses local Microsoft Zira. Per-word timestamps in
16 kHz reference output are checked against the 48 kHz author recording.
Noto Serif SC/Noto Sans SC (SIL OFL) are rasterized into PNG sprites, not
redistributed as fonts. Pillow/NumPy/fontTools are optional offline author deps.
The proof compares actual Windows UI pixels and the real Runner mixer capture;
objective PCM checks do not imply subjective listening.
