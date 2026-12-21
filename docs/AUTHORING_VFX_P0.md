# Cinematic VFX P0 (Windows desktop) / 电影感特效 P0

Probe the Windows desktop Runner with `--build-info` for `cinematic-vfx-p0-v1`. No extra pass, runtime dependency or game change without an authored VFX opt-in. This is not a mobile rendering claim.

## Shared preset · 共用效果

Use the existing `presentation.json.effects[name]` entry. This added exactly:

- `soft_depth_cm`: integer 0–150 cm, default 0. When a draw chooses a nonzero fade, one bounded opaque/masked depth view samples the same camera and renderable assets; it uses a full viewport up to 1280×720 with a nearest sampler. The fade affects coverage of the billboard/mesh in front of geometry, not only the original hard depth test. Transparent surfaces that do not write depth do not serve as a depth receiver. No transparent order-independent compositor, volume lighting or hit collision is added. An unsupported depth texture leaves normal depth coverage (with a diagnostic when capture verification is enabled).
- `local_light`: optional `{rgb, radius_cm, intensity_percent, reduced_percent}`. A local color defaults to the effect color, radius 10–650 cm (250 default), intensity 0–250% (100 default), and reduced brightness 0–100% (32 default). At 100%, the PBR point uses a reference 1300 cd, with no shadow map; Toon receives a bounded additive stylized normal response, not photometric luminance. At most four strongest active point lights are stably retained per scene. Callers opt in by defining the field. Default assets, existing shadow setup and combat damage do not change.

The battle mapping continues reading a stable provider-confirmed `hit`, `block` or `graze` with its world position/existing socket fallback. A whiff does not schedule a contact, and a repeated confirmed event ID is not respawned between render frames. Use the existing `combat_feedback` or per-slot override to point to the same named effect below. This path does not create any authoritative collision or rewind simulation. Cinematic reduced-flash control here applies to this track; it does not add a new game accessibility menu.

```json
{
  "schema": 1,
  "effects": {
    "contact_a": {
      "shape": "spark_spray", "rgb": 16760221, "size_cm": 85,
      "life_ticks": 12, "soft_depth_cm": 32,
      "local_light": {"radius_cm": 225, "intensity_percent": 115, "reduced_percent": 25}
    }
  },
  "combat_feedback": {"hit": {"effect": "contact_a"}}
}
```

## Seekable track · 可拖动的镜头轨

In a pure-Lua arena preview (nonempty `preview_arena`, no `preview_fighter`), use optional `UiFrameOptions.vfx_timeline`. It takes one 60 Hz integer `tick` (0–216000), optional `reduced_flash` boolean (default false) and `cues` (a dense array of up to 16). Each cue has unique positive `id`, `at` in the same tick units, registered `effect`, world `x,y,z` in meters (x/z ±200, y −80..100), optional `yaw_deg` (−360..360, default 0) and `gain` (0–2, default 1). Unrecognized keys, malformed arrays, duplicate IDs, numeric ranges or an inapplicable preview return `false, "invalid_vfx_timeline"` without replacing the accepted frame. Unknown registered names are skipped and logged at capture (no implicit fallback). Omitting the track clears its clips.

```lua
local t = 54 -- read this from a Canvas progress slider or from the cinematic clock
local ok, reason = engine.set_ui_frame(
  {{kind="rect",x=0,y=0,w=1,h=1,color="#00000000"}}, true,
  {preview_arena="chamber", preview_paused=true,
   vfx_timeline={tick=t,reduced_flash=false,cues={
     {id=1,at=54,effect="contact_a",x=0,y=1.4,z=0}
   }}}
)
if not ok then error(reason) end
```

Cues use a half-open lifetime: the first sample is at `at`, and there is no draw at `at + life_ticks`. Pausing, seeking backwards, jumping to a new marker and replaying evaluate the same samples from data and do not enqueue extra effects or sounds. Audio remains an explicit cue; keep it muted or gate it while scrubbing. Existing camera, animation and optional [3D flow ribbons](AUTHORING_FLOW_RIBBON.md) use the same author tick. Camera control is independent; this API does not seize the fight camera. Move the trigger or replace the live flow point positions to retime an effect without rebaking its GLB.

For camera-aligned projection and depth API details, see [Filament’s material and render-target guide](https://google.github.io/filament/Materials.html). To verify, compare identical camera/tick with only local light or soft depth disabled, a moved occluder, and opt-out/old content. Record actual Filament GPU duration separately from image readback; report sampling, warmup and render profile. Use [the optional review workflow](AUTHORING_VFX_CINEMATICS.md) for fixed-step captures.

