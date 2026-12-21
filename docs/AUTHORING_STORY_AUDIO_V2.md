# Story audio v2 (Windows cinematic preview)

Works with the existing `show_timeline` and day-independent 60 Hz director tick. Playback uses the existing 48 kHz signed PCM reader and mixer. No new Lua binding: pass the existing `cinema_tick` and `cinema_audio=true` in the preview UI. The recipe is optional, does not play in combat, and cannot be combined with the original `show_audio` array on the same level.

```json
"show_audio_v2": {
  "voices": ["soft", "bright"],
  "default_voice": "soft",
  "sentence_ends": [36, 78, 132],
  "switches": [
    {"tick": 36, "voice": "bright"},
    {"tick": 78, "voice": "soft"}
  ],
  "tracks": [
    {"id": "soft-voice", "voice": "soft", "file": "assets/soft.wav"},
    {"id": "bright-voice", "voice": "bright", "file": "assets/bright.wav"},
    {"id": "wind-bed", "file": "assets/wind.wav", "gain_percent": 53,
     "gain_keys": [{"tick": 0, "gain_percent": 10}, {"tick": 55, "gain_percent": 72},
                   {"tick": 132, "gain_percent": 5}]},
    {"id": "hoof-and-shoe", "file": "assets/trail-steps.wav", "gain_percent": 65}
  ]
}
```

- Replace 132 with your actual show duration. Voice selectors are authored data: 1–4 unique IDs, up to 32 changes at explicitly listed sentence ends, up to 128 strictly ascending sentence-end positions including the final show tick. No switch at time 0 or the final tick; use `default_voice` for the opening. A letter, number, underscore or hyphen identifies a voice; id lengths are bounded.
- Align alternate complete narration files to the same timing, including silence and sentence boundaries. The old voice ends at the declared edge and the selected stem begins at that same director sample, with the existing short click protection; trim the utterance or add padding in source if some language needs more speech time. This is authored switching, not a live dubbing or text-to-speech service, not automatic sentence detection, and not a runtime language picker.
- At most 8 WAV stems (common wind/music/cues or a voice-specific track), from safe project-relative `assets/*.wav` paths. An unlabeled track mixes as before across all voices. V1 defaults are unchanged: `start_tick=0`, `trim_tick=0`, `length_ticks` runs to show end, and `gain_percent=75` with a 0–100 range. V2 optional `gain_keys` runs 0..200 percent as a multiplier, at most 24 sorted keys; begin at director tick 0 and end exactly at the show duration. A missing optional WAV leaves silence and a diagnostic; other stems continue. Use headroom on overlapping stems.
- WAV input accepted through the existing reader (48 kHz PCM16, mono/stereo). This story output and native `audio.wav` proof are mono; stereo sources are downmixed. Directional pan is not implied. An explicit jump samples the same timed source after the short startup ramp; a held tick must not repeat. Indexing, deterministic captures and bounded lazy live pages use the previous W9 audio path.

## Bake original shoe/hoof cues from a W15 contact sheet

```text
python tools/assets/bake_contact_audio.py stamped_contacts.json assets/trail-steps.wav --ticks 132
```

The input is the authored contact-row array (`id`, `tick`, `shape: "shoe"/"hoof"`, `strength_percent``; visual XYZ and facing can stay in the same JSON). Every contact begins at director sample `tick × 800`; sound design adds deterministic shape/strength/ID-based pitch and transient variation. This is original synthesized Foley, not physical footstep detection. The CLI mixes to a new mono WAV, leaves the contact table intact, writes a sample-index/peak JSON receipt, and refuses to overwrite any already-produced WAV or receipt. One stem is bounded to 128 contact cues and 60 seconds (split longer shows into separately placed stems); 128 is the **offline cue count**, not 128 realtime mixer channels or an extension of the battle cue bank.

Use the original Windows scene runner and the `runner.story_audio_v2` native frame/PCM regression. It deliberately uses analytic witness tones instead of impersonating people. Align an authored voice exactly to strict sentence edges, listen to the actual stem/mix for art review, and keep the native PCM and previous-version evidence separate.

