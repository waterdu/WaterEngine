# Windows 故事音轨与镜头同步

故事音轨不是把长 WAV 注册成短 SFX，也不改变现有 `set_audio_layers` 对音乐分层的控制。关卡需要 `show_timeline`，再登记可选 `show_audio` 数组，由同一预览时间驱动。

```json
"show_audio": [
  {"id":"narration","file":"assets/cg/narration.wav","start_tick":12,
   "trim_tick":1800,"length_ticks":240,"gain_percent":75},
  {"id":"music","file":"assets/cg/strings.wav","start_tick":0,
   "trim_tick":0,"length_ticks":264,"gain_percent":60}
]
```

- 1..4 条资产，`id` 是唯一简短 ASCII 标识；文件是项目内 `assets/… .wav`。源使用 48 kHz、16 bit 整数 PCM WAV（单声道或双声道；双声道沿 Windows Runner 目前的单声道输出做简单下混，不破坏原文件）。支持长文件，并从固定大小缓冲分页而不是整首读入；超界、缺失、不可读或不支持格式都不会把其它合法声轨静音。
- 时间统一为 60 Hz。 `start_tick` 是故事起点，`trim_tick` 是源文件起点，`length_ticks` 是故事片段长度，省略为从该起点直至镜头结束。取样映射为每 tick 800 个 48 kHz 样本。 `gain_percent` 每条 0..100，受项目原主音量、音乐音量与 duck 动态影响。既有 adaptive layers 仍可用原 API，与故事音轨一起过现役 mixer/limiter；没有用独立系统播放器抢时钟。
- 用 `engine.set_ui_frame(commands, true, {preview_arena="id", cinema_tick=tick, cinema_audio=true, ...})` 显式启用。不给音频标志时安静且不改变现有菜单/战斗音效。保持 tick 不变不会反复播放；跳转到新 tick 从对应采样开始，短起始包络避免硬跳。同样可用 Lua 先跳并保持静音：只有试听/释放拖条时才设 true。
- 可见 Windows 的文件读页在后台；尚未读好的那页先静音或继续其它已读轨，而不是把旧 tick 堵到新画面。慢磁盘不承诺硬件扬声器零延迟。用于确定性回放验证/录制的 Windows 路径允许固定输入下同步定位到对应页；测试结果只代表实际引擎的捕捉 PCM 与捕捉画面节律，不声称另测了扬声器/显示器的物理输出。
- 普通游戏菜单、实时战斗以及其他场景无需此数据。不要以此取代现有网络确定性或音效事件。预览结束即退出故事播放，不写项目音频、设置或用户录音。

For using the same timer and PCM reader with extra authored voices, sentence-end switches, bed gain automation, or the offline contact-cue recipe, see [story audio v2](AUTHORING_STORY_AUDIO_V2.md).
