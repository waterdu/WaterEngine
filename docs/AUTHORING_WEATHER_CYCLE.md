# Windows 3D 昼夜与雨景

`presentation.json → levels.<id>.environment.day_cycle` 为可选表现层时间线。未配置时沿用原天空、灯、描边材质、天气、雾和镜头；不改逻辑、角色或联网。此路径不能同时指定静态 `minute_of_day`。如另有旧 `weather`，在 day_cycle 生效时以 day_cycle 的雨/雾为准；关闭预览时旧入口正常。

- `duration_ticks`: 1..216000，60 tick/s；`loop` 默认 true，循环末键必须与首键数据相同。`preview` 默认 true，选择是否在关卡预览播放；false 不关闭战斗场景表现，省略整个 day_cycle 则两者都关闭。随关卡的确定性表现时钟采样；若同场也用了 `cinema_tick`，预览使用该绝对 tick。没有按真实日期做天气预测。
- `keys`: 2..24 个绝对 tick，首键 0，末键等于 duration，严格递增。关键帧间按 smoothstep 插值颜色、太阳方向/色温/强度、环境/室内灯、曝光、雾、云、星、雨和湿度；漫反射/天空色在线性空间内混合、太阳偏航沿近路转换。昼夜只是导演层，不是实际天空物理模拟。
- `sun_yaw`：−360..360°；`sun_elevation`：−85..85°；`sun_kelvin`：2000..20000 K（Filament 色温转换）；`sun_percent`、`ambient_percent`、`point_light_percent`：0..300，相对该场已注册的 PBR 光源；不会凭空添加灯。 `exposure_tenths_ev`：−20..40，叠加原场景风格。
- `zenith_rgb`、`horizon_rgb`、`nadir_rgb`、`cloud_rgb`、`fog_rgb` 为 24 位 sRGB 整数，`cloud_percent` 与 `stars_percent` 为 0..100。自绘 GPU 远背景只写颜色，前景保持实际深度遮挡；程序星/薄云、太阳晕在同空间混合，不生成 cubemap 序列、不占用天气对象的阴影。与旧 HDRI 勿同时宣称双天空；选 `day_cycle` 时用动态远景，旧探针/间接光资产仍是原来源。
- `fog_start_cm` 篇级 0..60000 cm，`fog_density_millionths` 逐键 0..250000，0 即无距离雾。 `rain_percent`、`wetness_percent` 逐键 0..100，可独立做「停雨但地面湿」。作者标为 Toon `surface_class:2` 的岩/地面以及已有非零 `wetness_percent` 的材质参与动态湿面，不自动把角色和任意 glTF/PBR 贴成湿材质。
- `precipitation` 可选：`streaks` 0..96（默认48）、`curtains` 0..4（默认3）、`water_ripples` 0..8（默认5）、`radius_cm` 60..1800、`height_cm` 80..1400、`floor_cm` −20000..20000、`rgb`。雨丝/幕复用不透明场景深度软相交；涟漪固定在真实已登记水面上，不改物理、不代替水的波面模拟。无水不画雨点圈，容量满时不扩散到无界动态对象。透明物体不保证参与不透明深度；不是屋檐排水模拟。

作者示例：`tests/fixtures/w7-day-rain` 可由桌面 Runner 直接打开；按需要在脚本把 `local scene` 改成 `"arcade"` 看第二种场地。专门复跑用 `runner.day_cycle`；测试天光五档、实际湿/干和雨开/关、旧预览的关闭对照。把 TAA/dithering 关、shadows=pcf，以固定的渲染 tick 比较画素。不据 Windows 结果推论 Android 性能。

渲染接入参考 [Filament 1.81.2 的 Skybox 源](https://github.com/google/filament/blob/v1.81.2/filament/src/materials/skybox.mat) 和 [Filament 的 Device 顶点空间约定](https://google.github.io/filament/main/materials.html#materialdefinitions/materialblock/vertexandattributes:vertexdomain)；时间、颜色、云、星和降雨数据与实现均在 WaterEngine。
