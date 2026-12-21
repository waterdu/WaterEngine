# HDR sky and directional shadows (Windows desktop)

These two optional scene settings use the existing 60 Hz `environment.day_cycle` and the stock desktop PBR renderer, respectively. They add no Lua bindings and do not change older scenes unless explicitly authored. They don't configure combat, movement or gameplay time.

## Reproject an HDR sky and light a PBR set

Inside a level's `environment`, add this next to the existing `day_cycle`:
```json
"panorama_cycle": {
  "sky": "assets/marsh-cirrus-128.ktx",
  "reference_yaw_degrees": 10,
  "blend_percent": 82,
  "moon_yaw_offset_degrees": 180,
  "moon_altitude_degrees": 14,
  "sun_radius_tenths": 18,
  "moon_radius_tenths": 16,
  "sun_luminance_percent": 320,
  "moon_luminance_percent": 170,
  "ambient_interval_ticks": 90,
  "ambient_lux": 9000
}
```
Use the existing packed linear RGB KTX1 cube convention (R11F_G11F_B10F, six power-of-two faces of 4–512 px; one level or full mips). Author or convert a 2:1 HDR panorama to this format once; runtime reprojection samples its direction, not a flat overlay. The relative yaw keeps your authored bright landmarks consistently oriented relative to the solar clock. The original W7 procedural atmosphere still supplies ground color, cloud cover and stars; day/night sets the HDR contribution. Visible discs are independent of flare/bloom. The moon follows an art-directed offset and fixed elevation; this is not astronomical ephemeris, an eclipse simulator, or a sky weather model.

| Field | Default | Range/behavior |
|---|---:|---|
| `reference_yaw_degrees` | 0 | −180…180° |
| `blend_percent` | 70 | 0…100; soft horizon mixing |
| `moon_yaw_offset_degrees` | 180 | −180…180° from sun |
| `moon_altitude_degrees` | 28 | 4…75° |
| `sun_radius_tenths`, `moon_radius_tenths` | 13 | 3…50 tenths of a degree; blended rim |
| `sun_luminance_percent`, `moon_luminance_percent` | 240 / 135 | 0…800 / 0…500; 0 removes that disc contribution |
| `ambient_interval_ticks` | 0 | 0 leaves existing lighting intact. 60…1800 turns on bounded frame-cell radiance for PBR. |
| `ambient_lux` | 10000 | 1…60000, only with runtime radiance. |

Runtime world light builds a 32×32×6 linear radiance cube, six GGX-filtered mip levels and 3-band diffuse spherical harmonics from a bounded, 64 px or smaller cached source. It updates only when entering a different **authored** tick cell or seeking to it, not each frame. The background and direct sun continue to animate between updates; reflected and diffuse lighting refresh in steps. Use smooth changes or a 60–120 tick interval for fast cinematic clocks. Individual upload spikes are separate from steady GPU timing. It cannot be combined with local reflection probes or a separately authored reflection cube or irradiance file, because only one scene probe owns those inputs. One can still enable the visual sky alone. Invalid KTX or schema fails at author validation; desktop resource loss is logged and uses the W7 sky/static ambient fallback. No Android/OES visual compatibility is promised.

## Stable directional PCF shadows

Next to `pbr` and `effects`, add:
```json
"directional_shadows": {
  "stable": true,
  "cascades": 2,
  "split_1_percent": 42,
  "near_hint_cm": 95,
  "normal_bias_percent": 94,
  "constant_bias_mm": 1
}
```

This requires a PBR key with `key_lux > 0`, a nonzero `shadow_map_size` and the existing `effects.shadows: "pcf"`. Omitting this object leaves the previous configuration unchanged. With the object present, defaults are stable, 2 cascades, 24% / 52% / 76% available splits, 100 cm near hint, normal bias 100%, constant bias 1 mm. Cascade count 1…4 only allows the first N−1 strictly spaced splits (5…95%, at least four points apart), near hint 20…2000 cm and before a finite `pbr.key_shadow_far_cm`, normal bias 20…250%, constant bias 0…12 mm. Start with 2 maps at 1024 px, keeping close silhouettes near the first split. Increase map size sparingly: the memory and rendering costs grow with map size and cascade count.

The pinned Filament implementation still owns camera-frustum placement, reference-texel snapping, normal bias, shadow coverage and PCF sampling. This feature does not replace the stock PCF taps with an author-controlled 3×3/17-tap kernel and does not offer an independent fade-width slider or a manual world-target projection. Shadow-far attenuation depends on the active Filament material variant; its [shader implementation](https://github.com/google/filament/blob/v1.81.2/shaders/src/surface_light_directional.fs#L50-L64) is distinct from the result of any particular scene test. See [stable projection in the pinned renderer](https://github.com/google/filament/blob/v1.81.2/filament/src/ShadowMap.cpp#L158-L187).

For comparisons, hold light direction and material values constant, repeat the same camera route, record the same GPU/driver/options and use `taa.enabled=false`, `dithering=false`, `shadows=pcf`. Pair cold/seek equivalence with a camera motion witness; a single image cannot certify stability. Use `--frame-timing` without image recording for pacing.

