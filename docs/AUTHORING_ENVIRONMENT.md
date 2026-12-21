# Presentation environment

可选的 60 Hz [昼夜与雨景时间线](AUTHORING_WEATHER_CYCLE.md) 可单独作者化天色、室内灯、曝光、雨及湿度；是视觉层，不影响玩法。

镜头、焦距、焦点、道具与 glTF 形态的 60 Hz 时间线见 [Windows 3D 演出](AUTHORING_CINEMA.md)。不启用时，本文的环境参数及既有镜头保持原语义。

In the JSON document referenced by game.json's presentation field, add
an environment to one named level. The existing exposure, contrast,
lighting colors and optional background_rgb still work unchanged.

    {
      "schema": 1,
      "levels": {
        "plaza": {
          "model": "assets/plaza.glb",
          "environment": {
            "background_rgb": 2634300,
            "sky_gradient": {
              "zenith_rgb": 2651575,
              "horizon_rgb": 14263137,
              "nadir_rgb": 1512227
            },
            "distance_fog": {"color_rgb": 6589612, "start_cm": 1200, "end_cm": 4300}
          }
        }
      }
    }

- Each color is an integer from 0 to 16777215 encoded as sRGB RRGGBB.
  The three all-required stops represent straight above, the horizontal
  horizon and straight below. The engine makes a small cubemap at the
  stage transition; it follows camera rotation and never tracks its position.
  You do not need to supply a material, texture or offline tool for the gradient.
- Distance fog is optional independently of the sky. Start and end are
  integer centimetres, 0 ≤ start < end ≤ 100000. The built-in desktop scene
  materials apply no fog before start, then a linear blend with full fog
  at end and beyond. Distance is radial from the camera, not camera
  depth or distance from the world origin. The fog is scene-only and
  deliberately does not tint the skybox or authored HUD. Custom Filament
  materials need the native fog variant and linearFog: true to use that curve.
- The stage still uses its existing exposure and color grading. Treat the
  JSON colors as inputs, not displayed post-tone-mapped RGB values. If far
  objects show no change, first verify that some visible geometry is beyond
  start.
- Neither field is required. Omitting sky_gradient returns to the
  existing background_rgb; omitting distance_fog leaves no configured
  distance fog. JSON unknown keys, missing subfields, out-of-range RGB and
  reversed/equal distances are errors with the full field path.
- The gradient and fog above are static defaults, not IBL/reflection probes,
  a moon/sky texture, or a substitute for shadow geometry. See the optional
  authoring fields below. Android runtime rendering is not validated here.

Uses [Filament's built-in Skybox](https://github.com/google/filament/blob/v1.81.2/filament/src/details/Skybox.cpp)
and [native linear fog](https://github.com/google/filament/blob/v1.81.2/shaders/src/surface_fog.fs);
no new material file is needed to draw a gradient.


## One repeatable art pass

1. **Lock the shot before adjusting the look.** Open the standalone
   [Atmosphere Preview](../templates/atmosphere-preview/game.json) with a
   current Windows Runner that reports scene-atmosphere-v1:

       .\build\preview\waterengine_runner.exe --game .\templates\atmosphere-preview

   Use the on-screen buttons to compare the flat baseline, the gradient,
   fog with a distant moon, and fog with a nearer card. The fixed absolute
   Lua camera makes the comparisons repeatable; the last button translates
   both eye and target 3 metres without rotating the camera.
2. **Tweak the sky independently of fog.** Edit only presentation.json's
   sky_gradient values first. Compare an empty top-of-frame patch with a
   horizon patch. Both are influenced by camera pitch, so use the intended
   gameplay view, not just a top-down asset inspector. Make the horizon and
   near silhouettes distinct, not just more saturated.
3. **Tune fog against the depth of the actual stage.** Start beyond the
   local actor and most common fight separation, place the fog end among or
   beyond distant silhouettes, and use a tint that is close to the horizon.
   The demo uses 22–74 m as a visual teaching example, not a universal
   default. Measure or inspect a foreground edge, a middle-depth landmark
   and a distant landmark. Keep the fixed HUD readable and then verify a
   real interaction with active effects in a second pass.
4. **Treat a GLB moon as scenery, not sky.** This example includes an
   original texture embedded into each GLB, on a round static mesh. A
   world-space disc can be authored in a modelling tool like any other
   scenery prop; the runtime needs only the exported GLB. The distant disc
   is fogged because it is world geometry. A closer, rescaled card works
   for a locked view, but shifts more during camera translation and may be
   occluded by scene geometry. Use that compromise only if the shot and
   viewing bounds make sense; do not model a global sky or use a screen-space
   UI moon for a rotating, freely moving camera.

The template's assets and colors are entirely synthetic. They are ready to
use without Python. For an optional offline byte-reproduction check, run
tools/visual_verify/build_atmosphere_preview.py with --out set to a new,
existing directory; never replace assets in a running game. For packaged
projects include only their referenced scene assets. A Blender source,
generator or executable is not part of this author template.


### Capture the same A/B frames

Use the included input fixtures from the checkout (not part of the
packaged author data):

    $out = ".\build\atmosphere-preview-frames"
    New-Item -ItemType Directory $out
    .\build\preview\waterengine_runner.exe --game .\templates\atmosphere-preview --desktop-flow-replay .\tests\fixtures\atmosphere-preview\steps.tsv --capture-ui-input .\tests\fixtures\atmosphere-preview\clicks.tsv --capture-replay $out --capture-from-step 1 --capture-count 26

The useful frames end in 000002 (flat sky), 000006 (gradient), 000010
(fogged far card), 000014 (near card with fog), 000018 (near card with the
camera translated), and 000022 (unfogged far card with the same camera
translation).

The measured demo places the moon card 92 m or 17 m in front of the camera
along the view axis. The farther card beyond the configured fog end retains
its silhouette but loses the crater texture; the closer card retains
detail. At 1280 × 720, a pure 3 m camera translation moved the near moon
122 px, versus 23 px for the far moon. The sky colors themselves did not
move. For a translation-invariant, fog-exempt moon with a free gameplay
camera, the existing gradient plus a world-space model is not sufficient;
it would need an authored sky layer or cubemap instead. No new renderer
feature is required for the demonstrated fixed-shot card and layered terrain.



## Compose a material slot and a one-shot cue

In the same preview, click **Fog + far moon**, **Compare accent**, then
**Preview ring**. The camera, sky, fog and GLB stay identical during the
material A/B. Only the imported GLB slot named `Near foothills` is tinted
and given an emissive factor. The ring is placed below the camera for a
readable horizontal footprint. **Clear cues** resets the preview effect pool
without changing the scene.

The author files have two independent registrations: the scene variant in
`presentation.json.levels.far_fog_accent` contains an optional
`material_overrides` map, and `presentation.json.effects.ridge_echo`
contains the ring preset. The slot name is exact and unique in the GLB; the
colour edit multiplies the base material and retains its textures and alpha.
Emissive strength is an additive shaded-surface contribution, not a light
source. JSON colours are **decimal** 24-bit values.

```lua
assert(engine.set_ui_frame(commands, true, {
    preview_arena = "far_fog_accent", preview_epoch = epoch,
}))
if requested_once then
    assert(engine.spawn_vfx("ridge_echo", 0, 0.55, -5, 0))
end
```

The one-shot request is tied to the UI activation edge, not the held button or
every update. Position is world metres, the final argument is yaw in radians,
and recipe size/rise are centimetres. Increment `epoch` to clear the same
scene; changing scenes also clears old cues. Reissue the camera on a reset,
as in the template. A near-horizontal view at ring height compresses it
into a thin line: use a lower placement for ground rings, or the registered
`spark` billboard for a readable point marker. Use confirmed native
`combat_feedback` / per-slot `skill_feedback` for gameplay hit cues, not
this preview trigger.

To reproduce, use the same desktop capture command above with
`composition-steps.tsv`, `composition-clicks.tsv` and `--capture-count 45`.
At zero-based step 16 the material changes; the ring fires on steps 24, 54 and
68. The first expires naturally at step 42, epoch reset removes the second at
60, and a scene switch removes the third at 74. Read
`RUNNER_PREVIEW_VFX` for admission/submission and compare the captured pixels;
a successful Lua enqueue alone is not proof of rendering. More detail:
[Runner presentation effects](RUNNER_PRESENTATION_EFFECTS.md) and
[material slots](RUNNER_DESKTOP_CONTROLS.md#r7-direction-bits-native-action-clocks-and-built-in-material-slots).

## Opt-in desktop PBR scenes

Add `environment.pbr` to a level to load that level GLB through Filament's
precompiled glTF metallic-roughness material provider, rather than the
legacy Toon provider. Color, normal, roughness/metallic, occlusion and
emissive textures go in the GLB. Characters, attachments, legacy levels
and projects that omit this block keep their original provider. Omit
`material_overrides` for a PBR level: that older overlay is Toon-only
and combining it with PBR is an explicit authoring error.

```json
"environment": {
  "key_yaw_degrees": -38,
  "key_elevation_degrees": 42,
  "key_rgb": 16777215,
  "fill_rgb": 14737632,
  "pbr": {
    "key_lux": 36000,
    "ambient_lux": 18000,
    "shadow_map_size": 512,
    "point_lights": [
      {"x_cm": -360, "y_cm": 210, "z_cm": 70, "radius_cm": 730,
       "lumens": 85000, "color_rgb": 16744332}
    ]
  }
}
```

- `key_lux`: integer 0–180000, default 55000; 0 disables the only
  directional light. Its direction and sRGB color use the existing key
  yaw, elevation and color fields. `ambient_lux`: integer 0–120000,
  default 16000; 0 disables optional diffuse irradiance. Its color
  uses `fill_rgb`. This is an authored constant diffuse fill, **not**
  image-based reflections, a reflection probe or baked GI.
- `shadow_map_size`: 0 (default, no map), 256, 512, 1024, or 2048. Optional
  directional shadows limit shadow distance to 42 m. Local lights do
  not cast shadows. Toon actors can cast onto the opted-in stage;
  they keep their own lighting model. Use 0 for a lower budget; a
  larger shadow map is not automatically better. The Studio render
  profile's shadow cap (see [STUDIO_3D_PROFILE.md](STUDIO_3D_PROFILE.md))
  may shorten it further.
- `point_lights`: absent/empty or an array of at most four lights. Each
  requires world `x_cm`, `y_cm`, `z_cm` (integers −40000…40000), radius
  `radius_cm` 25…5000, and `lumens` 1…10000000. Optional `color_rgb` is
  sRGB RRGGBB decimal 0…16777215, default white. Unknown keys and
  invalid values fail at the full field path.
- No new Lua signature or always-on effects. Lights and their resources
  change only at scene load; the PBR shader archive is compiled ahead
  of time. Windows capability: `--build-info` contains `scene-pbr-v1`.
  An older runner rejects the unknown field. The headless parser validates
  the recipe without GPU rendering; other platform renderers, including
  Android, are not validated for this feature.
- Run the original [scene material sample](../templates/scene-pbr/game.json)
  with `--game templates/scene-pbr`, and press Enter to compare Toon and
  PBR from a locked camera. `runner.scene_pbr` checks malformed/conflicting
  fields and a real Toon → PBR → Toon render. The demo assets belong
  to this project and contain no game-specific content.


## Level-only establishing shot

For a level in `presentation.json`, add `"preview_camera":{"eye_cm":[-400,680,780],"target_cm":[-400,145,-420],"fov_degrees":56}`
to frame the arena when Lua requests `preview_arena` without a `preview_fighter`.
Coordinates are three integer centimetres in project world X/Y/Z (each ±40000);
eye and target must differ horizontally. Field of view is vertical, 20–85°,
default 50°. Omitting the object retains the old framing. It does not control
player selection portraits, match tracking, input or collision. On Windows,
`--build-info` includes `level-preview-camera-v1`. See the `templates/scene-pbr`
paired sample and `runner.scene_pbr` (actual GPU and invalid vertical view).

## Authored HDR sky and baked environment reflections

The visible sky and the environment reflected by level materials are separate,
optional assets. For example, interior glass and brass can reflect a broad
painted window probe even with no sky showing. This is a distant environment
probe, not screen-space reflections, mirrors, realtime local objects or GI.
Scene-level diffuse bounce is still the separately authored `fill_rgb` /
`pbr.ambient_lux`, not recovered from the sky picture, unless
`radiance.irradiance` supplies a baked 3-band irradiance SH (below).

```json
"radiance": {
  "sky": "assets/env/afternoon-sky.ktx",
  "reflections": "assets/env/gallery-reflections.ktx",
  "reflection_intensity_lux": 18000,
  "irradiance": "assets/studio-irradiance.json"
},
"mobile": {
  "max_point_lights": 2,
  "max_shadow_map_size": 256,
  "sky_max_face": 128,
  "reflection_max_face": 32
}
```

- `radiance.sky` and `radiance.reflections` are project-relative `assets/*.ktx`
  paths. At least one is required when the object is present. Reflections
  require `environment.pbr`. The optional reflection strength is an integer
  0–120000 lux (default 16000; zero skips reflection upload). It controls the
  environment probe; it does not choose which sky image is displayed.
- Runtime subset: little-endian KTX1 cubemap, six square faces in +X,-X,
  +Y,-Y,+Z,-Z order, each side a power of two 4–256; finite scene-linear
  `GL_R11F_G11F_B10F` texels (4 packed bytes/pixel), at most 2,200,000 bytes
  per image. Sky is one authored level or a complete mip chain; reflections
  require complete, **GGX-prefiltered** roughness levels through 1×1. The parser
  checks header, bounds, type, lengths and finite texels. This is not a
  general-purpose KTX2/ASTC decoder.
- `tools/assets/bake_radiance.py --kind sky|reflections --face 64 --output ...`
  accepts either a 2:1 linear RGB PFM (`--panorama`) or an authored analytic sky
  recipe (`--recipe`). The latter is convenient for licensed original
  environments; it does not generate photographs. A reflection input can be
  a separately captured or authored panorama. See
  [Filament's environment-lighting reference](https://google.github.io/filament/main/filament.html)
  and the [KTX1 layout](https://registry.khronos.org/KTX/specs/1.0/ktxspec.v1.html).
- `radiance.irradiance` (Windows capability `scene-irradiance-sh-v1`): optional
  project-relative `assets/*.json` baked 3-band irradiance SH; requires
  `environment.pbr`. When present it replaces the single-band constant
  diffuse fill, and `pbr.ambient_lux` becomes the mean diffuse illuminance
  scale (the SH is normalized so the mean luminance of `sh[0]` is 1.0).
  Format: `{"bands":3,"scale":1000000,"sh":[[r,g,b] x 9]}` with integer
  fixed-point coefficients (`value = integer / scale`, `scale` 1000…100000000,
  coefficient magnitude ≤ 32, `sh[0]` mean luminance 0.001…16). Row order is
  Filament `IndirectLight` irradiance: L00, L1−1(y), L10(z), L11(x), L2−2(xy),
  L2−1(yz), L20(3z²−1), L21(xz), L22(x²−y²). Bake with
  `python -B tools/assets/bake_irradiance_sh.py --recipe <recipe.json>
  --output <assets/*.json> --samples 65536`. See
  [STUDIO_3D_PROFILE.md](STUDIO_3D_PROFILE.md) for the hero-stage values.
- Mobile caps (Android configured scenes only): `max_point_lights` 0–4,
  default 2; `max_shadow_map_size` 0/256/512, default 256; `sky_max_face`
  16/32/64/128/256, default 128; `reflection_max_face` 0/16/32/64, default
  32, zero disables. Cap a cube by choosing the first existing mip no larger
  than the limit. For a sky without suitable mips, an explicitly configured
  `sky_gradient` is the fallback. Absent `mobile` uses the defaults.
- Android's low-RAM profile also disables reflection, point lights and
  dynamic shadows, keeping direct light, diffuse fill, fog and a sky no
  larger than 64. Normal app launches choose profile by the device's
  low-RAM flag. The internal test option
  `adb shell am start -n <package>/org.waterengine.project.PlayerActivity --es waterengine_scene_quality low`
  selects low explicitly (`balanced` selects balanced after force-stopping
  that test app). `ANDROID_SCENE_ENV` in the app log shows the applied budget.
  Android applies the settings during active battle; it does not inherit the
  Windows camera rigs or their level-only preview screen.
- Windows feature marker: `scene-radiance-ktx-v1`. Existing projects omitting
  these keys retain previous behavior. The independent
  `templates/scene-radiance` sample cycles through no HDR, sky-only, both,
  and reflections-only. `runner.scene_radiance` checks real output pixels,
  separate sky/probe switching, malformed KTX, path escape and invalid caps.
  Android build and ABI checks alone are not physical-device GPU acceptance.

## Tone mapping and view effects (hero imaging stage)

The environment fields below are available on the
Windows desktop Runner when `--build-info` advertises `scene-tonemap-v1` and
`scene-view-effects-v1` (first shipped with `studio-hero-v1`; full profile
table and calibration data in [STUDIO_3D_PROFILE.md](STUDIO_3D_PROFILE.md)).

- `exposure_tenths_ev`: integer tenths of an EV, −120…120 (−12.0…+12.0 EV).
- `tonemap`: `aces` (default), `agx` (look `NONE`), `filmic`, or `pbr_neutral`.
- `effects`: optional complete object; when present its sub-objects replace the
  hero defaults as a set:
  - `ao`: `enabled` (default false in authored effects), `type`
    (`gtao` default, or `sao`), `radius_cm` (5–500, default 35),
    `intensity_percent` (0–200, default 100), `quality`
    (`low`/`medium`/`high`/`ultra`, default `high`), and boolean
    `bent_normals` (default false). Windows OpenGL Runners advertising
    `stable-gtao-opengl-v1` keep GTAO active but resolve a true screen bent
    normal request to the scalar path. This avoids the extra darkening of
    metallic reflections; scalar AO and baked material occlusion still
    contribute. This does not change SAO, the default Studio Hero AO, or explicit
    AO off; it does not change Android. Older Windows builds retain their old
    behavior, so use false when targeting both. Minimal opt-in inside
    `environment.effects`: `{"ao":{"enabled":true,"type":"gtao","bent_normals":false}}`.
    `--desktop-smoke` logs `RUNNER_AO_PATH` with algorithm, enablement,
    requested/effective bent normals and fallback reason. Non-boolean values,
    unknown algorithms and out-of-range numeric inputs are still rejected.
  - `ssr`: `enabled`, `max_distance_cm`.
  - `taa`: `enabled`, `feedback_percent`.
  - `antialiasing`: `project` (default) preserves the project's existing
    AA/MSAA policy; `fxaa` uses FXAA with one sample for this scene, then
    restores the previous policy when the scene unloads. Probe
    `--build-info` for `scene-antialiasing-v1` before declaring this key.
    Windows only; Android validates the JSON but does not change its sampling.
    Unknown values/types and `taa.enabled: true` alongside `fxaa` are rejected.
  - `dof`: `enabled`, `coc_scale_percent`, `max_aperture_mm`. Windows desktop
    also accepts optional physical-lens fields (probe `RUNNER_LENS_DOF` /
    `runner.lens_dof`): `focal_length_mm` (0–300, 0 derives focal length from
    the actual vertical FOV), `fstop_x10` (0–320; 0 keeps the legacy path,
    non-zero is tenths of an f-stop and must be ≥8 = f/0.8),
    `focus_distance_cm` (0–100000; 0 auto-focuses on the current look-at
    target), `focus_bias_cm` (-10000…10000), `ring_count` (0–17 CoC gather
    rings), `max_coc_px` (0–32). Setting `focal_length_mm` without
    `fstop_x10` is rejected. Physical DOF maps focal length / f-stop / focus
    plane onto Filament camera aperture and DOF options, then restores the
    default camera exposure (f/16, 1/125 s, ISO 100) when physical DOF is
    turned off or the scene changes. Projects that omit all new keys keep the
    legacy DOF path unchanged.
  - W8 camera-cue lens fields (`set_camera_cue` options, `runner.camera_lens`):
    optional `focal_length_mm` (1–300, requires `fstop`), `fstop` (0.8–32),
    `focus_distance_m` (0.05–1000) and `shutter_degrees` (1–360), alongside
    `eye`/`target`/`fov_deg`. They mirror `WEShow.sample_camera` output
    (`focal_mm`/`fstop`/`focus_m`/`shutter_deg`): map `focal_mm ->
    focal_length_mm`, `focus_m -> focus_distance_m`. A cue carrying `fstop`
    blends a physical lens from the environment baseline (or auto-focus when
    DOF is off) and activates real-time DOF for the shot even when
    `environment.effects.dof.enabled` is false; `focus_distance_m` moves the
    focus plane; `shutter_degrees` overrides `motion_blur.shutter_degrees`
    while the automatic motion-blur pass is enabled. `absolute` blends to the
    target by cue progress, `offset` adds it; when the cue ends the environment
    DOF options, default exposure (f/16, 1/125 s, ISO 100) and focus distance
    are restored. Omitting all four fields keeps the old cue behavior
    byte-for-byte. Invalid values, `focal_length_mm` without `fstop`, or an
    empty options table return `invalid_camera_cue_options`. Probe logs
    `RUNNER_CAMERA_CUE_LENS` / `RUNNER_CAMERA_CUE_SHUTTER`; regression
    `runner.camera_lens`.
  - `ground_fog` (Windows desktop, probe logs `RUNNER_GROUND_FOG` /
    `runner.director_post`; default off): depth-aware ground-hugging volumetric
    fog rendered in the screen-space volume pass. Fields: `enabled` (default
    `false`), `ground_y_cm` (-100000…100000, default 0), `height_cm` (20–5000,
    default 180 — fog slab top), `density_percent` (1–400, default 55),
    `color_rgb` (24-bit sRGB, default `0xc8d4dc`), `noise_scale_percent`
    (10–400, default 100), `noise_speed_percent` (0–400, default 100, drift is
    driven by the deterministic presentation tick, not wall clock),
    `max_distance_cm` (200–100000, default 6000), `steps` (4–48, default 14,
    capped at 32 in the shader) and `top_fade_percent` (0–100, default 60).
    The ray is clipped against scene depth, enters the slab by ray-slab
    intersection and fades across the slab top; the fog adds light with
    transmittance, so occluded background geometry and shadowed regions are
    dimmed. Unknown fields or out-of-range values reject the presentation.
    Android validates but does not apply this desktop pass.
  - `grade` (Windows desktop, probe logs `RUNNER_STAGE_GRADE`; default off):
    stage-level colour grading applied after volumes and ground fog, before
    lens/film output. Fields: `enabled` (default `false`),
    `temperature_percent` (-100…100, default 0, warm/cool balance),
    `tint_percent` (-100…100, default 0, green/magenta balance),
    `contrast_percent` (0–300, default 100, pivot at 0.18 linear) and
    `saturation_percent` (0–200, default 100) and W2 stylized preset
    `style` (`none` default, `filmic`, `rainy`, `paper`, `animation`;
    applied inside the same linear-HDR grade before saturation; `none`
    leaves the legacy grade untouched), optional 3D colour LUT `lut`
    (project-relative `assets/*.wegclut`; WEGLUT01 binary: 16-byte header
    `"WEGLUT01"` + uint8 size 2–64 + 7 reserved bytes, followed by
    size^3 RGBA8 sRGB-encoded texels in blue-major order, red fastest,
    packed as size^2 × size tiles) and `lut_strength_percent` (0–100,
    default 100; mixes graded result over the un-LUT frame in linear HDR;
    0 leaves the frame untouched; a corrupt/unsupported LUT file logs
    `RUNNER_GRADE_LUT_FALLBACK reason=invalid_lut` and degrades to no LUT).
    Unknown fields, unknown style names or out-of-range values reject the
    presentation. Android validates but does not apply this desktop pass.
  - `motion_blur` (Windows desktop, probe logs `RUNNER_MOTION_BLUR` /
    `runner.motion_bloom`; default off): camera shutter motion blur sampled by
    reprojecting each pixel's reconstructed world position through the previous
    frame's view-projection matrix (previous-frame history is kept inside the
    screen pass and reset when presentation steps are not consecutive). Fields:
    `enabled` (default `false`), `shutter_degrees` (1–360, default 180, fraction
    of the frame interval covered by the open shutter — 180 = half frame),
    `samples` (2–16, default 6) and `max_blur_px` (1–128, default 48, clamps
    extreme velocities). Static cameras produce no blur (pixel delta below
    0.05 px returns the untouched sample); HUD/subtitles rendered into the main
    view are part of the frame and are sampled like scene pixels. Unknown fields
    or out-of-range values reject the presentation. Android validates but does
    not apply this desktop pass.
  - `threshold_bloom` (Windows desktop, probe logs `RUNNER_THRESHOLD_BLOOM`;
    default off): dual-channel soft-knee threshold bloom gathered in the same
    screen pass after stage grade and before film output. `threshold_percent`
    (0–1000, default 100 = 1.0 linear HDR), `knee_percent` (0–200, default 40,
    soft-knee width as a percentage of the threshold), `core_radius_px` (1–64,
    default 8, 12-tap core channel), `halo_radius_px` (2–128, default 28,
    32-tap jittered wide halo channel), `intensity_percent` (0–500, default
    100) and `halo_percent` (0–200, default 45, weight of the halo channel
    relative to the core). Bright extraction is capped at 3.0 linear per tap to
    limit fireflies on tiny specular highlights. Taps read the raw HDR scene
    colour (before fog/grade), so bloom is composited onto the graded frame.
    Unknown fields or out-of-range values reject the presentation. Android
    validates but does not apply this desktop pass.
  - `wind` (Windows desktop, probe logs `RUNNER_WIND` / `runner.wind`; default
    off): deterministic world-space vertex sway for `scene_models`. Batched
    untextured static pools use `scene_instanced.mat`; non-batched gltfio/toon
    scene-model pools (textured, alpha/mask or `material_overrides`) receive the
    same uniforms on their `toon*` material instances. All vertex materials add
    `getWorldOffset()` to Filament's camera-relative `material.worldPosition`
    before computing height weight, spatial phase and gust-front position.
    A gust front travels along the wind direction (derived from time and world
    position, no per-instance state); phase, amplitude and sway/flutter mode
    vary by world cell, and vertices lean downwind inside the front. Playable
    characters are not scene-model pools and stay unaffected (evaluated: skinned
    animation and collision consistency are preferred over bending characters);
    shadow/depth wind sync and dedicated grass/bamboo scene coverage are still
    open. Fields:
    `enabled` (default `false`), `direction_yaw_deg` (0–360, default 45; 0
    blows toward +Z, 90 toward +X), `amplitude_cm` (1–100, default 12, peak
    lateral displacement at full height weight), `height_cm` (50–2000, default
    200, height over which weight ramps quadratically from 0 to 1),
    `ground_y_cm` (-10000…10000, default 0, world height where weight is 0),
    `frequency_percent` (20–400, default 100, time rate; phase is driven by the
    deterministic presentation tick — preview uses `preview_tick_` and freezes
    when `preview_paused`, battle uses `combat_tick_`, never wall clock) and
    `gust_percent` (0–100, default 35, amplitude of slower gust/flutter
    harmonics and of the travelling gust front). The batch culling box is
    padded by `amplitude_cm`. Disabled/default wind writes zero displacement
    and preserves the previous output (the toon materials default the wind
    uniforms to zero for characters and other loaders). Unknown fields or
    out-of-range values reject the presentation.
  - `ambient_particles` (Windows desktop, probe logs `RUNNER_AMBIENT_PARTICLES` /
    `runner.ambient_particles`; default off): deterministic world-space ambient
    particle field rendered through the shared VFX billboard pool in both
    preview and battle (up to 96 sprites, no RNG state). Four strata (falling
    leaves, drifting petals, far motes, surface skimmers) are pure functions of
    tick, index and world position; the preview clock freezes while
    `preview_paused`, battle uses the combat tick. When `effects.wind` is
    enabled particles advect along its direction (amplitude scales drift); when
    `environment.water` is configured, falling particles over the water square
    clamp to the water level and drift slowly, while ground particles fade near
    the floor. The VFX billboard pool is allocated only when a level enables
    this feature. Fields: `enabled` (default `false`), `density_percent`
    (0–100, default 60; 0 emits nothing), `color_rgb` (0–0xffffff, default
    `0xe8c98a`), `fall_speed_percent` (25–300, default 100), `size_percent`
    (25–300, default 100) and `wind_follow_percent` (0–200, default 100).
    Unknown fields or out-of-range values reject the presentation. Still open:
    canopy-shedding emission, plot-scoped enabling, persistent ground piles,
    reflection-layer exclusion proof and frame-cost gate.
  - `vignette`: `enabled`, `mid_point_percent`, `feather_percent`.
  - `dithering`: boolean; `shadows`: `pcf`/`pcss`/`vsm`;
    `penumbra_percent`.
  - `bloom` (Windows desktop, probe `--build-info` for `hdr-post-v1`):
    optional Filament `View::BloomOptions` override with `enabled` (default
    `false`), `strength_percent` (0–500, default 10), `threshold` (boolean,
    default `true`), `levels` (1–11, default 6), `quality`
    (`low`/`medium`/`high`, default `low`), `lens_flare` (default `false`),
    `starburst` (default `true`), `chromatic_aberration_ppm` (0–30000, default
    5000), `ghost_count` (0–16, default 4), `ghost_spacing_percent` (0–200,
    default 60), `ghost_threshold` (1–100, default 10),
    `halo_thickness_percent` (0–100, default 10), `halo_radius_percent`
    (0–100, default 40), `halo_threshold` (1–100, default 10) and `highlight`
    (10–100000, default 1000). Omitting `bloom` keeps the render profile's
    legacy bloom untouched; `enabled:false` explicitly turns it off. Unknown
    fields or out-of-range values reject the presentation. Older builds
    without `hdr-post-v1` reject the unknown `bloom` field; omit it to keep
    profile bloom. Android validates but does not apply this desktop override.
  - `film` (Windows desktop, probe `--build-info` for `film-post-v2`; default
    off): deterministic post pass after the volume/lens composite and before
    the final output. Fields: `enabled` (default `false`), `grain_percent`
    (0–200, default 0, luminance film grain amplitude), `grain_size_percent`
    (25–400, default 100), `dither_percent` (0–100, default 0),
    `halation_percent` (0–100, default 0, warm 8-tap highlight bleed),
    `halation_threshold_percent` (1–100, default 70),
    `highlight_rolloff_percent` (0–100, default 0). Omitted or
    `enabled:false` keeps the legacy path byte-identical; seeded by the
    presentation frame counter, so replays are deterministic. Unknown fields
    or out-of-range values reject the presentation. Not applied on Android.
  - `lens` (Windows desktop, probe `--build-info` for `lens-ray-v1`/`lens-ray-v2`; default
    off): optional local screen-space lens distortion sampled inside a
    normalized radius, driven by a project-relative offline deflection LUT
    `deflection_lut: "assets/<name>.welut"` (required when `enabled:true`;
    header `WELUT001` + 256×1 RGBA8 rows, baked outside runtime by
    `tools/blender/bake_lens_lut.py`, optional `primary` argv to keep only the
    primary image; `R` = normalized displacement 0…1,
    `G` = shadow/occlusion mask, `B` = photon-ring mask). Fields:
    `center_x_permille`/`center_y_permille` (0–1000, default 500),
    `radius_percent` (5–100, default 35), `strength_percent` (0–300,
    default 100), `edge_fade_percent` (0–40, default 12).
    `lens-ray-v2` adds `bend_volume` (bool, default `true`; with `false`,
    the background still samples the warped screen while volume ray/depth
    coordinates stay at the original pixel — layered lens), `thin_ring`
    (bool, default `false`; derives an antialiased thin photon ring from
    LUT blue channel instead of adding the legacy thick ring color),
    `ring_width_px_percent` (50–400, default 100) and
    `ring_gain_percent` (0–300, default 100). Pixels outside the authored
    radius are untouched; with `bend_volume:true` warped coordinates also
    drive the local-volume ray direction. If the LUT cannot be loaded the
    lens is disabled with a log fallback; it is a bounded local screen-space
    LUT approximation, not a per-pixel geodesic volume integrator. Unknown
    fields or out-of-range values reject the presentation.
- `studio-hero-v1` defaults: GTAO (`bent_normals:false`), TAA feedback 0.12,
  PCSS shadows, dithering on; SSR/DOF/vignette off. Projects that omit
  `render_profile`, `tonemap`, `effects` and `radiance.irradiance` keep their
  previous pixels exactly.

To isolate a scene with thin, high-contrast geometry from a project's 4×
MSAA, add this inside its authored `environment`:

```json
"effects": {
  "antialiasing": "fxaa",
  "taa": { "enabled": false }
}
```

As with any explicit `effects` block, set any other desired scene effects in
that block; this example does not inherit the Hero effect defaults. The
override does not change bloom, shadow resolution, the render profile,
the simulation, or the HUD rules.

## Animated stage practicals and timing

For a visible lamp, export a few low-cost, opaque emissive pieces into the map GLB rather than a camera-facing alpha card. Animate the nodes around the fixture origin, and set the name exactly, for example:

    "market": {
      "model": "assets/market.glb",
      "ambient_animation": "LanternLoop",
      "environment": {
        "pbr": {
          "point_lights": [{
            "x_cm": 120, "y_cm": 160, "z_cm": -300,
            "radius_cm": 850, "lumens": 160000,
            "color_rgb": 16751680, "flicker_percent": 15
          }]
        },
        "mobile": {"max_point_lights": 2}
      }
    }

In a real level keep existing required PBR fields and combine this option with its baked reflection/light settings; the example adds only the practical. The GLB clip must be unique, nonempty, 0.05 to 120 seconds on Windows. An unbound clip leaves the stage static and reports it on desktop. Android animates the same named stage clip; the bounded optional 0–30-percent light flicker above is desktop-only (mobile uses the authored base intensity). No shadow-casting local light, gameplay physics, or texture generation is implied. Keep it an accent under a mobile light budget, not a replacement for a baked contact shadow, actual holes or beveled stone.

For a sample-independent counter, optionally put `"frame_rate_overlay": true` in the separate game.json. Measure on the target device after warming it; the game engine cannot extrapolate a 16.7 ms Android frame budget from a desktop data point.


## Optional weather and desktop sky budgets

The Desktop Runner reports `weather-presentation-v1` and
`desktop-sky-512-v1`. For a PBR level already using `distance_fog`, the
optional `environment.weather` property can modulate the fog, fill and
decorative embers. A fixed-clock example (the other environment fields
remain in the same object):

~~~json
"weather": {
  "ember_rgb": 16748857,
  "phases": [
    {"ticks": 720, "fog_end_cm": 11000, "fog_rgb": 5188925, "ambient_percent": 100, "embers": 0},
    {"ticks": 600, "fog_end_cm": 9500, "fog_rgb": 5913169, "ambient_percent": 85, "embers": 4},
    {"ticks": 840, "fog_end_cm": 8500, "fog_rgb": 6374995, "ambient_percent": 72, "embers": 8}
  ],
  "flash": {"phase": 3, "after_ticks": 480, "ticks": 18, "strength_percent": 32}
}
~~~

Two to four phases, each 120–7200 visual ticks at 60 Hz. The fog end is
in centimetres and must exceed the static start. Ambient is 40–140% of
the authored level setting. Ember count is 0–12; colors are integer sRGB.
An optional flash is a bounded light pulse, not bolt geometry; phase is
one-based, start is relative to the phase, pulse length is 12–36 ticks
and strength is 1–50%. It must fit within the phase. Missing `weather`
preserves the static behavior. This system does not alter simulation,
hit feedback or the saved state. Android keeps the static environment.

Rain, wet surfaces and daylight (2026-12-19 extension): optional
`weather.rain_percent` and `weather.wetness_percent` are 0–100 (default 0);
`rain_rgb` is sRGB 24-bit (`#b8c6d4` default), `rain_speed_percent` 40–250,
`rain_streak_length_percent` 40–300, `rain_curtain_percent` 0–100 (default 50).
`environment.minute_of_day` 0–1439 (default -1 = off) drives a presentation-only
daylight sample (night sky mix, light scaling) when `sky_gradient` is present.
`environment.water` is optional `{level_cm,size_cm,color_rgb,opacity_percent,ripple_percent}`
with defaults 0 / 6000 / 0x2d4a5c / 55 / 60; W3 adds optional `center_x_cm/center_z_cm`,
`reflection_percent`, `reflection_scale_percent` (25/50/100), `reflection_interval_frames` (1–4),
`reflection_clip_below_water` (default true, oblique near-plane reflection clip), wave/flow/foam/
absorption fields and is rendered by `FilamentWater` + `water.mat` (see `docs/PUBLIC_API.md`).
It is a visual plane, not a physics/swimming volume. On Windows Desktop the combat `feedback()` path emits
up to 48 rain-streak billboards, 4 rain curtains, one water disc and up to 8
expanding ripples from the weather sample; the preview path does not yet emit
these weather VFX. `surface_roughness` and `surface_reflectance` are core
sample outputs, not yet applied to Filament material uniforms. Validation:
`scene.weather_and_sky`; projection/appearance remains presentation-only and is
not verified on Android.

### Water optics and timed ripples

Use one legacy `environment.water` object or `environment.water_surfaces` (one to three objects of the same shape), never both. All coordinates are centimetres in project world space, and each water can have a different height/color/extent. Omit both keys to disable planar water; SSR and local environment probes remain available independently. The original single-surface defaults are unchanged.

```json
{
  "water_surfaces": [
    { "level_cm": 0, "size_cm": 500, "center_x_cm": -275,
      "refraction_percent": 92, "underwater_percent": 82,
      "ripple_sources": [
        { "x_cm": -346, "z_cm": 30, "start_tick": 8,
          "life_ticks": 120, "speed_cm_sec": 115, "width_cm": 33,
          "strength_percent": 90 }
      ] },
    { "level_cm": 72, "size_cm": 500, "center_x_cm": 275,
      "refraction_percent": 78 }
  ]
}
```

`refraction_percent` and `underwater_percent` are integers 0–100, both off by default. At least one refracting surface requests a shared half-resolution (max 2048 px per dimension) real scene color+depth capture. All water planes are omitted from that auxiliary draw. The shader uses displaced screen coordinates and rejects samples at/before the surface; pixels offscreen or without valid behind-surface depth cannot be recovered. The capture is not a second camera looking through geometry, and ordinary translucency can still be present in its color. A missing capture degrades to legacy water. The underwater pass runs only when the camera is below an opted-in surface inside its XZ extent; the highest such surface takes precedence. It attenuates the ray in that finite horizontal water extent before compositing the untouched UI.

Each surface can have up to eight one-shot `ripple_sources`. Centers must be inside the owning square. `start_tick` 0–216000 (default 0), `life_ticks` 2–3600 (150), `speed_cm_sec` 1–4000 (145), `width_cm` 2–500 (37), `strength_percent` 0–100 (65). X/Z default to the owning center. Rings expand and decay from fixed presentation/combat ticks without physics input or the wall clock. Replay restarts with the scene clock. Multi-surface planar mirrors take one update turn per frame; e.g. an interval of 2 across 3 surfaces refreshes that mirror every 6 frames in steady state. Neither SSR nor local probes requires planar water, and neither can reveal the missing offscreen content of screen-space refraction.

Use the Windows authoring input above to validate water appearance. The dedicated graphics fixtures are not included in this distribution. No Android or physical water simulation claim.


Static `environment.radiance.sky` accepts KTX cubemap faces up to 512 px
on desktop; the reflection budget is unchanged. Add
`"mobile_sky": "assets/sky-mobile.ktx"` beside `sky` for a 128 or 256 px
per-face mobile alternative, keeping the default path as the desktop
input. The alternate is explicitly validated, requires the main sky,
and is ignored on Windows. A skybox is translation-invariant; author a
world mesh instead if a celestial object should have true positional
parallax or be subject to scene-space lighting.

### Rooted grass and crop wind (Windows)

Use an optional `profile` on `levels.<id>.environment.effects.wind`: `"legacy"` (the original wind and shadow behavior, default), `"grass"` (shorter and less coherent blades), or `"crop"` (longer, row-coherent waves). Existing inputs still apply, e.g. `{ "enabled": true, "profile": "crop", "direction_yaw_deg": 83, "amplitude_cm": 45, "height_cm": 160, "ground_y_cm": 0, "frequency_percent": 118, "gust_percent": 58 }`.

Grass and crop use a shared world-position vertex block instead of render-time random offsets. Vertices at/below the authored root height stay still, while the upper blade bends and has bounded downward sag as the crest travels. The same material and current instance transforms are used in the color, PBR directional-shadow and available opt-in FX depth views. The legacy mode does not add batch casters; the new modes explicitly allow active Toon batches to cast if the scene uses a directional light with a nonzero shadow map. `enabled=false` keeps the opted-in rest-pose shadow route. The supplemental depth pass remains optional: no new view is rendered merely because a wind profile was selected. The normal Toon glTF path uses the same vertex helper, while stock PBR meshes or fighter skeletons do not gain wind through this setting. The ground anchor is one authored world-space height, not a terrain or rigid-body simulation.

Use `runner.w4_plant_field` with `tests/fixtures/w4-plant-field`. A static grass GLB is eligible for the existing batching subset when authored with explicit faces; the original bamboo uses the regular Toon material route. For measurable shadows use the existing PBR transform/light and `shadows: "pcf"`; to see soft-depth intersection compare the same cue with and without `effects.<id>.soft_depth_cm`. Verified only on the Windows Runner.

### Canopy petals and bounded scene regions (Windows)

Keep the existing `environment.effects.ambient_particles` block. With no `regions`, behavior is unchanged. With one to four regions, petals detach from authored canopy volumes, drift down under sampled departure wind, stay on the floor for a bounded time, and float on the first opted-in visual water surface encountered (the topmost valid crossing wins). These are deterministic presentation samples: no per-petal object creation, terrain raycast, physics, networking or save state.

```json
"ambient_particles": {
  "enabled": true, "density_percent": 85, "color_rgb": 16749763,
  "quality": "balanced", "reflect_in_water": false,
  "near_density_percent": 100, "middle_density_percent": 82, "far_density_percent": 55,
  "regions": [
    { "id": "orchard", "seed": 555, "center_x_cm": 220, "center_z_cm": -159,
      "width_cm": 470, "depth_cm": 510, "canopy_y_cm": 401, "ground_y_cm": 0,
      "density_percent": 100, "accumulation_ticks": 520 }
  ]
}
```

The renderer visits at most 8 (`low`), 16 (`balanced`, default) or 24 (`high`) candidates per region and 96 total. Densities are stable candidate masks; reducing quality or density removes candidates, not their clocks. Region coordinates and floor/canopy heights are centimeters in world space. X/Z centers and Y heights are −100000..100000; width/depth 100..5000 (defaults 400). Canopy must be 20..3000 cm above the floor. Each unique ID is 1..32 lowercase ASCII letters, digits, underscores or hyphens. Seed is 0..2147483647 (default stable hash of ID). Accumulation lasts 0..3600 ticks (default 480); 0 removes floor persistence but retains independent surface drifting. Dormant candidates occupy no active draw.

Density uses near (<4 m), middle (<9 m) and far bands relative to the camera along the ground, defaults 100/82/55. Regions have independently placed branches and limits. One stratum consists of small camera-responsive distant motes, clamped to the region. Bigger petals originate at canopy heights, not in screen space; air and ground/water particles remain depth-occluded. `reflect_in_water=false` (default for authored regions) keeps these petals in the main view and out of the planar mirror and refraction source captures. Set true explicitly for those auxiliary views; this does not alter the existing reflection behavior of unrelated combat or legacy weather particles. Bloom/SSR behavior is otherwise unchanged; do not treat this as a general guarantee for every post-effect’s screen samples.

See `runner.w5_peach_regions`, `scene.ambient_petal_state`, and `tests/fixtures/w5-peach-grove`. This is a Windows development capability; do not interpret it as tested on Android.

## Desktop world resolution with native-size HUD

`levels.<id>.environment.world_render` is an optional scene-local object.
It does not replace `environment.effects`, alter the project output resolution,
or downscale the Canvas, editor controls, fonts or input hit targets.

```json
"world_render": { "scale_percent": 85, "upscaler": "fsr1" }
```

The Windows Runner capability is `desktop-world-scale-v1`. In fixed mode, use
a required integer `scale_percent` of `50..100`. Below 100, it is a fixed proportional **width and
height** scale of the 3D View. `upscaler` defaults to `"fsr1"` and can be
`"bilinear"`. FSR1 uses Filament's spatial reconstruction, not frame generation,
temporal super resolution or an automatic GPU budget controller. It prefers
TAA or MSAA without noise; an active FXAA scene preserves FXAA and uses bilinear
instead of stacking it with FSR1. Active FSR1 disables temporal dithering on the
world View to avoid sharpening noise. At 100 or on omission, the original
native path is kept with the original scene dithering policy. Changes clear only
the world's temporal history; the next native scene cannot inherit the scale.

See `RUNNER_WORLD_SCALE` for requested percent, effective backend X/Y scale
in basis points, chosen reconstruction, output size and native UI. It is emitted
when a scale is active or restored. Device alignment may round the final scale.
Capture images remain native output size. `--frame-timing` additionally prints
`RUNNER_GPU_FRAME_TIMING` when valid Filament GPU duration samples exist;
`sync_us` and `interval_us` remain separate CPU-side diagnostics.

Windows desktop-only rendering behavior; Android source accepts the scene
object for asset portability but does not apply it. Old Runners without this
capability must not be used for a project declaring this field. This is a
viewport performance/quality trade, not a new material, asset or Lua API.
See [rendering upgrade notes](RENDERING_ENGINE_UPGRADE.md).

### Optional Windows GPU budget

```json
"world_render": {
  "upscaler": "bilinear",
  "adaptive": { "min_scale_percent": 75, "gpu_budget_us": 14000 }
}
```

The `desktop-world-gpu-budget-v1` build capability adds `adaptive` as an
alternative to `scale_percent`, not an additional field in the fixed mode.
`min_scale_percent` (required, integer 50–99) is the lowest acceptable world
width/height percentage. `max_scale_percent` (integer 51–100, default 100)
must exceed the minimum. `gpu_budget_us` (required, integer 5,000–50,000
microseconds) is an input to the GPU controller, not a frame-rate limit or
guarantee. For a 60 Hz project, 14,000 µs is a starting test budget, not proof
of 60 FPS. Use a fixed value or omit the object for repeatable render capture.

Per scene (and when the drawable window dimensions change), start at the
maximum. The controller ignores unsupported, pending, duplicate and prior
scene/scale readings, uses a short GPU percentile window to reduce 3D
resolution, and restores it more slowly after sustained GPU headroom. It
does not react to slow CPU work alone or change simulation, camera, shadows,
materials, window size, Canvas or input. If no usable GPU timings arrive,
the starting scale is preserved; a timing gap after an adjustment holds
the current scale until usable timings resume (or a scene/resize reset).
Effects with a predominantly fixed cost and CPU-bound scenes may not benefit;
the lower bound can be reached without meeting the budget.

With SSR enabled, this already-opted-in Windows GPU budget first reduces
the *world-space ray reach* before reducing world resolution. Full keeps
the authored maximum and a 2-texel stride. The next two tiers keep
60% / 30% of that distance, with 3 / 4 texel steps respectively. A
near-distance guard keeps up to 125 / 80 cm without ever exceeding the
authored maximum. The source View, IBL radiance and planar water reflection
settings are unchanged; short or missed hits fall back to existing IBL.
Very small or distant screen-space details can disappear earlier. This is
not independent half-resolution SSR, a camera-distance fade, a new per-material
switch, or an API field. Fixed mode, disabled SSR and unsupported/no usable
GPU samples keep the preceding optics and world-scale behavior.

A real ray-tier change resets the affected View's temporal history; sustained
headroom restores world resolution first, then full ray reach. Scene or
drawable-size changes restart at full rays. `RUNNER_SSR_TIER` reports the
effective requested distance, stride, tier and unchanged world scale during
that transition. Keep adaptive disabled and use fixed 100% for repeatable
final pixels or shots that depend on thin/distant reflections. The existing
author controls `environment.effects.ssr` and `world_render.adaptive` keep
their names, units, validation ranges and input schema. Android was not
validated and does not receive this desktop policy.

At any scaled step FSR1/FXAA fallback remains as in fixed mode. World
temporal history is cleared on a real render-scale/filter change.
`RUNNER_WORLD_ADAPTIVE` logs reset / raise / lower; `RUNNER_WORLD_SCALE`
reports the backend's realized scale and native-size UI. With
`--frame-timing`, `RUNNER_GPU_FRAME_TIMING` reports valid GPU P95 and P99
(in ns converted to integer µs, after warm-up) or gives
`source=unavailable`. This is GPU duration for the whole submitted frame,
not a per-pass breakdown, CPU/present timing or a phone performance claim.
On the Windows OpenGL backend the GPU query spans the swap-chain commit;
presentation scheduling can influence the observed duration. Adaptive replay
renders preceding steps to acquire the controller history; its captures can
take longer and may pick different scales on different machines.

Android recognizes the shared JSON shape but has no runtime controller
or scaling for this field; use the Windows capability test for a consumer
that needs this behavior. Older Windows Runners reject configurations with
this unrecognized branch; update the Runner or remove the new object.

## Windows baked reflection regions

The Windows capability token is `desktop-reflection-probes-v1`. In
`presentation.json`, add an optional `reflection_probes` array inside a level's
`environment`, which must already define `pbr`. Existing `radiance.sky`,
`radiance.reflections`, and optional SH irradiance keep their old meanings.

```json
"reflection_probes": [
  {
    "id": "warm_room",
    "min_cm": [-550, 50, 100],
    "max_cm": [550, 420, 620],
    "reflections": "assets/reflect/warm-room.ktx",
    "intensity_lux": 12500,
    "exit_margin_cm": 40
  }
]
```

- Provide one to four regions. Every region needs a unique identifier,
  1–32 lowercase ASCII letters, digits, underscores, or hyphens. `global`
  is reserved. `min_cm` and `max_cm` are world XYZ (Y is up) integer
  centimetres in ±1,000,000, with max strictly greater on all three axes.
  The optional `intensity_lux` is 1–120000 (default 16000); set it together
  with the authored HDR light level. The optional `exit_margin_cm` permits
  0–300 cm (default 40).
- The **actual camera position** enters a region on its unexpanded box. It
  stays with the selected region until it leaves its expanded exit bounds
  or enters an earlier, higher-priority valid region. Aiming or orbiting
  within the same room is not a reason to switch. Put inner/priority rooms
  before broader regions or place boundaries in doorways/occluded passages.
  A crossing between very different maps can still visibly pop: this is
  hysteresis, not a cross-fade. Third-person cameras outside the room need
  a volume that includes the camera orbit.
- Each path must be project-relative `assets/*.ktx`; traversal, wrong
  fields, or invalid bounds fail validation. An absent, unreadable or
  invalid cubemap cannot hijack the region: skip it, use another matching
  valid region or the original level-global reflection. Logs record
  `RUNNER_REFLECTION_PROBE_FALLBACK` on a degraded asset and
  `RUNNER_REFLECTION_PROBE_ACTIVE` on an actual switchover. KTX structure is
  checked by the desktop texture uploader, not by a headless-only run.
- Use `tools/assets/bake_radiance.py --panorama <linear-2x1-RGB.pfm> --output
  assets/reflect/warm-room.ktx --kind reflections --face 128
  --samples 32 --lod-convention filament --orientation world` on an
  equirectangular scene-linear RGB PFM captured near the room centre
  (Y-up, longitude centre is world +Z). Align a distinct panel or window
  once against the camera in-engine. `--orientation world` is opt-in for new
  local reflections; the prior bake output and existing sky/global asset
  orientation do not change. KTX1 must contain six finite R11F_G11F_B10F
  faces, a complete prefiltered mip chain, and power-of-two face size 4–256;
  64–128 is a sensible starting budget.
- A level preloads its valid explicitly listed cubemaps once. Their nominal
  texture storage is logged (`local_texel_bytes`), excluding GPU driver
  bookkeeping, the global cubemap and temporary upload buffers. Four
  256-face maps cost at most about 8 MiB nominal texels; session and VRAM
  budgets must account for the actual project. Textures are released on
  level change or exit.
- Filament uses one scene-wide IBL at a time. A chosen cubemap supplies
  **static environment reflection even when the source is off-screen**.
  SSR is a separate on-screen contribution when compatible materials and
  effects enable it. The sky, direct lights and authored diffuse SH/fill are
  retained (intensity compensation uses the existing single IBL multiplier).
  This does not make indirect diffuse and specular entirely independent;
  nonmetals can still show the probe on shiny parts. Without the optional settings below there is no parallax
  correction, reflection shape projection, per-object lookup, probe
  blending, live recapture of actors or real-time ray tracing. The feature
  is Windows-only; mobile must keep its established fallback. No Lua changes.

### Continuous doorways and authored box receivers (Windows)

Windows Runners advertise `desktop-probe-blend-v1` and
`desktop-box-probe-coat-v1` in `--build-info`. Both additions are opt-in.

- Optional `environment.reflection_probe_blend_cm` is an integer 0–400
  (default 0, the legacy priority/hysteresis switch). A nonzero setting
  requires `reflection_probes`. Transitions use actual camera world position
  and a band that extends that many centimetres on both sides of each influence
  AABB. Shared adjacent rooms blend throughout the crossing; earlier saturated
  interiors keep priority. There is no clock-based transition or automatic
  switch to a second scene. GPU outputs are genuine linear HDR blends of each
  authored mip, with one scene-wide IBL. Glossy materials and baked diffuse SH
  retain their existing roles; this is not realtime capture or SSR.
- For mixing use matching square KTX1 reflection cubemaps, with the same
  complete prefiltered mip chain and size at most 128 pixels per face. A missing
  local is skipped; truly incompatible resolved cubes keep the named legacy
  behavior and log `RUNNER_REFLECTION_MIX_FALLBACK`. Without a global cubemap
  the global part contributes no extra cubemap; the authored diffuse SH/fill
  and direct lights still apply. Loaded original assets keep their established
  caps; the opt-in mix uses up to one extra prefiltered cubemap and dirty-only
  uploads for quantized 1/1024 spatial weights. `--desktop-flow-replay`
  reports actual weights, uploads and nominal cube bytes.
- To add a box receiver, define a probe's optional `capture_box` with integer
  world XYZ centimetre `min_cm`, `max_cm` and `capture_cm`. The baked capture
  position must be strictly inside its projection box. This box is separate
  from the camera influence `min_cm`/`max_cm`. Name a simple, one-sided,
  untextured opaque PBR **level** material `WE_BOX_PROBE_...` before exporting.
  The receiver projects the actual fragment reflection ray to the room box and
  looks from the baked origin towards the hit. Outside the projection box, it
  samples the ordinary vector. Camera weights crossfade each authored probe's
  sample. Use `WE_RAW_PROBE_...` for the identical coating with parallax
  correction disabled, useful for an artist's A/B. This coating composites
  a baked reflection over ordinary lighting; it is not a replacement BRDF
  for all glTF materials. Unmarked materials only receive the shared scene IBL;
  textured/transparent materials, actors, other scene models, Android, dynamic
  reflections and lightmap/second-UV authoring are out of this capability.
- Example: set `"reflection_probe_blend_cm": 80` beside the probe array.
  Inside one probe put `"capture_box":{"min_cm":[-450,0,-600],"max_cm":[450,440,840],"capture_cm":[0,165,110]}`,
  use the same `capture_cm` for the cubemap bake, and give the reflective
  level material a `WE_BOX_PROBE_` prefix. Wrong coordinates, degenerate
  bounds, range/type errors and blend width without probes are rejected.

## Windows instanced cinematic debris

Use the Windows Runner that advertises `gpu-debris-instances-v1` in `--build-info`. One optional `levels.*.environment.effects.gpu_debris` object per level; it does not modify the older ambient particle field. Omit the entire object in projects which target old Runners. Android does not claim this capability.

| Field | Default | Accepted value |
|---|---:|---|
| `enabled` | false | Boolean; opt-in |
| `count` | 1024 | 1–8192 total shards; start smaller for a large close-up |
| `seed` | 1 | 0–2147483647, integer |
| `start_tick` | 0 | 0–2147483647; confirmed match/preview presentation clock where provided, otherwise level visual time |
| `spread_ticks`, `lifetime_ticks` | 12, 240 | 0–600 and 1–3600, respectively, at 60 Hz; highest index is born before the stated spread ends if spread is nonzero |
| `spread_cm`, `speed_cm_s`, `size_cm` | 220, 650, 4 | 1–1600 cm; 10–1800 cm/s; 1–30 cm |
| `origin_x_cm`, `origin_y_cm`, `origin_z_cm`, `floor_cm` | 0 | ±100000 cm; floor at or below the origin |
| `gravity_cm_s2` | 980 | 1–4000 cm/s² |
| `light_rgb`, `dark_rgb` | 13934963, 5850428 | Integers 0–16777215 encoding sRGB colors (`#d4a173` and `#59453c`) |

The engine prepares the seed data once and submits one manually instanced faceted model. Trajectories, tumble and contact with the authored horizontal ground plane are analytic in the vertex shader (not per-particle CPU rigid bodies or scene collision). An empty interval submits no debris; disabling or omitting the object has no debris seed generation, allocations, shader draws or GPU frame pass. Unsupported graphics texture format skips the effect with a diagnostic. Main scene camera only; no shadow casting, planar water reflection, independent particle lighting or gameplay hitbox. No Lua VM dependency in the deterministic core. Keep the total effect budget measured in a representative view.

## Windows object shutter in author previews

Use the Windows Runner advertising `object-shutter-v1`. In a level's `environment.effects.motion_blur` object, set `objects: true`. Omission or `false` keeps the old render route; if older Runners must open the project, omit the optional field. This switch is separate from the original `enabled` (camera-vector motion blur). Example:

~~~json
{"motion_blur":{"enabled":false,"objects":true,"shutter_degrees":180}}
~~~

- `shutter_degrees` sets the interval from now to the earlier sample (1–360 degrees of one 60 Hz authoring tick); the active authored shot or camera cue can override it. The object exposure takes two equally weighted endpoint samples in linear scene color; it is not a continuous per-pixel motion-vector reconstruction. Fast actions can show two silhouettes at a long shutter. Shorten the angle when that matters.
- Uses the current camera for both samples. Joint/node deformation comes from the selected, currently playing GLB clip, sampled just before the current pose; the earlier GPU shards use their analytic earlier flight time. The runtime restores the current pose, attachments and particle clock before the real frame. Author HUD and text remain outside this world exposure. Does not resimulate a match, accumulate a past camera frame, blend across a hard loop, or double-advance procedural springs.
- Initially limited to previews / author cinematics, up to 16 currently sampled animation targets per preview. Static cue root changes and procedural spring rigs are not temporally interpolated. Manual shard emission boundaries are not extrapolated. This does not change ordinary running combat, deterministic simulation, animated shadows in a main match, physically-based depth of field or a saved build-time animation.
- The earlier sample uses one additional HDR color allocation when there is eligible motion and temporarily renders one more offscreen world view. It reuses the compositing depth. At 1080p, one RGBA16F target is approximately 15.8 MiB excluding driver overhead; if the original project used no HDR composer the color+depth pair is also required in this preview. Omitting/false creates no extra draw, exposure target or animation sample. Existing raw-HDR composer behavior applies while enabled, including use of the current sample's depth for effects; test TAA/SSR, reflections and more expensive combined post passes in your intended scene. This path is not claimed on Android.
- In profiling, `RUNNER_GPU_FRAME_TIMING` describes the normal Filament frame, not the standalone early capture. Use warmed total submission intervals (including the standalone capture) and the frame CSV as the cross-mode budget check; don't sum independently reported percentiles or equate main-frame GPU time to the total.

## Windows local light shadows

Use a Windows Runner that advertises `local-light-shadows-v1` in `--build-info`. The schema is optional inside a level's `environment.pbr`. Old runners require their removal. The legacy `point_lights` list still has at most four non-shadowed point lights and retains its units/ordering; no Android DTO or existing asset changes.

- `max_local_lights` (0–16, default 4) counts the legacy and additional scene lights together. First admit legacy lights in order, then `local_lights` in order. Excess lights are not created. The sun, IBL, and separately owned VFX light pool do not consume the scene local count.
- `max_local_shadow_faces` (0–8, default 7) counts only dynamic shadows from the new list. A casting point takes six faces, a casting spot one. An admitted light over this budget still illuminates without shadow; healthy spots after an oversized point can still claim any remaining faces. The reported assignment counts describe admission, not the camera's actually visible shadow-map draws.
- `key_shadow_far_cm` (100–20000, default 4200) changes the directional shadow distance only. The optional sun shadow map remains controlled by the existing `shadow_map_size`. For point/spot range use each light's `radius_cm` instead. No forced camera or sun cascade changes.
- `local_lights` accepts up to 16 objects, each with `type: "point"` or `"spot"`; integer `x_cm/y_cm/z_cm` (−40000..40000), `radius_cm` (25..5000), and `lumens` (1..10000000). `color_rgb` is packed sRGB, default white; `flicker_percent` (0..30, default 0) uses the existing deterministic visual flicker. `shadow_map_size` is 0/unshadowed by default, or 256/512; this is the requested per-face texture size, not a GPU memory estimate. Fit light radius and shadow size to the shot.
- Spots travel toward +Z at yaw 0; positive yaw rotates toward +X, negative pitch points down. `yaw_degrees` −360..360 (default 0), `pitch_degrees` −90..90 (default −45), `outer_degrees` 2..80 (default 35), and `inner_degrees` 0..79 and strictly less than outer (default min(20, outer−1)). Angles are half-angles. Spot-only keys in a point entry are rejected.
- Native Filament shadows on opted-in PBR stage geometry; Toon/unlit surfaces do not acquire new lighting. These additions are desktop-only; the mobile adapter continues to use the existing independent legacy limits. When no light requests a map, the new branch does not allocate a local shadow face.

~~~json
{
  "pbr": {
    "max_local_lights": 4,
    "max_local_shadow_faces": 7,
    "key_shadow_far_cm": 4200,
    "local_lights": [
      {"type":"point","x_cm":-180,"y_cm":300,"z_cm":140,"radius_cm":650,"lumens":12000,"shadow_map_size":256},
      {"type":"spot","x_cm":180,"y_cm":340,"z_cm":190,"radius_cm":750,"lumens":10000,"yaw_degrees":-137,"pitch_degrees":-48,"inner_degrees":19,"outer_degrees":37,"shadow_map_size":256}
    ]
  }
}
~~~

For optional HDR panoramas driven by the day clock, dynamic PBR ambient light, and stable directional PCF cascades, see [celestial lighting](AUTHORING_CELESTIAL_LIGHTING.md).

## Optional paired-image plates and word-level cinema captions

- [Paired-image layers, masks and procedural FX2D](AUTHORING_FLAT_PLATES.md) add
  an opt-in flat mode to the existing Windows plate_show.
- [Word-level captions and aligned WAV](AUTHORING_KARAOKE_CAPTIONS.md) reuse the
  existing Canvas, story audio and the native film exporter for portrait projects.

For look development see [the offline style catalog](AUTHORING_STYLE_LIBRARY.md) and [the procedural material author mode](AUTHORING_PROCEDURAL_MATERIALS.md). The new procedural templates are 2D fields, not a fluid or atmosphere solver.

[Painted alpha card worlds](AUTHORING_CARD_WORLDS.md) add a separate sorted Windows author batch and long-range camera option; non-opted scenes retain the old camera behavior.
