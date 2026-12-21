# Authoring a W20 depth plate

A plate is one original offline Blender view that WaterEngine can recompose with subtle camera parallax, independent vegetation sway and distance-dependent weather. It is not a freely explorable 3D location. This opt-in path runs only on a **desktop arena preview with an explicit `cinema_tick`**, not in a fight. Closing the preview or omitting the tick leaves the standard 3D view.

## Export

Keep the active Blender camera centered and perspective. Assign Blender object pass index 1, 2, 3 or 4 to four categories that may move independently; leave fixed scenery at 0. Use the validated Blender export script in the W20 evidence to write a new directory:

- `color.png`: straight-alpha, noninterlaced RGBA8 sRGB beauty. A real sky hole is transparent.
- `depth.png`: noninterlaced *grayscale U16*, exact optical depth along the camera axis computed from Blender's Position pass, not a normalized Image Editor screenshot or ray length. 0 is no opaque surface, 1..65535 cover the authored near/far millimetres including endpoints.
- `vegetation-1.png` through `vegetation-4.png`: four distinct dimensions-matched linear grayscale U8 coverages. A zero map is valid when that category is unoccupied.
- `plate.json`: plate-compositor-v1, source extent, asset basenames, depth interval, horizontal FOV in millidegrees, framed overscan per mille, fallback linearized from RGBA8. Windows v1 checks native PNG headers, dimensions, complete chunk structure, checksums and decoder precision before uploading. Maximum source 3840×2160, max 64MiB per accepted PNG; target coverage is primarily small camera variations.

Keep PNGs and the optional outdoor HDR cubemap beside the descriptor in `assets`; no absolute paths. For an indoor shot use an actually enclosed scene, mark `outdoor: false`, and export depth at every pixel. The sky is never placed behind absent interior geometry by guessing.

## Compose

Use `presentation.json` → `levels.<arena>.plate_show.shots`. Each local shot ends at a strictly increasing authored 60-Hz tick and references one of at most two packs. There are up to eight shots. Other level data remains intact. Example:

```json
{"plate_show":{"shots":[
 {"end_tick": 120, "plate": "assets/willow/plate.json", "outdoor": true, "motion": "dolly", "strength_percent": 78},
 {"end_tick": 255, "plate": "assets/willow/plate.json", "outdoor": true, "motion": "truck", "strength_percent": 60},
 {"end_tick": 600, "plate": "assets/gallery/plate.json", "outdoor": false,
  "motion": "zoom", "strength_percent": 64, "blend_in_ticks": 42}
]}}
```

Motion names: `dolly`, `truck`, `zoom`, `pedestal`, `pan`, `tilt`, `roll`, and `view_offset`. Optional fields `exposure_percent`, `distance_haze_per_mille`, `gust_percent`, `cloud_shadow_percent`, `leaf_glint_percent` are bounded. An indoor plate does not gain outdoor cloud shadows. A dissolve requires different adjacent packs and fit within half the incoming shot; two actual render targets blend in linear light. Advection and camera are functions of the authored tick, including seek.

## What it does not do

Scene geometry is reconstructed only for visible surfaces. Discontinuous triangles are deliberately dropped, with a limited source-plate guard behind them; heavy lateral movement can reveal or double pixels that were never rendered offline. Modest movements are the recommended use; author a new plate or switch to 3D for larger changes. Fallback texture and foreground share the same screen-space depth-aware grade so cutout contours do not receive mismatched fog. This pass does not simulate water, generate new scenery or promise direct player navigation. It keeps the HUD after composition but does not implicitly apply legacy scene post passes to the plate. No Android/iGPU or 4K timing claim. Missing or corrupt assets in the Windows constructor fall back to the normal scene with a specific `RUNNER_PLATE_FALLBACK` log; structural metadata errors are rejected before play.

## Opt-in water on a projected plate (water-surface-v2)

This is a Windows desktop **author preview** extension of the existing plate compositor. It reuses the W3 surface Fresnel, absorption and timed radial waveform helpers, but does not create a second gameplay water simulation. It adds no Lua signatures. Use the same cinema tick and the same nearby camera motion bounds as the dry plate.

Export matched files from the **same** original camera. Do not bake the changing fish or waves into the beauty plate:

- Base color, optical depth and four canopy masks remain normal W20 files. Set the shot outdoor and, for reflected HDR lighting, choose its sky KTX.
- An unfiltered RGBA8 wet stencil packs R = coverage, G/B = high/low bytes of the 16-bit **water surface** optical Z. Code/coverage 0 leaves the pixel untouched.
- Independently render the bottom color (sRGB RGBA8) and bottom optical Z (R/G = high/low bytes, RGBA8). Hide only the water, with original camera, meshes and transforms unchanged. Code 0 means unknown. The normal plate near/far/depth definition still applies.
- The source camera gives 12 signed Q20 values, columns [right.xyz, up.xyz, back.xyz, eye.xyz], from a rigid right-handed Z-up camera-to-world transformation. The actual authored horizontal surface Z is in millimetres, and the source camera must point down. Minimum valid optical thickness is 0.052 m. A bent ray outside wet coverage or without known bottom uses the water tint, not a dry foreground sample.
- The renderer reprojects the water plane from the actual preview camera and checks the W20 projected geometry depth. Refraction samples the bottom plate, not live gameplay meshes. Large camera movement and disocclusions, fluid simulation, arbitrary 3D refraction, reflections of moving local objects and Android are outside this mode.

Example object inside a plate-compositor-v1 JSON next to sky_cube (the matrix must match the exported source):

    "water": {
      "schema": "water-surface-v2",
      "surface_mask_z": "surface-mask-z8+16.png",
      "bottom_color": "bottom-color.png",
      "bottom_z": "bottom-z16-packed.png",
      "source_camera_q20": [880160, 569939, 0, -156480, 241653, 1008280,
                            548037, -846336, 287893, 8283750, -11324621, 5767168],
      "level_mm": 14,
      "bend_percent": 78,
      "absorption_percent": 58,
      "reflection_percent": 110,
      "glint_percent": 55,
      "caustic_percent": 22,
      "tint_linear_rgb8": [15, 43, 33],
      "ripples": [
        {"x_mm": -760, "y_mm": -110, "start_tick": 12, "life_ticks": 148,
         "speed_mm_s": 1300, "width_mm": 230, "strength_percent": 90}
      ],
      "school": {"bounds_xy_mm": [-3060, 980, -1940, 1250], "bed_height_mm": -460,
                 "count": 10, "seed": 93}
    }

Image paths are distinct basenames next to the plate descriptor. Packed masks/depth stay linear and nearest sampled; bottom color is sampled in linear working space. Bend is 0–100; absorption 2–200; reflection/caustics 0–150; glint 0–200. Bend 0 turns off displacement only. At most eight W3-style radial sources use the 60 Hz director time. School (optional, 1–10 body/tail pairs) uses source-world [minX,maxX,minY,maxY] and bed height in millimetres. Pose, tail, procedural skin and surface wakes replay at the same tick. Its separately projected color buffer has an explicit black background; attenuation uses each native fish position, immersion and incidence, with depth ordering in the school scene.

Omitting the object keeps the exact previous W20 path/normal W3 world water. A malformed descriptor rejects with the field path. A supplementary image or allocation error logs RUNNER_PLATE_WATER_DEGRADED and retains the original W20 plate. Missing/bad HDR uses its non-HDR reflection tint.


### Fountain jets and cascades on optical water (fountain-jet-v1)

Place the optional fountain object inside the water-surface-v2 descriptor. It is only supported by the Windows desktop authored plate preview. The opted-in basin retains W21’s normal water color, sampling and W3 optics. Ordinary WaterEngine world water, ordinary gameplay and Lua signatures do not change.

A jet is a visible 3D tube with an exact source-world mouth and landing in millimetres, a parabolic crown above the straight line, a bounded radius and an authored 60 Hz travel time. The artist controls 5–12 radial sides and 8–48 axial segments. Optional non-overlapping windows use ticks, not wall-clock timers. Water still in flight drains after a window ends; if an opening overlaps the prior in-flight tail, the separate gap remains visible. The thin sheet/spout material uses view Fresnel, the basin’s sky and nearby source plate color (not live scene ray tracing). W20’s matching source optical depth occludes tubes and sprites against the authored foreground. The direct actor geometry is oriented to the composited camera layer; the independent mirror target keeps its own sampling polarity. The Windows regression verifies mouth-to-impact projections as well as simple image differences. A genuine mirrored geometry layer is sampled only inside the W21 wet region, and landing points create deterministic radial waves.

    "fountain": {
      "schema": "fountain-jet-v1",
      "reflection_percent": 85,
      "ripples_percent": 100,
      "droplets_percent": 100,
      "jets": [
        {"origin_mm": [-2650, 1410, 830], "impact_mm": [-2460, -640, 14],
         "crown_mm": 570, "radius_mm": 61, "flight_ticks": 35,
         "seed": 91, "sides": 9, "slices": 36, "droplets": 24, "foam_percent": 88,
         "windows": [{"begin_tick": 12, "end_tick": 64},
                     {"begin_tick": 416, "end_tick": 653}]}
      ]
    }

One to five jets per basin. The mouth needs at least 75 mm clearance above the plate surface; the landing must be within 45 mm of that surface. Each jet has one to four ordered, non-overlapping emission windows. Its maximal flight-time envelope fits the existing director duration guard. Sprite author count is 0–32 per jet, shared W5 selection and **96 live sprite slots per rendered plate**, interleaved across jets. Spray includes accelerated droplets, contact flecks and thin spreading foam. Reflection, spray and wave controls are independent; zero skips the corresponding work, and removing the fountain object keeps previous W21 output.

This is a small authored cinematic effect, not a gameplay volume, standalone fluid solver, engine-wide collision model, live ray trace, large-camera or mobile feature. Compose within an authored bounded source camera and check the real Windows view. Capture tests disable temporal AA and use PCF for reproducibility against previous plates.

## W23 / W24：光学底片的原生前景和剪辑

前景由底片描述符单独启用（不是游戏照相机的全屏景深）：

    {
      "foreground": {
        "schema": "plate-foreground-v1",
        "ground_mask": "near-lawn.png",
        "branch_mask": "branch-anchors.png",
        "grass_count": 150, "branch_count": 24,
        "near_mm": 7000, "far_mm": 15500, "discontinuity_mm": 230,
        "grass_height_mm": 610, "branch_span_mm": 970,
        "focus_mm": 11500, "blur_px": 10, "wind_percent": 52,
        "weather": "petals", "quality": "balanced", "seed": 622
      }
    }

灰度 8 位 PNG 遮罩必须与原始彩板、U16 光深一致。用 Blender 的可用落脚对象/材质 ID 或作者绘制灰度定义地面、树枝根部，不要拿颜色通道自行猜水和草。浅灰稀、白密；边缘、天空无深度和深度断层不种。程序三叶草和五叶枝共上限 768 根（枝 ≤96）；遮罩、裁剪与深度在初始化时解析，运行时同 tick 可寻址。风用 W4 统一空间波和阵风、带轻微叶脉透光近似；贴地高低来自光学深度，不改变底片后层。前景有独立半分辨率 RT、原生深度和 W20 源深度遮挡；只模糊前景，不把后方建筑整体加糊。focus是镜头焦距的作者化距离控制，不模拟真实物理光圈。

天气可选 snow / petals / leaves / dust；低、中、高最多 32、64、96，复用 W5 的有界散列和预算。可调整 weather_percent、weather_near_mm / weather_far_mm、weather_halfwidth_mm / weather_halfheight_mm。ground_y_mm 为投影作者坐标地面（朝画面下方）；在落点 x 超过 wet_above_x_mm 时用水区衰减。这是光学小场景指定的衰减区域，不做刚体碰撞、任意形状真实流体或积雪；dust 作为加性亮屑不落地。无鸟、船或生物自动生成。无 foreground 键不申请近景资源；坏遮罩时只降级这一个前景，不弄丢底片。

在下一镜的配方上选 transition，必须有前一镜且相邻底片不同。用已有的 blend_in_ticks 指时间（8–180、同时不超过新镜长的一半），**或**在 transition 内设 bpm（30–300）加 beats（1–8），以 60 ticks/s 四舍五入；不得两者并填。

    {
      "blend_in_ticks": 38,
      "transition": {
        "schema": "cinematic-transition-v1",
        "mode": "light_leak", "strength_percent": 66,
        "angle_degrees": 40, "seed": 85
      }
    }

八个模式：soft_luma、focus_dissolve、diffusion_drag、light_leak、scan_wave、beam_flash、iris、split_shutter。合成取真实双底片视图而非视频覆盖，转场前后恢复各普通镜头；一个节目已有 8 镜上限（最多 7 次转场）。光束单次使用且是温和曝光叠加，不是高速频闪。作者可在 plate_show.film_grade 另设同名 schema 及 contrast_percent、saturation_percent、shoulder_percent、vignette_percent、grain_percent、halation_percent、corner_softness_percent。默认中性的强度是对比/饱和 100，其他 0；颗粒索引是 floor(2*tick/5)，不按墙钟或渲染帧漂移；局部 halation 是暖色近似。老镜头没有上述字段时仍走 W20 合成，旧 W21 水和 W22 喷泉继续可用。此接口是 Windows 光学底片 JSON，不新增 Lua 绑定、真机移动端或游戏录像编码依赖。可选模板不是商业成片素材。

## W26: link sky, terrain and water

Declare sky_relight in an outdoor, transparent depth-plate pack. Set schema plate-sky-relight-v1, hdr_equirect and mountain_lut as project-relative assets ending .we26. The author script tools/cinema/plate-sky-relight-v1/make_original_sky.py emits a lawful original set with a 24-byte WESKY26 header, exact dimensions and 0..32 finite positive radiance. Give duration_ticks and 2..8 keys first at zero, last at exact duration, with tick, yaw_degrees, elevation_tenths, key_percent, ambient_percent, haze_per_mille, horizon_rgb, ground_rgb. loop requires identical endpoint light settings. yaw_trim_degrees, horizon_milliradians (-420..420), sky_percent, mountain_percent, and reflection_percent are adjustable. Use the same physical sky/look files for both water plates so they share textures, not a separately painted reflection. Correct the optical horizon for a tilted plate with the bounded offset rather than changing its geometry. Invalid image content only degrades the opt-in overlay; no fields use old native paths.

## W27: native film export, bounded and repeatable

Run tools/cinema/film-export-v1/film_export.py with verified Windows --runner, existing --base project and a fresh --output. Supply --start / --stop (60 Hz absolute ticks), --fps 24/30/60 and --width/--height. A root engine JPEG/PNG is never passed off as a video input; the Replay window writes each original native frame and its tick/SHA. Set --editorial for the W25 seam in the author-controlled flow to sample titles/camera at the same tick. A transparent no-op canvas item must remain valid when the stage has no other text. Media packaging requires existing verified --ffmpeg and --ffprobe. Pick --codec h264 or hevc. Optional --audio WAV (one or two, source time aligned), --subtitles existing UTF-8 SRT, --chapters the title-card JSON, and --raw RGBA8 (max 2 GiB per segment). PNG decoding and frame checks happen before encode; decode resulting MP4 fully. No fallback resampling or interpolated frames. Original project and older proofs stay unchanged; temporal/physical playback throughput and actual display refresh are separate measurements.
