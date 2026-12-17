# Desktop preview inspection

The public Lua contract lives in [api_manifest.json](../src/script/api_manifest.json). These features are optional and presentation-only; neither is part of fixed-step simulation, native module state, or a network snapshot.

## Capture a preview region

Check `engine.preview_pointer_version` before using version 1. From `on_runner_update`, use `engine.set_ui_frame(commands, true, {layout_id="inspect", preview_fighter=1, preview_pointer={x=0,y=0,w=1000,h=560}})`. A level-only preview can use `preview_arena` instead. The rectangle is in the frame's 1280×720 design coordinates and must fit within that reference canvas. A layout ID and a preview actor or level are required. Invalid values fail with `invalid_preview_pointer_region`, leaving any valid submission in that update unchanged.

Read `input.preview_pointer` (absent when there are no events). Its ordered events have:

- `kind`: `down`, `move`, `up`, `cancel`, or `wheel`; `touch` identifies the primary touch stream.
- `x,y` are region ratios (top-left origin). Captured moves/releases can be outside `0..1`; `dx,dy` are same-unit movement. Consecutive moves within an update may be coalesced. Use a down-to-current movement threshold if a drag should suppress a click.
- `view_x,view_y` are framebuffer ratios (top-left origin); `aspect` is framebuffer width divided by height. These are for camera math and do not crop the camera. `wheel` is signed vertical notches (+ towards the scene), excluding synthesized touch-wheel input.
- Visible actionable Canvas buttons and scrollable Canvas regions take precedence when acquiring capture. Scrollable regions keep their wheel priority at the scroll boundary. An acquired primary pointer's motion and release do not start another interaction. Losing layout, focus, or starting a match drops preview capture. At most 32 events are queued for an update; overflow cancels the current gesture rather than retaining an unusable partial drag.
- Desktop only; single primary mouse/touch, no multitouch pinch. A headless runtime recognizes the contract but produces no input from a physical device.

Optional `preview_rotation={yaw_deg,pitch_deg,pivot_y}` requires a preview actor and never applies in battle. Angles are degrees; yaw is within ±360, pitch within ±90, and the pitch pivot is an authored world-space height in metres. This rotates the actor and its socket attachments while keeping the backdrop fixed.

A Lua author can implement orbit, catalog spin, pan or zoom by composing this with `engine.set_camera_cue`. An absolute, zero-duration cue is a presentation override. Keep bounded yaw/pitch/zoom in Lua; graphics FOV is clamped 18–90 degrees.

## Set a named fabric appearance in place

Guard using `engine.material_fabric_version() >= 1` when available. Submit a `material_fabric` array in the UI frame options. It applies to already-loaded actor materials (preview uses seat 1; matches can use 1 and 2). An omitted slot restores the original shader path; changing an option does not reload a rig, restart an idle animation, or reapply multipliers to already-tinted colors.

Example: `material_fabric={{seat=1, slot="Shade Cloth", optical_depth=0.8, edge=0.5, sheen=0.4, roughness=0.5, cap=0.9, min_nv=0.18, alpha_scale=1, lining_rgb=0xA3A9AF}}`. Up to eight unique seat/slot pairs per frame. Slots are exact names (1–96 bytes). Optical depth is required (0–12); other numeric multipliers are 0–1, except `min_nv` (0.05–1) and a 24-bit `lining_rgb`. Unsuitable script values fail with `invalid_material_fabric`. A missing, ambiguous or incompatible material logs `RUNNER_FABRIC_UNBOUND` and leaves that material unchanged. Never apply this to a whole character atlas just to tint one surface.

An authored OPAQUE layer blends its lining and fabric in the fragment and preserves opaque coverage/depth. A separately authored BLEND layer computes camera-angle-dependent opacity/shading and still requires a correct underlayer. With `mask_from_base_alpha=true`, texture alpha is a fabric-region mask (0 means opaque trim), not artistic transparency. Ordinary glTF opaque/blend/mask materials are unaffected unless opted in; MASK slots are not converted. New Runner executables require the matching rebuilt `toon.filamat` and `toon_alpha.filamat` from that build.

## Deferred desktop actors and warm switching

`engine.preview_stream_version()` signals contract v1. Submit `preview_deferred=true` together with `preview_fighter` to keep the current stage and fully shown actor until the newly requested one and its accessory have finished loading. This is optional and confined to desktop presentation. `input.preview_visible_fighter` is the actor actually shown (absent before first commit); `input.preview_failed_fighter` identifies a failed request. Authors should draw a real pending/failed indicator when the requested ID differs, and keep a same-scene modal on the same preview instead of loading a different arena under it.

GLB reads run off the rendering thread, and Filament decodes resources asynchronously; creation, upload advancement and scene changes remain on the render thread. Only the latest requested ID may commit. The displayed actor plus one pending **or** one hidden reusable actor bound the resident preview model count. The hidden actor and its accessory retain the same gltfio asset and GPU resources, but leave the Scene and stop animation/attachment updates; a warm swap does not read, parse or decode. An immutable manifest actor ID plus exact body/accessory paths, byte lengths and modification times identifies the version within the session. Compressed source bytes are not kept as a separate cache. Leaving the stage releases the preview actors and the pending upload; uninstalling an active upload uses the SDK's cancellation before destruction.

The cap is a desktop count bound, not a guarantee about decoded byte/VRAM usage and not an Android claim. The preexisting per-file 128 MiB GLB input cap still applies. First shader/mesh creation and GPU synchronization can still cause a cold spike. The independent `--frame-timing` mode now reports `RUNNER_PREVIEW_TIMING` phase timing and `RUNNER_PREVIEW_STREAM` request/ready/cache hits for repeatable diagnosis.

### One-shot authored preview pose on Windows

A named `characters[id].preview.animation` defaults to looping as before.
Set `"loop": false` within `preview` to play it once and hold its final
sample. The clock restarts on the actual displayed actor swap (including a
cached swap) or when the existing preview epoch changes. It pauses only
under the existing preview pause policy. This does not alter battle animation,
preview rotation, image resources, or asset cache ownership.

Set `"show_attachment": false` in the same preview object to skip loading and drawing the optional attachment in the preview only. The default is true. A battle still loads its separately defined attachment.
