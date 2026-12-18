# WaterEngine 3D Studio

Open this folder as an authored project with a compatible Windows Runner:

```powershell
waterengine_runner.exe --game .\templates\studio-3d
```

The ordinary project contains only Lua, JSON and original GLB/KTX art. The
scene is usable offline without a native match DLL, Blender, Python, or
a machine-specific path. Enter (or the Orbit button) toggles a controlled
camera movement. The moving foreground highlight, four material samples,
thin rails, and perforated cutout are calibration targets. **Inspect silver**
zooms in on the last sample and **Back to samples** restores the four-sphere
view. Enter toggles orbit in either view. Swap changes
the foreground independent ceramic/copper GLB when the Runner exposes
`scene_models_version()`; no geometry or video material is embedded in Lua.

**To replace the foreground piece:** place your licensed, Y-up, metre-scale
GLB in `assets/`; update one `characters.<id>.model` registry entry in
`presentation.json`. Keep the same Lua scene slot. The supplied swap models
are two independent files so the test does not require editing the room GLB.
The actual room uses an authored PBR environment and prefiltered reflections;
the background wall is geometry, not a pre-rendered image.

## Regeneration (optional, not part of a shipped game)

```powershell
python -B templates/studio-3d/offline/build_geometry.py templates/studio-3d/assets
python -B tools/assets/bake_radiance.py --recipe templates/studio-3d/offline/reflections.json --kind reflections --face 128 --samples 256 --lod-convention filament --output templates/studio-3d/assets/studio-reflections.ktx
python -B tools/assets/bake_irradiance_sh.py --recipe templates/studio-3d/offline/reflections.json --output templates/studio-3d/assets/studio-irradiance.json --samples 65536
```

All meshes, mask texture, and light-probe recipe were produced procedurally
for the sample. `studio-irradiance.json` is the baked 3-band diffuse irradiance
SH (integer fixed-point JSON; see `docs/STUDIO_3D_PROFILE.md`) consumed via
`environment.radiance.irradiance`. There are no third-party asset downloads or references.
Keep authoring Python out of the game package. The preview and calibration
scenario target Windows, not evidence of phone rendering or performance.

The shipped template opts into the versioned `studio-hero-v1` render
contract (MSAA4, GTAO, SSR, TAA, PCSS, Bloom 0.13, dithering), ships a 128²-face
prefiltered reflection probe, and pairs it with an
authored ACES exposure of +0.8 EV, an `ambient_lux` of 7000 and the SH asset
above. It does not silently alter any existing project. For a reproducible
moving-camera comparison, use the recorded input in
`offline/calibration-replay.tsv` with `--desktop-flow-replay`. Compare frame
capture and frame timing in separate runs; a headless run verifies Lua and
data only. The visual fixture is not an Unreal comparison or a mobile bench.
## Matched reference capture

The right-hand metal uses core glTF base color/metalness, a linear G-channel
roughness map and a tangent-space linear normal map. The shot is a working
game scene, not a pre-render. In a different renderer, import the same GLB,
including channel packing and positive-Y glTF normal convention. Rebuild from
the original linear radiance environment rather than import the prefiltered
Filament KTX as if it were an unfiltered source.

```powershell
python -B templates/studio-3d/offline/export_reference_hdr.py --output D:\Studio-Calibration-Environment.hdr
```

1. Use 1280×720 internal and output resolution, 100% screen percentage and
   no dynamic scaling. Compare raw linear where possible, then displays with
   a common tone/output transform: switch off bloom and auto-exposure, keep
   one measured exposure, and don't use unrelated content or a LUT.
2. Camera snapshot in WaterEngine GLB coordinates (Y up, metres): inspection
   eye (3.45, 1.94, 2.82), target (3, 1.24, −.25), vertical FOV 31° (horizontal
   52.4886° at 16:9). Wide eye (.68, 2.75, 8.40), target (0, 1.28, −.62),
   vertical FOV 40° (horizontal 65.8104°). Convert to the target engine's
   axes/units and align the cubemap's yaw zero to GLB +Z; verify by the four
   sphere centers and a direct key direction, not just imported Euler values.
3. Mirror the authored luminaires from `presentation.json`, and match
   mid-gray and light-patch levels before judging highlight shape on the
   silver. Use the same non-reordered GLB. For Unreal external comparison,
   run first in [Default Lit metallic/roughness](https://dev.epicgames.com/documentation/en-us/unreal-engine/physically-based-materials-in-unreal-engine),
   with GI, screen-space/RT reflections, and cinematic post effects excluded;
   then run a separately labelled UE default project for the product target.
   WaterEngine's same-engine 128² probe is only a prefilter reference; neither
   mode has been measured against Unreal here.
