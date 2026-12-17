# Windows 离线动画工作台

安装 Blender 4.5 LTS（外部程序，不随 WaterEngine 打包）。从仓库根打开工作台：

```powershell
.\scripts\AnimationWorkbench.cmd
```

启动器从 `-Blender`、`BLENDER_EXE`、PATH 及 Windows Program Files 位置查找 4.5.x。第一次生成一个已蒙皮的合成人形 `build/animation-workbench/PoseLab.blend`，随后复用文件，不覆盖用户保存内容。进入原生 Animation 工作区、活动骨架 WorkbenchRig 和 Action `reach`。默认不安装插件、不联网、不运行 .blend 内嵌 Python。

1. 在下方 Action Editor 标尺选择第 17 帧（也可拖动播放头）。
2. 中间 Pose Mode 视口中选 `hand.R`（面向正视图时在画面左侧）。按 `R`, `Y`, `3`, `0`, `Enter`，再按 `I`。第 17 帧出现新关键帧。按 `Ctrl+S` 保存。
3. 在另一个终端用 `.\scripts\AnimationWorkbench.cmd -Export`。它只暂存活动骨架的蒙皮网格及当前那个 Action，再调用现有 `tools/blender/export_character.py`，打印 `character.glb` 与配套 `report.json` 路径。每次默认新建一个小导出目录，不覆盖以前的结果。检查精确片名和时长，用 导出报告校验。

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
