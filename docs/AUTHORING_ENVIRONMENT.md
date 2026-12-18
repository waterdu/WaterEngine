# Presentation environment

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
  - `ao`: `enabled`, `type` (`gtao`/`sao`), `radius_cm` (1–2000, default 35),
    `intensity_percent` (0–400, default 100), `quality`
    (`low`/`medium`/`high`/`ultra`, default `high`), `bent_normals`
    (boolean, default `false` — GTAO bent normals corrupt metallic spheres on
    the OpenGL backend, leave off unless re-captured).
  - `ssr`: `enabled`, `max_distance_cm`.
  - `taa`: `enabled`, `feedback_percent`.
  - `antialiasing`: `project` (default) preserves the project's existing
    AA/MSAA policy; `fxaa` uses FXAA with one sample for this scene, then
    restores the previous policy when the scene unloads. Probe
    `--build-info` for `scene-antialiasing-v1` before declaring this key.
    Windows only; Android validates the JSON but does not change its sampling.
    Unknown values/types and `taa.enabled: true` alongside `fxaa` are rejected.
  - `dof`: `enabled`, `coc_scale_percent`, `max_aperture_mm`.
  - `vignette`: `enabled`, `mid_point_percent`, `feather_percent`.
  - `dithering`: boolean; `shadows`: `pcf`/`pcss`/`vsm`;
    `penumbra_percent`.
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

Static `environment.radiance.sky` accepts KTX cubemap faces up to 512 px
on desktop; the reflection budget is unchanged. Add
`"mobile_sky": "assets/sky-mobile.ktx"` beside `sky` for a 128 or 256 px
per-face mobile alternative, keeping the default path as the desktop
input. The alternate is explicitly validated, requires the main sky,
and is ignored on Windows. A skybox is translation-invariant; author a
world mesh instead if a celestial object should have true positional
parallax or be subject to scene-space lighting.
