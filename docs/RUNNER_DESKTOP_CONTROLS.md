# Desktop controls, seat camera and attachments

These are optional desktop authoring inputs. Existing projects without them keep their own input/camera defaults. They do not change simulation rules or enable unavailable actions. A private provider can implement any physical ability itself; passing a button mask to a provider does not imply it handles the action.

## Local desktop controls

Set `"desktop_controls":"data/desktop_controls.json"` in game.json. Example:
```json
{
  "schema": 1,
  "move": {"left":"A","right":"D","forward":"W","back":"S"},
  "buttons": {"1":["U","MouseLeft"],"2":["I","MouseMiddle"],"4":["O"],"16":["Space"]}
}
```
The `buttons` keys are one ABI bit (1, 2, 4, …, 256), not a default game action taxonomy. Names are SDL physical key names; mouse buttons use `MouseLeft`, `MouseMiddle`, `MouseRight`, `MouseX1`, `MouseX2`. Escape and Backspace belong to the UI. Short press-and-release sequences between fixed ticks are retained. Multiple aliases for the same bit do not release it until the last is up. Held inputs are not inherited when ownership moves from a menu, modal, or lost focus to the match. In a match, a left click beginning on an authored, enabled HUD control belongs to that UI through release; a click starting elsewhere cannot become UI activation. When the camera follows local seat 1, hold the right button and drag to look; scroll moves the camera closer or farther without changing the lens. An authored scroll region owns its wheel while the mouse is not captured by right-drag, even at the end of the scroll range. A seat-2 observation camera neither consumes local camera input nor rotates seat-1 controls. Modals and focus loss clear local camera input.

## Optional seat-follow camera

At `presentation.json.levels[id].camera`, optionally specify `seat_follow`. This is a distinct camera policy and cannot be combined with `fit_actors=true`. Outer `fov_degrees`, `minimum_distance_cm` and `maximum_distance_cm` remain the lens and zoom range. For example:
```json
{
  "fov_degrees": 50,
  "minimum_distance_cm": 180,
  "maximum_distance_cm": 1600,
  "seat_follow": {
    "seat": 1, "anchor_height_mm": 2000, "distance_cm": 550, "near_clip_cm": 10,
    "shoulder_cm": 250, "side_percent": 78, "arm_cm": -5,
    "free_shoulder_cm": 100, "free_side_percent": 60, "free_arm_cm": 0,
    "visual_yaw_deg": -30, "visual_pitch_deg": -7, "close_blend_cm": 450,
    "look_millideg_per_px": 150, "max_look_delta": 27,
    "hold_manual_until_activity": true, "zoom_enters_observation": false,
    "invert_mouse_y": true, "mode_blend_ms": 350, "manual_grace_ms": 1200
  }
}
```
Optional tuning includes `initial_pitch_deg`, `auto_lock`, `lock_freeze_cm`, `lock_ramp_end_cm`, `lock_speed_deg`, `lock_smooth_ms`, `transition_deg_per_second`, `max_look_delta`, `pitch_min_deg`, `pitch_max_deg`, `free_pitch_min_deg`, `free_pitch_max_deg`, `zoom_step_cm`, and `max_zoom_notches`. This first policy is a ground-relative perspective rig; it adds no scene collision/occlusion or vertical simulation. The local axes are rotated by the controller's gameplay heading, not by the visual shoulder correction. Existing match replays already contain world vectors and are not rotated a second time. In the default camera, keyboard forward still uses the original world −Z.

Desktop authored UI can opt into `scale_mode="balanced"` or `"fit"` in `engine.set_ui_frame` options. The independent `block_battle_controls=true` only neutralizes local gameplay input while this frame is current; the script must separately request a real pause if wanted. Close a settings panel by omitting/clearing the flag. Do not leave it set on the HUD and do not use a setting menu as a substitute for the native simulation's pause operation.

For a scrim spanning the sides of an ultrawide window, use a root rectangle such as `{kind="rect",space="viewport",x=0,y=0,w=1280,h=720,color="#00000099"}`. This leaves the scaling of safe/design controls untouched. If the rect has a hit ID, its stretched drawing and input bounds remain the same. Regions, non-rect commands and explicit anchor/pivot do not support this coordinate mode.
For projects that want camera observation to persist after release, set
`hold_manual_until_activity: true` inside `seat_follow`. Only actual pointer
motion while looking or (by default) a wheel event enters observation. Set
`zoom_enters_observation: false` to change only distance on the wheel; it does not
clear an existing manual view, start one or reset the field of view. Bounds
and the selected distance are shared across both modes. `invert_mouse_y: true`
reverses vertical drag in this rig (default false); it does not invert the wheel.
Both options are strict booleans. Omission preserves the existing behavior.
Releasing the pointer
or waiting does not cancel it. Real local movement above 0.2 m/s or an accepted
native attack, cast or guard allows the camera to blend back, not an unused
button or a blocked move. Providers without an authoritative action pose still
support the displacement exit. Omitting the option keeps timed legacy follow.

Optional `min_eye_y_cm` and `max_eye_y_cm` (signed world centimetres) shorten
the camera's physical offset along the line to the follow point when it would
cross an authored horizontal plane. They preserve aim, the gameplay heading
and the stored zoom preference. Example for a flat ground at Y=0:
`"min_eye_y_cm":14`. When both are set, min must be strictly below max.
These optional planes are not a terrain raycast, occluder query or simulation
ceiling. Open-air scenes may omit the maximum.

## Attachments

Legacy auto-grip remains available. For an asset that has already been calibrated in the imported GLB bone basis, use `attachment.socket_local` and remove legacy yaw, pitch, scale, pivot and grounding adjustments:
```json
{
  "attachment": {
    "model": "assets/held-object.glb",
    "socket": "NamedHandSocket",
    "socket_local": {
      "translation_mm":[35,0,0], "rotation_ppm":[0,0,0,1000000],
      "scale_ppm":[1000000,1000000,1000000],
      "grip_mm":[0,0,0], "palm_mm":[35,0,0]
    }
  }
}
```
Quat order is XYZW and each quantity uses its stated units. `grip_mm` / `palm_mm` are a pair of optional **measured** marks in the GLB attachment-root and resolved bone bases respectively. The complete animated GLB bone world matrix is multiplied by the calibrated TRS; internal child transforms in the attachment asset are still its own. A valid exact socket has one unique node. Do not copy another renderer's local transform without reconciling the import coordinate basis and model pivot first.

`trace_pose=true` adds capture logs for the GLB bone and attachment world matrices plus the nominated grip distance when both marks exist. Check sequence and collisions in final visuals; zero marker distance alone does not prove no clipping.

## Playback-based desktop input QA

Use an explicit capture-only `--capture-physical-input <text>` alongside a native desktop flow replay. Its header is `WE_PHYSICAL_INPUT_1`, then e.g. `90 down W`, `96 up W`, `110 down MouseRight`, `111 look 240 -120`, `112 wheel 2`, `115 up MouseRight`. Quote physical names with spaces, e.g. `100 down "Left Shift"`. Mouse button rows can append viewport coordinates in 0..10000. Wheel rows may also append the pointer position (e.g. `112 wheel 2 5000 5000`; old wheel rows default to center). Nonfinite values, incomplete coordinate pairs and values outside the viewport range are rejected in this fixture. The fixture feeds the same event route without posting any OS-level input; the flow replay still chooses menus. Logs show physical button bits, world axes, gameplay and camera headings and submitted frames. Compare captured frames with matched inputs; this is not a human-control or original-application acceptance claim.

## Optional authoritative actor motion (Windows desktop)

If an already trusted native provider implements `we_read_match_motion_v1`, WaterEngine reads **the same round and current simulation tick** as the normal frame. The C struct and flags are in `include/waterengine/runner/match_module.h`. It can independently expose per-seat height, facing and a locomotion pose and age; each unflagged field falls back. The optional symbol does not change existing input, replay, match, event, or network ABI. This is presentation, not Physics or adding a jump action.

Author clip names with `characters[id].locomotion_animations`, using `idle`, `walk`, `run`, `jump_start`, `air`, `land`, `back_walk`, or `back_run`. Unmapped clips use the existing pose. Only standing/walking can be overridden; authoritative combat poses and explicit animation cues retain precedence. Captured diagnostics label accepted authoritative states, local animation age, height and actual chosen GLB clip. A possible new movement contact, rule or action must be built in the provider; a Lua/JSON animation mapping does not make an unsupported button work.

## R7: direction bits, native action clocks and built-in material slots

A project whose native provider needs **local** forward/back meaning can add `"direction_buttons":{"forward":64,"back":128}` to the existing desktop-controls JSON. Choose bits already assigned to those meanings by your provider; this is not a cross-game button convention. All four direction names are optional. Every extra mask must be one unclaimed bit in 1–256 and must not collide with a different direction or a button entry. The held, pressed and released bits come from the very same physical movement sample used to compute world x/z; they follow the same focus and UI-suppression rules. Replay rows that already contain world samples are not silently rewritten.

Advance a combat animation with an authority's current local action age when available. In `we_match_visual_v1.flags[seat]`, opt in with `WE_VISUAL_ACTION_TICK_AUTHORITATIVE` only when that provider's `action_tick[seat]` measures the exact live combat action's elapsed 60 Hz steps **and actually holds during hit stop**. It freezes both pose sampling and an in-progress blend. Changing `action_serial` still restarts the same named clip; idle/walk, KO/result presentation, absent or invalid age and unmodified providers retain their appropriate clocks. The host never guesses hit stop from held buttons or lack of movement. Captures distinguish `RUNNER_ACTION_CLOCK`, `RUNNER_MOTION_SOURCE` (available even with no mapped GLB clip), and `RUNNER_AUTHORITATIVE_MOTION` (mapped GLB clip in use).

For a look edit on the installed desktop Toon shader, add a JSON override on a model (level, role or attachment), for example:

```json
{
  "material_overrides": {
    "Exact GLB Slot": {
      "seat": 1,
      "tint_rgb": 6782847,
      "emissive_rgb": 11684607,
      "emissive_strength_percent": 75
    }
  }
}
```

Use the GLB slot's exact case-sensitive name and make it unique within that imported instance. Optional `seat` narrows a role/attachment override to one live battle seat; omit it to apply to every copy of the model, including preview where it is shown. `tint_rgb` multiplies the original linear base-colour factor by the decoded sRGB tint; textures and original alpha are not replaced. `emissive_rgb` is an additive colour in the existing Toon shading and does not light nearby objects; optional strength is 0–500 percent. Either field may be used alone. Missing or ambiguous slots and parameter-incompatible materials fail with the model and name attached. This does not replace the material shader or set global material defaults.

### Offline custom Filament materials

Keep authored `.mat` files separate from build outputs. The pinned Filament SDK's `matc --version` reports the package ABI (81 in this desktop build). An engine-side compatible material is compiled offline with the matching SDK, e.g.:

```powershell
matc -p desktop -a opengl -o build/materials/toon.filamat author/custom-toon.mat
matc -r parameters author/custom-toon.mat
```

This desktop Runner actually creates OpenGL and the existing provider depends on the registered sampler, texture/UV, factor, lighting and emissive parameters and pipeline variants. A source `.mat` is not a runnable `.filamat`; compilation alone does not make a project load it. The runtime loads only its installed known material package names from its executable directory. In an isolated engine QA directory, a compatible precompiled package under the known `toon.filamat` name loads and renders; the same is **not** an arbitrary project material path, Lua shader compiler or cross-backend compatibility promise. Use the JSON slot override for normal colour edits and avoid packaging unreferenced author sources.


## Position interpolation, ground probes and look scale (Windows desktop)

`seat_follow.interpolate_position: true` optionally interpolates both actors' visible
positions between consecutive fixed steps. The camera pivot, attachments, and HUD
projection use the same rendered position. Authoritative input mapping remains on
fixed-step gameplay yaw. Step-locked replay captures use exact step endpoints.

`seat_follow.surface_probe` optionally uses the existing integer [level manifest
schema](../include/waterengine/level/level_manifest.hpp), for example:

~~~json
{"level_manifest":"data/levels/arena.json","units_per_metre":100,"ground_mask":128,"ceiling_mask":256}
~~~

The referenced project-relative JSON must have the same level ID. Units are integer
manifest cells per metre (1-10,000, default 100); each optional mask is 0-2147483647,
0 disables that direction. At least one nonzero mask must match an authored static
collider. Co-occurrence with explicit eye planes is rejected rather than guessed.
Vertical rays start at the actual follow anchor, extend 50 m down/40 m up, and
only consider those layers; an absent hit leaves that constraint disabled. The
camera stays 0.14 m above ground and 0.45 m below a ceiling, with a 0.85 m minimum
ground slide. This does not create physics collision, horizontal wall push-out,
terrain meshes, or change gameplay direction. Both features default off.

`engine.set_camera_look_scale(0.5)` accepts a finite number in **0.25-4**, defaults
to 1 per Lua host, returns true/nil on success, or false plus
`invalid_camera_look_scale_type` / `invalid_camera_look_scale_range` without
changing the current value. Probe with `type(engine.set_camera_look_scale) ==
"function"`. Windows seat-follow consumes the multiplier on the next manual look
delta, after bounding the raw delta; wheel zoom, UI preview and cinematic cues
are not affected. Headless accepts the call but never generates a look input.
Android input does not use the multiplier. Save a player choice in author data.

## Direction aliases and vertical locomotion

Two logical directions may share one optional `desktop_controls.direction_buttons`
bit (e.g. `"left":256,"right":256`). Held state ORs the physical directions, so
releasing one alias while the other is held emits no false release. It is still
invalid to assign that ABI bit to an action key at the same time. Omission
preserves old mappings, keyboard capture boundaries, and tape encoding.

A Windows native project may map the generic `flight` locomotion clip in
`presentation.json.characters[id].locomotion_animations`. It plays only when a
compatible authoritative motion provider publishes `WE_MOTION_FLIGHT`, never by
inferring an action from a key. The enum addition is additive; the motion struct
layout does not change. Ship a matching Runner with a plugin that emits the
new state, since old motion validators may reject snapshots using that value.
Without a mapped clip the normal pose fallback is preserved.

`geometry/horizontal_capsule_pair.hpp` is an optional C++ fixed-grid CPU query
for a pair of kinematic upright capsules: bounded author positions, vertical
separation, relative horizontal sweep, tangential movement, and room clamping.
It does not move projects automatically; a simulation chooses when to use
the result and which contacts are excluded. It is not a rigid-body solver or a
replacement for skill hitboxes.


## Animation and authoritative motion

Disabling engine application of root motion does not remove translation already baked on a skinned model's Hips node. Use an in-place clip for a state in which the simulation already moves the whole actor. Retain articulation, orientation and local vertical motion verified against the source pose, mapping each clip explicitly. The Windows Runner does not feed sampled bones, attachments or visual effects into position, body collision or attack hit tests; actor world transforms are taken from the match and its optional motion provider. Gameplay lunges and knockback belong to the simulation, not a visual GLB property.

## Optional local-player camera occluders (Windows desktop)

A level can mark **independently drawn, solid foreground objects** that should
fade only when they obscure the local player. This is a presentation feature;
it never changes collision, camera input, skill hit tests, or network state.
Without this key (or with `"enabled": false`) the original opaque rendering is
used. It requires the local `camera.seat_follow.seat = 1` configuration; a
spectator camera must not implicitly make the other actor the local owner.

Add a `camera.occlusion` object to the existing level camera, for example:

```json
"occlusion": {
  "nodes": ["CameraWall.Left", "CameraPillar.03"],
  "heights_cm": [25, 120, 270],
  "fade_percent": 95,
  "fade_ms": 160,
  "restore_ms": 150,
  "release_hold_ms": 80,
  "clearance_cm": 65
}
```

`enabled` defaults to true. The node list is required when enabled, has 1–48
distinct exact names (1–80 UTF-8 bytes; no control characters), and selects
nodes with 1–4 primitives each. Heights are strictly ascending in 0–500 cm;
fade is 10–100 percent; fade and restore are 50–1,000 ms; release hold is
0–500 ms; eye clearance is 0–100 cm. The numbers in the example are the
defaults. Each marked node needs a tight bounding box around the actual solid
object; do not bind a material batch that contains multiple unrelated columns,
a terrain span, or an entire level.

Export the same texture and material parameters in an opaque default material
and in a glTF `KHR_materials_variants` variant named `WaterEngineCameraFade`
using `BLEND`. A deterministic offline helper can author the variant from an
embedded GLB:

```powershell
python tools/asset_pipeline/camera_occlusion_variant.py level.glb level-fadable.glb CameraWall.Left CameraPillar.03
```

It does not modify the source GLB. Marked and unmarked geometry never share
opacity state. Once loaded, the Runner tests up to three visible probes per
marked object using the rendered eye and interpolated actor, after camera cues.
It uses the node's oriented bounds, not a triangle-accurate silhouette or
physics raycast; openings should be split into separately drawn opaque pieces.
The renderer uses alpha blending (not stochastic dithering). It restores the
original material after the hold/restore interval and on scene or round reset.
A missing or invalid variant disables fading for that scene and logs
`RUNNER_CAMERA_OCCLUSION_DISABLED`; opaque appearance is preserved. There is no
Android implementation and no per-occluder duplicate material instances on a scene that opts out.

### Optional smooth battle zoom

A seat-follow camera can set `camera.seat_follow.zoom_smooth_ms` to an integer
0–500. Omitted or 0 preserves an immediate wheel step. The value is the time
constant (milliseconds) for exponential easing of rendered eye distance and
the linked shoulder framing; approximately 95% is reached after three time
constants. Wheel notches still update the bounded target immediately and
preserve the current observation policy. Turn, gameplay input yaw, collision,
arena physics, and native match state are unchanged. Scene/round resets
immediately seed the authored starting distance.
