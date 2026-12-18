# WaterEngine 公开 API 参考

面向使用 **Lua 5.4、JSON 和授权资产**制作游戏的人。这里介绍已实现的作者接口、使用方法和边界，不是发行清单。完整参数、返回类型和数据字段见自动生成的 [Lua 签名表](LUA_API_SIGNATURES.md)。Lua 签名唯一来源是 [api_manifest.json](../src/script/api_manifest.json)；JSON 与 CLI 查对应解析器和验收说明。

## 目录

- [开始一个项目](#开始一个项目)
- [平台和版本](#平台和版本)
- [Lua 接口](#lua-接口)
- [JSON 配置](#json-配置)
- [Windows Runner 与 SDK](#windows-runner-与-sdk)
- [边界与维护](#边界与维护)

## 开始一个项目

最小项目包含 `game.json` 和 `scripts/main.lua`。以下例子不需要 native 模块、GLB、编译器、Blender 或 Python：

~~~json
{
  "schema": 1,
  "id": "hello_water",
  "title": "Hello WaterEngine",
  "entry_script": "scripts/main.lua",
  "window": { "width": 1280, "height": 720 }
}
~~~

~~~lua
function on_sim_summary(state)
    assert(engine.set_hud_state(
        "Hello WaterEngine", "Lua project running", 1,
        "", 0, "", "", "", false))
end
~~~

用预构建 Windows Runner 启动：

~~~powershell
.\engine\waterengine_runner.exe --game .\hello-water --headless --ticks 3
.\engine\waterengine_runner.exe --game .\hello-water
~~~

在 `game.json` 加 `"flow_script": "scripts/flow.lua"` 后，流程脚本可在同一 Lua Host 定义 `on_runner_update(state,input)`，用来画页面和响应输入。入口脚本与流程脚本分开；不要在同一回调反复创建/请求资源。可直接参考 [Lua SDK 模板](../templates/lua-game/game.json) 和 [纯作者环境预览](../templates/atmosphere-preview/game.json)。

## 平台和版本

| 能力 | Windows 桌面 Runner | Windows 无头 | Android / 其它宿主 |
| --- | --- | --- | --- |
| 项目配置、Lua 状态和流程请求 | 可用；原生对局需显式 `--native` 和兼容插件 | 可检验状态/拒绝，不绘制 | 以该宿主已接入口为准；不能从 ZIP 或构建成功判断真机 |
| Lua Canvas、路由、滚动 | 绘制和输入有实窗夹具；[缩放和命中](AUTHORED_UI_SCALING.md) | 只检查 API 合同、逻辑/拒绝 | 有独立 [共享表面协议](AUTHORED_UI_SURFACE.md)；不同宿主负责实际绘制/输入。不以桌面 `balanced`、字体、窗口管理或数据验证冒充设备通过 |
| 3D 预览、手势、布料、异步资源 | 合同使用能力探针；需同构建 Runner/材质包，见 [预览说明](RUNNER_PREVIEW_INSPECTION.md) | 绑定可接受参数，不会运行真实 GPU 或物理指针 | 未声明桌面同等能力；Android Player 的纯场景预览、镜头/VFX 不是桌面同路线 |
| 环境、镜头、GLB 动画、确认反馈、录制 | 由桌面项目资源与宿主消费 | 请求成功不代表有画面/声音；可核对局状态 | 不给出 Android 真机等价承诺 |
| 桌面窗口配置、拖拽 slider | 源码/签名表可出现进行中的接口。对没有验收的构建，保持默认窗口与普通按钮；不保证它已在 SDK 发行 | 不用作显示能力探针 | 不视作支持 |

**版本约定。** 签名表的 manifest schema 和 Lua 版本不是 Runner 产品版本。冻结测试同时记二进制、配套材质/插件、项目和回放标识。可选能力检查函数存在，再比较版本；候选字段出现在生成表不等于稳定发行。公开参考的常用兼容探针：`ui_layout_version()`、`preview_pointer_version()`、`preview_stream_version()`、`material_fabric_version()`（本文提到的对应能力用 `>=1`）。未验收的桌面窗口候选宜探测 `input.desktop_window`，不可返回时隐藏入口；按钮 slider 和 `ui_event.kind=5` 同属此处标记的**候选**，仅靠 Lua 类型不能证明输入路由通过。

## Lua 接口

### 回调、类型与结果

- 最小模板用 `on_sim_summary(SimSummary)`。比赛 HUD 作者可用 `on_hud_update(SimSummary,CameraHudInput)`；菜单/对局流程用 `on_runner_update(RunnerState,RunnerInput)`。传入的是宿主报告，不直接写权威实体或模拟。键按下、UI 帧、角色动作年龄和模拟 tick 不是同一个时钟。
- 写入/请求一般返回 `true,nil` 或 `false,reason`；读取失败通常 `nil,reason`。部分历史绑定在**参数类型错误**时直接抛 Lua 错（如 `play_anim`、`read_json`、`spawn_vfx`），不是所有错误统一返回。示例遇错要断言或显示原因；不要用返回 true 证明资源已经提交、播放或完成加载。
- 引擎全局为只读接口。开放的库是基础、table、string、math、utf8；无 `io/os/package/debug/require`，不加载外部可执行片段。需要 UI 助手时，在开发期按 [模板说明](../templates/lua-game/README.md) 合并源 Lua；这不是运行时插件加载接口。

### 画布、输入和预览

`set_ui_frame(commands,hide_legacy,options)` 提交有序画布命令，1–128 条。画布默认设计尺寸 **1280×720**；窗口逻辑点、framebuffer 像素、设计单位各不等同。交互 ID **1–255**；颜色数值为 RGBA（或 `#RRGGBB[AA]`），与 JSON 的 24bit RGB 区分。可从 [缩放说明](AUTHORED_UI_SCALING.md) 查 `fit/balanced`、`safe/viewport`、裁切、选择和列表；图片引用已登记的 asset ID 而非任意文件。使用每页不同且页内稳定的 `layout_id`。

~~~lua
local count = 0
function on_runner_update(state, input)
    local e = input.ui_event
    -- 用同一激活来源；不要再把兼容 menu_item 算成第二次激活。
    if e and e.kind == 3 and e.id == 1 then count = count + 1 end
    assert(engine.set_ui_frame({
        {kind="button",id=1,focus=true,x=32,y=32,w=260,h=50,color="#30465EFF"},
        {kind="text",x=48,y=38,w=224,h=38,size=20,text="Count: "..count,color="#FFFFFFFF"}
    }, true, {layout_id="example_counter"}))
end
~~~

`kind=1/2/3/4` 是 focus / press / activate / cancel。焦点可用于高亮，不等于提交。出界松开、旧布局取消、禁用按钮不是激活；一个非法命令会拒绝整份 UI 帧，检查 `invalid_ui_command` 等诊断。握住的战斗键也不因为 UI 键变动而获得新边沿。需要局部禁用战斗输入用 `block_battle_controls`，不把它当模拟暂停。`set_hud_state` 是旧基础 HUD（HP/Mana 比值 0–1）；`set_menu_state` 是旧行式选择；新多页用画布。

预览用 `preview_arena` / `preview_fighter`，不启动模拟。异步预览需同时用 `preview_fighter` 与 `preview_deferred`；阅读 `input.preview_visible_fighter` / `preview_failed_fighter`，不要把目标与实际呈现混为一体。设为不同 `preview_epoch` 可清同场 cue，不强制重载模型；`preview_paused` 的暂停是预览粒子年龄，不是比赛。指针与布料详细输入、范围、老版退化见 [预览说明](RUNNER_PREVIEW_INSPECTION.md)。


#### Windows 设置候选：窗口握手和拖条

Windows 隔离候选已有窗口化模式 **1600×900 提交并回到 1280×720**，以及拖条事件、取消、保存再开验证。未据此验收可见无边框全屏的实际尺寸、所有失败路径或其它宿主，也不宣布 SDK/正式游戏已包含这些接口。

- 仅在 `input.desktop_window` 存在时显示窗口配置。一次性提交 `UiFrameOptions.desktop_window`：非零 32 位 `serial`，加 `fullscreen`；窗口化需要 `width`、`height`（输入边界为 640–7680、360–4320），无边框全屏则不传宽高。等待相同 `serial` 的反馈，检查 `error`、实际逻辑宽高和 `pixel_width/pixel_height`；不能把请求通过或 SDL flag 等同实际尺寸。可用最大宽高由宿主反馈。
- 在已验证同版中，稳定 `layout_id` 配 `kind="button",slider=true,value=0.0..1.0`。拖动事件 `ui_event.kind=5` 携带 `value`，不是 `activate/menu_item`；应用持续变化但仅对提交动作做保存。对于没有功能证据的旧版，退化为两枚普通按钮，不赌未知字段会被忽略。


### 项目数据与保存

`read_json` 读取项目根内安全相对 `.json` 原文（≤1 MiB）；`read_json_table` 解析严格 JSON 对象/数组，数组索引从 1 开始。作者数据用整数、布尔、字符串、表；不要把小数或 `null` 当成必填的稳定 DTO 值。越界、缺失与无效数据会给 `unsafe_or_*`、`json_read_failed` 或 `invalid_json` 等诊断；可在初始化读一次，不要在绘制时反复 IO。

`engine.read_json_table` 支持单键对象 `{"$ref":"child.json"}`，相对当前文件，支持项目内父目录，不支持片段或跨项目；循环、越界、缺文件、非法引用返回 `invalid_json_ref`（Runner 配置报具体文件和 JSON 路径）。原文接口 `engine.read_json` 不展开。Windows / Android 共用加载器源码，本次验证为 Windows。新旧版能力可在测试项目中用一个最小引用文件探测；规则、限制、作者工具与可运行正反例见 [JSON authoring](../tools/inspector/JSON_AUTHORING.md#runtime-semantics) 和 [runner.json_refs](../tests/game_runner.cmake)。


`save_kv(slot,payload)` 是本地存档槽（字符串≤64 KiB，无换行）；用 `load_kv` 读回。宿主必须配置保存位置，测试用独立 `--save-dir`。`save_kv_corrupt_or_missing` 目前不区分首启与损坏；使用中立的默认值提示，不自动删用户存档。这是带校验的本地保存而非云存储、秘钥仓库或公开存档格式。

### 对局请求与提示

`start_match(p1,p2,level_id,mode,cpu?)` 的角色为已注册正整数 ID、模式 `versus/practice`、CPU 1–4（缺省 3/1）；实际规则由提供方决定。`restart_match`、`return_to_menu`、`pause_match` 都是流程请求。仅在流程运行中可入队，每帧至多一次；等待下次 `RunnerState.mode/phase/round/paused/error`，不能预先宣布成功。纯 Lua 项目的按钮能工作，但尝试 start_match 仍会被无 native 提供方明确拒绝。`load_level` 是入口场景请求，不替代开局/选场；`emit_hint` 和 `get_entity_health` 属已有基础引导/实体读法，后者仅接受宿主提供的有效句柄和代数。

[战斗 HUD 数据](RUNNER_COMBAT_HUD.md)：可选的本机输入席、角色头顶/身体投影和按受击席分组的权威连段。老宿主及没有提供方的模式可不返回这些字段。

### 镜头、动画、音频与 VFX

- `set_camera_cue(shake,fov_delta_deg,duration_ms,options?)`：基本时长毫秒 0–60,000，FOV 以度；绝对/相对镜头的点位是世界米，导演选项用表现 ticks。先验证你的场景是否实际消费；不用于改玩家方向或碰撞。[镜头/输入 JSON](RUNNER_DESKTOP_CONTROLS.md)
- `play_anim(actor_id,clip_name,fade_ms,options?)`：淡入 0–5,000ms，片段起终为 0–1 且起点小于终点，速度倍数 0.01–8；具体角色命名和座位由消费方说明。不能从 clip、淡入或图片推断命中、击停、根位移或规则。
- `set_audio_mix(bgm,sfx,muted?)`：两项增益 0–1，省略 `muted` 保留已有状态。`play_audio_cue(cue_id,volume)` 用登记 ID，音量有限值并裁到 0–1。实际混音和缺失资源另验。
- `spawn_vfx(id,x,y,z,yaw)`：米、Y 向上，yaw 弧度；每次 drain 前最多 128 请求，渲染池更小。Lua 预览提示在激活边沿发一次。真实战斗命中用提供者稳定事件和 JSON `combat_feedback` / `skill_feedback`，不要 Lua 再发同一击。定位 fallback 可能是视觉挂点/座位估计，不是权威接触点。[效果与验收](RUNNER_PRESENTATION_EFFECTS.md)

## JSON 配置

新建 3D 项目可使用 [3D Studio 模板与渲染档](STUDIO_3D_PROFILE.md)。`game.json.render_profile` 为可选的版本化 JSON 项目配置，未声明或写 `"legacy"` 都保留原宿主行为；新版 Windows Runner 用 `studio-render-profile-v1` 标识，并另以 `scene-tonemap-v1`、`scene-view-effects-v1`、`scene-irradiance-sh-v1` 标识 `environment.tonemap` / `environment.effects` / `environment.radiance.irradiance` 等高档位成像字段（默认档位 `studio-hero-v1`，详见 [STUDIO_3D_PROFILE.md](STUDIO_3D_PROFILE.md)）。Android 只消费现有场景的保守资源上限，未声明桌面试件、后期或真机等价。该项没有新增 Lua 绑定。

**桌面动作特效：** [action_effects](RUNNER_PRESENTATION_EFFECTS.md#action-attached-effects-desktop-native-match) 将已登记的通用特效挂到权威动作槽及动作帧；`action-slash-bundle-v1` 支持共享三弧形状及可选作者透明度，旧缺省不变。可选 [action_effects_authority](RUNNER_PRESENTATION_EFFECTS.md#optional-authority-aligned-melee-edge) 从只读匹配插件同步真正的范围和有效窗，缺能力时只保留余光；不把渲染或输入反推成命中，不改战斗规则。Android 未接此绘制桥。
- Character projectile_effects optionally binds live per-skill native projectiles to bounded authored sprite atlases; older providers retain their previous display. See [projectile sprites](RUNNER_PRESENTATION_EFFECTS.md#live-projectile-sprites-desktop-native-match-optional).

| 文件 / 字段 | 合同与例子 |
| --- | --- |
| `game.json` schema 1 | 必需 `id/title/entry_script/window`；窗口宽高整数 1–8192。可选 `default_level`、`flow_script`、`presentation`、`desktop_controls`、`touch_layout`。路径均为项目内相对路径。`match_module/match_recipe/match_catalog` 指接入提供者，不在作者包嵌入任意本机插件。 [最小项目](../templates/lua-game/game.json) |
| 由 `presentation` 指向的 JSON，schema 1 | 投影/外观/声音的数据注册：`levels`、`characters`、`ui_images`、`effects` 及按需引用。建议看现成 [环境模板](../templates/atmosphere-preview/presentation.json)，不要从另一项目直接复制材质名字或资产。 |
| `levels[id].environment` | 三色 `sky_gradient` 与可选线性 `distance_fog`，颜色十进制 sRGB 24bit、距离厘米，0 ≤ start < end ≤ 100000；不承诺动态天气、天球贴图、阴影与反射。另可选 `exposure_tenths_ev`（−120…120）、`tonemap`（`aces`/`agx`/`filmic`/`pbr_neutral`）、`effects`（AO/SSR/TAA/DoF/Vignette/Dithering/阴影类型与半影；Windows 可选场景级 FXAA）与 `radiance.irradiance`（3 波段辐照度 SH JSON），详见 [环境参数](AUTHORING_ENVIRONMENT.md) 与 [3D Studio 档位](STUDIO_3D_PROFILE.md)。 |
| `levels[id].environment.pbr` | Windows opt-in GLB metallic-roughness scene materials, key/ambient lights and up to four local lights; Toon remains the default. `shadow_map_size` 允许 0/256/512/1024/2048；提供 `radiance.irradiance` 时 `ambient_lux` 表示平均漫反射照度标尺。 [PBR authoring](AUTHORING_ENVIRONMENT.md#opt-in-desktop-pbr-scenes). |
| `material_overrides` | 对明确唯一的原 GLB 槽名调色；`tint_rgb/emissive_rgb` 用 24bit RGB，`emissive_strength_percent` 0–500。保留原纹理/alpha，发光不是照亮周边；不支持把任意 shader 塞进项目运行。[槽及座位约束](RUNNER_DESKTOP_CONTROLS.md) |
| `effects[id]` 与 `combat_feedback` | 例如 `{"shape":"ring","rgb":7399118,"size_cm":190,"life_ticks":18,"rise_cm":30}`；配方尺寸/抬升用厘米，寿命用 60 Hz 表现步。确认反馈的事件来源和队列另见 [效果说明](RUNNER_PRESENTATION_EFFECTS.md)。 |
| `camera.seat_follow`／`desktop_controls` | Windows 已实现的选用场景镜头输入/显示协议见 [桌面控制](RUNNER_DESKTOP_CONTROLS.md)。相机距离 cm、角度 deg，根锚某些字段为 mm（以字段名为准）。镜头可选字段存在不代表任一既有游戏默认启用；保持旧模式/回放，不用段落渲染偏移改变权威输入。 |
| `levels[id].camera.occlusion` | Optional Windows desktop local-seat foreground fade. Only explicitly named stand-alone GLB nodes with an authored blend variant can fade; no simulation or collision changes. [Configuration and validation](RUNNER_DESKTOP_CONTROLS.md#optional-local-player-camera-occluders-windows-desktop) |

## Windows Runner 与 SDK

| 用法 | 支持状态及注意 |
| --- | --- |
| `--ui-preview` | 独立作者模式，浏览正式界面的登记样例；不启用私有运行时、联机或存档。详见 [界面预览](AUTHOR_UI_PREVIEW.md)。 |
| `--game <目录>` | 运行已有项目，目录内有 `game.json`；`--help` 查你手中构建支持的语法。 |
| `--headless --ticks N` | 1–10,000 固定步，检查入口与脚本，无图形/声音输出证明。`--desktop-smoke` 是另一路桌面三帧检查，二者不要同用。 |
| `--native` | 只选可信兼容模块；项目需声明 `match_module/default_level`。不通过 Lua/JSON 运行任意 DLL 位置。 |
| `--headless --flow-replay <file>` 或 `--desktop-flow-replay <file>` | 项目声明 `flow_script` 才能用。原生对局输入另用 `--native --headless --replay` 或 `--native --desktop-replay`；不要混搭两个回放时钟。 |
| `--capture-replay <已存在的空目录>` | 桌面回放输出；`--capture-from-step` 是零基回放步，不是比赛 tick；`--capture-count` 限写图数。`--capture-ui-input` 仅桌面流程回放，`--capture-physical-input` 另需 native；两者均为 QA 夹具，不是游戏公开输入注入接口。 |
| `--frame-timing <新.csv>` | 桌面回放无截图采集时使用，CSV 记录提交前 CPU、显式同步返回与提交间隔，不是 GPU 硬件计时/手机性能。 |

打包用 [SDK 模板说明](../templates/lua-game/README.md) 与 `scripts/package_game.ps1`。SDK 下的作者模板已把说明放到 SDK 根；从**源码 checkout** 制包时先准备只含 Lua、JSON 和授权资产的项目目录，不把模板里的开发 README 当项目资产。预构建 SDK 无 LuaLS 时才用 `-SkipLuaCheck`，不省略运行验收。离线 Blender 工具是制作流程，不是玩家或 Lua 运行依赖。引擎自带的离线电影渲染器 `waterengine_pathtrace.exe`（CPU 路径追踪，独立可执行文件，不参与实时渲染、手机端或打包）用于物理参考与静态成片，用法见 [离线路径追踪器](OFFLINE_PATHTRACER.md)。插件 C ABI 在 `include/waterengine/runner/match_module.h`，给集成人员单独查，不是作者 Lua API。

## 边界与维护

私有游戏的专有角色/配置、战斗规则、回滚/联机协议、终端工具内部结构、日志格式和 QA 夹具，不因能被引擎读取便成为公共接口。共享文档用授权合成示例；私有 Blender 工具不进入公共源码包。

新增、改变或弃用公开行为时，同一改动更新本页或其对应专题，附最小示例、成功和拒绝/降级测试，标明版本、平台和单位。Lua 签名改 manifest 后运行两个生成脚本；不要改生成文件。验收：

~~~powershell
.\scripts\sync_lua_api.ps1 -Check
.\scripts\sync_public_api_docs.ps1 -Check
.\CheckLua.cmd -VerifyNegatives
~~~

自动门验证签名表与源 manifest 完全一致并拒绝人为漂移；功能语义、JSON/CLI 覆盖和设备验收仍由实现测试及评审把关。详见 [仓库开发规则](../AGENTS.md)。


### Local direct matches (optional Windows provider)

This opt-in mode opens **one two-seat session on IPv4 loopback only**. It is not a two-PC LAN, public address, discovery, matchmaking, account, or reconnect API. Windows requires an existing native match provider with both symbols in [`match_direct.h`](../include/waterengine/runner/match_direct.h); a provider without them fails explicitly rather than starting an offline or CPU match. Existing projects and mobile builds are unchanged.

```powershell
# Two terminals, same project/provider, default level, roster, port and code;
# use different fresh save directories, outside your normal player profile.
.\waterengine_runner.exe --game .\project --native --direct-match host 4056 532416 1 2 --save-dir .\qa\seat1
.\waterengine_runner.exe --game .\project --native --direct-match join 4056 532416 1 2 --save-dir .\qa\seat2
```

The port is 1024–65535 (IPv4 `127.0.0.1` only), room code is 1–999999999 (a session correlator, not a password), and roster IDs must exist in the presentation. A project also needs `flow_script` and `presentation`. The native status supplies the actual local seat (host `1`, join `2`); use existing Lua `state.mode == "direct"` and `state.local_seat` rather than guessing from the camera or roster. `state.phase` can be `direct_waiting`, `direct_peer_left` or `direct_failed`, or the ordinary confirmed `fighting`, `p1_win`, `p2_win`, `draw`. For `direct_failed`, `state.error` identifies opener failure, selection mismatch, timeout, protocol error or remote close via the `direct_*` reasons. Leaving is a UI-to-menu command, not a win. Do not call `start_match`, `restart_match` or `pause_match` during direct play; open and join a fresh session for another direct game. No new Lua signatures are needed.

`--headless --flow-replay <tape>` or `--desktop-flow-replay <tape>` are controlled test modes. Only a direct flow replay accepts `--direct-test-delay-ms` (0–250 ms applied to that process's outgoing traffic) and `--direct-test-start-hp`. Setting delay to `150` on both sides adds about `300` ms to the round trip before application polling and scheduling. App RTT and input-to-render **submission** logs are host telemetry, not physical display latency or a minimum supported network quality. The base read/step publishes confirmed game state, not the provider's predicted frontier. Direct active animation visual sampling uses confirmed action age when exported by the provider; a local camera and terminal playback are presentation, not authoritative state.
#### Application-authored loopback menu

On Windows, an explicit `--local-direct-ui` may authorize a native flow project to open a loopback match from Lua. Ordinary projects without the switch keep the field false and cannot open a socket through this API. `state.direct_available` indicates the host permits this mode; if the selected provider lacks its required ABI, the open still fails visibly. In a menu callback, pass the same address, port, roster and level on both clients; select roles independently. There is no player-facing room code. The earlier explicit CLI is supported for repeatable QA, not a replacement for a project's menu.

```lua
-- Typical menu callback after actually activating Host or Join.
if state.direct_available and engine.start_direct_match and clicked_join then
    local ok, err = engine.start_direct_match("join", "127.0.0.1", 4056, 1, 2, "starter_arena")
    -- ok only enqueues a request: await state.mode/phase for actual connection;
    -- err describes rejected arguments or an unavailable request slot.
end
```

`start_direct_match(role, address, port, p1, p2, level_id)` accepts only `"host"` or `"join"`, the literal IPv4 `"127.0.0.1"`, integer port `1024..65535`, character IDs `1..65535`, and an authored level identifier. The binder rejects a non-loopback address (`direct_loopback_required`), wrong types/ranges (`invalid_direct_arguments`, `invalid_direct_selection`), or an unavailable update slot (`runner_request_unavailable`). Runner additionally requires native authored flow, display data, a suitable module and no active match. The return value means requested, not connected. `return_to_menu()` closes the current provider instance. No sockets from ordinary Lua without the host flag, and no host flag or public address on Android.

An optional `we_read_match_direct_startup_v1` reader may provide a single local, pre-contact skeleton sample for one speculative input. A desktop provider may omit it. The renderer applies it only to the local actor between confirmed effect resolution and frame submission, then restores confirmed bones. It does not change authoritative action serial/age, movement, camera, HP/mana, hit/guard/Hitstop, attached combat VFX, audio, Lua event streams, or results. `--direct-test-no-startup` suppresses this visual-only layer in direct flow replays for A/B diagnostics. The same-match confirmed state must not change when it is suppressed; speculative input-to-submission and authority-to-submission are distinct metrics. Console labels are diagnostic only.
#### Authenticated application-provided peer relay

Existing native-flow projects may optionally supply `we_create_match_peer_relay_v1` and the same direct read/destroy API. Nothing is enabled by default. `--peer-relay host|join <numeric-peer> <16-lowercase-hex-build-tag> <p1> <p2>` is a Windows developer launch contract for an explicitly chosen authenticated peer. It requires `--native`, an authored flow/presentation and a separate `--save-dir`; mutually exclusive with the loopback CLI/menu, smoke, headless, replay, capture and artificial-latency options. The host validates role, identity and content before entering the same confirmed match flow. Missing ABI or unavailable provider is explicit; never silently selects offline, CPU or another transport. The tag binds the same full application build chosen by the trusted launcher via its initial 64-bit prefix; it is not a credential. The engine accepts an opaque platform identity and does not load a particular SDK.

Lua receives existing `state.mode == "peer_relay"`, direct waiting/error/result phases and authoritative `local_seat`; `return_to_menu()` tears down the connection. `direct_relay_unavailable` means no verified relay match is available. No directory listing, accounts, platform configuration, matchmaking, teammate consent or dedicated server allocation is supplied by this API; those belong to the application. No new Lua function or DTO signature. An end-to-end session requires the platform's actual authentication and current developer entitlement. The generic ABI has no simulated account or switch that bypasses either check.
### Static level preview camera

The optional `levels[id].preview_camera` contract is documented in [scene environment authoring](AUTHORING_ENVIRONMENT.md#level-only-establishing-shot).

### HDR skies and independently baked probes

See [the authored HDR/cubemap and mobile budget contract](AUTHORING_ENVIRONMENT.md#authored-hdr-sky-and-baked-environment-reflections)
for optional `levels[id].environment.radiance` and `mobile`, the offline baker,
the Android budget selection, and the independent sample. No Lua signatures
were added for these scene-load JSON options.

### Frame-rate overlay and level ambience

- Set game.json `"frame_rate_overlay": true` to enable a right-corner, non-interactive overlay on Windows and Android. Optional Boolean, false by default; it does not change match rules, game ticks, UI input, save data, refresh rate or resolution. F10 toggles the active Windows session. The Android development intent extra `waterengine_frame_rate_overlay` overrides the JSON value.
- `FPS` means the backend reported actual display-present timestamps. `GPU FPS` means the intervals between completed GPU frames, not GPU execution time; `SUB FPS` falls back to successful frame submissions, not monitor output. `--` means collecting or no current sample. The rolling P95 is an interval in ms, not minimum FPS. The native overlay never treats fixed simulation ticks, smoke runs or screenshot counts as real FPS.
- For a desktop measurement with repeatable inputs and no readback, run `--desktop-flow-replay <file> --paced-fps-replay`. It does not combine with `--headless`, smoke, pixel capture or `--frame-timing`. The normal pacing still applies; FPS is measured from its actual timestamps. `RUNNER_FPS` reports the timestamp source, phase, map, size, interval count, FPS, P95 and worst measured interval. Record the timestamp source before comparing platforms.
- Optional `levels[id].ambient_animation` names one unique animation embedded in that level's GLB. It loops only as presentation, and resets on level reload. It does not create a collider or act as a fight signal. See the [small authored example](AUTHORING_ENVIRONMENT.md#animated-stage-practicals-and-timing).

### Windows landscape touch preview and authoritative movement

- Run `waterengine_runner.exe --game <project> --native --mobile-touch-preview` on Windows to use the same authored project, native match and render path with a simulated landscape touchscreen. Off by default, not a headless option, not the Android runtime or an Android package. Authored UI takes priority over the controls; a menu/modal, focus loss or layout change clears transient input. This does not change game rules or require touching the normal desktop profile.
- The preview reads `game.json.touch_layout` or `data/touch_layout.json`, a project-contained strict JSON file up to 64 KiB. A schema-1 example is in `templates/lua-game/data/touch_layout.json`. The required `modes` maps menu/versus/practice/online/paused/result to IDs in `layouts`, and each layout lists IDs in `groups`, with at most 24 controls and no repeated action in one mode. Pad centers are integer thousandths of the safe area (0–1000); radius is in thousandths of the short safe side (25–200). Optional dead zone 0–600 (default 160), gutter 0–100 (default 18); if present, orientation is `landscape`. Missing/bad file, IDs, or bounds reject preview rather than defaulting to a different game. Android reuses the same supported layout/actions and applies platform safe insets.
- Schema 1 optionally supports the [floating stick, short-edge anchors and touch image IDs](AUTHORING_TOUCH.md) on Windows touch preview and the Android project source. Without opt-in, existing fixed analog stick and relative centers are unchanged.
- `move` gives an analog stick. A/B/C/Dash/Jump latch native action bits 1/2/4/8/16; projects define what these bits mean. Real touch can move and attack simultaneously. The Windows mouse's left click/drag is one finger. In live battle, hold Ctrl while dragging/releasing the stick, then click a pad to simulate a second finger; release Ctrl to neutralize the stick. A free drag in battle looks around. The wheel drives the battle camera through the same separation-to-zoom curve as a pair of free contacts; authored UI scrolling wins when it has focus. Android's two-finger camera zoom uses only unclaimed contacts, but its separate Android camera is not a pixel-identical Windows camera.
- A `--desktop-flow-replay ... --capture-ui-input ... --capture-replay <empty-dir>` fixture can use `touch_down`, `touch_move` and `touch_up` rows with an optional final contact ID 1–8 (default 1). Outside this preview existing desktop input follows its existing path. The mobile preview replay consumes these contact samples instead of fixture battle axes; this permits testing actual movement, skill, modal and camera routing from the same entry point. CTest `input.touch_preview` tests dead zone, capture, simultaneous controls, true pinch/wheel equality, cancel, invalid radius and unsupported schema.
- `input.touch_preview` is true on this Windows preview and the Android touch host, absent for a normal desktop session. `state.p1_motion` and `state.p2_motion` are optional native simulation snapshots. The `x,z` fields are signed world coordinates in 6,000 fixed units per metre; `y`, `grounded` and `locomotion` are present only when the corresponding optional motion provider has actually supplied the field for that tick and round. The locomotion integer uses the public `WE_MOTION_*` enum (0–9 for unknown/idle/walk/run/jump start/air/land/back walk/back run/flight). No keyboard input is used as proof of motion; when no native match exists the table is absent. Lua can make movement-based tutorial gates optional for providers without height/locomotion.


## 同一场景中的多个 3D 模型

Windows Runner 支持 [用 Lua 同时布置多座模型](AUTHORING_SCENE_MODELS.md)。游戏规则仍由 Lua 自己维护。headless 只验脚本，Android 不承诺这个桌面渲染能力。
