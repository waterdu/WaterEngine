# WaterEngine

**Documentation:** [Get started (中文)](docs/GETTING_STARTED.md) · [Public API (中文)](docs/PUBLIC_API.md) · [Lua starter project](templates/lua-game/game.json)

<p align="center">
  <em>"Be water, my friend." — Bruce Lee</em>
</p>

<p align="center">
  <strong>English</strong> | <a href="README_CN.md">简体中文</a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/AI-Vibe%20Coding%20Native-blueviolet.svg" alt="AI Vibe Coding" />
  <img src="https://img.shields.io/badge/C%2B%2B-20-blue.svg" alt="C++20" />
  <img src="https://img.shields.io/badge/Lua-5.4%20%2B%20LuaLS-000080.svg" alt="Lua 5.4" />
  <img src="https://img.shields.io/badge/Blender-Python%20Pipeline-E87D0D.svg" alt="Python Blender" />
  <img src="https://img.shields.io/badge/Renderer-Google%20Filament-orange.svg" alt="Google Filament" />
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT%20%2B%20NO%20CLAUDE-blue.svg" alt="License | MIT + NO CLAUDE" /></a>
</p>

**WaterEngine** is a game engine foundation for **AI-assisted, text-first game development (Vibe Coding)**. Its desktop workflow is Windows-first; [Android arm64 packages](android/ANDROID_PLAYER.md) have a separate preview scope.

A Lua script or JSON change is easy to inspect in a diff. You can check the script offline, then run a short headless replay or open the playable scene when you need to judge the result. Separate worktrees and build directories help agents work in parallel; shared contracts and files still need coordination.

The [source-available core](LICENSE) uses C++20, Lua 5.4 with LuaLS definitions, the Filament renderer and offline tools including Blender/Python. The [Public API](docs/PUBLIC_API.md) lists supported author-facing surfaces; when working from a binary, use its own `--help` and `--build-info` to confirm what that build supports.

---

## Visual showcase

Explore the Windows [3D Studio showcase](docs/STUDIO_3D_PROFILE.md) using its included procedural materials and authored lighting. Offline path tracing is not included in this Windows Runner package.

---

## 1. Core design principles (built for AI Vibe Coding)

WaterEngine is designed around **a developer directing AI-assisted work, with small reviewable changes and repeatable checks**. Four priorities guide its design:

| Priority | Principle | Core goal |
|---|---|---|
| **1** | **Low AI development cost** | Limit context and rework by making authoring contracts and small tests easy to find. |
| **2** | **Fast developer verification** | Keep a playable project and a short path from edited parameters to a result the developer can judge. |
| **3** | **AI self-verification** | Use offline checks, headless simulation and replay as technical evidence; use captures and human review for the visual result. |
| **4** | **Multi-AI parallel development** | Split domains and build directories; agree on shared contracts and review integrations. |

---

## 2. AI-assisted workflows across four engines

### 1. Authoring and verification

| Dimension | **WaterEngine** | Unity | Godot | Unreal Engine |
|---|---|---|---|---|
| **Authoring** | Lua gameplay, JSON authoring data and GLB assets | C# with Inspector, scenes and prefabs | Scenes and scripts such as GDScript or C# | Blueprints, C++ and editor assets |
| **Parallel editing** | Review Lua/JSON changes in text; agree on shared files and contracts | Coordinate edits to shared scenes and prefabs | Coordinate shared scene/resource edits | Coordinate Blueprint, level and other asset ownership |
| **Feedback** | Offline LuaLS, core CTest, headless logic/replay, separate visual captures | Use the project’s script, editor and test workflow | Use the project’s scene, script and test workflow | Use the project’s Blueprint, native build and automation workflow |
| **Platform and graphics** | Windows desktop profile; Android arm64 preview is separate | Depends on the chosen project, renderer and target | Depends on the chosen project, renderer and target | Depends on the chosen project, renderer and target |

### 2. Comparing turnaround honestly

A Lua syntax check, a cold engine launch, a visual capture and a packaged build measure different things. For a reproducible comparison, report the engine versions and hardware, use the same task and workload, separate warm and cold trials, and publish the command and raw results. This README makes no cross-engine speed, rendering, mobile thermal or networking ranking.

---

## 3. Why mix these 4 languages?

Many people find "4 languages" complicated, but it is the opposite: **let each language do the one thing it does best, without crossing boundaries or forcing anything, and it becomes simpler**:

| Language | What is it for? | Why is it irreplaceable? |
|---|---|---|
| **C++20** | Core simulation, rendering integration, networking contracts and platform adapters | Typed native interfaces and a deterministic core that can be tested without a renderer. |
| **Lua 5.4 (+ LuaLS)** | Gameplay, UI and sequencing | Frequent gameplay edits stay outside native builds; generated API declarations let LuaLS flag covered mistakes before play. |
| **Python** | Offline asset and validation tools, including Blender export | Automates batch export, GLB checks and other authoring steps; not needed by the game runtime. |
| **Filament Mat / GLSL** | Rendering materials and passes, including desktop PBR and Toon | Compiled materials are built for supported backends. Output and costs still need platform-specific validation. |

### Why choose this scripting language?

1. **A quick feedback loop.** Most gameplay changes can be checked before rebuilding C++. The script host has a staged, frame-boundary replacement mechanism for development hosts that explicitly invoke it; the ordinary public Runner does not promise reload-on-save.
2. **Catch some mistakes before play.** LuaLS uses the generated [API declarations](docs/LUA_API_SIGNATURES.md) to flag cases such as unknown fields and incorrect argument types. It does not verify gameplay or eliminate runtime errors.
3. **Keep the script host focused.** Shipping and device costs depend on the build, assets, allocation patterns and hardware. Lua still has garbage collection. Package size, peak memory and frame-time tails are metrics to measure, not guarantees of the language choice.

### Mobile game language comparison (scripting languages and native/engine languages)

Compare each tool in its intended role rather than treating authoring languages, native languages and editor workflows as one axis.

| Language or workflow | Typical role | Fit in WaterEngine |
|---|---|---|
| **C++20** | Typed native engine implementation | Core, runtime host and platform integration |
| **Lua / LuaLS** | Embedded scripting with offline tooling | Gameplay and UI contracts |
| **Luau / AngelScript** | Alternative embedded scripting or typing models | Different design choices; not interchangeable with the Lua 5.4 API |
| **C# / .NET** | Application and game scripting with managed tooling | Useful elsewhere; not required to write WaterEngine gameplay |
| **Python** | Asset automation and batch tooling | Offline authoring; no in-game interpreter requirement |
| **JS / TS** | Browser or embedded scripting, depending on the host | Not a supported substitute for the Lua gameplay host |
| **GDScript / Blueprints** | Authoring integrated with their respective engines | Different integration models, not a performance comparison |

### Why not choose one language for every layer?

WaterEngine keeps changes at the narrowest layer: commands and rules in Lua, data in JSON, typed runtime services in C++, and batch processing offline. Choose another stack where its editor, authoring conventions or deployment targets better match your project.

---

## 4. Architecture for parallel AI development

The goal is to reduce cross-layer conflicts, not guarantee conflict-free merges. Use the following five practices when multiple people or agents share a project:

| Mechanism | What it protects | How to apply it |
|---|---|---|
| **1. Contract-first** | Consumers of the core and Lua bindings | Use `src/script/api_manifest.json` for Lua or public `include/waterengine/*.hpp` contracts for C++; coordinate changes to the contract first. |
| **2. Snapshots and event streams** | Simulation authority | Have UI, audio and rendering consume documented snapshots/events rather than independently rewriting gameplay state. |
| **3. Text authoring, offline art** | Reviewable rules and data | Diff Lua and JSON; version binary GLBs as assets. Blender tooling can emit GLBs with validation reports. |
| **4. Isolated builds and targeted checks** | Build caches and test evidence | Use separate build directories and run relevant headless checks (`ctest -R <module>`). Review and run integration checks before merging. |
| **5. Layer ownership** | Shared source and authoring boundaries | Work in the relevant layer. Assign a single editor for shared files or contracts and hand off by revision. |

```mermaid
flowchart TB
    subgraph AI["Parallel AI work with assigned ownership"]
        A["Window A: core and physics/simulation"]
        B["Window B: Lua gameplay and HUD"]
        C["Window C: Filament rendering and materials"]
        D["Window D: Blender 3D asset pipeline"]
    end

    subgraph CONTRACT["Thin contract layer (plain text, drift-resistant)"]
        HPP["include/waterengine/*.hpp<br/>(Core / Camera / Audio / INetTransport)"]
        MANIFEST["api_manifest.json -> LuaLS static declarations"]
        REPORT["Blender report.json + SHA-256"]
    end

    subgraph ENGINE["WaterEngine 4-language collaborative foundation"]
    CPP["C++20 headless core & platform adapters"]
        LUA["Lua 5.4 gameplay host + LuaLS offline checks"]
        RENDER["SDL3 + Google Filament<br/>(Toon / Outline / HUD)"]
        PY["Python + Blender CLI<br/>(offline FBX -> GLB export)"]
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
├── include/waterengine/   # [Contract layer] C++20 public interfaces & built-in generic frameworks
│   ├── geometry/          #   - WE-HITBOX: pure-integer Q14 convex/capsule/sphere hitbox queries
│   ├── animation/         #   - WE-SPRING-BONE: deterministic secondary spring-bone physics (cloth/hair)
│   ├── vfx/               #   - WE-VFX-RUNTIME: headless VFX lifecycle, particles/trails/hit-flash
│   ├── level/ & config/   #   - WE-LEVEL-RUNTIME: strict JSON parser & level manifest loader
│   ├── input/             #   - WE-INPUT-KIT: unified touch/keyboard-mouse input frames, button latch & merge
│   ├── session/           #   - WE-SESSION-ROLLBACK: generic rollback/replay/input-delay session kernel
│   └── net_transport.hpp  #   - Zero-dependency cross-platform transport abstraction (INetTransport)
├── src/
│   ├── core/              # [Parallel slot A] headless core logic (no graphics/window/script dependencies)
│   ├── script/            # Lua 5.4 host and api_manifest.json
│   ├── desktop/           # [Parallel slot C] SDL3 + Google Filament rendering, spring-bone/VFX bridges, toon materials, HUD
│   ├── android/           # Android arm64 native packaging entry
│   └── sample/            # Independent license-free samples (lighthouse island, etc.)
├── tools/
│   ├── blender/           # [Parallel slot D] Python + Blender offline export (characters/levels via export_level.py) & deterministic checks
│   ├── audio/             #   - Offline audio pipeline (convert_wav48k.py: 48kHz PCM WAV batch conversion & verification)
│   └── lua_defs/          # LuaLS type declarations generated from api_manifest.json
├── templates/
│   └── ai-workflow/       # [Ready to use] built-in AI production pipeline templates (step roadmap, status handoff, model tiers)
├── scripts/               # Dependency setup, Lua checks and API drift checks
└── tests/                 # Core, tooling and integration tests
```

> **Keep the game repository focused:** engine services belong in the engine; a starter game can be Lua, JSON and assets. Compatible native providers are optional when a feature specifically requires them.

---

## 5. Understand usage in 10 lines of code (AI writes, then verifies)

Put this callback in `scripts/main.lua` and point the starter `game.json` at it. LuaLS reads the generated declarations; the [starter walkthrough](docs/GETTING_STARTED.md) shows the minimal project and headless run.

```lua
function on_sim_summary(state)
    assert(engine.set_hud_state(
        "Hello WaterEngine", "Lua project running", 1,
        "", 0, "", "", "", false))
end
```

---

## 6. Cross-platform networking interface and recommended adapters

[`INetTransport`](include/waterengine/net_transport.hpp) is a C++ transport boundary, not a shipped lobby, relay or browser player. A game that needs native networking must supply a compatible provider and validate it on each target; the [Runner reference](docs/API_RUNNER.md) documents its opt-in contract.

| Use case | External technologies to evaluate | What is not included by this interface |
|---|---|---|
| PC distribution | Steamworks | Steam account, matchmaking and relay integration |
| Cross-platform services | Epic Online Services | SDK, accounts, permissions, device and cross-play validation |
| Self-hosted transport | ENet or GameNetworkingSockets | An adapter, server deployment and operational testing |
| Browser networking | WebSocket or WebRTC | A WaterEngine browser player or a validated browser transport |

---

## 7. Built-in AI production pipeline (out-of-the-box Vibe Coding workflow)

Use the following file conventions to organize AI-assisted work. They are project conventions, not an agent scheduler:

- `ROADMAP.md`: staged tasks with prerequisites and acceptance criteria.
- `STATUS.md` and `AGENTS.md`: work ownership, evidence and handoff.
- `WORKFLOW.md`: suggested model tiers and when to escalate; it does not select or activate models on your behalf.

---

## 8. Quick start

### 1. Start a game without building the engine

Follow the [getting-started guide](docs/GETTING_STARTED.md) with a compatible prebuilt Windows x64 Runner, or open the [Lua starter project](templates/lua-game/game.json). Use the installed binary’s `--help` and `--build-info` to verify options and features. A first logic-only run needs no native provider, GLB asset or Blender:

```powershell
.\engine\waterengine_runner.exe --game .\templates\lua-game --headless --ticks 3
```

### 2. Build the core or desktop Runner from source

Use the Windows x64 C++ developer shell (MSVC and Windows SDK), CMake and Ninja. Core-only CTest does not require desktop dependencies. For the desktop Runner with Lua, follow the pinned dependencies and explicit build flags in [SOURCE_BUILD.md](docs/SOURCE_BUILD.md). `scripts/setup.ps1 -FromArchives <directory>` is the documented offline dependency route. Source and packaged capabilities are not interchangeable.

### 3. Lua checks, packaging and device scope

Use the [Public API](docs/PUBLIC_API.md) and [Runner reference](docs/API_RUNNER.md) for Lua/JSON rules, replay, timing and packaging. [Android player notes](android/ANDROID_PLAYER.md) list its separate source build and preview capability scope. Desktop tests do not establish Android device performance.

---

## 9. License

- WaterEngine-owned engine code on this branch is offered under **[MIT + NO CLAUDE (MITNC-1.0)](LICENSE)**. It is source-available, not standard MIT or OSI open source.
- Previously published versions, including [v0.1.0-preview.3](https://github.com/waterdu/WaterEngine/releases/tag/v0.1.0-preview.3), keep their original MIT grants. See the [license scope and history](LICENSE-SCOPE.md).
- Third-party open-source component licenses are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
