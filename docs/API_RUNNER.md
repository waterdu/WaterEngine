# Windows Runner、作者工具与原生 C ABI

[公开 API 总览](PUBLIC_API.md) · [上手手册](GETTING_STARTED.md) · [Lua](API_LUA.md) · [项目与场景](API_PROJECT.md) · [Runner 与原生 C ABI](API_RUNNER.md)

这里查启动、预览、回放、导出、计时和原生插件接入。引擎源码用 C++20；对游戏开发者公开的是这里列出的作者接口和原生 C ABI，不承诺整个内部 C++ 类型或某个平台 SDK 为稳定插件接口。

## 按任务找

- [运行、录制和计时](#windows-runner-与-sdk)：先用手中构建的 `--help` / `--build-info` 确认可用选项；录制和计时分开。
- [原生插件与对局提供方](#原生提供方与-c-abi)：可信模块、只读时钟、可选的本机直连和应用方中继。
- [触控输入预览](#windows-landscape-touch-preview-and-authoritative-movement)：Windows 模拟与 Android 实机分开验收。
- [帧率来源与环境动画](#frame-rate-overlay-and-level-ambience)：显示、GPU 完成、提交的读数区分。
- [打包与作者离线工具](#作者离线工具)：动画候选、纹理预算和成片导出入口。
- [支持范围与文档检查](#平台和版本)：能力探针、版本、维护。

<a name="windows-runner-与-sdk"></a>

## Windows Runner 与 SDK

| 用法 | 支持状态及注意 |
| --- | --- |
| `--ui-preview` | 独立作者模式，浏览正式界面的登记样例；不启用私有运行时、联机或存档。详见 [界面预览](AUTHOR_UI_PREVIEW.md)。 |
| `--game <目录>` | 运行已有项目，目录内有 `game.json`；`--help` 查你手中构建支持的语法。 |
| `--headless --ticks N` | 1–10,000 固定步，检查入口与脚本，无图形/声音输出证明。`--desktop-smoke` 是另一路桌面三帧检查，二者不要同用。 |
| `--native` | 只选可信兼容模块；项目需声明 `match_module/default_level`。不通过 Lua/JSON 运行任意 DLL 位置。 |
| `--headless --flow-replay <file>` 或 `--desktop-flow-replay <file>` | 项目声明 `flow_script` 才能用。原生对局输入另用 `--native --headless --replay` 或 `--native --desktop-replay`；不要混搭两个回放时钟。 |
| `--capture-replay <已存在的空目录>` | 桌面回放输出；`--capture-from-step` 是零基回放步，不是比赛 tick；`--capture-count` 限写图数；`--capture-stride` 1..8（默认 2，仅与 `--capture-replay` 合用；`--capture-stride 1` 每回放步写一张 PNG，能力标识 `replay-capture-stride-v1`）。`--capture-ui-input` 仅桌面流程回放，`--capture-physical-input` 另需 native；两者均为 QA 夹具，不是游戏公开输入注入接口。 |
| `--frame-timing <新.csv>` | 桌面回放无截图采集时使用，CSV 记录提交前 CPU、显式同步返回与提交间隔，不是 GPU 硬件计时/手机性能。 |

打包用 [SDK 模板说明](../templates/lua-game/README.md) 与 `scripts/package_game.ps1`。SDK 下的作者模板已把说明放到 SDK 根；从**源码 checkout** 制包时先准备只含 Lua、JSON 和授权资产的项目目录，不把模板里的开发 README 当项目资产。预构建 SDK 无 LuaLS 时才用 `-SkipLuaCheck`，不省略运行验收。离线 Blender 工具是制作流程，不是玩家或 Lua 运行依赖。这个 Windows Runner 包不包含独立 CPU 路径追踪器、Blender 或其他离线工具。插件 C ABI 在 `include/waterengine/runner/match_module.h`，给集成人员单独查，不是作者 Lua API。

<a name="原生提供方与-c-abi"></a>

## 原生提供方与 C ABI

入口头文件：[match_module.h](../include/waterengine/runner/match_module.h)；可选直连的 ABI 见 [match_direct.h](../include/waterengine/runner/match_direct.h)。不从游戏项目加载任意 DLL。

The optional native provider export `we_read_match_clock_v1` in [match_module.h](../include/waterengine/runner/match_module.h) supplies a read-only presentation clock. On success (return 0), provide `struct_size`, `round` and `tick` matching the confirmed frame, `combat_tick <= tick`, `freeze_remaining <= 600` fixed steps, and a zero `reserved` field. A missing export, invalid values or a stale frame preserves legacy behavior. Lua receives the optional `state.combat_tick` (fixed steps at 60 Hz), for elapsed timers; `state.tick` retains its established network/frame meaning. A genuine confirmed perfect-dodge event can use a bounded, forward-only local clip sampler during an authoritative hold. It does not advance world transforms, input, projectiles, or collision. No gameplay policy or network mode is added by the clock.

<a name="local-direct-matches-optional-windows-provider"></a>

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
<a name="application-authored-loopback-menu"></a>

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
<a name="authenticated-application-provided-peer-relay"></a>

#### Authenticated application-provided peer relay

Existing native-flow projects may optionally supply `we_create_match_peer_relay_v1` and the same direct read/destroy API. Nothing is enabled by default. `--peer-relay host|join <numeric-peer> <16-lowercase-hex-build-tag> <p1> <p2>` is a Windows developer launch contract for an explicitly chosen authenticated peer. It requires `--native`, an authored flow/presentation and a separate `--save-dir`; mutually exclusive with the loopback CLI/menu, smoke, headless, replay, capture and artificial-latency options. The host validates role, identity and content before entering the same confirmed match flow. Missing ABI or unavailable provider is explicit; never silently selects offline, CPU or another transport. The tag binds the same full application build chosen by the trusted launcher via its initial 64-bit prefix; it is not a credential. The engine accepts an opaque platform identity and does not load a particular SDK.

Lua receives existing `state.mode == "peer_relay"`, direct waiting/error/result phases and authoritative `local_seat`; `return_to_menu()` tears down the connection. `direct_relay_unavailable` means no verified relay match is available. No directory listing, accounts, platform configuration, matchmaking, teammate consent or dedicated server allocation is supplied by this API; those belong to the application. No new Lua function or DTO signature. An end-to-end session requires the platform's actual authentication and current developer entitlement. The generic ABI has no simulated account or switch that bypasses either check.

## 帧率与触控

<a name="frame-rate-overlay-and-level-ambience"></a>

### Frame-rate overlay and level ambience

- Set game.json `"frame_rate_overlay": true` to enable a right-corner, non-interactive overlay on Windows and Android. Optional Boolean, false by default; it does not change match rules, game ticks, UI input, save data, refresh rate or resolution. On Windows the player overlay counts observed presentations over roughly one second, falling back to successfully submitted frames when the platform does not report presentations. GPU completion and P95 are replay diagnostics, not player FPS. F10 toggles FPS for the current Windows session. In a live direct or peer relay match, a fresh provider-measured RTT may appear independently of FPS. Missing, disconnected and offline readings are hidden.
- Windows graphical Lua example: `assert(engine.set_frame_rate_overlay(true))` shows the FPS counter; `false` hides only FPS. The setting overrides this session's JSON default; persist separately in the game if desired. The strict Boolean setter rejects an argument like `"true"` with `false, "invalid_frame_rate_overlay_type"` and returns `false, "frame_rate_overlay_unavailable"` on unsupported hosts (headless, Android and editor author preview). Rejection leaves settings unchanged. The Android development intent extra `waterengine_frame_rate_overlay` overrides the JSON value.
- `FPS` means the backend reported actual display-present timestamps. `GPU FPS` means the intervals between completed GPU frames, not GPU execution time; `SUB FPS` falls back to successful frame submissions, not monitor output. `--` means collecting or no current sample. The rolling P95 is an interval in ms, not minimum FPS. The native overlay never treats fixed simulation ticks, smoke runs or screenshot counts as real FPS.
- For a desktop measurement with repeatable inputs and no readback, run `--desktop-flow-replay <file> --paced-fps-replay`. It does not combine with `--headless`, smoke, pixel capture or `--frame-timing`. The normal pacing still applies; FPS is measured from its actual timestamps. `RUNNER_FPS` reports the timestamp source, phase, map, size, interval count, FPS, P95 and worst measured interval. Record the timestamp source before comparing platforms.
- Optional `levels[id].ambient_animation` names one unique animation embedded in that level's GLB. It loops only as presentation, and resets on level reload. It does not create a collider or act as a fight signal. See the [small authored example](AUTHORING_ENVIRONMENT.md#animated-stage-practicals-and-timing).

<a name="windows-landscape-touch-preview-and-authoritative-movement"></a>

### Windows landscape touch preview and authoritative movement

- Run `waterengine_runner.exe --game <project> --native --mobile-touch-preview` on Windows to use the same authored project, native match and render path with a simulated landscape touchscreen. Off by default, not a headless option, not the Android runtime or an Android package. Authored UI takes priority over the controls; a menu/modal, focus loss or layout change clears transient input. This does not change game rules or require touching the normal desktop profile.
- The preview reads `game.json.touch_layout` or `data/touch_layout.json`, a project-contained strict JSON file up to 64 KiB. A schema-1 example is in `templates/lua-game/data/touch_layout.json`. The required `modes` maps menu/versus/practice/online/paused/result to IDs in `layouts`, and each layout lists IDs in `groups`, with at most 24 controls and no repeated action in one mode. Pad centers are integer thousandths of the safe area (0–1000); radius is in thousandths of the short safe side (25–200). Optional dead zone 0–600 (default 160), gutter 0–100 (default 18); if present, orientation is `landscape`. Missing/bad file, IDs, or bounds reject preview rather than defaulting to a different game. Android reuses the same supported layout/actions and applies platform safe insets.
- Schema 1 optionally supports the [floating stick, short-edge anchors and touch image IDs](AUTHORING_TOUCH.md) on Windows touch preview and the Android project source. Without opt-in, existing fixed analog stick and relative centers are unchanged.
- `move` gives an analog stick. A/B/C/Dash/Jump latch native action bits 1/2/4/8/16; projects define what these bits mean. Real touch can move and attack simultaneously. The Windows mouse's left click/drag is one finger. In live battle, hold Ctrl while dragging/releasing the stick, then click a pad to simulate a second finger; release Ctrl to neutralize the stick. A free drag in battle looks around. The wheel drives the battle camera through the same separation-to-zoom curve as a pair of free contacts; authored UI scrolling wins when it has focus. Android's two-finger camera zoom uses only unclaimed contacts, but its separate Android camera is not a pixel-identical Windows camera.
- A `--desktop-flow-replay ... --capture-ui-input ... --capture-replay <empty-dir>` fixture can use `touch_down`, `touch_move` and `touch_up` rows with an optional final contact ID 1–8 (default 1). Outside this preview existing desktop input follows its existing path. The mobile preview replay consumes these contact samples instead of fixture battle axes; this permits testing actual movement, skill, modal and camera routing from the same entry point. CTest `input.touch_preview` tests dead zone, capture, simultaneous controls, true pinch/wheel equality, cancel, invalid radius and unsupported schema.
- `input.touch_preview` is true on this Windows preview and the Android touch host, absent for a normal desktop session. `state.p1_motion` and `state.p2_motion` are optional native simulation snapshots. The `x,z` fields are signed world coordinates in 6,000 fixed units per metre; `y`, `grounded` and `locomotion` are present only when the corresponding optional motion provider has actually supplied the field for that tick and round. The locomotion integer uses the public `WE_MOTION_*` enum (0–9 for unknown/idle/walk/run/jump start/air/land/back walk/back run/flight). No keyboard input is used as proof of motion; when no native match exists the table is absent. Lua can make movement-based tutorial gates optional for providers without height/locomotion.

<a name="作者离线工具"></a>

## 作者离线工具

<a name="offline-character-animation-acceptance"></a>

### Offline character animation acceptance

The authoring entry stages a GLB before validation. The Blender scan, intake and project CLI act only on the local author workflow; no runtime, networking or Blender dependency is added to the game. Windows new projects get a review policy. The package command checks it separately from Lua and excludes review evidence. See [Character Animation Review](AUTHOR_ANIMATION_REVIEW.md) for interfaces, limits and failure states.

<a name="android-character-texture-authoring-offline"></a>

### Android character texture authoring (offline)

`asset_tool.py mobile-textures <file.glb> [--strict-single-atlas]` reports embedded bytes, legacy RGBA8 base, full-mip RGBA8/ETC2/ASTC projections, provisional atlas target and separate raw file safety bounds. Device format/VRAM remains unknown. See [Mobile Texture Budget](AUTHOR_MOBILE_TEXTURE_BUDGET.md) for shape, statuses and exit codes; no runtime or Lua API changes.

- Author-only headless binding: on Windows x64, `authoring-tools/AnimationWorkspace/waterengine_inspector.exe --apply-candidate <game.json> <character> <slot>=<clip> [...]` (probe: the installed executable answers `--apply-candidate` with exit code 2 and its usage line). It performs the same reviewed-candidate load and atomic `presentation.json` token patch as the Animation Workspace GUI, validates that every clip in the base GLB's animation bank survives uniquely in the candidate GLB, and prints `WORKSPACE_APPLY_OK ...` on exit 0. Exit code 2 means bad CLI usage; exit code 3 means blocked (`WORKSPACE_APPLY_BLOCKED ...` on stderr) for unsigned/stale candidates, missing or duplicate clips, a changed presentation, or no effective binding change. Details and positive/negative examples are in [Animation Workspace](ANIMATION_WORKBENCH.md#无头加载与绑定候选官方-cli).

成片导出查 [film-export-v1 的时钟、格式与限制](API_PROJECT.md#windows-w26--w27)。

<a name="平台和版本"></a>

## 平台和版本

| 能力 | Windows 桌面 Runner | Windows 无头 | Android / 其它宿主 |
| --- | --- | --- | --- |
| 项目配置、Lua 状态和流程请求 | 可用；原生对局需显式 `--native` 和兼容插件 | 可检验状态/拒绝，不绘制 | 以该宿主已接入口为准；不能从 ZIP 或构建成功判断真机 |
| Lua Canvas、路由、滚动 | 绘制和输入有实窗夹具；[缩放和命中](AUTHORED_UI_SCALING.md) | 只检查 API 合同、逻辑/拒绝 | 有独立 [共享表面协议](AUTHORED_UI_SURFACE.md)；不同宿主负责实际绘制/输入。不以桌面 `balanced`、字体、窗口管理或数据验证冒充设备通过 |
| 3D 预览、手势、布料、异步资源 | 合同使用能力探针；需同构建 Runner/材质包，见 [预览说明](RUNNER_PREVIEW_INSPECTION.md) | 绑定可接受参数，不会运行真实 GPU 或物理指针 | 未声明桌面同等能力；Android Player 的纯场景预览、镜头/VFX 不是桌面同路线 |
| 环境、镜头、GLB 动画、确认反馈、录制 | 由桌面项目资源与宿主消费 | 请求成功不代表有画面/声音；可核对局状态 | 不给出 Android 真机等价承诺 |
| 桌面窗口配置、拖拽 slider | 源码/签名表可出现进行中的接口。对没有验收的构建，保持默认窗口与普通按钮；不保证它已在 SDK 发行 | 不用作显示能力探针 | 不视作支持 |

**版本约定。** 签名表的 manifest schema 和 Lua 版本不是 Runner 产品版本。冻结测试同时记二进制、配套材质/插件、项目和回放标识。可选能力检查函数存在，再比较版本；候选字段出现在生成表不等于稳定发行。公开参考的常用兼容探针：`ui_layout_version()`、`preview_pointer_version()`、`preview_stream_version()`、`material_fabric_version()`（本文提到的对应能力用 `>=1`）。未验收的桌面窗口候选宜探测 `input.desktop_window`，不可返回时隐藏入口；按钮 slider 和 `ui_event.kind=5` 同属此处标记的**候选**，仅靠 Lua 类型不能证明输入路由通过。

<a name="边界与维护"></a>

## 边界与维护

私有游戏的专有角色/配置、战斗规则、回滚/联机协议、终端工具内部结构、日志格式和 QA 夹具，不因能被引擎读取便成为公共接口。共享文档用授权合成示例；私有 Blender 工具不进入公共源码包。

新增、改变或弃用公开行为时，同一改动更新本页或其对应专题，附最小示例、成功和拒绝/降级测试，标明版本、平台和单位。Lua 签名改 manifest 后运行两个生成脚本；不要改生成文件。验收：

~~~powershell
.\scripts\sync_lua_api.ps1 -Check
.\scripts\sync_public_api_docs.ps1 -Check
.\CheckLua.cmd -VerifyNegatives
~~~

自动门验证签名表与源 manifest 完全一致并拒绝人为漂移；功能语义、JSON/CLI 覆盖和设备验收仍由实现测试及评审把关。详见 [贡献指南](../CONTRIBUTING.md)。
