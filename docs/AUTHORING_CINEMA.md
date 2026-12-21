# Windows 3D 演出时间线

用于实际 3D 关卡预览、CG 样片与出片工具。脚本持有播放/暂停和当前位置；引擎只按该整数 tick 采样，60 tick = 1 秒，不用墙钟。这不是战斗模拟、远端状态或预烘焙视频。

- 在 `presentation.json: levels.<id>.show_timeline` 注册关卡演出。 `duration_ticks` 范围 1..216000，`shots` 1..16 条，首镜从 0 开始，各镜相邻，最后的 `end_tick` 等于总时长。可给 `start_tick` 复核作品，不写由上一镜结束得出。 `chapters` 最多 32、`phrases` 最多 128，使用不交叠的 `{id,start_tick,end_tick}` 区间；上下文用短小 ASCII 字母/数字/下划线/连字符标识。边界为左闭右开；在结尾保留最终姿态。
- 各镜的 `keys` 是最多 64 个严格递增的局部 tick，首键必须为 0；只有一键时镜头固定，多键的末键需到本镜末尾。 `eye_cm/target_cm` 是三个厘米整数；`focal_mm` 12..300，省 `fov_degrees` 从 24 mm 竖幅的焦距换算；显式 FOV 18..90° 可单独控制构图。 `fstop_x10` 8..320，`focus_cm` 5..39900，`shutter_degrees` 1..360、`exposure_tenths_ev` −20..40。曝光不会暗中补偿为固定亮度；f-stop 选择景深，`dof:false` 关闭这一镜的景深但保留曝光。帧间运动模糊是否打开仍由环境 `effects.motion_blur` 控制。生产时间线若再叠加旧 `set_camera_cue`，旧 cue 仍是后置相机覆盖；验证绝对 seek 时不要叠加随调用历史变化的 cue。
- `curve` 选 `hermite`（默认）、`linear` 或 `step`。 `transition` 选 `cut`（硬切，`in_ticks:0`）、`blend`（匹配移动和曝光的单相机过渡，不是双路渲染）、`fade`（相邻镜分隔处淡出为黑再淡入；从当前帧采样，HUD 保持可读）。后两种需 `in_ticks:1..120` 且不长于入镜。长跳可像样例一样在 UI 先淡黑、更新绝对 tick 再淡入；渐变属于操作反馈，不被记进作品的原时间轴。
- `model_tracks` 可选，最多 12 条不同 `slot`，绑定 Lua 的场景实例 ID。每条 `keys` 1..64 个全局 tick，以 0 开始；物体位姿 `position_cm` 必填、`rotation_degrees` 为可连续跨圈的 [yaw,pitch,roll]、`scale_percent` 默认为 100。可指定 `clip` 及每键 `clip_tick`；这是 glTF 已有骨骼或形态键动画的绝对 60 Hz 取样，不改源 GLB、不会创造形态键，也不调用物理或混入角色状态；动画名拼错会产生 `RUNNER_CINEMA_CLIP_MISSING` 验证日志。没有层叠多轨混权；复杂复合请先做好 GLB 动画。
- 点击现有 authored button 后切 `cinema_focus_model` 来改焦点；按钮 ID 与被跟焦道具 ID 分开。跟焦到当帧实例中心投影深度，隐藏、位于镜头后方或未加载时会回退到本镜焦点距离。该输入只适用于无 preview_fighter/first_person 的关卡预览，不改旧相机或实时战斗。

```lua
assert(engine.set_ui_frame(hud, true, {
    preview_arena = "amber", preview_paused = true, cinema_tick = playhead,
    cinema_focus_model = focus_slot, scene_models = props
}))
```

在 Windows Runner 下运行 `--game tests/fixtures/w6-cinema-show`。可切换近焦 / 合金花、暖色庭院 / 冷色长廊，以及跨章节长跳。量化时使用该样例的 PCF、TAA/dithering 关闭，先让资源驻留，关闭按历史采样的运动模糊等时域效果，比较同 tick 的实际抓帧；不能由确定性数据数学推出所有使用噪声和时域累积的任意场景也逐像素一致。


可选的同 tick 音轨、源跳转和降级见 [Windows 故事音轨与镜头同步](AUTHORING_STORY_AUDIO.md)。只提交镜头 tick 不会自动开始播放。


Native story typography, chapter/scrub controls, and optional bounded `cinema_look`: [Narration and camera look-around](AUTHORING_NARRATION.md).
