# Procedural Material Library (W31, Windows)

The optional procedural-material-lib-v1 capability extends the existing W28
flat-camera effects list. It does **not** import arbitrary shader code; no new
Lua binding or Z-depth surface is introduced. Select a template with the schema
procedural-material-lib-v1. Keep the same W28 strength, scale, seed, 1/2/4 sample
and center budgets. For this family speed sets the magnitude of temporal
evolution; time itself follows a six-second 60 Hz loop shared by all kernels.

15 modes: capillary-packet, rain-ring-field, shore-foam, shallow-caustics,
splash-crown, draining-vortex; stone-strata, valley-inversion, cloud-sea,
eroded-ridges; warp-weft, radial-metal, lacquer-sheen, lens-halo, film-patina.
Treat these as bounded artistic fields. The water/metal/atmosphere effects in
this author build are 2D looks, not a coupled fluid, metal BRDF, volumetric scene,
or replacement for the existing W3/W21 world water model.

For neutral diagnostics turn on neutral_preview only with a single procedural
template and no film grade; this diagnostic explicitly bypasses the old
filmic color transform, which otherwise tints neutral output. Ordinary projects
keep the same final color combine, even when strength=0 or the old authored
schema merely omits the field. Follow the W28 pipeline, not a separate capture
engine. This keeps the W28-only shader unchanged.

Verification: test valid code and an intentionally invalid missing-symbol source
using Filament matc (OpenGL compiler), once per real compiler change. Native QA
requires grayscale channel spread <=1 level, dark image samples <2%, and
clipped bright samples <1%. It also checks separate on/off and midpoint motion,
exact start/end of the 6-second loop, arbitrary reverse seek, unchanged W28
pixels at strength zero, and two malformed data contracts. Do not infer real
motion or style from positive compilation alone.

Sources: the algorithm families and test approach were researched against
https://github.com/gokayfem/glsl-studies (Gökay Aydoğan, MIT); the compact
WaterEngine kernels are independent scalar/coordinate reimplementations, not
copies of the upstream preview artwork or project-specific shaders. The
study-provenance table links the pattern references for each implemented mode.
