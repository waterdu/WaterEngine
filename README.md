# WaterEngine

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
  <img src="https://img.shields.io/badge/License-MIT-green.svg" alt="MIT License" />
</p>

**WaterEngine** is a lightweight **four-language game engine foundation built for AI Vibe Coding**. The desktop Runner targets Windows x64; Android ARM64 is a separate preview.

AI can write code in seconds, but the rest of the feedback loop can still drag: **compilation, configuration an agent must learn to read, mistakes that only appear in play, and several AI windows touching the same scene or build directory.**

WaterEngine was built around these pain points: **C++20 for simulation and rendering, Lua 5.4 + LuaLS for gameplay iteration and offline checks, and Python for Blender asset automation.** The goal is for developers and multiple AIs to collaborate as smoothly as flowing water.

> The engine code is under the **MIT license**. This source preview includes the core, desktop rendering, Lua host, optional offline Blender tools and test framework. It does not ship a proprietary game, a network provider, or platform SDKs.

---

## 1. Core design principles (built for AI Vibe Coding)

Traditional engines are designed around "a human engineer clicking the mouse in a heavy visual editor." WaterEngine is designed around **"a developer directing multiple AIs to iterate fast + automatic verification."** Every trade-off follows these 4 priority levels:

| Priority | Principle | Core goal |
|---|---|---|
| **1** | **Low AI development cost** | Compress context, avoid repeated compilation and blind rework, reduce token and high-tier model consumption. |
| **2** | **Fast developer verification** | Open a playable build at any time, tweak parameters and feel instantly, shorten the feedback loop. |
| **3** | **AI self-verification** | Use headless simulation, automated battles, screenshots, and recordings so AI can complete regression testing and result checks on its own. |
| **4** | **Multi-AI parallel development** | Separate module ownership and build directories; review shared contracts before integrating. |

---

## 2. Why is AI Vibe Coding painful in traditional engines? (Hardcore four-engine comparison)

### 1. Pain points and experience comparison

| Dimension | **WaterEngine** | Unity | Godot | Unreal Engine |
|---|---|---|---|---|
| **AI Vibe Coding workflow** | Lua/JSON/text-first, generated API declarations and offline checks. | C# and text serialization are available; many authors configure assets through the Inspector. | GDScript and text scenes work well in a code-first workflow. | C++ is text-based; Blueprint assets use the editor's own workflows. |
| **Parallel work** | Plain-text contracts and separate build directories reduce overlap; shared changes still need coordination. | Use separate checkouts and divide ownership of scene/prefab edits. | Text scenes can be diffed; changes to the same scene still need coordination. | Divide ownership of binary assets and use source control. |
| **Mobile workflow** | ARM64 Android preview; measure package size, memory and frame time on devices. | Mobile tooling; results depend on project and settings. | Mobile exports; results depend on the rendering path and content. | Mobile renderer and device profiles; results depend on project and settings. |
| **Rendering and networking** | Filament PBR and toon materials; public transport/provider contracts, not a bundled network stack. | Engine rendering and separately chosen network packages. | Engine rendering and multiplayer APIs. | Engine rendering and networking/replication tools. |

### 2. Feedback-loop examples and measured verification

> The worst thing in AI Vibe Coding is not that AI writes code slowly, but that **"AI finishes the code in 3 seconds, then waits 1 minute for the engine to compile/start/enter the scene, discovers a typo, and does it all again."**

| Workflow | WaterEngine behavior | Comparable approach elsewhere |
|---|---|---|
| Edit gameplay and validate | Generated Lua declarations, LuaLS and focused CTest | Use each engine's own script or native build tooling and match the workload |
| Render a scene or effect | Desktop samples can verify selected render paths | Compare the same scene, output size and measured startup conditions |
| Check deterministic movement | Replay fixed-step inputs and compare recorded results | Use equally scoped recorded inputs and output checks |

**Checked on one Windows x64 machine:** the audited core build passed **88/88 CTest tests** (2.21 s); the desktop + Lua build passed **111/111** (15.54 s), and the supplied Lua template ran for three headless ticks. These are test-run timings, excluding compilation, not startup, device performance or an apples-to-apples ranking of engines.

---

## 3. Why mix these 4 languages?

Many people find "4 languages" complicated, but it is the opposite: **let each language do the one thing it does best, without crossing boundaries or forcing anything, and it becomes simpler**:

| Language | What is it for? | Why is it irreplaceable? |
|---|---|---|
| **C++20** | Engine foundation (rendering, simulation, geometry, platform APIs) | Native control over memory, resource lifetime and fixed-step simulation; no blanket performance guarantee. |
| **Lua 5.4 (+ LuaLS)** | Runtime gameplay, UI/guide flow and numeric orchestration | Small author-facing surface, generated declarations and offline diagnostics; hot reload is development-only where the host enables it. |
| **Python** | **Only the offline bridge to Blender** (never enters the game runtime) | Blender is the open-source 3D creation standard, and its native scripting language is Python. Use Python to export models as `.glb` and check bone/weight budgets automatically; AI can validate art assets with one command. |
| **Filament Mat / GLSL** | 3D materials and cartoon rendering (Toon / outline / HUD) | Offline material compilation where supported; Android and desktop scenes are not guaranteed to look identical. |

### Why choose this scripting language?

When choosing a scripting language for a C++ mobile game, three questions **directly determine whether making games with AI is pleasant and whether players get smooth performance**:

1. **Why is "seconds from code change to visible result" a matter of life and death?**
   - A small edit may still trigger a compile, reload or scene startup depending on the engine. WaterEngine keeps frequent gameplay edits in Lua; use the development host's opt-in reload or restart the sample when that host does not reload. C++ changes still require recompilation.
2. **Why insist on "error prevention (static type checking)"? What happens without it?**
   - A typo like `health` → `heath` or passing the wrong type can surface only when the player reaches that skill. **LuaLS and generated declarations catch many such mistakes offline**; runtime tests still cover dynamic behavior.
3. **The art assets are already several gigabytes—why does "large script engine size" matter to developers and players?**
   - **It matters a lot!** "Runtime size" here is not compared with the later gigabyte-sized hot-update art packs; it directly affects three things:
     - **First download:** splitting authored content and optional development tooling from the player reduces what has to be shipped.
     - **Memory and cold start:** track what actually loads on representative phones; offline converters do not need to ship with the player.
     - **Frame time:** Lua and other runtimes can have GC cost. Measure worst frames and memory on representative gameplay, not only binary size.

### Mobile game language comparison (scripting languages and native/engine languages)

WaterEngine does not choose "one scripting language over another"; it puts a **native high-performance layer** and an **upper gameplay-authoring layer** in the same engine. The table compares C++, C#, Python, JavaScript/TypeScript, Lua/Luau, GDScript/Blueprints and other languages and workflows side by side. Lua is WaterEngine's gameplay scripting layer, C++ is the low-level executor, and Python is only an offline asset tool.

| Language / approach | Which layer? | How fast is one-line change to result? | Can it catch AI typos early? | Runtime cost and mobile friendliness | Is it handy with C++? | Overall recommendation |
|---|---|---|---|---|---|---|
| **C++20** | Simulation, rendering and platform adaptation | Requires compilation | Compile-time checks | No VM required for native code; cost depends on implementation | Native | ⭐⭐⭐⭐⭐ foundation; ⭐⭐ frequent gameplay edits |
| **Lua 5.4 (+ LuaLS)** | Gameplay, UI and numeric orchestration | No C++ rebuild for Lua edits; dev reload when enabled | LuaLS checks annotated interfaces | Small embedded runtime; includes GC | Straightforward C API | ⭐⭐⭐⭐⭐ gameplay-layer choice here |
| **Luau** | Alternative gameplay scripting | Depends on host | Gradual typing | Depends on host and workload | Requires embedding/integration | ⭐⭐⭐⭐⭐ where the host already uses it |
| **C# + .NET** | Gameplay and tooling in engines such as Unity | Compile/reload behavior depends on tooling | Strong static typing | Managed runtime; profile GC and packaging | Via bindings | ⭐⭐⭐ |
| **Python** | **Offline tooling in WaterEngine** (Blender pipeline) | Run offline batches | Optional types | Not shipped with the WaterEngine player | via offline tools | ⭐⭐ runtime here; ⭐⭐⭐⭐⭐ Blender tools |
| **JS / TS + QuickJS, etc.** | Embedded scripting or web front end | Depends on host/toolchain | TypeScript and checked JavaScript workflows can help | Depends on chosen runtime | Requires bindings | ⭐⭐⭐⭐ |
| **GDScript / Blueprints and other engine-native languages** | Gameplay scripting or visual scripting inside a specific engine | Fast inside the editor | Limited; visual graphs are hard to text-diff | Depends on the engine | Coupled to its own engine | ⭐⭐⭐ |
| **AngelScript and other embedded scripts** | Game script layer | Faster | Yes | Light | Handy | ⭐⭐⭐⭐ |

**Why does WaterEngine end up with C++ + Lua + Python?** C++ handles foundation performance and cross-platform capability, Lua handles high-frequency gameplay and UI edits, and Python only runs the Blender offline asset export. The three have clear boundaries and do not compete for responsibility. C#, JS, GDScript, Blueprints, and others each have their uses; WaterEngine does not require every project to put all languages into the runtime, nor does it treat every language as a "scripting language" for an adversarial comparison.

### A different trade-off: Godot's integrated language and WaterEngine's Lua

[Godot's documentation](https://docs.godotengine.org/en/latest/getting_started/step_by_step/scripting_languages.html) explains why it builds GDScript around its engine and editor. WaterEngine makes a different choice: use Lua 5.4 as a small embedded author-facing layer and publish LuaLS declarations for the engine boundary. The trade-off is editor integration versus a text-first, tool-agnostic scripting workflow, not a proven ranking of AI accuracy.

---

## 4. What kind of engine architecture truly enables "multi-AI parallel development with fewer conflicts"?

In traditional engines, running 3 AI windows at once almost always causes a fight—because traditional engines have four natural sources of conflict: **single-instance editor locks, huge single-file scenes (`.unity`/`.uasset`/`.tscn`), global shared state, and a shared build directory**.

WaterEngine is designed from the architecture up around **5 parallel-development laws**, so multiple AI windows can work like a pipeline—each doing its own part and integrating after review:

| Parallel mechanism | Which conflict does it solve? | How it works in WaterEngine |
|---|---|---|
| **1. Contract-first** | Prevents "A changed the foundation and B's half-written code breaks everywhere" | Cross-layer work relies only on thin contracts (`api_manifest.json` and `include/waterengine/*.hpp`). Once contracts are fixed, the C++ window and Lua window develop in parallel without waiting for each other. |
| **2. Read-only snapshots + event streams** | Prevents "UI / audio / effects fighting over state" | Core simulation emits only read-only state snapshots and event streams each frame; UI, audio, and rendering windows subscribe to events and **do not know each other exists**. |
| **3. Text scene configuration + offline asset pipeline** | Reduces merge conflicts in authoring data | Logic, configuration and material sources are text; binary GLB assets go through offline export with a JSON report. |
| **4. Isolated builds and targeted tests** | Avoids contention for one shared build folder | Use independent directories or branches and focused tests such as `ctest -R <module>`. |
| **5. Physical layer isolation** | Prevents context bloat and accidental edits to others' code | Core simulation (`src/core`), script host (`src/script`), rendering (`src/desktop`), and asset pipeline (`tools/blender`) are physically isolated; each AI only reads a small set of files in its own layer. |

```mermaid
flowchart TB
    subgraph AI["Multi-AI parallel development (independent work areas)"]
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
        CPP["C++20 headless core & platform layer<br/>(Windows desktop / Android ARM64 preview)"]
        LUA["Lua 5.4 + LuaLS host<br/>(opt-in development reload at frame boundaries)"]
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
│   ├── script/            # [Parallel slot B] Lua 5.4 host, api_manifest.json, hot reload
│   ├── desktop/           # [Parallel slot C] SDL3 + Google Filament rendering, spring-bone/VFX bridges, toon materials, HUD
│   ├── android/           # Android arm64 native packaging entry
│   └── sample/            # Standalone sample scenes (e.g. the lighthouse)
├── tools/
│   ├── blender/           # [Parallel slot D] Python + Blender offline export (characters/levels via export_level.py) & deterministic checks
│   ├── audio/             #   - Offline audio pipeline (convert_wav48k.py: 48kHz PCM WAV batch conversion & verification)
│   └── lua_defs/          # LuaLS type declarations generated from api_manifest.json
├── templates/
│   └── lua-game/          # Minimal Lua/JSON author project
├── scripts/               # Dependency setup, regression and API sync tools
└── tests/                 # CTest cases and Lua error/compatibility examples
```

> **All-in-one engine philosophy (minimal game repo)**: All generic capabilities (C++20 foundation frameworks + Python offline tools) live directly inside `WaterEngine` without a fragmented plugin ecosystem; game repositories focus on **Lua gameplay scripts + JSON data configs + assets**, keeping engine and game cleanly decoupled.

---

## 5. Understand usage in 10 lines of code (AI writes, then verifies)

The LuaLS declarations come from `api_manifest.json`. This excerpt is based on the tested [Lua starter](templates/lua-game/scripts/main.lua); see the [public API](docs/PUBLIC_API.md) for callbacks and their fields.

```lua
---@param sim SimSummary
function on_sim_summary(sim)
    assert(engine.set_hud_state(
        "WaterEngine Lua starter", "Lua project running", 1.0,
        "", 0.0, "", "", "", false))
end
```

---

## 6. Cross-platform networking interface and recommended adapters

The public [`INetTransport` contract](include/waterengine/net_transport.hpp) and optional [native match interfaces](docs/PUBLIC_API.md) are integration points, not a bundled transport or matchmaking service. Applications provide and validate their own adapters and platform entitlement. The examples below are options to evaluate, not integrations shipped in this source tree.

| Target platform | Recommended networking solution | Characteristics and use cases | Official entry |
|---|---|---|---|
| **PC (Steam)** | **Steamworks SDK** | Platform lobbies, invitations and relay services where entitled | [Steamworks](https://partner.steamgames.com/doc/features/multiplayer) |
| **Cross-platform play** | **Epic Online Services (EOS)** | Evaluate lobbies, P2P/relay and account services for the target platforms | [EOS](https://dev.epicgames.com/docs/epic-online-services) |
| **PC / mobile self-hosted** | **ENet / GameNetworkingSockets** | Lightweight open-source reliable UDP libraries; suitable for authoritative servers and low-latency action games | [ENet](https://github.com/lsalzman/enet) · [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) |
| **Web browser** | **WebSocket / WebRTC** | Natively supported by browsers; WebSocket suits turn-based/auto-battler games, WebRTC DataChannel suits low-latency real-time battles | [MDN WebSocket](https://developer.mozilla.org/en-US/docs/Web/API/WebSocket) · [MDN WebRTC](https://developer.mozilla.org/en-US/docs/Web/API/WebRTC_API) |

---

## 7. AI production workflow (from a template to a verified build)

Start with [the Lua/JSON template](templates/lua-game/) and [project layout](docs/GAME_PROJECT_LAYOUT.md). Keep the useful parts of an AI production pipeline, without embedding a team's internal task notes:

- **Small numbered steps:** record prerequisites and explicit acceptance checks.
- **Short handoffs:** capture the changed files, measured evidence and what is not verified.
- **Effort by complexity:** use light models for mechanical work; reserve architecture or regression work for deeper review.

---

## 8. Quick start (no heavy IDE; one command line for AI)

> A Visual Studio IDE is not required. Use the Windows x64 C++ Build Tools with Windows SDK, CMake and Ninja in a developer shell.

### 1. Prepare Windows build tools and dependencies

Use x64 MSVC and a Windows SDK, CMake, Ninja and PowerShell. The [source-build guide](docs/SOURCE_BUILD.md) lists pinned dependencies and how to use cached archives; `setup.ps1` verifies dependency hashes.

### 2. Build and test the headless core (no optional dependencies)

```powershell
cmake -S . -B build/core -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON
cmake --build build/core
ctest --test-dir build/core --output-on-failure
```

### 3. Enable Lua and the Windows desktop Runner

```powershell
.\scripts\setup.ps1
cmake -S . -B build/preview -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON -DWATERENGINE_SCRIPT=ON -DWATERENGINE_DESKTOP=ON
cmake --build build/preview
ctest --test-dir build/preview --output-on-failure
.\build\preview\waterengine_runner.exe --game .\templates\lua-game --headless --ticks 3
```

See [Android ARM64 preview](android/ANDROID_PLAYER.md) for its separate toolchain and device checks, and [Animation Workspace](tools/inspector/README.md) for the optional Blender workflow.

---

## 9. Open source license

- This project is open-sourced under the **[MIT License](LICENSE)**; you are free to use, modify, and commercially integrate it.
- Third-party open-source component licenses are listed in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
