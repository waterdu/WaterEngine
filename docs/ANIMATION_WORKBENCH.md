# Windows 离线动画工作台

安装 Blender 4.5 LTS（外部程序，不随 WaterEngine 打包）。从仓库根打开工作台：

```powershell
.\scripts\AnimationWorkbench.cmd
```

启动器从 `-Blender`、`BLENDER_EXE`、PATH 及 Windows Program Files 位置查找 4.5.x。第一次生成一个已蒙皮的合成人形 `build/animation-workbench/PoseLab.blend`，随后复用文件，不覆盖用户保存内容。进入原生 Animation 工作区、活动骨架 WorkbenchRig 和 Action `reach`。默认不安装插件、不联网、不运行 .blend 内嵌 Python。

1. 在下方 Action Editor 标尺选择第 17 帧（也可拖动播放头）。
2. 中间 Pose Mode 视口中选 `hand.R`（面向正视图时在画面左侧）。按 `R`, `Y`, `3`, `0`, `Enter`，再按 `I`。第 17 帧出现新关键帧。按 `Ctrl+S` 保存。
3. 在另一个终端用 `.\scripts\AnimationWorkbench.cmd -Export`。它只暂存活动骨架的蒙皮网格及当前那个 Action，再调用现有 `tools/blender/export_character.py`，打印 `character.glb` 与配套 `report.json` 路径。每次默认新建一个小导出目录，不覆盖以前的结果。检查精确片名和时长，可对照本页的候选准入步骤检查导出报告。

已有专用模板可显式传 `-Project <.blend> -Rig <骨架名> -Action <动作名> -Hand <手骨名>`，导出仅前三个字段。该骨架要在当前 View Layer，Action 必须已绑定其有效 slot。桥接不合并 NLA、不猜动作为何物，不替带约束/脚本的作者控制器自动视觉 Bake；复杂 rig 先用 Blender 原生 Bake 到导出骨架。打包只用最终 GLB；报告留作来源和排错，不依赖 Blender runtime。

## 扩展取舍

- **姿势微调默认零扩展。** Pose Mode、Action Editor 和 FBX/glTF 均已具备；同骨名同 rest pose 的重新烘焙走已有导出器，跨骨架用现有明确映射，别把姿势调整误当视频动捕。
- **新控制骨架可选 Rigify。** 本机 4.5.10 发行版自带 Rigify 0.6.10（GPL-2.0-or-later；亦见 [扩展版本表](https://extensions.blender.org/add-ons/rigify/versions/)）。隔离 Blender 进程中以 `addon_utils.enable("rigify", default_set=True, persistent=False)` 注册，实际执行 `bpy.ops.object.armature_basic_human_metarig_add()` 创建 29 骨，`bpy.ops.pose.rigify_generate()` 创建 222 骨控制器。没有保存用户偏好。UI 对应启用 Rigify、添加 Basic Human、对齐网格、Generate Rig、绑定/权重校验；至少五个阶段，已绑骨的姿势修改不值得先重新做这一套。
- **UE to Rigify 仅备选。** [Blender Extensions 发布记录](https://extensions.blender.org/add-ons/ue2rigify/versions/)所示发布支持 4.2 LTS 起、GPL 3 系列；[官方说明](https://github.com/EpicGames/BlenderTools)是基于节点的重定向，至少需要准备两套骨架、选映射模板或连接骨节点、转换/Bake 和验姿势，不是只改手的必要步骤。当前没有安装及执行该扩展，未验证 4.5 实机或其脚本操作入口，不作为阻塞依赖。

以上模板、脚本和示例是纯引擎离线工具，不要求作者安装额外的 Python，也不读入游戏源项目。

## 无头标准人形绑骨与重定向

用本机 Blender 4.5 和官方 [MPFB 2.0.18](https://extensions.blender.org/add-ons/mpfb/versions/)。插件 GPL-3.0-or-later；既有标准基体、骨架和权重数据为 [MakeHuman CC0 资产](https://www.makehumancommunity.org/about/license.html)。读取已有未绑骨标准人形，再由 MPFB 的公开 HumanService API 自动应用 game_engine 骨架和预存权重，不为任意网格推断关节。脚本验骨、验权重并先测右前臂35°变形，恢复中立后再导出。

从官方页下载 MPFB 2.0.18 ZIP。验证为 45,956,992 B，SHA-256 C075B3E9B94B8E5556A5F03F4653602D02EA306DE08126E8F55ED6DEE28A2DAD。在仅对当前 PowerShell 有效的独立扩展目录安装和执行，不改个人 Blender 设置：

```powershell
$blender = $env:BLENDER_EXE
$zip = (Resolve-Path ./build/mpfb-2.0.18.zip).Path
if ((Get-FileHash -LiteralPath $zip).Hash -ne 'C075B3E9B94B8E5556A5F03F4653602D02EA306DE08126E8F55ED6DEE28A2DAD') { throw 'MPFB SHA-256 mismatch' }
$env:BLENDER_USER_RESOURCES = Join-Path (Get-Location).Path 'build/human-rig-profile'
& $blender --offline-mode --command extension install-file -r user_default -e $zip
& $blender --background --disable-autoexec --offline-mode --python-exit-code 1 --python ./tools/blender/auto_rig_human.py -- --out-dir ./build/example-human
```

得到 model.fbx、rigged.blend 和 rig_report.json。有效体 13,380 顶点、53 骨。已有动作若为单 Action FBX 直接使用。若只拿到已烘焙的 Blender Action，可用工作台的现在活动槽和精确骨架、帧段导出独立 FBX（只要源骨架，不需要源网格）：

```powershell
& $blender --background --disable-autoexec --offline-mode ./build/capture.blend --python-exit-code 1 --python ./tools/blender/animation_workbench.py -- clip ./build/reach.fbx CaptureRig CapturedAction 1 25
& $blender --background --factory-startup --disable-autoexec --offline-mode --python-exit-code 1 --python ./tools/blender/export_character.py -- --model ./build/example-human/model.fbx --retarget-anim ./build/reach.fbx --retarget-map ./tools/blender/maps/rigify_basic_to_mpfb_game.json --out-dir ./build/example-human-reach
$sha = (Get-FileHash ./build/reach.fbx).Hash
python -B tools/assets/asset_tool.py animation ./build/example-human-reach/character.glb --report ./build/example-human-reach/report.json --clip reach --expect-source-sha256 $sha
```

以上映射仅用于 Rigify Basic Human **29骨 metarig** 到 MPFB game_engine，不用于222骨生成控制器。只有真实存在的 trunk/四肢骨可匹配；表不传 root 位移、手指或面部数据。其它骨架先给精确映射，不按近似名推断。只打包最终 GLB，资产许可、最终多帧姿势、脚滑和游戏时序分别验收；本流程不识别视频。

如果输入是已获授权的视频而不是 Action，请走 [Windows 离线视频到动画的一条命令](VIDEO_TO_ANIMATION.md)。

## Animation Workspace 一键入口（作者工具）

免费版随引擎提供离线 Animation Workspace（`tools/inspector`）。源码更新或首次使用时，把 `tools/blender` 的作者包（面板入口、`we_anim` 等，清单与 `tools/inspector/CMakeLists.txt` 的 install 保持一致）同步到 `authoring-tools/AnimationWorkspace`：

```powershell
.\scripts\InstallAnimationWorkspace.ps1          # 只同步 Python 作者包；加 -Check 仅报告差异
.\scripts\InstallAnimationWorkspace.ps1 -Build   # 有 build/deps/filament-1.81.2 时顺带编译安装 Inspector；PATH 无 CMake/MSVC 时自动定位 Visual Studio Build Tools 并加载 vcvars64 环境
```

打开某个游戏工程（等价于 `waterengine_inspector.exe --project <game.json> --blender <blender.exe>`）：

```powershell
.\scripts\AnimationWorkspace.cmd -Project path\to\game.json
```

在 Workspace 选中片段后打开编辑，会以 `--factory-startup --disable-autoexec --offline-mode` 启动 Blender 并加载 `we_anim` 侧栏（需工程自己的 `animation_workspace.json` 登记 `.blend` 源、Action 槽与 profile）。`AnimationWorkspace.ps1 -Check` 只打印解析出的 Exe / Project / Blender / 参数，不启动窗口；`-NoSync` 可跳过自动同步。

### 无头加载与绑定候选（官方 CLI）

`waterengine_inspector.exe --apply-candidate <game.json> <character> <slot>=<clip> [<slot>=<clip>...]` 是动画工作台 “Load exported clip → 拖到槽位 → Apply bindings...” 的无头等价入口，不需要 Filament 窗口，也不启动游戏：

- 读取 `build/animation-workspace/latest.json` 与审核通过的版本化 GLB，重算 GLB SHA-256 并核对审核指纹；候选缺失、被改写、基座模型已变化都拒绝（退出码 3，stderr 打印 `WORKSPACE_APPLY_BLOCKED <原因>`）。
- 直接从基座 GLB 与候选 GLB 的 JSON 块读取动画名，要求基座中每个已有动画名在候选中仍唯一存在（不丢动画库），请求的 `slot=clip` 槽位必须存在且片段唯一；不会做部分写入。
- 与 GUI 共用 `Document::save` 的原子 token 补丁：只改 `characters.<id>.model` 与指定 `animations.<slot>`，保留其他字节；`presentation.json` 在加载后被外部改动会拒绝应用。
- 成功时 stdout 打印 `WORKSPACE_APPLY_OK model=<相对路径> clip=<候选片名> sha256=<审核指纹> slots=<槽位列表>`。参数缺失或格式错误退出码 2。

```powershell
.\authoring-tools\AnimationWorkspace\waterengine_inspector.exe --apply-candidate ".\MyGame\game.json" 1 "attack_2=ReviewedLeap"
```

将项目路径、角色 ID、动作槽与片段名替换为自己项目中已经审核的值；上例不包含候选资源。

`retarget_humanoid.py` 的通用人形重定向除 Bip001 / Unity 命名外，还识别 `mixamorig:` 全部 30 个手指骨与 MPFB game_engine 命名（`pelvis`、`spine_01..03`、`neck_01`、`head`、`clavicle_l/r`、`upperarm_l/r`、`lowerarm_l/r`、`hand_l/r`、`thigh_l/r`、`calf_l/r`、`foot_l/r`、`ball_l/r`、`thumb_01_l` 等手指名），可直接把 Mixamo 单动作 FBX 重定向到 `auto_rig_human.py` 产出的 game_engine 骨架。Rigify 222 骨控制器与 29 骨 metarig 的导出仍走上文的精确映射表，不走自动候选名。

### 一键登记动画源

手写 `animation_workspace.json` 容易写错项目相对路径、Action 名或骨名。用 `scripts/RegisterAnimationSource.ps1`（或 `.cmd`）把已有 `.blend` 登记为某角色的动画源：

```powershell
.\scripts\RegisterAnimationSource.ps1 -Project path\to\game.json -Character 1 -Clip "Original idle" `
  -Blend authoring/idle.blend -Action IdleEdit -Profile authoring/idle-profile.json `
  -Preview authoring/idle.glb -PreviewClip IdleOriginal
```

- 路径可写工程相对路径或工程内绝对路径，登记表只保存 POSIX 相对路径；`game.json` 的 presentation 中不存在的角色、工程外文件、保留片名（`Edited xxxxxxxxxxxx`）都直接拒绝。
- 打开 `.blend` 校验：场景恰好一个骨架、Action 存在且有 slot、骨架当前活动 Action 与该 slot 正是登记项；profile 的 `schema`、`editable_action`、`original_action`、`joints`、`limits`、`hands`（四条指链、指骨、腕骨、手掌向量与角度字段）、`groups`、`protected_hands`、`attachment`（对象确实挂在指定骨骼上）、`root_motion`、`markers`、`duration` 全部与骨架吻合；`-Preview` 还会核对 GLB 2.0 内确有 `-PreviewClip` 同名动画。
- 已存在的片段名默认拒绝，需显式 `-Replace` 覆盖；`-DryRun` 只校验不写盘。写入用临时文件 + 原子替换，被拒绝时原登记表不变，打印 `WE_ANIM_SOURCE_REJECTED` 并返回退出码 3。

### Filament 蒙皮骨数预算（256 关节/ skin）

桌面与移动端的 Filament/gltfio 对单个 glTF skin 有 **最多 256 个关节** 的硬限制；超过时 Runner 启动会在 filamento 构建阶段拒绝（`bone count > 256`），不是渲染掉帧。修改或导入多骨角色时先检查每个 `skins[].joints` 长度：

- `tools/blender/export_character.py` 导出角色时按材质拆分网格、只把实际加权骨标为变形骨；超过 256 个唯一加权骨时按权重从小到大向最近父骨合并并写入 `report.json`。
- `append_animation_clip.py`（追加/导出新动作候选）与 `animation_review_gate.py`（作者审核门禁、准入）拒绝任一 skin 超过 256 关节的 GLB，并报 `exceeds Filament limit 256`；遇到时应拆分网格/蒙皮或裁剪未加权骨，不要把多出的骨骼简单丢弃到动画轨道中。
- 门禁检查的是 GLB 的实际 `skins[].joints` 数量；独立自制导出器也必须把每个 skin 控制在 ≤256，并保留 `JOINTS_0`/`WEIGHTS_0` 与 4 影响归一化。

### 单命令回归

```powershell
.\scripts\CheckAnimationTools.ps1        # 自动查找 Blender 4.5；-Keep 保留日志目录
```

在临时目录内顺序运行全部 Blender 无头测试（live_guard、transactions、panels 源码树与安装副本、humanoid_batch、authoring_fixes、retarget_humanoid、register_animation_source、不依赖私人资产的合成工程 `test_workspace_a2.py --synthetic` 编辑/导出双链路，以及存在真实 `build/T1-R8-autorig/human/rigged.blend` 时的 `test_retarget_real_rig.py`）、纯 Python 的 `test_append_animation_clip.py`、复核门禁夹具生成 + 扫描 + 契约测试，以及临时引擎副本上的作者复核 intake 端到端流程；逐步打印 PASS/FAIL，失败附日志尾部并返回非零。真实 MPFB `rigged.blend` 的单测也可单独运行：`blender --background --factory-startup --disable-autoexec --offline-mode --python-exit-code 7 --python tools/blender/tests/test_retarget_real_rig.py -- --rigged build/T1-R8-autorig/human/rigged.blend`。

统一验收入口是根目录 `CheckAll.cmd`（`scripts/check_all.ps1`）：自动选择带 `luac.exe` 且 CTest 清单较新的构建目录，依次运行 `CheckHeadless`（核心无头 CTest）、`CheckLua -VerifyNegatives`（Lua/LuaLS/文档漂移）和 `CheckAnimationTools`（动画工具链），输出三段 PASS/FAIL 汇总，任一失败返回非零；可用 `-BuildDir`、`-Blender`、`-Python` 显式指定，或 `-SkipHeadless` / `-SkipLua` / `-SkipAnimation` 跳过单个阶段。
