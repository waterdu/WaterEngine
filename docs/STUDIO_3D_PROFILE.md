# WaterEngine 3D Studio: opt-in project defaults

The profile is project policy, not a Lua signature or a save setting. Old projects continue the original Runner path when the field is omitted. Explicit `"legacy"` is equivalent to omission. Before shipping against an existing preset, check the installed `waterengine_runner.exe --build-info` for `studio-render-profile-v1`; older Runners may ignore the optional key instead of rejecting it. The author launcher refuses that silent fallback.

```json
"render_profile": "studio-balanced-v1"
```

Use this top-level key in `game.json`, along with a valid `presentation` containing at least one authored level. Unknown name/invalid type/missing presentation fail clearly at `game.json.render_profile`; no implicit profile selects a new appearance. Lua, simulation ticks, hit data, audio, HUD rules and project saves are unchanged.

| Profile | Windows Runner requests | Windows shadow cap |
|---|---|---|
| `studio-mobile-v1` | native world resolution, FXAA, no extra multisamples, Bloom off | 256 |
| `studio-balanced-v1` | native world resolution, 4× MSAA request, FXAA off, Bloom off | 512 |
| `studio-cinematic-v1` | native world resolution, 4× MSAA request, restrained threshold Bloom 0.13 | 1024 |
| `studio-hero-v1` | native world resolution, 4× MSAA request, FXAA off, restrained Bloom 0.13, GTAO ambient occlusion (bent normals off), TAA (feedback 0.12), PCSS shadows, dithering | 2048 |
| `legacy` / omitted | leave the existing View policy alone | existing authored settings |

The MSAA count is requested; hardware/backend can choose a lower effective count. Shader capability flags and the profile log are not visual proof. The non-hero Studio profiles do not add TAA, adaptive exposure, dynamic resolution or GPU timer queries in this version. UI geometry and input are unchanged; there is no automatic downsampling of HUD. Scene exposure uses the existing explicit EV/tonemapping path; `tonemap` and `environment.effects` select the target tone mapper and view effects described below. `studio-hero-v1` is the template default since the hero imaging stage; the older profiles are kept so existing projects and comparisons can still reproduce their original look.

### Hero imaging stage: `studio-hero-v1`

`studio-hero-v1` raises the default imaging quality of a new Studio project and exposes the Filament view effects and environment controls needed for physical calibration. Its defaults when `environment.effects` is omitted: GTAO ambient occlusion (type `gtao`, radius 35 cm, intensity 100%, quality `high`, `bent_normals: false`), screen-space reflections on (max distance 500 cm), TAA on (feedback 0.12), PCSS shadows (penumbra 100%), dithering on, DOF/vignette off. The shadow map cap is 2048. A level with no authored environment still inherits the neutral light with that cap (`shadow_map=2048`).

`levels[id].environment` additions (available with the capability tokens `scene-tonemap-v1`, `scene-view-effects-v1`, `scene-irradiance-sh-v1`):

| Field | Contract |
|---|---|
| `exposure_tenths_ev` | integer in tenths of an EV, −120…120 (−12.0…+12.0 EV; previously −30…30). |
| `tonemap` | `aces` (default), `agx`, `filmic`, `pbr_neutral`. AgX uses look `NONE` and appears flatter/greyer at the same EV; the template keeps ACES. |
| `effects` | Optional complete object; if present, all its sub-objects replace the hero defaults as a set. `antialiasing: "fxaa"` is a scene-local Windows override (see [the authoring contract](AUTHORING_ENVIRONMENT.md#tone-mapping-and-view-effects-hero-imaging-stage)); omitted or `"project"` inherits the profile AA policy. Sub-objects: `ao` (`enabled`, `type`: `gtao`/`sao`, `radius_cm` 1–2000 default 35, `intensity_percent` 0–400 default 100, `quality`: `low`/`medium`/`high`/`ultra` default `high`, `bent_normals` default `false`); `ssr` (`enabled`, `max_distance_cm`); `taa` (`enabled`, `feedback_percent`); `dof` (`enabled`, `coc_scale_percent`, `max_aperture_mm`); `vignette` (`enabled`, `mid_point_percent`, `feather_percent`); `dithering`; `shadows`: `pcf`/`pcss`/`vsm`; `penumbra_percent`. |
| `pbr.shadow_map_size` | `0`, `256`, `512`, `1024` or `2048` (previously up to 1024). |
| `radiance.irradiance` | Project-relative `assets/*.json` baked 3-band irradiance spherical harmonics. Requires `environment.pbr`. When present, it replaces the legacy single-band `fill_rgb × ambient_lux` diffuse fill with a directional 3-band SH; `pbr.ambient_lux` then acts as the mean diffuse illuminance scale (the SH is normalized so the mean luminance of `sh[0]` is 1.0). The template therefore uses `ambient_lux: 7000` instead of the old `19000`, which is the energy-equivalent setting for the supplied recipe. |

`radiance.irradiance` JSON format (integer-only because the Runner's strict JSON parser rejects floats): `{"bands": 3, "scale": 1000000, "sh": [[r,g,b] × 9]}` where each coefficient is a fixed-point integer equal to `value × scale` (`scale` integer 1000…100000000; coefficients within ±32; `sh[0]` mean luminance must be within 0.001…16). The nine RGB rows use Filament's `IndirectLight` irradiance convention (Lambertian 1/π and SH reconstruction factors folded in), in order `L00, L1-1(y), L10(z), L11(x), L2-2(xy), L2-1(yz), L20(3z²−1), L21(xz), L22(x²−y²)`. Regenerate the template asset with:

```powershell
python -B tools/assets/bake_irradiance_sh.py --recipe templates/studio-3d/offline/reflections.json --output templates/studio-3d/assets/studio-irradiance.json --samples 65536
```

Unknown fields, non-JSON or wrong-extension paths, wrong band count, out-of-range coefficients and malformed SH are rejected with field-level diagnostics; `tests/studio_render_profile.cmake` covers these negatives.

### Stage-3 hero upgrades: SSR, 128² probe, frame timing

- The template reflection probe is now **128²-face / 256 samples / 8 mips**: 524,376 bytes, baked with `--lod-convention filament`. Against a 256²-face reference on the same hero zero-key fixture, full-frame / inspect-crop RMSE dropped from **1.037 / 1.547** (64²) to **0.456 / 0.622** (128²); Android's source policy still caps reflection faces at 32. Evidence: `build/Studio3D/engine-compare/hero-lab/stage3-probe/probe_results.json`.
- `studio-hero-v1` now also requests **screen-space reflections** (max distance 500 cm) by default. On the calibration camera the polished metal sphere reflects neighbouring spheres and the wall instead of reading as flat grey, and the brass plate reflects the teal ceramic. This is a Windows desktop profile default; legacy/balanced/mobile/cinematic profiles keep SSR off. An explicit `environment.effects.ssr` still overrides it.
- Frame timing (`--frame-timing`, same Studio tape, 660 frames, 540 post-warm-up samples, 1280×720, Windows/OpenGL/RTX 3060 Laptop) — SSR costs real time on this fixture: legacy P50/P95/P99 = 6.07/6.34/6.91 ms, balanced 6.06/6.30/6.69 ms, **hero with SSR 9.38/11.78/12.20 ms** (prior hero without SSR measured 6.07/6.23/6.50 ms). That is about 85 fps at 720p on this laptop, not a mobile or game-level claim. Evidence: `build/Studio3D/engine-compare/hero-lab/stage3-timing/timing_results.json`.

**GTAO `bent_normals` and the OpenGL backend.** On the Windows OpenGL backend, Filament 1.81.2 GTAO with `bent_normals: true` visibly corrupts metallic spheres on this fixture (dark rings and smeared highlights; frame mean dropped from 165.2 to 134.6 in the hero lab). The hero default therefore keeps `bent_normals: false`, and `ao: sao` is a working fallback (no bent-normal artifacts observed). `ao.type` accepts both; do not turn `bent_normals` on without re-capturing the fixture.

**Stage-0 exposure finding.** The original WaterEngine-vs-Godot/EEVEE/Cycles gap was mostly a ~2 EV exposure convention difference on the neutral-sphere comparison: at fixed geometry the sphere-centre P50 was 75.4 at 0 EV, 162.6 at +1.8 EV (Cycles reference 158.7) and 181.7 at +2.2 EV (Godot 188.9); single-band constant SH also over-brightened Lambertian diffuse by 16–24%, fixed by the SH asset above. With the hero profile, `exposure_tenths_ev: 8`, ACES, `ambient_lux: 7000` and the SH asset, the template's fixed-camera frame rose from the old mean 94.4 / P50 93.3 to mean 107.9 / P50 117.6 with clean AO/TAA/PCSS and a visible directional wall gradient. Full diagnosis and calibration sheet: `build/Studio3D/engine-compare/STAGE0-DIAGNOSIS.md`.

Explicit `levels[id].environment` always owns shading intent: its chosen PBR/Toon provider, exposure, ambient colors, optional sky/IBL and lights remain, except that a lower selected shadow cap may shorten the graphics budget. A level with neither an environment nor legacy Toon overrides gets a neutral display background, a warm neutral key light, cool-neutral diffuse fill and a profile-capped directional shadow. A custom level can supply local diffuse fill and a separate prefiltered KTX reflection map; the Studio template does. The engine never searches the disk for an ambient HDRI for an arbitrary GLB.

On Android, the opt-in profile only applies a conservative **source-level resource policy** to an already supported visible authored native-match scene: max one local light, max 256 shadow map, max sky face 128 and reflection face 32, or the lower per-scene limits the author declared. The existing lower-memory/device fallback can reduce this further. The Android Renderer does not adopt desktop AA, Bloom or preview modes. The pure-Lua Studio showroom is Windows-first; no Android visual/device/thermal parity is asserted.

## Start a 3D project

In a checkout with the Studio-capable Windows build:

```powershell
.\New3DStudio.cmd -Destination D:\MyStudio
.\New3DStudio.cmd -Destination D:\AnotherStudio -Play
.\New3DStudio.cmd -Verify
```

Double-click `New3DStudio.cmd` or call it with no arguments to open the supplied calibration scene, without generating a second project. `-Destination` creates a fresh project in an existing parent, never overwrites an existing project, and copies its runtime assets/code plus the isolated authoring preview manifest, adapter and `Preview UI.lnk`. The generated preview opens one real Studio screen, with four fixture states. Subsequent screens still need to be registered. To use the launcher immediately, supply or build a Runner that advertises `author-ui-preview-v1` and `author-ui-adapter-v1`. With no `-RunnerPath`, the command looks at `WATERENGINE_STUDIO_RUNNER` then the checkout's `build/Studio3D/candidate/waterengine_runner.exe`. Specify the full Runtime EXE path for other builds. `-Verify` checks headless and then actual hidden Windows frames. The standalone Windows build can use standard CMake options `-DWATERENGINE_DESKTOP=ON -DWATERENGINE_SCRIPT=ON -DBUILD_TESTING=ON` and target `waterengine_runner`; no game-specific native module is required.

Open `templates/studio-3d/README.md` for the calibration lens, native-size crop and how to swap the included ceramic/copper runtime asset. Export GLB in metres; base-colour and emissive textures use sRGB; normal/roughness/metalness/occlusion are linear. Retain named scopes and distinguish mask from blend; do not assign new colour space semantics to a texture just to compensate for poor lighting.

## Author/host regression

`ctest --test-dir build/Studio3D/candidate -R "runner.studio_render_profile|runner.scene_pbr|runner.scene_radiance|runner.desktop" --output-on-failure` uses registered positive and negative tests. Profile comparison should capture the same authored assets and tape with **only the profile varied**; record display size, shadow cap, actual submitted image and backend. Run `--frame-timing` on the same motion separately so readback does not distort the interval, and keep its explicit sync wait distinct from GPU hardware timings. For Android author integration, do not advertise any true display-time policy until tested on that host/device.


## Original default-profile calibration evidence

Windows / OpenGL / RTX 3060 Laptop, native 1280×720. The same four source assets, same camera tape and same Runner were used for each policy. Explicit legacy and an omitted key gave identical pixels on the fixed camera. The real template was then cloned through the launcher and 33 steps of pointer replay proved the labelled asset-swap button went from ceramic to copper (SceneModel id 1, model 1 then 2).

On three no-readback motion runs per policy, after 120 warm-up frames there were 540 samples per run. P95 submission intervals: legacy 6.28–6.40 ms, balanced 6.28–6.42 ms, mobile-reference on Windows 6.25–6.44 ms, cinematic 6.22–6.28 ms. This small scene did not show a repeatable balanced cost difference; this is not a display FPS or GPU timestamp test and does not predict a game level or a mobile GPU.

At the fixed camera, compared with the same Legacy renderer at 2560×1440 area-downsampled to 1280×720, sRGB edge-crop RMSE fell from 7.06 to 2.93 on left rods, 4.94 to 3.49 on right rods, 3.22 to 1.96 on the step edge and 4.98 to 4.67 on the textured mask. These are native geometry/coverage results on this fixture, not a measurement of temporal shimmer or an Unreal comparison. The Windows FXAA surrogate was not consistently better than legacy on these crops; use balanced as the Windows default. Cinematic matched balanced on these tested edges; the optional bloom is not a separate measured visual-quality gain.



## Silver-sphere calibration and Windows packaging

Open **Inspect silver** on the original four-material screen to examine the last sphere's machining grain and smooth silhouette. Enter toggles the same controlled orbit; **Back to samples** restores the four-sphere camera. The three reference meshes and their material records are unchanged. Only the last sphere's glTF mesh gain and two linear textures change geometry/material content. The shared analytic light recipe, exposure, render profile, and fixture sizes are held fixed; the separately calibrated probe affects all reflective surfaces that use it.

The earlier offline writer put perceptual roughness linearly across levels while Filament's [runtime shader](https://github.com/google/filament/blob/v1.81.2/shaders/src/surface_light_indirect.fs#L104-L109) samples at normalized lod r(2–r). For example a material roughness of .45 requests .6975, where the old map had baked .6975 roughness. The optional bake flag `--lod-convention filament` uses the inverse, consistent with [Filament 1.81.2 cmgen](https://github.com/google/filament/blob/v1.81.2/tools/cmgen/src/cmgen.cpp#L859-L870). It leaves existing defaults, files, runtime renderer and old project's materials unchanged. A new Unity/Unreal renderer may use other prefilter choices: compare from the original linear HDR, not this Filament-format prefiltered cube.

The template now ships the **128²-face, 256-sample bake** (524,376 bytes, 8 mips) chosen on the same hero zero-key fixture; the earlier 64² bake (131,156 bytes) was compared against a 128² reference with center-crop RMSE **1.008**, and the new 128² template against a 256²-face reference on the full frame / inspect sphere crop is **0.456 / 0.622**, versus **1.037 / 1.547** for the old 64² template (`engine-compare\hero-lab\stage3-probe\probe_results.json`). This measures proximity to the high-resolution calibration reference, not cross-engine superiority, not a temporal shimmering score and not a scene-average fidelity score. The close-up was inspected with both a locked camera and the orbit. Android's resource policy still caps reflection faces at 32 when the profile is used there. The earlier 64² timing run showed no detected penalty (P95 6.369–6.394 ms old vs 6.351–6.382 ms new); no mobile or Unreal performance claim. The package skips Android and does not publish.

The Windows packager now accepts bounded KTX1 only in the renderer's named sky/mobile-sky/reflection slots. It still checks reviewed media hashes when a ledger is supplied. Bad/unreferenced KTX fails before output; deeper structural validation uses the same Runner parser on staged assets. A Studio package also checks the capability flag, and with `-VerifyGraphics` actually renders the authored level, not just the installation scene. Use a launcher-generated project rather than the source template with offline art scripts. Reproduction:
```powershell
python -B tests/studio_bake_regression.py D:\new-studio-bake-test
.\tests\studio_package.ps1 -GameDir D:\MyStudio -BuildDir .\build\Studio3D\candidate -RuntimeRedistDir <official-x64-CRT-dir> -Work D:\new-studio-package-test -VerifyGraphics
```
