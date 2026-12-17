# WaterEngine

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
  <img src="https://img.shields.io/badge/License-MIT-green.svg" alt="MIT License" />
</p>

**WaterEngine** 是一个**专为 AI Vibe Coding（AI 协同编程）打造**的轻量、四语言协同游戏引擎底座。桌面 Runner 面向 Windows x64，Android ARM64 是单独的预览。

AI 已经能秒写代码，但反馈链路还是可能很长：**等编译、让 AI 看懂配置、进游戏才发现拼写错误，以及多个 AI 窗口同时修改同一场景或占用同一个构建目录**。

WaterEngine 从第一天起就围绕这些痛点设计：**C++20 负责模拟与渲染，Lua 5.4 + LuaLS 负责玩法迭代与离线检查，Python 专职做 Blender 资产自动化**，让制作人和多个 AI 像水流一样协作。

> 引擎代码采用 **MIT 协议**。本源码预览包含核心、桌面渲染、Lua 宿主、可选 Blender 离线工具和测试框架，不包含私有游戏、联机实现或平台 SDK。

---

## 一、核心设计原则（为 AI Vibe Coding 而生）

传统引擎是围绕“人类工程师在重型可视化编辑器里点鼠标”设计的；WaterEngine 是围绕**“制作人指挥多个 AI 高速迭代 + 自动验证”**设计的，一切取舍严格按以下 4 级优先级执行：

| 优先级 | 原则 | 核心目标 |
|---|---|---|
| **1** | **AI 开发成本低** | 压缩上下文、避免重复编译与盲目返工，降低 Token 与高级模型消耗。 |
| **2** | **制作人快速验证** | 随时打开试玩、即时调整参数与手感，缩短体验反馈链路。 |
| **3** | **AI 自主验证** | 通过无头模拟、自动对战、截图与录像，让 AI 自动完成回归测试与结果检查。 |
| **4** | **多 AI 并行开发** | 模块分工、构建目录隔离，共用契约先约定再合流。 |

---

## 二、为什么传统引擎做 AI Vibe Coding 很痛苦？（四引擎硬核对比）

### 1. 痛点与体验对比

| 对比维度 | **WaterEngine** | Unity | Godot | Unreal Engine |
|---|---|---|---|---|
| **AI Vibe Coding 工作流** | Lua／JSON 文本优先，有自动生成的 API 声明和离线检查。 | 有 C# 和文本序列化；许多资产也可通过 Inspector 配置。 | GDScript 和文本场景适合代码优先的工作流。 | C++ 是文本；蓝图资产使用引擎自己的编辑器工作流。 |
| **多 AI 并行** | 纯文本契约和独立构建目录减少重叠；共享文件仍需协调。 | 用独立检出并约定场景和 Prefab 的所有权。 | 文本场景可比较差异，共改同一场景仍需协调。 | 二进制资产适合明确所有权并配合版本控制。 |
| **手机端工作流** | Android ARM64 预览；包体、内存和帧耗需要真机测。 | 有手游工具链，实际表现取决于项目和设置。 | 支持移动导出，结果取决于渲染路径与内容。 | 有移动渲染和设备配置，结果取决于项目和设置。 |
| **渲染与联网** | Filament PBR 和卡通材质；公开传输／适配接口，不内置联机实现。 | 引擎渲染和可选联网包。 | 引擎渲染和多人游戏 API。 | 引擎渲染和网络同步工具。 |

### 2. 反馈链路与验证实测（改完代码，等多久能看到结果？）

> AI Vibe Coding 最怕的不是 AI 写代码慢，而是**“AI 3 秒写完代码，等引擎编译/启动/进场景花了 1 分钟，然后发现拼错一个字再来一遍”**。

| 操作 | WaterEngine 的验证方式 | 横向对比时应统一什么 |
|---|---|---|
| 改玩法并检查 | 生成 Lua 声明、LuaLS 和定向 CTest | 使用各自的脚本或原生验证工具，工作量一致 |
| 取场景或特效画面 | 用桌面示例验证指定渲染路径 | 同场景、同分辨率、同启动条件 |
| 查移动确定性 | 固定 Tick 输入回放并比较记录 | 同一规模的记录输入与输出检查 |

**一台 Windows x64 机器上的实测**：核验的独立核心构建通过 **88/88 项 CTest**（2.21 秒），桌面＋Lua 构建通过 **111/111 项**（15.54 秒），随附 Lua 模板无头跑通 3 Tick。这是测试本身用时，不包含编译，不代表启动速度、手机表现或跨引擎同条件排名。

---

## 三、为什么是这 4 种语言混用？

很多人看到“4 语言混用”会觉得复杂，其实恰恰相反——**让每种语言只干它最擅长的那一件事，不越界、不硬凑，反而最简单**：

| 语言 | 干什么用？ | 为什么非它不可？ |
|---|---|---|
| **C++20** | 引擎底座（渲染、模拟、几何、平台接口） | 原生掌控内存、资源生命周期和固定步模拟，不拿语言选型替代实测。 |
| **Lua 5.4 (+ LuaLS)** | 游戏玩法、UI／引导、数值编排 | 作者接口小，有生成声明和离线诊断；只在宿主启用的开发路径支持热重载。 |
| **Python** | **只做连接 Blender 的离线桥梁**（绝不进游戏运行时） | Blender 是开源 3D 创作标准，原生脚本就是 Python。用 Python 自动把模型导出成 `.glb`、自动查骨骼和权重有没有超标，AI 一条命令就能验收美术资产。 |
| **Filament Mat / GLSL** | 3D 材质与卡通渲染（Toon／描边／HUD） | 支持的材质走离线编译；安卓与桌面的实际画面不保证完全一致。 |

### 为什么要这么选脚本语言？

在给 C++ 手机游戏挑脚本语言时，下面三个问题**直接决定了你和 AI 做游戏爽不爽、玩家玩起来卡不卡**：

1. **为什么“改代码到看到效果要几秒”生死攸关？**
   - 一处小改动也可能触发编译、重载或场景启动，耗时取决于具体工作流。WaterEngine 把高频的玩法调整放在 Lua；宿主支持时用开发热重载，不支持时重开示例。C++ 修改仍须编译。
2. **为什么一定要“防错检查（静态类型检查）”？没有会怎样？**
   - 比如把 `health` 写成 `heath`，或给技能传错类型，可能要到玩家真用技能才暴露。**LuaLS 和生成声明会在离线阶段拦住许多错误**，动态行为仍要跑测试。
3. **游戏美术资源都几个 G 了，“脚本引擎体积大”关制作人和玩家什么事？**
   - **关系非常大！** 这里的“运行时体积”不是拿去和后续热更的几个 G 美术包比，而是直接影响三件事：
     - **首包**：把作者工具和玩家运行时拆开，能少带玩家根本用不到的东西。
     - **内存与冷启动**：到代表性手机上查实际加载内容，离线转换工具不需要随游戏安装。
     - **帧耗**：Lua 等运行时也有垃圾回收开销，拿代表性玩法测慢帧与内存，不只看库体积。

### 手机游戏语言选型横向对比（脚本语言 + 原生/引擎语言）

WaterEngine 选语言不是“脚本语言之间二选一”，而是把**原生高性能层**和**上层玩法编写层**放进同一个引擎里。下表放在一起比较 C++、C#、Python、JavaScript/TypeScript、Lua/Luau、GDScript/蓝图等不同语言与工作方式；其中 Lua 是 WaterEngine 的玩法脚本层，C++ 是底层执行器，Python 只做离线资产工具。

| 语言 / 方式 | 用在哪一层？ | 改一行代码看效果有多快？ | AI 写错字能不能提前拦住？ | 运行开销与手机友好度 | 和 C++ 配合顺手吗？ | 综合推荐 |
|---|---|---|---|---|---|---|
| **C++20** | 模拟、渲染、平台适配 | 需要编译 | 编译期检查 | 原生代码不需要脚本 VM，开销看实现 | 原生 | ⭐⭐⭐⭐⭐ 底座；⭐⭐ 高频玩法 |
| **Lua 5.4 (+ LuaLS)** | 玩法、UI、数值 | Lua 修改不重编 C++；开发模式按宿主支持热重载 | LuaLS 检查有声明的接口 | 可嵌入运行时，有 GC | C API | ⭐⭐⭐⭐⭐ 本项目玩法层首选 |
| **Luau** | 可选玩法脚本 | 取决于宿主 | 渐进类型 | 取决于宿主和工作负载 | 需要嵌入或集成 | ⭐⭐⭐⭐⭐ 已采用它的项目 |
| **C# + .NET** | Unity 等引擎的玩法和工具 | 编译／重载取决于工具 | 静态类型检查 | 托管运行时，测 GC 与包体 | 经绑定调用 | ⭐⭐⭐ |
| **Python** | **WaterEngine 只做离线**（Blender 管线） | 跑离线批处理 | 可选类型注解 | 不随 WaterEngine 玩家运行时交付 | 经离线工具配合 | ⭐⭐ 本项目运行时；⭐⭐⭐⭐⭐ Blender 工具 |
| **JS／TS + QuickJS 等** | 嵌入脚本或 Web | 取决于宿主和工具链 | TS 或启用 JS 类型检查能帮忙 | 看运行时 | 需要绑定 | ⭐⭐⭐⭐ |
| **GDScript / 蓝图等引擎内语言** | 特定引擎的玩法脚本或可视化脚本 | 编辑器内较快 | 有限；可视化图难以文本 diff | 取决于引擎 | 与自家引擎耦合 | ⭐⭐⭐ |
| **AngelScript 等嵌入式脚本** | 游戏脚本层 | 较快 | 能 | 较轻 | 顺手 | ⭐⭐⭐⭐ |

**为什么 WaterEngine 最终是 C++ + Lua + Python 的组合？** C++ 负责底座性能和跨端能力，Lua 负责高频修改的玩法和 UI，Python 只做 Blender 离线资产导出；三者边界清晰，不互相抢职责。C#、JS、GDScript、蓝图等各有适用场景，WaterEngine 不要求项目把所有语言都塞进运行时，也不把这些语言简单当成“脚本语言”来对立比较。

### 不同取舍：Godot 的引擎内语言与 WaterEngine 的 Lua

[Godot 官方文档](https://docs.godotengine.org/en/latest/getting_started/step_by_step/scripting_languages.html)解释了为什么 GDScript 紧贴自己的引擎和编辑器。WaterEngine 选择用 Lua 5.4 做易嵌入的作者层，并发布引擎接口的 LuaLS 声明。这里比的是深度编辑器集成与文本优先工作流的取舍，不是 AI 准确率排名。

---

## 四、什么样的引擎架构，才能真正做到“多 AI 并行开发少冲突”？

在传统引擎里，同时开 3 个 AI 窗口干活几乎一定会打架——因为传统引擎有四个天然冲突源：**单实例编辑器锁、巨型场景单文件（`.unity`/`.uasset`/`.tscn`）、全局共享状态、共用同一个构建目录**。

WaterEngine 从架构底层按 **5 条并行铁律** 设计，让多 AI 窗口可以像流水线一样各干各的、按验收合流：

| 并行机制 | 解决什么冲突？ | 在 WaterEngine 中如何落地？ |
|---|---|---|
| **1. 契约先行（Contract-First）** | 防止“A 改了底层，B 写一半全报错” | 跨层只认薄契约（`api_manifest.json` 与 `include/waterengine/*.hpp`）。契约定好后，C++ 窗口和 Lua 窗口按契约各自并行开发，互不等待。 |
| **2. 只读快照 + 事件流（Snapshot & Events）** | 防止“UI / 音效 / 特效互相修改状态打架” | 核心模拟每帧只输出只读状态快照和事件流；UI 窗口、音效窗口、渲染窗口各自只订阅事件，**互不知道对方存在**。 |
| **3. 文本场景配置 + 离线资产管线** | 减少作者数据的合并冲突 | 逻辑、配置和材质源码是文本；GLB 是离线导出的二进制资产，另带 JSON 报告。 |
| **4. 独立构建与定向测试** | 避免多个窗口共用构建目录 | 分开目录或分支，按模块跑 `ctest -R <模块>`。 |
| **5. 物理分层隔离** | 防止上下文膨胀与误改他人代码 | 核心模拟（`src/core`）、脚本宿主（`src/script`）、渲染表现（`src/desktop`）、资产管线（`tools/blender`）物理隔离，AI 只需读自己那一层的少量文件。 |

```mermaid
flowchart TB
    subgraph AI["多 AI 窗口并行开发（独立工作区）"]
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
        CPP["C++20 无头核心与平台层<br/>(Windows 桌面 / Android ARM64 预览)"]
        LUA["Lua 5.4 + LuaLS 宿主<br/>(可选开发热重载，帧边界切换)"]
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
│   ├── script/            # 【并行槽位 B】Lua 5.4 宿主、api_manifest.json、热重载
│   ├── desktop/           # 【并行槽位 C】SDL3 + Google Filament 渲染、弹簧骨骼/VFX 桥接、卡通材质与 HUD
│   ├── android/           # Android arm64 原生打包入口
│   └── sample/            # 独立示例场景（如灯塔小岛）
├── tools/
│   ├── blender/           # 【并行槽位 D】Python + Blender 离线导出（角色/场景 export_level.py）与确定性校验
│   ├── audio/             #   - 音频离线管线（convert_wav48k.py：48kHz PCM WAV 批量转码与校验）
│   └── lua_defs/          # 由 api_manifest.json 自动生成的 LuaLS 类型声明
├── templates/
│   └── lua-game/          # 最小 Lua／JSON 作者项目
├── scripts/               # 依赖安装、回归和 API 同步
└── tests/                 # CTest 及 Lua 负例、兼容性用例
```

> **一体化引擎定位（游戏仓极简原则）**：所有通用能力（C++20 底层框架 + Python 离线管线）均直接内置在 `WaterEngine` 中，不拆碎为繁杂的外部插件生态；业务游戏仓库聚焦 **Lua 玩法脚本 + JSON 数值配置 + 资产**，实现引擎与游戏彻底解耦。

---

## 五、10 行代码看懂怎么用（AI 写完即验）

LuaLS 声明由 `api_manifest.json` 生成。下面节选自已通过启动验证的 [Lua 模板](templates/lua-game/scripts/main.lua)；回调和字段见 [公开 API](docs/PUBLIC_API.md)。

```lua
---@param sim SimSummary
function on_sim_summary(sim)
    assert(engine.set_hud_state(
        "WaterEngine Lua starter", "Lua project running", 1.0,
        "", 0.0, "", "", "", false))
end
```

---

## 六、全平台通用联网接口与推荐适配方案

公开的 [`INetTransport` 契约](include/waterengine/net_transport.hpp)和可选[原生对局接口](docs/PUBLIC_API.md)供接入使用，不随源码提供联机实现或匹配服务。适配、平台权限和实测由应用负责。下表是可评估的方向，不是已内置的集成。

| 目标平台 | 推荐联网方案 | 特点与适用场景 | 官方入口 |
|---|---|---|---|
| **PC (Steam)** | **Steamworks SDK** | 平台权限满足时可评估大厅、好友邀请和中继 | [Steamworks](https://partner.steamgames.com/doc/features/multiplayer) |
| **跨端联机** | **Epic Online Services (EOS)** | 按目标平台评估大厅、P2P／中继和账号服务 | [EOS](https://dev.epicgames.com/docs/epic-online-services) |
| **PC / 手机自建服** | **ENet / GameNetworkingSockets** | 轻量开源可靠 UDP 库，适合自建权威服务器与低延迟动作游戏 | [ENet](https://github.com/lsalzman/enet) · [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) |
| **Web 浏览器端** | **WebSocket / WebRTC** | 浏览器原生支持；WebSocket 适合回合/自走棋，WebRTC DataChannel 适合低延迟实时对战 | [MDN WebSocket](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket) · [MDN WebRTC](https://developer.mozilla.org/en-US/docs/Web/API/WebRTC_API) |

---

## 七、AI 制作管线（从模板到可验证的构建）

从 [Lua／JSON 模板](templates/lua-game/)和[项目结构](docs/GAME_PROJECT_LAYOUT.md)开始。保留 AI 制作流程里有用的办法，但不把团队的本机任务记录带给社区：

- **分步推进**：写清前置依赖和可验收条件，一次做一个小目标。
- **短交接**：记录修改文件、实测证据和未验证范围。
- **按复杂度分档**：机械工作用轻量模型，架构和疑难回归留给更深入的审查。

---

## 八、快速开始（无需重型 IDE，AI 命令行一键跑通）

> 不需要 Visual Studio 图形 IDE。用带 Windows SDK 的 x64 C++ Build Tools、CMake、Ninja，从开发者命令行构建。

### 1. 准备 Windows 工具链和依赖

使用 x64 MSVC、Windows SDK、CMake、Ninja 和 PowerShell。[源码构建指南](docs/SOURCE_BUILD.md)列出锁定依赖与离线归档选项；`setup.ps1` 会校验依赖文件的 SHA-256。

### 2. 构建无头核心并跑测试（不需要可选依赖）

```powershell
cmake -S . -B build/core -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

### 3. 启用 Lua 与 Windows 桌面 Runner

```powershell
.\scripts\setup.ps1
cmake -S . -B build/preview -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DWATERENGINE_SCRIPT=ON -DWATERENGINE_DESKTOP=ON
cmake --build build/preview
ctest --test-dir build/preview --output-on-failure
.\build\preview\waterengine_runner.exe --game .\templates\lua-game --headless --ticks 3
```

独立工具链和真机验收见 [Android ARM64 预览](android/ANDROID_PLAYER.md)，可选 Blender 流程见[动画工作台](tools/inspector/README.md)。

---

## 九、开源协议

- 本项目采用 **[MIT License](LICENSE)** 开源，欢迎自由使用、修改与商业化集成。
- 第三方开源组件许可声明详见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。
