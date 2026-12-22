# WaterEngine

**文档入口：** [快速上手](docs/GETTING_STARTED.md) · [公开 API](docs/PUBLIC_API.md) · [Lua 起步项目](templates/lua-game/game.json)

<p align="center">
  <em>"Be water, my friend." — Bruce Lee</em>
</p>

<p align="center">
  <a href="README.md">English</a> | <strong>简体中文</strong>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/AI-Vibe%20Coding%20Native-blueviolet.svg" alt="AI Vibe Coding" />
  <img src="https://img.shields.io/badge/C%2B%2B-20-blue.svg" alt="C++20" />
  <img src="https://img.shields.io/badge/Lua-5.4%20%2B%20LuaLS-000080.svg" alt="Lua 5.4" />
  <img src="https://img.shields.io/badge/Blender-Python%20Pipeline-E87D0D.svg" alt="Python Blender" />
  <img src="https://img.shields.io/badge/Renderer-Google%20Filament-orange.svg" alt="Google Filament" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20%2B%20NO%20CLAUDE-blue.svg" alt="License | MIT + NO CLAUDE" /></a>
</p>

**WaterEngine** 是面向 **AI 辅助、文本优先游戏开发（Vibe Coding）** 的游戏引擎底座。桌面工作流以 Windows 为主；[Android arm64](android/ANDROID_PLAYER.md) 有独立的预览范围。

Lua 脚本和 JSON 改动可以直接审阅差异。先离线查脚本，再用短无头回放验证逻辑；需要看效果时，再打开可玩的场景。分开的工作树和构建目录便于并行；共享契约和文件仍需协调。

[源码可见的核心](LICENSE)采用 C++20、Lua 5.4 与 LuaLS 声明、Filament 渲染和 Blender/Python 等离线工具。[公开 API](docs/PUBLIC_API.md)列出支持的作者入口；使用二进制时，以该构建的 `--help` 和 `--build-info` 为准。

---

## 画面展示

Windows [3D Studio 展示场景](docs/STUDIO_3D_PROFILE.md)自带程序材质和灯光。Windows Runner 包不包含离线路径追踪工具。

---

## 一、核心设计原则（为 AI Vibe Coding 而生）

WaterEngine 围绕**开发者主导 AI 协作、小批量可审改动、可重复验证**设计。四项优先级决定取舍：

| 优先级 | 原则 | 核心目标 |
|---|---|---|
| **1** | **AI 开发成本低** | 让作者契约和小测试易查找，减少上下文和返工。 |
| **2** | **开发者验证快** | 保持项目可玩，缩短从改参数到看效果的路径。 |
| **3** | **AI 可自验** | 离线检查、无头模拟和回放提供技术证据；画质用截图或人工审阅判断。 |
| **4** | **多 AI 并行开发** | 拆开职责和构建目录；共享契约要协调，合并要复核。 |

---

## 二、四款引擎的 AI 辅助开发工作流

### 1. 作者入口与验证方式

| 维度 | **WaterEngine** | Unity | Godot | Unreal Engine |
|---|---|---|---|---|
| **作者入口** | Lua 玩法、JSON 作者数据和 GLB 资产 | C#、Inspector、场景与 Prefab | 场景配合 GDScript 或 C# 等脚本 | Blueprint、C++ 和编辑器资产 |
| **并行编辑** | 文本审阅 Lua/JSON；协调共享文件与契约 | 协调共享场景和 Prefab 的编辑权 | 协调共享场景和资源的编辑权 | 协调蓝图、关卡和其他资产的编辑权 |
| **验证方式** | LuaLS 离线检查、核心 CTest、无头逻辑/回放，出图另测 | 按项目的脚本、编辑器与测试流程验证 | 按项目的场景、脚本与测试流程验证 | 按项目的蓝图、原生构建与自动化流程验证 |
| **平台与画面** | Windows 桌面档；Android arm64 另有预览范围 | 取决于项目、所选渲染器和目标平台 | 取决于项目、所选渲染器和目标平台 | 取决于项目、所选渲染器和目标平台 |

### 2. 如何比较反馈速度

Lua 语法检查、冷启动、出图和打包测量的是不同阶段。可复现的比较要锁定引擎版本和硬件，做同任务同负载，分开冷热样本，并给出命令和原始结果。本页不对四个引擎的速度、画质、手机发热或联网表现排名。

---

## 三、为什么是这 4 种语言混用？

很多人看到“4 语言混用”会觉得复杂，其实恰恰相反——**让每种语言只干它最擅长的那一件事，不越界、不硬凑，反而最简单**：

| 语言 | 干什么用？ | 为什么非它不可？ |
|---|---|---|
| **C++20** | 核心模拟、渲染接入、联网契约和平台适配 | 强类型原生接口；确定性核心可以脱离渲染器测试。 |
| **Lua 5.4（配 LuaLS）** | 玩法、UI 和流程编排 | 高频玩法改动不必重编 C++；生成的声明让 LuaLS 在运行前发现一部分错误。 |
| **Python** | Blender 导出、资产检查等离线工具 | 自动批量导出、检查 GLB 和处理作者数据，不进入游戏运行时。 |
| **Filament Mat / GLSL** | 渲染材质和通道，包括桌面 PBR、Toon | 面向受支持后端编译材质。最终画面和开销仍需按平台实测。 |

### 为什么要这么选脚本语言？

1. **缩短反馈路径。** 大多数玩法脚本可在不重编 C++ 的情况下检查。脚本宿主提供开发宿主显式调用的帧边界分阶段替换；普通公开 Runner 不承诺保存文件就热重载。
2. **在运行前发现部分错误。** LuaLS 使用[生成的 API 声明](docs/LUA_API_SIGNATURES.md)检查未定义字段、参数类型等，不能验证玩法，也不能杜绝运行时错误。
3. **让运行时脚本宿主只做必要的事。** 发行包体、内存、帧耗取决于构建、资产、分配方式和设备。Lua 仍有垃圾回收；要判断移动端表现应测包体、内存峰值和慢帧，不凭语言选型打包票。

### 手机游戏语言选型横向对比（脚本语言 + 原生/引擎语言）

各工具按擅长的职责比较，不把作者语言、原生语言和编辑器工作流放到同一条性能尺上。

| 语言或工作流 | 常见职责 | WaterEngine 的取舍 |
|---|---|---|
| **C++20** | 强类型原生引擎实现 | 核心、运行时宿主和平台接入 |
| **Lua / LuaLS** | 可嵌入并可离线检查的脚本 | 玩法和 UI 契约 |
| **Luau / AngelScript** | 其他嵌入式脚本或类型模型 | 有各自的设计取舍，不能当作 Lua 5.4 API 的替换品 |
| **C# / .NET** | 通过托管工具编写应用和游戏逻辑 | 有适合的场景；写 WaterEngine 玩法不需要它 |
| **Python** | 资产自动化和批量处理 | 离线作者工具，不是游戏运行时依赖 |
| **JS / TS** | 取决于宿主，可用于浏览器或嵌入式脚本 | 不代替当前 Lua 玩法宿主 |
| **GDScript / Blueprints** | 与各自引擎深度集成的作者入口 | 是不同的集成方式，不作为性能比较 |

### 为什么不让一种语言包办四层？

把改动留在最小必要层：Lua 写规则和指令，JSON 存作者数据，C++ 提供强类型运行服务，离线工具做批处理。如果项目更依赖某款引擎独有的编辑器、作者习惯或部署入口，应按项目选型。

---

## 四、支持多 AI 并行开发的引擎架构

目标是减少跨层冲突，不承诺自动合并或零冲突。多人或多代理同时工作时，采用以下五条约定：

| 机制 | 保护什么 | 怎么做 |
|---|---|---|
| **1. 契约优先** | 核心和 Lua 绑定的使用方 | Lua 以 `src/script/api_manifest.json` 为准，C++ 查公开的 `include/waterengine/*.hpp`；先协调契约改动。 |
| **2. 快照与事件流** | 模拟层的状态权威 | UI、音频和渲染消费公开快照/事件，不各自改写玩法状态。 |
| **3. 文本配置，离线美术** | 可审阅的规则与数据 | 审 Lua 和 JSON 差异；二进制 GLB 作为资产单独管理。Blender 工具可导出 GLB 和校验报告。 |
| **4. 隔离构建、定向检查** | 构建缓存和测试证据 | 各用独立构建目录、跑相关无头检查（`ctest -R <module>`），合并前评审与集成验收。 |
| **5. 明确分层责任** | 共享源码和作者契约 | 改自己负责的层；共享文件或契约只由一方写，按版本交接。 |

```mermaid
flowchart TB
    subgraph AI["多 AI 并行，明确所有权"]
        A["窗口 A: 核心与物理/模拟"]
        B["窗口 B: Lua 玩法与 HUD"]
        C["窗口 C: Filament 渲染与材质"]
        D["窗口 D: Blender 3D 资产管线"]
    end

    subgraph CONTRACT["薄契约层（纯文本防漂移）"]
        HPP["include/waterengine/*.hpp<br/>(Core / Camera / Audio / INetTransport)"]
        MANIFEST["api_manifest.json -> LuaLS 静态声明"]
        REPORT["Blender report.json + SHA-256"]
    end

    subgraph ENGINE["WaterEngine 4 语言协同底座"]
    CPP["C++20 无头核心和平台适配"]
        LUA["Lua 5.4 玩法宿主和 LuaLS 离线检查"]
        RENDER["SDL3 + Google Filament<br/>(Toon / Outline / HUD)"]
        PY["Python + Blender CLI<br/>(离线 FBX -> GLB 导出)"]
    end

    A --> HPP --> CPP
    B --> MANIFEST --> LUA
    C --> RENDER
    D --> REPORT --> PY
    CPP <--> LUA
    CPP --> RENDER
    PY --> RENDER
```

```text
WaterEngine/
├── include/waterengine/   # 【契约层】C++20 公共接口与内置通用框架
│   ├── geometry/          #   - WE-HITBOX：纯整数 Q14 凸体/胶囊/球碰撞与 Hitbox 查询
│   ├── animation/         #   - WE-SPRING-BONE：确定性次级弹簧骨骼（衣摆/发丝）
│   ├── vfx/               #   - WE-VFX-RUNTIME：无头 VFX 生命周期、粒子/拖尾/击中闪光
│   ├── level/ & config/   #   - WE-LEVEL-RUNTIME：严格 JSON 解析与关卡 manifest 加载
│   ├── input/             #   - WE-INPUT-KIT：统一触屏/键鼠输入帧、按键锁存与合并
│   ├── session/           #   - WE-SESSION-ROLLBACK：帧回滚/重演/输入延迟通用会话内核
│   └── net_transport.hpp  #   - 零依赖跨端网络传输抽象（INetTransport）
├── src/
│   ├── core/              # 【并行槽位 A】无头核心逻辑（零图形/窗口/脚本依赖）
│   ├── script/            # Lua 5.4 宿主与 api_manifest.json
│   ├── desktop/           # 【并行槽位 C】SDL3 + Google Filament 渲染、弹簧骨骼/VFX 桥接、卡通材质与 HUD
│   ├── android/           # Android arm64 原生打包入口
│   └── sample/            # 独立无版权示例（灯塔小岛等）
├── tools/
│   ├── blender/           # 【并行槽位 D】Python + Blender 离线导出（角色/场景 export_level.py）与确定性校验
│   ├── audio/             #   - 音频离线管线（convert_wav48k.py：48kHz PCM WAV 批量转码与校验）
│   └── lua_defs/          # 由 api_manifest.json 自动生成的 LuaLS 类型声明
├── templates/
│   └── ai-workflow/       # 【开箱即用】内置 AI 制作管线模板（分步路线图、进度交接、模型档位分级）
├── scripts/               # 依赖准备、Lua 检查与 API 同步校验
└── tests/                 # 核心、工具和集成测试
```

> **让游戏仓专注项目本身：** 通用服务归引擎；起步项目只需 Lua、JSON 和资产。特定能力如需原生提供方，再接兼容的可选模块。

---

## 五、10 行代码看懂怎么用（AI 写完即验）

把回调存为 `scripts/main.lua`，让起步项目的 `game.json` 指向它。LuaLS 使用生成的声明；[快速上手](docs/GETTING_STARTED.md)给出最小项目和无头运行方式。

```lua
function on_sim_summary(state)
    assert(engine.set_hud_state(
        "Hello WaterEngine", "Lua project running", 1,
        "", 0, "", "", "", false))
end
```

---

## 六、全平台通用联网接口与推荐适配方案

[`INetTransport`](include/waterengine/net_transport.hpp) 是 C++ 传输接口，不是随包附带的大堂、转发服务或浏览器播放器。需要原生联网的游戏须接入兼容提供方，并在目标平台验收；[Runner 参考](docs/API_RUNNER.md)说明显式启用的契约。

| 使用场景 | 可评估的外部技术 | 该接口不附带的内容 |
|---|---|---|
| PC 发行 | Steamworks | Steam 账户、匹配和转发接入 |
| 跨平台服务 | Epic Online Services | SDK、账户、权限、设备端与跨平台联机验收 |
| 自建传输 | ENet 或 GameNetworkingSockets | 适配器、服务器部署和运维验证 |
| 浏览器联网 | WebSocket 或 WebRTC | WaterEngine 浏览器播放器或已验收的浏览器传输 |

---

## 七、内置 AI 制作管线（开箱即用的 Vibe Coding 工作流）

可以按下面的文件约定组织 AI 协作。它们是工作约定，不会自动调度代理：

- `ROADMAP.md`：含前置条件和验收标准的分阶段任务。
- `STATUS.md` 和 `AGENTS.md`：工作归属、证据和交接。
- `WORKFLOW.md`：模型档位和升档建议；不会替你选择或启动模型。

---

## 八、快速开始

### 1. 不编译引擎，启动项目

用兼容的预构建 Windows x64 Runner 看[上手手册](docs/GETTING_STARTED.md)，或从 [Lua 起步项目](templates/lua-game/game.json)开始。先用手中二进制的 `--help` 和 `--build-info` 核对命令和能力。首次纯逻辑运行不需要原生提供方、GLB 资产或 Blender：

```powershell
.\engine\waterengine_runner.exe --game .\templates\lua-game --headless --ticks 3
```

### 2. 从源码编译核心或桌面 Runner

准备 Windows x64 C++ 开发者终端（MSVC 和 Windows SDK）、CMake 和 Ninja。纯核心 CTest 不需要桌面依赖；编带 Lua 的桌面版则按 [SOURCE_BUILD.md](docs/SOURCE_BUILD.md)锁依赖和构建开关。已有原始依赖包时，按说明用 `scripts/setup.ps1 -FromArchives <目录>` 离线准备。源码和现成包的能力不能互相代替。

### 3. Lua 检查、打包与设备范围

[公开 API](docs/PUBLIC_API.md)和 [Runner 参考](docs/API_RUNNER.md)说明 Lua/JSON、回放、出图、测时和打包。[Android 播放器说明](android/ANDROID_PLAYER.md)单列源码构建与预览功能；桌面验收不能代表 Android 真机表现。

---

## 九、许可证

- 此主分支中 WaterEngine 有权重新许可的自研引擎代码采用 **[MIT + NO CLAUDE（MITNC-1.0）](LICENSE)**。源码仍可查看，但不是标准 MIT，也不是符合 OSI 定义的开源。
- 先前发布的版本（包括 [v0.1.0-preview.3](https://github.com/waterdu/WaterEngine/releases/tag/v0.1.0-preview.3)）原有 MIT 授权不变。参见[许可范围与历史](LICENSE-SCOPE.md)。
- 第三方开源组件许可声明详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
