# Windows 离线流程：授权视频 → 骨骼动作 GLB

这是技术参考链，不是动作成品自动签收。视频选取、许可、成片辨识度和技能规则仍由作者决定。Blender、MPFB、BlendArMocap NX 和 Python 都只在离线构建端使用；游戏只引用最终 GLB 的确切片名，不带入视频、插件、模型权重或 Python。

## 一次性准备

- **Windows x64 Blender 4.5.10 LTS**（随此版本的 Python 3.11 和 Rigify 0.6.10），单独安装。设 BLENDER_EXE 或给脚本传绝对路径。Git 用于确认外部插件的固定版本；FFmpeg 只在准备视频片段时用。
- 在一个独立依赖目录创建 blendarmocap_nx Git checkout，固定 [BlendArMocap NX](https://github.com/Ivangeraldo/BlendArMocap-UpdatedAPIPort-2026) commit **543a7473a3445d498cd4bfaec7667abe68c2aee7**，版本 **1.7.3 / GPL-3.0**。不修改其源码；若此前运行已写回未暂存的 prefs.json，入口只允许这一项，并在本次输出目录从 HEAD 创建自己的偏好副本，不用插件树里的偏好。
- 在该依赖目录的 verified-pydeps 提供 [锁定的 Windows wheels](../tools/blender/nx-wheels.lock.json)，含 MediaPipe 0.10.33、OpenCV contrib 5.1.0、NumPy 2.4.6。首次按锁中官方 PyPI URL 下载，逐项比对大小和 SHA-256，然后用 Blender 内置 Python 安装到目录，不做全局安装：python.exe -m pip install --no-index --find-links <已核对wheelhouse> --only-binary :all: --target <依赖目录>/verified-pydeps mediapipe==0.10.33。锁外包不要混入。
- 依赖目录的 models/pose_landmarker_full.task 来自 [MediaPipe Full v1 官方模型](https://storage.googleapis.com/mediapipe-models/pose_landmarker/pose_landmarker_full/float16/1/pose_landmarker_full.task)，SHA **5134A3AAD27A58B93DA0088D431F366DA362B44E3CCFBE3462B3827A839011B1**。另备官方 [MPFB 2.0.18](https://extensions.blender.org/add-ons/mpfb/versions/) ZIP（GPL-3.0-or-later，SHA **C075B3E9B94B8E5556A5F03F4653602D02EA306DE08126E8F55ED6DEE28A2DAD**）。入口只在独立 Blender profile 使用或安装 MPFB，默认在 ZIP 旁的 blender-profile 目录；不要传入个人日常 Blender 配置。MakeHuman 标准骨架/基体/权重作为 [CC0 资产](https://www.makehumancommunity.org/about/license.html)；使用其他网格或动作要独立核对许可。

## 人工选段后，运行一条命令

确认授权，选无遮挡、全身可见的短段，记下原链接、许可和起止时间。准备恒定 24 FPS、12–250 帧的本地视频；用 FFmpeg 时用 hflip 抵消固定版本 NX 自带镜像，不要把镜像当成左右手互换。不同素材别照搬示例的 crop。下例恰为 54 帧：

~~~powershell
ffmpeg -n -ss 7.00 -i ./build/capture-input/original.mp4 -t 2.25 -an -vf 'crop=970:970:230:35,scale=640:640:flags=lanczos,hflip,fps=24' -c:v libx264 -pix_fmt yuv420p ./build/capture-input/prepared.mp4

./scripts/AnimationFromVideo.cmd -InputVideo ./build/capture-input/prepared.mp4 -ExpectedFrames 54 -CaptureWork ./build/nx-dependencies -MpfbZip ./build/mpfb-2.0.18.zip -OutDir ./build/animation-review/first -ActionName MyReviewedAction -SourceNote "source URL; license URL; original source cut 7.00-9.25s"
~~~

命令依次执行 **现成 NX 本地捕捉 → Blender visual bake → 新进程复读 Action 和 FBX → 现成 MPFB 对标准人形绑骨并验证局部形变 → 已有显式骨映射重定向 → 现有 GLB 报告审计**。没有自写识别、追踪或姿态求解，入口也不联网下载依赖。重复跑要换一个新 OutDir；在固定缓存中重用一次性依赖。

输出 export/character.glb 与 export/report.json；其精确 GLB 片名固定为 nx-exercise，ActionName 用于源 Blender Action；不要把两者混写进游戏映射。run.json 哈希锁定输入、源 FBX、GLB 和报告；其它阶段按名留日志。22 对显式重定向映射、53 皮肤骨是结构门，**不等于 22 骨被插件有效追踪**。只有 status=technical_validation_passed 才完成技术链。版本或 SHA 错、源被改、覆盖现有目录、24 FPS 或解码/跟踪帧数不符、复读骨表不符、重定向时长或来源不符都会失败，保留现有阶段日志而不是输出一个成功标记。

## 作者签收，不用命令结果替代

按动作意图逐阶段，对照锁定机位的原素材和游戏预览；例如发球检查抛球手、抬肘和持拍剪影、过顶挥击、全身离地/落地与跨身随挥。参考视频镜头参数未知时，不把固定画面对比叫精确相机标定。当前默认插件映射丢失部分头/手/脚掌、手指和根运动，机位外遮挡会传到关节；54/54 捕捉也不能保证发球可辨认。正式技能优先选意图清楚且适合角色的已有授权成品，或在 [原生 Blender 工作台](ANIMATION_WORKBENCH.md) 复核和人工修关键姿势后再打包。该插件内部计时让重跑未必字节一致，验证按阶段采样、骨架、色块对照、动作相位和事件；单次 SHA 只标识该次产物。
