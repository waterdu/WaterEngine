# 项目与场景 JSON 参考

[公开 API 总览](PUBLIC_API.md) · [上手手册](GETTING_STARTED.md) · [Lua](API_LUA.md) · [项目与场景](API_PROJECT.md) · [Runner 与原生 C ABI](API_RUNNER.md)

`game.json` 选项目入口，`presentation` 指向资源和关卡配置。先查文件和字段，再到专题核对取值、默认、失败和平台边界。这里不定义新的 Lua 签名。

## 按任务找

- [项目结构、角色和环境字段](#json-配置)：schema 1、样板 JSON、素材档位及槽位。
- [成像、体积和渲染预算](#可选环境渲染字段)：能力标识、光学、世界分辨率、反射和回退。
- [战斗、声音和投射物表现](#confirmed-contact-cues-and-stage-declaration-dim-desktop)：确认事件是来源，不改变玩法。
- [同场多模型与演出](#同一场景中的多个-3d-模型)：模型实例、体积、时间线、世界包。
- [投影底板与合成](#desktop-depth-plate-preview)：Windows 作者预览、晕染与离线出片指向。

<a name="json-配置"></a>

## JSON 配置

| 文件 / 字段 | 合同与例子 |
| --- | --- |
| `game.json` schema 1 | 必需 `id/title/entry_script/window`；窗口宽高整数 1–8192。可选 `default_level`、`flow_script`、`presentation`、`desktop_controls`、`touch_layout`。路径均为项目内相对路径。`match_module/match_recipe/match_catalog` 指接入提供者，不在作者包嵌入任意本机插件。 [最小项目](../templates/lua-game/game.json) |
| 由 `presentation` 指向的 JSON，schema 1 | 投影/外观/声音的数据注册：`levels`、`characters`、`ui_images`、`effects` 及按需引用。建议看现成 [环境模板](../templates/atmosphere-preview/presentation.json)，不要从另一项目直接复制材质名字或资产。 |
| `data/character_tiers.json`（可选，离线作者元数据） | `character-tier-v1`：`schema` 为 1，`features.high_fidelity_character` 默认 false，`characters.<key>` 登记 `tier`（`standard`/`high_fidelity`）、项目内相对 `model` 路径以及可选 `approved_on`/`note`。缺文件即默认关闭；Runner 不读取。`python -B tools/assets/asset_tool.py character-tier check|status|opt-in ...` 预检 GLB（退出码 0 允许、2 需一次性 opt-in、1 错误），预算与 AI 接入规则见 角色资产档位（离线资产准入工具，不在 Windows Runner 包内）。 |
| `levels[id].environment` | 三色 `sky_gradient` 与可选线性 `distance_fog`，颜色十进制 sRGB 24bit、距离厘米，0 ≤ start < end ≤ 100000；不承诺动态天气、天球贴图、阴影与反射。另可选 `exposure_tenths_ev`（−120…120）、`tonemap`（`aces`/`agx`/`filmic`/`pbr_neutral`）、`effects`（AO/SSR/TAA/DoF/Vignette/Dithering/阴影类型与半影；Windows 可选场景级 FXAA）与 `radiance.irradiance`（3 波段辐照度 SH JSON），详见 [环境参数](AUTHORING_ENVIRONMENT.md) 与 [3D Studio 档位](STUDIO_3D_PROFILE.md)。 |
| `levels[id].environment.pbr` | Windows opt-in GLB metallic-roughness scene materials, key/ambient lights and up to four non-shadowed legacy point lights; Toon remains the default. With `local-light-shadows-v1`, see the [optional scene-local light/shadow budgets](AUTHORING_ENVIRONMENT.md#windows-local-light-shadows): `max_local_lights` 0–16 (default 4, including legacy), `max_local_shadow_faces` 0–8 (default 7). `shadow_map_size` 允许 0/256/512/1024/2048；提供 `radiance.irradiance` 时 `ambient_lux` 表示平均漫反射照度标尺。 [PBR authoring](AUTHORING_ENVIRONMENT.md#opt-in-desktop-pbr-scenes). |
| `material_overrides` | 对明确唯一的原 GLB 槽名调色/发光/透光；`tint_rgb/emissive_rgb` 用 24bit RGB，`emissive_strength_percent` 0–500，`translucency_percent` 0–200（逆光透光，默认关），`wetness_percent` 0–200（湿面压暗 + 高光，默认关），`emissive_pulse_percent` 0–100 与 `emissive_pulse_ticks` 2–600（需 `emissive_rgb`，非批处理 scene_models 与角色按确定性表现／预览 tick 脉动），`procedural_cutout_percent` 0–100（程序化 UV 叶/花瓣轮廓镂空，无需 alpha 贴图，默认关），`skin_wrap_percent` 0–100（包裹漫射柔和明暗，默认关），`triplanar_rock_percent` 0–100（世界空间三平面采样 + 石质层理/颗粒，默认关；均 toon/toon_alpha/toon_mask 可用）。`surface_class` 0–3（默认0；1叶透光/2三平面石层/3包裹光）与 `vertex_color_percent` 0–100（默认0，混合 GLB `COLOR_0.rgb`，缺失属性零变化）。保留原纹理/alpha，发光不是照亮周边；不支持把任意 shader 塞进项目运行。[槽及座位约束](RUNNER_DESKTOP_CONTROLS.md) |
| `effects[id]` 与 `combat_feedback` | 例如 `{"shape":"ring","rgb":7399118,"size_cm":190,"life_ticks":18,"rise_cm":30}`；配方尺寸/抬升用厘米，寿命用 60 Hz 表现步。确认反馈的事件来源和队列另见 [效果说明](RUNNER_PRESENTATION_EFFECTS.md)。 |
| `camera.seat_follow`／`desktop_controls` | Windows 已实现的选用场景镜头输入/显示协议见 [桌面控制](RUNNER_DESKTOP_CONTROLS.md)。相机距离 cm、角度 deg，根锚某些字段为 mm（以字段名为准）。镜头可选字段存在不代表任一既有游戏默认启用；保持旧模式/回放，不用段落渲染偏移改变权威输入。 |
| `levels[id].camera.occlusion` | Optional Windows desktop local-seat foreground fade. Only explicitly named stand-alone GLB nodes with an authored blend variant can fade; no simulation or collision changes. [Configuration and validation](RUNNER_DESKTOP_CONTROLS.md#optional-local-player-camera-occluders-windows-desktop) |

<a name="可选环境渲染字段"></a>

### 可选环境渲染字段

独立关卡的可选 JSON 天气时间线：见 [Windows 昼夜、动态雨与湿面](AUTHORING_WEATHER_CYCLE.md)。沿用关卡预览/cinema_tick 的现有 Lua 合约，不添加新 Lua 函数。

新建 3D 项目可使用 [3D Studio 模板与渲染档](STUDIO_3D_PROFILE.md)。`game.json.render_profile` 为可选的版本化 JSON 项目配置，未声明或写 `"legacy"` 都保留原宿主行为；新版 Windows Runner 用 `studio-render-profile-v1` 标识，并另以 `scene-tonemap-v1`、`scene-view-effects-v1`、`scene-irradiance-sh-v1` 标识 `environment.tonemap` / `environment.effects` / `environment.radiance.irradiance` 等高档位成像字段（默认档位 `studio-hero-v1`，详见 [STUDIO_3D_PROFILE.md](STUDIO_3D_PROFILE.md)）。Windows Runner 另用 `hdr-post-v1` 标识 `environment.effects.bloom`（可选 Filament Bloom/镜头光晕覆盖，省略保留档位 Bloom，字段与范围见 [环境规范](AUTHORING_ENVIRONMENT.md#tone-mapping-and-view-effects-hero-imaging-stage)）。`film-post-v2` 标识 `environment.effects.film`（可选胶片颗粒/抖动/光晕/高光滚降，默认关闭）；`lens-ray-v1` 标识 `environment.effects.lens`（可选局部屏幕空间 LUT 畸变/阴影与光子环遮罩，需项目内 `assets/*.welut`，默认关闭，LUT 读取失败时禁用并降级）；`lens-ray-v2` 在同一对象追加 `bend_volume`（默认 true；false 时背景仍弯曲而体积射线/深度保持原屏幕坐标）、`thin_ring`（默认 false；true 时用 LUT 蓝通道生成抗锯齿薄光子环）、`ring_width_px_percent`（50…400，默认 100）与 `ring_gain_percent`（0…300，默认 100）；Windows Runner 另用 `environment.effects.ground_fog`（贴地体积雾：`ground_y_cm`/`height_cm`/`density_percent`/`color_rgb`/`noise_scale_percent`/`noise_speed_percent`/`max_distance_cm`/`steps`/`top_fade_percent`）与 `environment.effects.grade`（阶段调色：`temperature_percent`/`tint_percent`/`contrast_percent`/`saturation_percent`，W2 风格预设 `style`: `none`/`filmic`/`rainy`/`paper`/`animation`，及外部 3D LUT `lut`: 项目内 `assets/*.wegclut`、`lut_strength_percent`: 0–100 默认 100；`lut` 文件损坏时打印 `RUNNER_GRADE_LUT_FALLBACK` 并按未加载降级）提供导演级后处理，字段范围与降级见 [环境规范](AUTHORING_ENVIRONMENT.md#tone-mapping-and-view-effects-hero-imaging-stage)，回归 `runner.director_post` / `runner.stage_grade_styles` / `runner.grade_lut`；另提供 `environment.effects.motion_blur`（`shutter_degrees`/`samples`/`max_blur_px`，上一帧 VP 重投影）与 `environment.effects.threshold_bloom`（`threshold_percent`/`knee_percent`/`core_radius_px`/`halo_radius_px`/`intensity_percent`/`halo_percent`，双通道阈值辉光），回归 `runner.motion_bloom`；`environment.effects.wind`（`direction_yaw_deg`/`amplitude_cm`/`height_cm`/`ground_y_cm`/`frequency_percent`/`gust_percent`，批处理与非批处理静态 `scene_models` 的确定性世界坐标顶点风摆，默认关闭；shader 用 `getWorldOffset()` 还原真实世界坐标，含沿风向推进的阵风前沿与世界空间相位/振幅/模态变化；preview 用 `preview_tick_`、战斗用 `combat_tick_`）回归 `runner.wind`。`environment.effects.ambient_particles`（W5 首批切片：`enabled`/`density_percent`/`color_rgb`/`fall_speed_percent`/`size_percent`/`wind_follow_percent`，默认关闭；preview 与战斗路径复用 VFX 公告板池，最多 96 个四层世界空间粒子，位置/相位/透明度只由确定性 tick、索引与世界坐标决定，受 `effects.wind` 平流并被 `environment.water` 水位钳制/水面漂浮；启用时初始化 VFX 池并输出 `RUNNER_AMBIENT_PARTICLES`，未知字段/越界拒绝；尚缺树冠离枝、区域开关、地面堆积与帧耗 Gate）回归 `runner.ambient_particles`。Android 只消费现有场景的保守资源上限，未声明桌面试件、后期或真机等价。该项没有新增 Lua 绑定。

`flow_ribbons.<id>.local_volume` 由 `volume-fx-v1` 标识（Windows 桌面，默认关闭）：活动流带 cue 在其 AABB 内做屏幕空间局部体积 raymarch（离屏 HDR+深度遮挡，最多 4 个活动体积）；省略或 `enabled:false` 保持旧渲染路径逐像素不变，无该能力或离屏合成不可用时静默降级，不新增 Lua 签名。字段、范围与限制见 [三维流带规范](AUTHORING_FLOW_RIBBON.md)；不实现透明流带互相排序。`volume-fx-v2` 追加 `field`（相对项目的 `.wevol` 8×8 切片图集，256×256 RGBA8 × 64 slices，离线由 `tools/blender/bake_volume_atlas.py` 烘焙）、`smoke_absorption_percent`（0…400）、`self_shadow_percent`（0…100）与 `steps` 8…64；省略 `field`、无该能力或解码失败自动退回程序体积。`volume-fx-v3` 追加 6 个细节/演化字段：`detail_erosion_percent`（0…100，默认 0）、`detail_scale_percent`（25…800，默认 180）、`detail_speed_percent`（0…400，默认 100）、`warp_percent`（0…200，默认 0）、`swirl_percent`（0…300，默认 0）、`core_power_percent`（25…300，默认 100）；全部默认值保持 v2 画面逐像素等价，仅在提供 `.wevol` 体纹理时启用细节侵蚀/域扭曲/差速旋涡/核心对比度/5-tap 自阴影；无该 token 或越界仍按既有规则降级/拒绝。

Windows 关卡可用 `environment.world_render` 设固定世界渲染比例及 FSR1/双线性，上采到原窗口尺寸，Canvas 与输入保留原生。能力标识 `desktop-world-scale-v1`。省略或 100% 不改变原行为；Android 不应用该可选字段。详见 [环境规范](AUTHORING_ENVIRONMENT.md#desktop-world-resolution-with-native-size-hud)；不加 Lua 签名。
Windows Runner 的 `desktop-world-gpu-budget-v1` 允许将固定比例替换为 `world_render.adaptive`，按 GPU 耗时降低或恢复 3D 比例，2D Canvas 保持原生。字段、范围、降级行为及日志见[可选 GPU 预算](AUTHORING_ENVIRONMENT.md#optional-windows-gpu-budget)。这不是 FPS 限制，不新增 Lua 签名。

Windows `desktop-reflection-probes-v1` 新增可选 `environment.reflection_probes`，相机进出区域时使用该室内烘焙反射，缺件回退原本环境；不是盒投影、混合探针或实时光追。字段、降级和烘焙方式见[环境规范](AUTHORING_ENVIRONMENT.md#windows-baked-reflection-regions)，不加 Lua 签名。

**桌面动作特效：** [action_effects](RUNNER_PRESENTATION_EFFECTS.md#action-attached-effects-desktop-native-match) 将已登记的通用特效挂到权威动作槽及动作帧；`action-slash-bundle-v1` 支持共享三弧形状及可选作者透明度，旧缺省不变。可选 [action_effects_authority](RUNNER_PRESENTATION_EFFECTS.md#optional-authority-aligned-melee-edge) 从只读匹配插件同步真正的范围和有效窗，缺能力时只保留余光；不把渲染或输入反推成命中，不改战斗规则。Android 未接此绘制桥。
- Character projectile_effects optionally binds live per-skill native projectiles to bounded authored sprite atlases; optional desktop native readback supports 64 typed live projectiles with v2 and retains v1 compatibility. See [projectile sprites](RUNNER_PRESENTATION_EFFECTS.md#live-projectile-sprites-desktop-native-match-optional).

## 战斗与声音表现

<a name="cinematic-vfx-p0-windows-desktop"></a>

### Cinematic VFX P0 (Windows desktop)

Existing effect presets can now opt into scene-depth soft intersections and a bounded local light. The same registered effect ID can be evaluated on a seekable pure-Lua arena track. See [Cinematic VFX P0](AUTHORING_VFX_P0.md).

<a name="confirmed-contact-cues-and-stage-declaration-dim-desktop"></a>

### Confirmed contact cues and stage declaration dim (desktop)

`confirmed_contact_feedback: true` opts in to presentation from the provider's read-only v2 confirmed contact events. The event ID, outcome (`hit`, `block`, or `graze`), delivered source/target seats and impact skill slot select the cue; the current button, cast animation, and HP delta never select it. Unmatched whiffs keep any existing startup/swings but produce no contact effect. An absent or invalid native provider supplies no confirmed contacts.

`combat_feedback` supplies outcome defaults. A matching `characters[id].skill_feedback[slot][outcome]` overrides only fields it authors (cue effect, cue audio, optional gain, socket, strength). Gain is an integer 0–100; set zero to suppress the selected sound. An override of the effect does not inherit the old effect's socket; explicitly author it if appropriate. `strength` is `light`, `medium`, or `heavy`, defaulting to medium for hits and light otherwise, and scales only the visible burst. Existing projects not opting in preserve legacy replacement semantics. Neither strength nor the legacy `hit_stop_extra_frames` presentation field applies a pause or changes any simulation.
An exact provider position remains preferred; otherwise the renderer uses a fresh requested socket or an explicitly estimated seat anchor. Direction is optional and logged as an estimated actor line, never mislabeled as a historical projectile trajectory. Duplicate confirmed event IDs are not replayed.

`declaration_dim` is a separate opt-in visual cue, with `enabled` (default true), `percent` (5–28, default 18), and `duration_ticks` (6–24, default 12 at 60 Hz). Only a cast in a character's bounded `declaration_skills` list starts it; IDs are distinct integers 1–65535. A confirmed startup action age (0–4 fixed steps) and its round/seat/action sequence identify the cast. Ordinary attacks, projectile impacts, blocks, grazes, and re-observed actions do not create a dim. No overlap/extension by nearby re-triggers. The cue dims the stage glTF instance's supported albedo, preserving character, weapon, HUD and projectile materials; materials without the required parameter are left alone. Earlier dim is cleared during world freeze, reset and menu. `--no-declaration-dim` or `enabled: false` disables it without changing outcome, clock, input or network state.

Minimal fragment (merge into a complete presentation with registered effect/audio keys and a real native cast in slot 8):

```json
{
  "confirmed_contact_feedback": true,
  "combat_feedback": {
    "hit": {"effect": "hit_spark", "audio": "body", "gain_percent": 70, "strength": "medium"},
    "block": {"effect": "shield_ring", "audio": "guard", "strength": "light"},
    "graze": {"effect": "pass_spark", "gain_percent": 0}
  },
  "declaration_dim": {"enabled": true, "percent": 18, "duration_ticks": 14},
  "characters": {"1": {"declaration_skills": [8], "skill_feedback": {"8": {
    "block": {"effect": "shield_ring"}, "hit": {"strength": "heavy"}
  }}}}
}
```

Probe with `--build-info`: `confirmed-contact-cues-v1` and `stage-declaration-dim-v1`. Windows desktop and Windows Touch Preview use one renderer (Android package/device not covered by these capabilities). The test `presentation.declaration_schedule` verifies no repeat or overlapping pulses, timing and round reset; `presentation.effect_position` covers source provenance.

<a name="project-wav-cue-bank"></a>

### Project WAV cue bank

Register up to **128 named WAV cues per project** in an optional presentation manifest. Each cue ID follows the existing character rules (up to 64 characters), and its path is a relative project `.wav` path. Volume, BGM selection, playback voice budget and Lua call signatures are unchanged. Reuse the same registered ID when two actions share a sound; the bank is loaded at startup on the desktop Runner, so keep short effects compact.

~~~json
{"schema":1,"audio":{"soft-step":"assets/audio/soft-step.wav","soft-guard":"assets/audio/soft-guard.wav"}}
~~~

From an ordinary desktop Lua presentation update, `engine.play_audio_cue("soft-step", 0.65)` schedules that registered cue using the SFX volume setting. Existing projects with at most 64 entries require no changes. To use entries 65–128, probe with `--build-info` for `audio-bank-128-v1`; older parsers reject larger banks at `presentation.json.audio`. A 129th cue is a validation error, not an ignored sound. The cross-platform manifest parser capacity is shared; actual new-bank playback was validated in the Windows desktop Runner, not an Android build/device. Test `runner.audio_bank_capacity` exercises 64/65/128 acceptance and 129 rejection.

<a name="optional-projectile-surface-cues-windows-desktop"></a>

### Optional projectile surface cues (Windows desktop)

Use [Projectile surface cues](PROJECTILE_SURFACE_CUES.md) to layer visual-only skim/plane effects over confirmed projectile readback without changing a battle hit, trajectory or retirement. Disabled when no authorable surface is declared.

## 场景预览与环境光

<a name="static-level-preview-camera"></a>

### Static level preview camera

The optional `levels[id].preview_camera` contract is documented in [scene environment authoring](AUTHORING_ENVIRONMENT.md#level-only-establishing-shot).

<a name="hdr-skies-and-independently-baked-probes"></a>

### HDR skies and independently baked probes

See [the authored HDR/cubemap and mobile budget contract](AUTHORING_ENVIRONMENT.md#authored-hdr-sky-and-baked-environment-reflections)
for optional `levels[id].environment.radiance` and `mobile`, the offline baker,
the Android budget selection, and the independent sample. No Lua signatures
were added for these scene-load JSON options.

<a name="同一场景中的多个-3d-模型"></a>

## 同一场景中的多个 3D 模型

Windows Runner 支持 [用 Lua 同时布置多座模型](AUTHORING_SCENE_MODELS.md)。游戏规则仍由 Lua 自己维护。headless 只验脚本，Android 不承诺这个桌面渲染能力。

- [三维流带 / Flow ribbons](AUTHORING_FLOW_RIBBON.md): flow-ribbons-v1, real world path, pulse, dynamic points and deterministic replay; optional flow-volume-v1 additive volumetric halo (off by default).


可选 UiFrameOptions.cinema_audio 由已存在的 cinema_tick 驱动已注册 show_audio 音轨，默认关闭，既有自适应配乐或短音效不变。见 [Windows 故事音轨与镜头同步](AUTHORING_STORY_AUDIO.md)。


Native story typography, chapter/scrub controls, and optional bounded `cinema_look`: [Narration and camera look-around](AUTHORING_NARRATION.md).

For optional multi-GLB packing, background source reading/residency, authored LODs, and scene-only IDs, see [Windows world-pack authoring](AUTHORING_WORLD_PACK.md). This reuses scene_models; it does not add or change Lua bindings.

Windows cinematic scene models can opt in to per-bone blend and seekable gait with stage_pose, same-tick stage_socket attachments, and movement-driven stage_links ribbons. The original scene_models and battle animation paths remain unchanged when omitted. See [the character stage authoring contract](AUTHORING_CHARACTER_STAGE.md).

Windows show timelines can opt into bounded authored contact events, world-view dust, flagged grass recovery, and depth-tested shoe/hoof imprints with show_footsteps. See [the show footstep contract](AUTHORING_SHOW_FOOTSTEPS.md). No new Lua binding.

Optional Windows presentation data: environment.panorama_cycle keys the HDR sky, visual sun/moon, and bounded runtime diffuse and reflection lighting to the existing day_cycle. environment.directional_shadows enables opt-in native stable directional cascades with PCF. See [celestial lighting](AUTHORING_CELESTIAL_LIGHTING.md); no new Lua method or mobile promise.

Scenes that explicitly opt in to stage_pose.contacts can add four position anchors and one capped gaze on ordinary GLB rigs. Windows desktop capability character-contacts-v1; meter coordinates, bounds, fallback and source example are in [the contact authoring contract](AUTHORING_CHARACTER_CONTACTS.md). Omitted contacts retain the normal stage pose. No gameplay or Android equivalent is declared.

Optional Windows timeline data: `show_audio_v2` uses the existing `cinema_audio` flag and adds authored sentence-end voice changes, bounded wind/bed gain curves, and compatible original Foley stems. See [story audio v2](AUTHORING_STORY_AUDIO_V2.md). No new Lua binding.

## 深度底板与编辑

<a name="desktop-depth-plate-preview"></a>

### Desktop depth-plate preview

Capability plate-compositor-v1 adds optional levels.<id>.plate_show JSON to the Windows desktop arena-only preview. It uses the already public Lua cinema_tick; no Lua signatures, gameplay, native plugin, networking, Android or default rendering behavior changed. Omitted or inactive data uses the ordinary scene; malformed structural metadata is rejected, and invalid image data at graphics load reports a reason and falls back to the ordinary scene. See [authoring and guard limits](AUTHORING_PLATES.md).

Capability water-surface-v2 extends an optional Windows 2.5D plate asset with a matched wet stencil, independent color/optical-depth bottom, shared W3 optical helpers and optional native 3D fish. It uses the existing cinema tick, is preview only, and leaves normal W3 world water and ordinary gameplay unchanged; no new Lua or Android support. See [the author contract](AUTHORING_PLATES.md#opt-in-water-on-a-projected-plate-water-surface-v2).

Capability fountain-jet-v1 adds optional actor-free tube, droplets, impact waves and mirrored geometry to Windows optical-plate preview. Placement and windows are derived from the existing director time; omitted data does not affect runtime games or old W21 rendering. See [the fountain JSON contract](AUTHORING_PLATES.md#fountain-jets-and-cascades-on-optical-water-fountain-jet-v1).
<a name="windows-plate-compositor-foreground-and-editing-w23w24"></a>

### Windows plate compositor foreground and editing (W23/W24)

Optional foreground metadata is plate-foreground-v1: bounded rooted geometry/weather and half-resolution foreground focus. Authored shot transition and film_grade are cinematic-transition-v1 (eight dual-view modes, ticks or BPM; fixed 24 Hz grain). These are opt-in projection presentation data and not new Lua calls; old W20 plates, W21 water, and W22 jets stay compatible. [Authoring](AUTHORING_PLATES.md).

<a name="title-card-v1-editorial-authoring-w25"></a>

### title-card-v1 editorial authoring (W25)
Recipe compiler using the existing UI image/crop/locale fields and authoritative cinema_tick. It emits bounded native Canvas scene overlays, chapters, and UTF-8 bilingual sidecar SRT, not a different native UI or new Lua binding. See [narration authoring](AUTHORING_NARRATION.md).

<a name="windows-w26--w27"></a>

## Windows W26 / W27

Sky-relight is optional in an outdoor depth-plate descriptor: sky_relight schema plate-sky-relight-v1, exact 4096x1024 unsigned linear half-float sky and 8192x1024 ridge RGBA8 lookup, relative .we26 paths within assets, up to eight ordered key records, consistent loop endpoints. It does not modify the Lua VM. One bounded optical horizon correction applies to both image and reflected rays; falling back to the W20/W21 materials doesn't change their pixels.

film-export-v1 is an author CLI over real desktop Replay capture, with [start,stop) in authoritative 60 Hz ticks, exact 24/30/60 cadence, validated PNG sequence, optional bounded RGBA stride, H.264/HEVC, two optional author WAV tracks, ASS/SRT/chapters and SHA-verified manifests. See authoring docs for limits and the offline workflow. No draw-time FFmpeg, Android export, or pre-rendered footage pasted into the scene.

<a name="flat-layer-v1--fx2d-layer-v1-windows-w28"></a>

### flat-layer-v1 / fx2d-layer-v1 (Windows, W28)

Optional **plate_show** paired-image descriptor; fixed-clock independent foreground/background
affines and grayscale mask, seven bounded built-in effects, 1/2/4 sub-samples, no arbitrary
shaders. Old depth plates remain unchanged. See [flat-layer authoring](AUTHORING_FLAT_PLATES.md).

<a name="caption-karaoke-v1-w29"></a>

### caption-karaoke-v1 (W29)

A bounded author JSON/sprite workflow using existing **set_ui_frame** and **show_audio_v2**;
no API-manifest change. See [karaoke captions](AUTHORING_KARAOKE_CAPTIONS.md).

<a name="w30-and-w31-author-tools"></a>

### W30 and W31 author tools

[Style library](AUTHORING_STYLE_LIBRARY.md) is an offline author catalog. [Procedural material library](AUTHORING_PROCEDURAL_MATERIALS.md) adds fifteen opt-in kernels on the existing Windows authored flat-camera effects schema. Both leave Lua bindings unchanged.

<a name="billboard-card-world-w32-windows"></a>

### Billboard card world (W32, Windows)

Optional level world_cards and bounded external cards_file run on the authored 3D timeline. See [Windows billboard worlds](AUTHORING_CARD_WORLDS.md). No new Lua binding or change to the W1 static instance pool.

**Cloud sea and fog banks (Windows OpenGL)**: optional level cloud_sea (schema cloud-sea-v1) on the same 3D timeline. Verify cloud-sea-v1 using --build-info; provides camera-following common-edge grids, deterministic tick-driven noise/displacement and up to three local world-space fog banks. Omitted/disabled preserves the original sky and fog. Invalid/absent night texture uses procedural tint; malformed/escaping JSON paths are rejected. See [cloud sea authoring](AUTHORING_CLOUD_SEA.md) for units, bounds, platform support, repro and fallback. No new Lua signature.

**World style fronts (Windows OpenGL)**: optional 3D level style_front (style-front-bloom-v1) shares a deterministic four-palette field across native cards, clouds, fog, sky, water and unlit particles. See [author guide and bounded JSON contract](AUTHORING_STYLE_FRONT.md).
