# 大尺度云海与雾带（Windows cloud-sea-v1）

仅 Windows OpenGL 桌面 Runner；用 --build-info 查 cloud-sea-v1。沿用作者 3D show_timeline 和 engine.set_ui_frame(..., { preview_arena=..., cinema_tick=... })；不新增 Lua 函数。可与 W32 world_cards 共用镜头，不支持 plate_show、角色预览、编辑器或在线对战。省略或 enabled:false 时不创建材质/网格，原 HDR 天空、全局雾和原资产默认保持；该参数不替换现有天空。

在 presentation.json 的 levels.<id> 对象内，保留其 model 与正常 show_timeline；为 3D 时间线设 world_far_m，至少达到 outer_radius_m。例：

    "cloud_sea": {
      "schema": "cloud-sea-v1",
      "altitude_m": 210,
      "near_radius_m": 920,
      "outer_radius_m": 12000,
      "night_begin": 670, "night_end": 1020,
      "painted_night": "assets/night-cloud-W33.png",
      "ring": {"x_m": 120, "z_m": -8650, "radius_m": 710,
               "amplitude_m": 100, "peak_tick": 1027, "width_ticks": 112},
      "fog_banks": [{"radius_m": 1050, "height_m": 125, "forward_m": 1340, "opacity_percent": 24},
                    {"radius_m": 620, "height_m": 76, "forward_m": 720, "opacity_percent": 20}]
    }

字段均严格验证，数值字段为整数，颜色为十进制 0..16777215 的 sRGB（文档可读十六进制不能直接写进 JSON）。坐标和尺寸是米，时刻和半窗为 60 Hz 绝对演出 tick，百分比是 0–100 单位。

| 字段 | 默认 | 范围/说明 |
| --- | --- | --- |
| enabled | true（仅提供整对象时） | boolean 切换；离开作者镜头时释放该关卡云海图元 |
| altitude_m, near_radius_m, outer_radius_m | 105, 1150, 11600 | -450..5500, 210..5200, 400..18000；外半径 ≥ 1.9×近半径；有云时镜头裁面远于外半径 |
| near_grid, far_grid | 72, 42 | 12..128, 12..80；近层 N×N 方格，远层在同一内边加 floor(far_grid/3) 层稀疏环；无两张重叠平面。 |
| noise_m, speed_mps | 540, 12 | 40..2200, 0..100；连续世界 UV 及 60 Hz 位移 |
| coverage_percent, sharpness_percent, opacity_percent | 62, 48, 85 | 5..97, 10..80, 0..100；云隙、边缘、透明度 |
| day_rgb, shadow_rgb, night_rgb | 0xcbd8d4, 0x748994, 0x384b62 | sRGB，渲染时转线性 |
| night_begin, night_end | 0, 0 | 0..216000；两项均零表示不入夜，否则正区间 begin < end；从白昼渐到夜色 |
| painted_night | 省略 | 工程内 assets/ 相对路径，512×512 RGBA8 PNG，最大 4 MiB，单帧；建议可平铺。坏/缺图用程序夜色，写 RUNNER_CLOUD_SEA_PAINT_FALLBACK；路径穿越和越根符号链接硬拒绝。 |
| ring | 省略 | 仅主云面局部顶点高度，不改变摄像机或物理：x_m/z_m 各 -18000..18000（默认0）；radius_m 140..3000（590）、amplitude_m -320..320（53）、band_percent 20..90（64）；peak_tick 0..216000（1027）、width_ticks 8..1200（92）。 |
| fog_banks | 空 | 最多三张柔边透明片，建议 2–3；每张 radius_m 240..6000（900）、height_m 30..450（85）、forward_m 140..7000（720）、opacity_percent 0..80（22）。相机水平朝向面向观众，世界 UV 不固定在屏幕；按远到近排序。 |

## 验收与边界

主云面是相机覆盖的透明高度片和远环：fBm 形成云隙，局部噪声梯度近似法线，有指数距离颜色/透明边缘，利用真实场景深度但不写深度。不是体积光追、实况云模拟、地下雾，也不向水面镜像、探针或阴影写云。近远共边在纯核做预算/顶点检查；实拍验证正反跳帧、坏贴图、切场、开关及老入口。画面着色与成本归于当前平台；不声明 Android 或 HDR 显示输出。云海数据错字段、越范围、无3D时间线或短投影拒绝，资源创建失败写 RUNNER_CLOUD_SEA_DEGRADED 接回普通天空/全局雾。帧时间只代表该设备和场景；RUNNER_CLOUD_SEA_LOAD 有 near_v/far_v/near_tri/far_tri/fog_tri 与网格估算字节（不含渲染器内部缓存）。

使用同机位同曝光开关，不把程序云层帧当真实天气。原生回归入口为 runner.cloud_sea_windows 和 cinema.cloud_sea_grid_tick_budget；第二场不依赖山卡启用，原创实体海面／岩礁与低雾共享相同云海代码。材质接口见 [Filament RenderableManager 1.81.2](https://github.com/google/filament/blob/v1.81.2/filament/include/filament/RenderableManager.h)。