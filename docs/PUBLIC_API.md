<a name="waterengine-公开-api-参考"></a>

# WaterEngine 公开 API 参考

第一次做项目，先看 [上手手册](GETTING_STARTED.md)；已经知道要找哪个函数、字段或命令，用下面的对应入口。

<a name="目录"></a>

## 目录

| 我要做什么 | 从哪里查 |
| --- | --- |
| **写 Lua**：UI、玩家流程、镜头、保存 | [Lua 行为与错误](API_LUA.md) · [按函数名查参数和返回类型](LUA_API_SIGNATURES.md) |
| **填项目／场景 JSON**：关卡、角色、灯光、素材 | [项目与场景字段](API_PROJECT.md#json-配置) · [环境字段规范](AUTHORING_ENVIRONMENT.md) |
| **运行／自动化**：无头验收、回放、截图、计时、打包 | [Windows Runner 与 CLI](API_RUNNER.md#windows-runner-与-sdk) |
| **开发 C++／原生插件**：编译引擎或接对局提供方 | [源码构建手册](SOURCE_BUILD.md) · [公开原生 C ABI](API_RUNNER.md#原生提供方与-c-abi)（非通用 C++ 插件 SDK） |

## 常见任务

- [先跑一个最小项目](GETTING_STARTED.md#开始一个项目)：`game.json` 加一个 Lua 文件，先用 Windows `--headless` 验证入口。
- [接角色与对局](API_LUA.md#对局请求与提示)：查 `start_match`、角色 ID 与拒绝条件。
- [布置场景与灯光](API_PROJECT.md#json-配置)：查 `presentation`、`levels[id].environment` 与默认值。
- [回放、截图、导出](API_RUNNER.md#windows-runner-与-sdk)：查帧范围和输出要求；测帧耗不能拿截图当基线。

## 支持与维护

- [平台矩阵和版本探针](API_RUNNER.md#平台和版本)：能无头解析，不等于有图形或声音；Windows 预览，不等于 Android 真机已验。

- [维护约定与检查命令](API_RUNNER.md#边界与维护)：Lua 签名只来自 [API manifest](../src/script/api_manifest.json)。JSON／CLI 以各自解析器和行为测试为准。

## 旧书签索引

旧 `PUBLIC_API.md#…` 链接仍可定位到下表；点击同名条目进入完整参考。

| 兼容书签 | 兼容书签 | 兼容书签 |
| --- | --- | --- |
| <a name="开始一个项目"></a>[开始一个项目](GETTING_STARTED.md#开始一个项目) | <a name="平台和版本"></a>[平台和版本](API_RUNNER.md#平台和版本) | <a name="lua-接口"></a>[Lua 接口](API_LUA.md#lua-接口) |
| <a name="回调类型与结果"></a>[回调、类型与结果](API_LUA.md#回调类型与结果) | <a name="相机投影与平面拾取view-projection-v1"></a>[相机投影与平面拾取（`view-projection-v1`）](API_LUA.md#相机投影与平面拾取view-projection-v1) | <a name="第一人称-walkerwalker-v2"></a>[第一人称 walker（`walker-v2`）](API_LUA.md#第一人称-walkerwalker-v2) |
| <a name="关卡动态对象与碰撞代理level-objects-v1"></a>[关卡动态对象与碰撞代理（`level-objects-v1`）](API_LUA.md#关卡动态对象与碰撞代理level-objects-v1) | <a name="第一人称相机与输入windows-桌面预览"></a>[第一人称相机与输入（Windows 桌面预览）](API_LUA.md#第一人称相机与输入windows-桌面预览) | <a name="玩家截图导出screenshot-export-v1"></a>[玩家截图导出（`screenshot-export-v1`）](API_LUA.md#玩家截图导出screenshot-export-v1) |
| <a name="运行时文字位图与自适应音乐层"></a>[运行时文字位图与自适应音乐层](API_LUA.md#运行时文字位图与自适应音乐层) | <a name="动态场景节点扩展scene_models_version1"></a>[动态场景节点扩展（`scene_models_version()==1`）](API_LUA.md#动态场景节点扩展scene_models_version1) | <a name="环境扩展雨量湿面与昼夜"></a>[环境扩展：雨量、湿面与昼夜](API_LUA.md#环境扩展雨量湿面与昼夜) |
| <a name="画布输入和预览"></a>[画布、输入和预览](API_LUA.md#画布输入和预览) | <a name="windows-设置候选窗口握手和拖条"></a>[Windows 设置候选：窗口握手和拖条](API_LUA.md#windows-设置候选窗口握手和拖条) | <a name="项目数据与保存"></a>[项目数据与保存](API_LUA.md#项目数据与保存) |
| <a name="对局请求与提示"></a>[对局请求与提示](API_LUA.md#对局请求与提示) | <a name="镜头动画音频与-vfx"></a>[镜头、动画、音频与 VFX](API_LUA.md#镜头动画音频与-vfx) | <a name="windows-3d-演出绝对寻址"></a>[Windows 3D 演出绝对寻址](API_LUA.md#windows-3d-演出绝对寻址) |
| <a name="json-配置"></a>[JSON 配置](API_PROJECT.md#json-配置) | <a name="windows-runner-与-sdk"></a>[Windows Runner 与 SDK](API_RUNNER.md#windows-runner-与-sdk) | <a name="边界与维护"></a>[边界与维护](API_RUNNER.md#边界与维护) |
| <a name="cinematic-vfx-p0-windows-desktop"></a>[Cinematic VFX P0 (Windows desktop)](API_PROJECT.md#cinematic-vfx-p0-windows-desktop) | <a name="confirmed-contact-cues-and-stage-declaration-dim-desktop"></a>[Confirmed contact cues and stage declaration dim (desktop)](API_PROJECT.md#confirmed-contact-cues-and-stage-declaration-dim-desktop) | <a name="project-wav-cue-bank"></a>[Project WAV cue bank](API_PROJECT.md#project-wav-cue-bank) |
| <a name="optional-projectile-surface-cues-windows-desktop"></a>[Optional projectile surface cues (Windows desktop)](API_PROJECT.md#optional-projectile-surface-cues-windows-desktop) | <a name="local-direct-matches-optional-windows-provider"></a>[Local direct matches (optional Windows provider)](API_RUNNER.md#local-direct-matches-optional-windows-provider) | <a name="application-authored-loopback-menu"></a>[Application-authored loopback menu](API_RUNNER.md#application-authored-loopback-menu) |
| <a name="authenticated-application-provided-peer-relay"></a>[Authenticated application-provided peer relay](API_RUNNER.md#authenticated-application-provided-peer-relay) | <a name="static-level-preview-camera"></a>[Static level preview camera](API_PROJECT.md#static-level-preview-camera) | <a name="hdr-skies-and-independently-baked-probes"></a>[HDR skies and independently baked probes](API_PROJECT.md#hdr-skies-and-independently-baked-probes) |
| <a name="frame-rate-overlay-and-level-ambience"></a>[Frame-rate overlay and level ambience](API_RUNNER.md#frame-rate-overlay-and-level-ambience) | <a name="windows-landscape-touch-preview-and-authoritative-movement"></a>[Windows landscape touch preview and authoritative movement](API_RUNNER.md#windows-landscape-touch-preview-and-authoritative-movement) | <a name="同一场景中的多个-3d-模型"></a>[同一场景中的多个 3D 模型](API_PROJECT.md#同一场景中的多个-3d-模型) |
| <a name="offline-character-animation-acceptance"></a>[Offline character animation acceptance](API_RUNNER.md#offline-character-animation-acceptance) | <a name="android-character-texture-authoring-offline"></a>[Android character texture authoring (offline)](API_RUNNER.md#android-character-texture-authoring-offline) | <a name="desktop-depth-plate-preview"></a>[Desktop depth-plate preview](API_PROJECT.md#desktop-depth-plate-preview) |
| <a name="windows-plate-compositor-foreground-and-editing-w23w24"></a>[Windows plate compositor foreground and editing (W23/W24)](API_PROJECT.md#windows-plate-compositor-foreground-and-editing-w23w24) | <a name="title-card-v1-editorial-authoring-w25"></a>[title-card-v1 editorial authoring (W25)](API_PROJECT.md#title-card-v1-editorial-authoring-w25) | <a name="windows-w26--w27"></a>[Windows W26 / W27](API_PROJECT.md#windows-w26--w27) |
| <a name="flat-layer-v1--fx2d-layer-v1-windows-w28"></a>[flat-layer-v1 / fx2d-layer-v1 (Windows, W28)](API_PROJECT.md#flat-layer-v1--fx2d-layer-v1-windows-w28) | <a name="caption-karaoke-v1-w29"></a>[caption-karaoke-v1 (W29)](API_PROJECT.md#caption-karaoke-v1-w29) | <a name="w30-and-w31-author-tools"></a>[W30 and W31 author tools](API_PROJECT.md#w30-and-w31-author-tools) |
| <a name="billboard-card-world-w32-windows"></a>[Billboard card world (W32, Windows)](API_PROJECT.md#billboard-card-world-w32-windows) |  |  |
