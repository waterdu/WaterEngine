# Runner presentation effects

## Pure Lua scene preview (desktop)

Register each reusable effect under `presentation.json.effects`. A project only needs Lua, JSON and its ordinary assets. An effect has `shape` (`spark`, `ring`, `slash`, `slash_triple`, `impact_burst`, or `spark_spray`), `rgb` (24-bit integer), `size_cm`, `life_ticks` (60 Hz presentation steps), and `rise_cm`. The asset registration is intentionally a bounded preset, not a general particle-editor schema. `slash_triple` uses one shared mesh of three tapered streaks; its bounded desktop pool has eight slots and is only allocated when the project registers that shape.

Select a registered scene with `engine.set_ui_frame(commands, true, { preview_arena = "stage" })`, then call `engine.spawn_vfx("preview_ring", x, y, z, yaw)` in that update. Position is in meters, yaw in radians. If the preview is changing that update, it loads and clears the old pool **before** accepting the new request. `preview_paused=true` holds particle age and discards new requests until resumed. Changing `preview_epoch` (integer 0..4294967295, default 0) clears particles and resets any director cue without reloading the same level/role GLB. Reissue a fixed camera cue on that update if wanted. A scene or role change, leaving the preview, and rematching also clear the previous presentation. Camera cue time is independent of the particle pause.

For a compact impact flash on desktop, register for example:

~~~json
{"shape":"impact_burst","rgb":16117409,"size_cm":145,"life_ticks":12,"rise_cm":6}
~~~

The renderer draws a hot core and three short streaks at the submitted effect
position, in a separate pool of up to 16 billboards. It carries no range,
contact, knockback or camera logic. Use a confirmed hit binding for the burst
and distinct presets for block and graze. Older parsers reject the new shape;
look for `impact-burst-v1` in `--build-info`. No new Lua signature, texture,
or Android VFX implementation is required or implied.

For moving fragments instead of a stationary bloom, use the optional
desktop `spark_spray` shape (`spark-spray-v1` in `--build-info`):

~~~json
{"shape":"spark_spray","rgb":16756065,"size_cm":205,"life_ticks":16,"rise_cm":3}
~~~

One compact hot core fades first; seven additive streaks travel outward,
lift and drop, then disappear within the existing visual lifetime.
At most two sprays can submit in one frame (16 billboards, including
cores); a project that does not register this shape keeps its previous pool
size. `size_cm` scales the spray, not the collision. `rgb` tints the fragments.
Bind it to confirmed `hit` for real-contact feedback, and use something
visually distinct for `block`, such as a cool ring. Do not put confirmed hit
fireworks in a swing's `action_effects`: a swing can miss or be guarded.
The queue's ordinary validation and diagnostics are unchanged; unsupported
shape names still fail with the field path. Android rendering is unchanged.

The Lua result is queue admission, not proof of rendering: 128 requests are accepted at most between drains (later requests return false / `vfx_queue_limit`), 32 can be live, and shape-specific Filament limits may be smaller (e.g. 12 rings). Unknown IDs or out-of-range renderer coordinates are not drawn. Use `--desktop-flow-replay ... --capture-replay ...` for submitted-frame `RUNNER_PREVIEW_VFX` and PNG evidence. The log separates requested, accepted, paused discards, invalid/missing, active-budget drops, and actual draw-pool submissions/drops. Headless mode doesn't draw. Android builds can package the same author files, but its current Player has no pure-scene 3D preview or camera/VFX execution bridge; the unsupported requests are drained and a one-time native diagnostic is available. This is not desktop renderer parity.

## Confirmed battle cues (desktop)

An optional match provider exports v2 using the existing presentation ABI. The engine consumes each stable confirmed event once per round, without turning raw input, contact, or a projectile guess into a hit. Old providers continue without v2; their existing fallback is unchanged.

`combat_feedback` maps `hit`, `block`, and `graze` to registered `effect`, `audio` and optional `gain_percent` (0..100). A character may add `characters[id].skill_feedback[slot][kind]` with the same fields. A confirmed event whose **source character** and **nonzero authoritative action slot** match an authored entry selects that entry in full; an absent slot/kind keeps the global mapping. Example:

```json
{
  "skill_feedback": {
    "2": {"hit": {"effect": "short_slash", "audio": "hit_light", "gain_percent": 75}},
    "8": {"hit": {"effect": "broad_ring"}}
  }
}
```

A flagged `WE_PRESENT_EVENT_HAS_POSITION` world point has priority, including the real origin; ABI units are 6000 per meter on each axis. Otherwise an optional `socket` (unique GLB node name, up to 128 UTF-8 bytes) may choose a visual anchor on `socket_actor` (`target` by default, or `source`). The live transform is sampled only when this event was observed at its own step (report tick equal to the event tick or the next tick after the same step). Missing or ambiguous nodes, or older delayed events, fall back to a target seat estimate, then a source estimate. No available anchor means no positioned effect, not a fabricated origin; a registered event sound can still play. A rendered socket or seat estimate is not an authoritative collision point. Capture logs state `position_source=world|socket|target|source|missing`, resolved coordinates in meters, and whether the effect entered the pool.

## Action-attached effects (desktop native match)

Use `characters[id].action_effects` in the presentation JSON to play an effect on a normal or special attack even on a whiff. The keys are canonical numeric skill slot strings (1–65535) reported by the match provider, not physical buttons. Up to 64 slots and four cues per slot. Each cue references an existing top-level `effects` ID. Only project JSON is required if the installed provider already exposes the live slot and authoritative action age.

```json
{
  "effects": {"arc": {"shape":"slash_triple","rgb":16728160,"size_cm":150,"life_ticks":18}},
  "action_effects": {
    "1": [
      {"effect":"arc","start_tick":12,"offset_cm":[15,140,48],
       "rotation_ppm":[707107,0,0,707107],"sweep_degrees":-52,"scale_percent":115,"opacity_percent":43}
    ]
  }
}
```

* `start_tick` defaults to 0, accepts 0–3600 fixed steps from the start of this action. Visibility is the half-open range `[start_tick, start_tick + life_ticks)`. A cue follows the source actor including elevation and facing. Offset is integer cm, right/up/forward, three components in −500..500, default zero. Rotation is a normalized local XYZW quaternion in millionths, default identity. `sweep_degrees` turns meshes in their local tangent plane as the effect ages (−180..180, default 0); `scale_percent` (10..300, default 100) scales the registered size. Optional `opacity_percent` is an integer 0..100 (0 suppresses the decorative draw, not the authoritative edge). Omitted values preserve 16% for authority-aligned actors and 92% otherwise, before age fading.
* Explicit action cues replace the old contact-window slash for that slot. Confirmed hit/block/graze cues remain separate. Missing authoritative data does not infer a cue from pressed keys. The visible cue is sampled from the current action, not enqueued on every frame. Paused ages hold; interruption, end of the round, menu and rematch drop the old action. Legacy projects without the map keep their prior presentation.
* Uses the existing desktop render pool. Budget still applies; `RUNNER_ACTION_VFX` identifies an eligible draw, not independently verified pixels. Look for `action-slash-bundle-v1` in `--build-info` before using the new shape or opacity field. New declarations are intentionally rejected by older parsers; existing files keep the prior behavior. This JSON contract does not add an Android render bridge or import third-party particle assets.

### Optional authority-aligned melee edge

Set `action_effects_authority: true` on a character that already has `action_effects`. When an authored slot is active, the brighter edge uses the recognized provider's actual convex footprint and timing instead of hand-authored scale or rotation. The authored streak defaults to low-opacity anticipation/afterswipe and never represents reach. Explicit opacity changes cosmetic visibility only. Set false (default) to keep legacy visual recipes. This is not a change to native hit/damage rules.

`we_read_match_melee_v1` is an optional read-only match export beside the existing versions, not a Lua pointer or a network message. Same tick and round as `read`; each populated seat supplies local action serial, age, slot and half-open sample interval, world-space prism center/radii in 6000 units/m, established mirrored XYZW Q14 rotation, and 4/6/8/12 sides. Match pose/action identity must agree before drawing a bright edge. The active bit also indicates whether the provider can still sample this attack, not whether the current target was hit. Target hurt shapes, prior contact, invulnerability, defense, and hit confirmation remain native. The shape uses the matching simulation pose without display interpolation. Finishing a round or changing modes clears the snapshot; it is drawn from state rather than enqueued.

Providers without the optional export (or with invalid/stale data) can still play the faint decorative streak, but the engine does not invent a bright reach volume. Desktop-only; no Android render parity implied. In the capture logs `RUNNER_MELEE_SURFACE` records the accepted geometry; a matching submitted screenshot is needed to evaluate appearance. At most one additional visible prism per seat. No new collision test is invoked by rendering.

## Live projectile sprites (desktop native match, optional)

Register a skill-slot style on a character in presentation JSON. The same atlas can be shared
by multiple slots/characters. The art updates from the provider's fixed step clock and does
not schedule new match events. For example, with an existing RGBA8 atlas in the project:

    "projectile_effects": {
      "8": {"atlas":"assets/effects/bolt.png","width_cm":160,"height_cm":110,
            "frames":4,"ticks_per_frame":3,"pivot_y_cm":30,"align_velocity":true}
    }

An atlas is a non-interlaced RGBA8 PNG under assets/, at most 1 MiB encoded, 1024 × 256 pixels,
one horizontal row of 1–8 equal frames (8–256 px each). Up to 15 distinct atlases per project
and at most 64 canonical slots per character. Width/height are 15–650 cm (defaults 200 and 140);
visual-only vertical pivot is −250..250 cm (default 0). The frame loop advances once every
1–120 fixed ticks (default 3); roll is −720..720 degrees/second (default 0). align_velocity
(default false) rotates along the projected current trajectory when one is defined.
A billboard blends emissively; art extents are not shapes used by simulation. Assets are resident
once, with a distinct limited billboard per live shot rather than an allocation on each spawn.

The optional C export we_read_match_projectiles_v1 returns up to 16 live records, exact tick
and round, seat 1/2, canonical skill slot, nonzero action sequence, member, born and maximum
expiry ticks, xyz and velocity xyz at 6000 grid units/metre. Velocity is per fixed tick.
Identity is (round, owner, sequence, member, born). Out-of-order/stale, duplicate identity,
out-of-bounds, wrong struct size or invalid slot/seat cancels the extension sample. Empty is
legitimate when a shot is retired or a round ends. Missing extension keeps prior legacy drawing
of untyped projectiles; a known but unmapped slot uses a neutral sprite at native height.
No spawn event queue is added, so repeated reads and rollback do not double-spawn afterimages.
Confirmed impacts, guard, and graze continue through skill_feedback. Android rendering not added.

## Reproducible frame timing

Use `--frame-timing <new.csv>` with `--desktop-flow-replay` or `--desktop-replay`. It is mutually exclusive with PNG/WAV capture and uses one replay input step per submitted frame in a hidden window. Logs include submitted frames, retries and process peak working set if available. The CSV contains replay step, render frame, match tick, whether a match was active, actual dimensions, first 120 submitted frames flagged as warm-up, CPU work through command submission (including the work in any begin-frame retries), time to return from the explicit Filament synchronization, and interval between submissions. No per-row file I/O occurs during capture. Use matched inputs/settings and repeat. CPU time, explicit wait and submission intervals are not GPU timestamp queries, visible-window pacing, hardware display latency, or an encoder's output fps.
