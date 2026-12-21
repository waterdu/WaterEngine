# Flat Layer and FX2D (W28, Windows Runner)

Use a runner that advertises **flat-layer-v1** and **fx2d-layer-v1** in
**--build-info**. Data belongs to the optional, existing level plate_show,
not the Lua VM. Existing plate-compositor-v1 depth packs are unchanged.

- A PNG pack descriptor uses schema flat-layer-v1, integer width/height
  and background/foreground (independent 8-bit RGBA PNGs, source adjacent),
  mask (independent 8-bit grayscale PNG, same extent), fallback_rgba
  (packed 32-bit RGBA), and vignette_percent (0--100). Each dimension is
  16--2048, totaling at most 2,097,152 pixels. No world depth or outdoor sky
  is needed. PNG file lengths fail early; invalid PNG bytes use the existing
  legacy-world fallback. Opacity is foreground alpha multiplied by mask.
- Flat shots set outdoor to false and have flat_camera instead of motion,
  strength_percent, or depth/lighting keys. The background and foreground
  tracks each specify from, to, and parallax_percent (0--200). Endpoints:
  x_per_mille/y_per_mille (-260..260), zoom_per_mille (850..1900), and
  angle_millidegrees (-19000..19000). Identity defaults are 0/0/1000/0.
  The host uses eased endpoints, aspect-correct rotation, and cover crop.
- kick_ticks (0--30), kick_percent (0--38) and flash_percent (0--50) affect
  the beginning of a shot. Nonzero kick/flash requires nonzero ticks.
  The existing plate_show grade and bounded transition path are reusable;
  two distinct packs are required for a blend.
- flat_camera.effects accepts zero to three entries: schema fx2d-layer-v1,
  one of rain/ripples/glow/dust/soft_flow/emblem/radial_smear, strength
  0--100, scale 25--250, speed 0--250 (percent), seed 0--65535, center
  x/y 0--1000 per mille. Subsamples is 1, 2 or 4 from a 1/240 s grid.
  Strength 0 has no effect. This is not an arbitrary shader runtime.
- The author can use bake_flat_fallback.py to render base two-layer PNG
  sequences for an image-based workflow. It intentionally omits the native
  FX, transition/kick and film grade; it is not pixel-identical or an
  automatic Android fallback.
- RUNNER_PLATE_FLAT_LOAD, RUNNER_PLATE_FLAT_TICK prove the authored GPU
  branch, not merely that the runner returned successfully. Compare with the
  same ticks and with TAA disabled / PCF shadows.

Pure core only samples affine keys and bounded time; file IO, PNG/WIC, and
Filament stay outside it.

W31 adds an optional schema for fifteen more native templates. Keep existing W28 content untouched, and use the documented [neutral/temporal author checks](AUTHORING_PROCEDURAL_MATERIALS.md) when opting in.
