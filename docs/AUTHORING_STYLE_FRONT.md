# World style fronts / style-front-bloom-v1

Opt-in desktop showcase feature (Windows OpenGL). Configure one level's
presentation.json: a 3D show_timeline is mandatory; plate_show is not supported.
The renderer reads the same engine.set_ui_frame(..., { cinema_tick = n, ... })
clock already used by the camera. No Lua signature or API manifest changes.

~~~json
{
  "schema":"style-front-bloom-v1",
  "enabled":true,
  "base_style":0,
  "sky_reach_m":2800,
  "palettes":[
    {"sky_rgb":9416114,"haze_rgb":12567725,"water_rgb":4944773},
    {"sky_rgb":6532541,"haze_rgb":9816235,"water_rgb":2653557},
    {"sky_rgb":15248256,"haze_rgb":14925198,"water_rgb":10710135},
    {"sky_rgb":2639218,"haze_rgb":5664408,"water_rgb":2833241}
  ],
  "fronts":[
    {"from_style":0,"to_style":1,"curve":"burst","edge_glow_percent":35,
     "keys":[
        {"tick":120,"x_m":0,"y_m":5,"z_m":-30,"radius_m":0,"soft_m":40,"noise_m":12},
        {"tick":480,"x_m":0,"y_m":5,"z_m":-30,"radius_m":300,"soft_m":40,"noise_m":12}
     ]}
  ]
}
~~~

Put this object at levels.<id>.style_front. Exactly four packed sRGB palettes
are required. Styles 0–3 can represent ink, green-blue, broken color and night,
or any four original palettes. Starts in base_style (default 0). Fields default
to enabled, no change outside a front and sky_reach_m=2800 (40–18000 m).
Zero to three fronts are applied in array order; each transfers only its
from_style weight, so overlapping fronts conserve the total contribution.
Choose distinct style indices. Edge energy peaks at 4*m*(1-m), capped by the
author's 0–85% strength and the weight available to the front.
A zero-radius key is invisible even inside the soft-width neighborhood; the
soft edge grows in as radius approaches 65% of its width.

Each front has 1–12 strictly increasing absolute ticks within the show. The
last key holds; the front is absent before the first key. World origins are
meters, bounded per axis to ±18000. Radius 0–22000 m, soft edge 24–4300 m
(default 350), 3D noise displacement 0–2100 m (default 110; use zero on clean
edges). Curve: linear, burst (cubic ease-out), or custom (default; a sampled
smooth segment for each author key, not executable code).

One 256-byte RGBA32F state is uploaded per distinct scene/tick, independent of
display time or playback order. Main-camera clients read that same state:
* W32 mountain/other billboard cards: re-samples the four atlas variants with
  alpha-correct weights, retaining existing fog, culling, order and soft feet.
* W33 cloud geometry and world fog banks: per-fragment haze and edge light,
  retaining original alpha, cloud deck geometry and procedural time.
* W3 native water: recolors the water body before reflecting and adding glints;
  does not recolor underwater volume or alter any surface depth/physics.
* Sky: dedicated far quad uses the same world field at the ray's authored
  proxy distance, not a whole-screen LUT or edit to the legacy sky.
* Filament's legacy homogeneous distance fog cannot have a world-space tint
  per pixel. In a static environment its tint uses the shared field at one
  distance along the view; W33 world fog uses actual 3D per-fragment positions.
  An existing day-cycle fog remains authoritative.
* Existing unlit VFX billboards/particles use position-based recolor while
  retaining alpha and emissive contribution. Does not recolor alternate GPU
  debris, legacy sky cubemaps or PBR GLB props. Secondary reflection camera
  sky styling has not been separately validated.

This is a presentation-only feature. Missing/disabled config leaves old views
unchanged, with no style texture allocation or upload and no gameplay state.
The public capabilities probe is style-front-bloom-v1. Malformed fields fail
at their JSON path. Missing material/texture fails closed to existing visuals
and logs the fallback. For author validation, use the original Runner preview
entry plus the native test (runner.style_front_world_windows) and pure
cinema.style_front_3d_weights_and_seek.
