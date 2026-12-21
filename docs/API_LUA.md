# Lua API 参考

[公开 API 总览](PUBLIC_API.md) · [上手手册](GETTING_STARTED.md) · [Lua](API_LUA.md) · [项目与场景](API_PROJECT.md) · [Runner 与原生 C ABI](API_RUNNER.md)

这里查回调时机、状态、请求和失败行为。函数名称、参数、类型和返回值用 [自动生成的 Lua 签名表](LUA_API_SIGNATURES.md) 按符号查；不要维护第二份签名表。

## 按任务找

- [回调与状态](#回调类型与结果)：`on_sim_summary`、`on_runner_update`。
- [相机投影与第一人称](#相机投影与平面拾取view-projection-v1)：投影、拾取、步行与碰撞代理。
- [UI、输入和预览](#画布输入和预览)：画布、指针、异步预览。
- [配置读取与存档](#项目数据与保存)：`read_json_table`、`save_kv`。
- [角色与对局](#对局请求与提示)：`start_match`、状态与错误；资源登记见 [项目配置](API_PROJECT.md#json-配置)。
- [镜头、动画、音频和 VFX](#镜头动画音频与-vfx)：确认反馈、表现请求和演出时间。

<a name="lua-接口"></a>

## Lua 接口

<a name="回调类型与结果"></a>

### 回调、类型与结果

- 最小模板用 `on_sim_summary(SimSummary)`。比赛 HUD 作者可用 `on_hud_update(SimSummary,CameraHudInput)`；菜单/对局流程用 `on_runner_update(RunnerState,RunnerInput)`。传入的是宿主报告，不直接写权威实体或模拟。键按下、UI 帧、角色动作年龄和模拟 tick 不是同一个时钟。
- 写入/请求一般返回 `true,nil` 或 `false,reason`；读取失败通常 `nil,reason`。部分历史绑定在**参数类型错误**时直接抛 Lua 错（如 `play_anim`、`read_json`、`spawn_vfx`），不是所有错误统一返回。示例遇错要断言或显示原因；不要用返回 true 证明资源已经提交、播放或完成加载。
- 引擎全局为只读接口。开放的库是基础、table、string、math、utf8；无 `io/os/package/debug/require`，不加载外部可执行片段。需要 UI 助手时，在开发期按 [模板说明](../templates/lua-game/README.md) 合并源 Lua；这不是运行时插件加载接口。

<a name="相机投影与平面拾取view-projection-v1"></a>

### 相机投影与平面拾取（`view-projection-v1`）

`engine.view_projection_version() == 1` 表明宿主提供以下纯数学接口：右手系、Y 向上、米、1280×720 设计画布，归一化视图坐标左上 `(0,0)`、右下 `(1,1)`，与 `WECamera` 和 `PreviewPointerEvent.view_x/view_y` 同口径。它们不读取场景活动相机，也不依赖 GPU，桌面、无头和其他暴露本 manifest 的宿主行为相同（Android 未另行真机验收）。

相机表严格只接受 `eye = {x,y,z}`、`target = {x,y,z}`、`fov`（1–179 度）、可选 `near`（>0，默认 0.1）、可选 `aspect`（>0）；多余键或非有限数返回 `nil,"invalid_camera"`。`eye == target` 返回 `degenerate_lens`。

- `engine.world_to_view(camera, x, y, z) -> {x, y, depth, visible} | nil, err`：`x/y` 为设计画布像素，`depth` 为沿前向轴距离；`depth <= near` 时仍返回有限投影但 `visible = false`。非有限点返回 `invalid_point`。
- `engine.screen_ray(camera, view_x, view_y, aspect?) -> {ox, oy, oz, dx, dy, dz} | nil, err`：`dx/dy/dz` 为单位向量；视图坐标越界返回 `invalid_view_point`；`aspect` 省略时取 `camera.aspect`，两者都缺返回 `invalid_aspect`。
- `engine.view_to_plane(camera, view_x, view_y, plane_y, aspect?) -> {x, y, z, depth} | nil, err`：与高度 `plane_y` 求交，`depth` 为射线距离；射线平行返回 `parallel_to_plane`，交点位于相机后方或近平面内返回 `behind_camera`。`plane_y` 非有限返回 `invalid_plane`。

~~~lua
local lens = { eye = {0, 2, 0}, target = {0, 0, -2}, fov = 90, aspect = 16 / 9 }
local p = assert(engine.world_to_view(lens, 0, 0, -2))
local hit = assert(engine.view_to_plane(lens, 0.5, 0.5, 0)) -- x=0, y=0, z=-2
~~~

负例由 `camera_projection_test` 与 `script.camera_projection` 覆盖；纯 Lua 侧仍可继续使用 `WECamera`。

<a name="第一人称-walkerwalker-v2"></a>

### 第一人称 walker（`walker-v2`）

`engine.walker_version() == 2` 提供固定 60 Hz、确定性的核心 walker（米、Y 向上、无墙钟/随机/渲染依赖，纯 C++ `waterengine_core` + Lua）。`walker_create(options)` 返回整数 id（每宿主最多 8 个）；`options` 可选 `x,y,z,yaw_deg,pitch_deg` 与 `radius(0.35) height(1.8) eye_height(1.65) speed(5) gravity(20) jump_speed(6) max_step(0.3) max_slope_deg(45) ground_snap(0.25) base_ground(0)`。世界由 `walker_add_box(id,{min_x,min_y,min_z,max_x,max_y,max_z})`（最多 256）与 `walker_add_ramp(id,{min_x,min_z,max_x,max_z,y_min,y_max,axis="x"|"z"})`（最多 64，轴向上坡）组成。

`walker_add_heightfield(id,{origin_x,origin_z,cell_size,width,height,heights})` 额外登记 1–4 个高度场（每场最多 16384 采样，`width,height >= 2`，`heights` 长度必须等于 `width*height`；越界/NaN 返回 `invalid_walker_heightfield`，超上限返回 `walker_heightfield_limit`）。高度场采用双线性插值；坡度不超过 `max_slope_deg` 时作为支撑面，陡峭台地高过 `y+max_step` 时阻挡水平移动。高度场与盒体/坡道一起进入同一 60 Hz 步进。

`walker_add_mesh(id,{vertices={x0,y0,z0,...},indices={a,b,c,...}})` 登记双面静态三角网格碰撞（每 walker 最多 8 个网格、合计 8192 个非退化三角形，`vertices` 为扁平 xyz 三元组、`indices` 为扁平三角形索引三元组且 0 基）。坡度不超过 `max_slope_deg` 的三角形作为可走支撑面并逐点高度插值；陡峭三角形（墙/陡坡）与高于 `y+max_step` 的台面在水平移动时按胶囊半径阻挡并二分贴合；低台阶（三角形最高点 ≤ `y+max_step`）允许通过并抬升。非法长度、越界索引、NaN/超界顶点返回 `invalid_walker_mesh`，超数量返回 `walker_mesh_limit` / `walker_mesh_triangle_limit`。

`walker_add_dynamic_box(id,box,enabled?)` 返回稳定正整数句柄（最多 64 个动态盒体；无效/超限返回 `nil,err`，超限为 `walker_dynamic_box_limit`）。`walker_update_dynamic_box(id,handle,box,enabled?)` 原地移动或启停门/桥碰撞代理（`enabled` 默认 `true`），`walker_remove_dynamic_box(id,handle)` 删除；未知句柄返回 `walker_dynamic_box_not_found`。动态盒体与静态盒体共用支撑、台阶与阻挡规则，适合门、升降台和移动障碍。

示例：
~~~lua
local id = assert(engine.walker_create({ speed = 6 }))
assert(engine.walker_add_mesh(id, {
    vertices = {-2,0,-2, 2,0,-2, 2,3,-2, -2,3,-2},
    indices = {0,1,2, 0,2,3}
}))
local door = assert(engine.walker_add_dynamic_box(id,
    { min_x=-1, min_y=0, min_z=-3, max_x=1, max_y=3, max_z=-2.8 }))
assert(engine.walker_update_dynamic_box(id, door,
    { min_x=-1, min_y=0, min_z=-3, max_x=1, max_y=3, max_z=-2.8 }, false))
~~~

`walker_set_input(id,{forward,strafe,jump?,look_dx?,look_dy?})`：`forward/strafe` 为 -1..1 并保持，`look_dx/look_dy` 是单次 tick 角度增量（度），`jump` 是一次性边沿。`walker_step(id,ticks?)`（1–600 tick，默认 1）推进并返回 `{x,y,z,yaw_deg,pitch_deg,eye_x,eye_y,eye_z,vy,grounded}`；`walker_state(id)` 只读当前状态；`walker_destroy(id)` 释放。yaw 0 面向 -Z、+90 面向 +X；pitch 限制 ±85°；墙体按圆柱半径阻挡并沿轴滑动，低台阶（≤`max_step`）自动抬升，超 `max_slope_deg` 的坡面不作为支撑，重力/落地/跳均为固定步。错误码包括 `walker_limit/walker_not_found/invalid_walker_options/invalid_walker_collider/invalid_walker_input/invalid_walker_ticks/walker_box_limit/walker_ramp_limit/invalid_walker_heightfield/walker_heightfield_limit/invalid_walker_mesh/walker_mesh_limit/walker_mesh_triangle_limit/walker_dynamic_box_limit/walker_dynamic_box_not_found`。验证：`walker.core`、`script.walker`、`script.first_person`、`runner.first_person`；三角网格与动态盒体已接入同一确定性步进（Windows 桌面/无头通用，无平台专属分支）。

<a name="关卡动态对象与碰撞代理level-objects-v1"></a>

### 关卡动态对象与碰撞代理（`level-objects-v1`）

`engine.level_objects_version() == 1` 提供关卡级对象数据与碰撞代理查询。对象作为可选 `objects` 数组写在既有整数关卡清单（`schema_version=1`，如 `data/levels/<id>.json`）中，最多 512 个；C++ 解析器、Python 校验器与运行时查询使用同一套约束：

- 必填：`id`（稳定唯一，≤80 字节、无控制字符）、`model`（项目相对 `.glb` 路径，拒绝绝对路径与 `..`）、`position`（整数 `[x,y,z]`，须在关卡 `bounds` 内）。
- 表现元数据：`yaw_deg`/`pitch_deg`/`roll_deg`（-360..360，默认 0）、`scale_percent`（10..1000，默认 100）、`visible`（默认 true）、`clip`（≤64 字节剪辑名）与 `loop`（默认 false；`loop=true` 时必须提供 `clip`）。这些字段供关卡/渲染层使用，C++ 只保存并暴露给 Lua。
- 碰撞代理 `collider`（可选，局部整数坐标，查询时加上对象当前 `position`；旋转不会旋转代理）：`shape="box"` 需 `box:{min,max}`；`shape="sphere"` 需 `center` 与 `radius`（1..1,000,000）；`shape="capsule"` 需 `start`、`end` 与 `radius`；均支持 `layer_mask`（默认 1）。对象可带 `collider_enabled`（默认 true）。平移后的坐标必须仍在 ±24,576,000 内，否则解析失败。

Lua 接口：

- `level_objects_load(path)`：从数据根目录（项目根）读取相对 `.json` 路径并替换当前对象集，返回 `count,nil`；解析/路径/缺失文件失败返回 `nil,err` 且保留上一次已接受对象集（错误以 `invalid_level_manifest <field>: <reason>` 返回，缺失文件为 `level_manifest_not_found`，越界路径为 `unsafe_or_unconfigured_json_path`）。重新加载会恢复文件中的初始 transform/碰撞开关。
- `level_objects_info()`：返回 `LevelObjectInfo[]`，含上述字段及碰撞代理的世界 AABB `min_x..max_z`（`collider_shape="none"` 时全 0）；未加载返回 `level_objects_not_loaded`。
- `level_objects_set_transform(id,x,y,z)`：修改对象位置并即时平移其碰撞代理；`level_objects_set_collider_enabled(id,enabled)` 开关代理（门/桥开关）。未知 id 返回 `level_object_not_found`，坐标越界返回 `invalid_level_object_transform`。
- `level_objects_query_sphere(x,y,z,radius,layer_mask?)`：返回与球体重叠的启用对象 id 数组（声明顺序）；盒体、球、胶囊均按整数几何精确检测；`layer_mask=0` 匹配任意非零层。参数非法返回 `invalid_level_objects_query`。
- `level_objects_cast_segment(x0,y0,z0,x1,y1,z1,layer_mask?)`：返回最早命中的 `LevelObjectHit{id,t_num,t_den}`（精确有理时间 `t_num/t_den`），无命中返回 `nil,nil`；盒体为精确线段-AABB，球/胶囊使用其世界包围盒作保守宽相。

最小示例：
~~~lua
local count = assert(engine.level_objects_load("data/levels/demo.json"))
local objects = assert(engine.level_objects_info())
local door = objects[1] -- 盒体代理
local walker_id = assert(engine.walker_create({ x = 0, z = 0, speed = 50 }))
local door_handle = assert(engine.walker_add_dynamic_box(walker_id, {
    min_x = door.min_x, min_y = door.min_y, min_z = door.min_z,
    max_x = door.max_x, max_y = door.max_y, max_z = door.max_z
}))
assert(engine.level_objects_set_collider_enabled(door.id, false))
assert(engine.walker_update_dynamic_box(walker_id, door_handle, {
    min_x = door.min_x, min_y = door.min_y, min_z = door.min_z,
    max_x = door.max_x, max_y = door.max_y, max_z = door.max_z
}, false))
local ids = assert(engine.level_objects_query_sphere(0, 100, -400, 1, 1))
~~~

验证：`level.manifest`（C++ 解析、原子失败、盒/球/胶囊查询、移动/挂牌、上限）、`tools/assets/test_asset_tools.py`（离线校验）与 `script.level_objects`（Lua 加载/查询/变换/开关/错误码及 walker 动态门联动）。无头与 Windows 桌面通用；Android 未单独验收；与 Filament `scene_models` 渲染节点目前是分开的入口：本接口负责关卡数据与碰撞代理，视觉实例由 `scene_models`/作者渲染层按同一份对象字段绑定。

<a name="第一人称相机与输入windows-桌面预览"></a>

### 第一人称相机与输入（Windows 桌面预览）

`set_ui_frame(..., options.first_person = {eye={x,y,z}, target={x,y,z}, fov_deg?=60, capture_mouse?=false, capture_keys?=false})` 在 `preview_*` 预览渲染路径覆盖活动相机并启用第一人称输入；`eye`/`target` 必须同时存在，缺失或越界返回 `invalid_first_person_camera`。桌面 Runner 在窗口获得焦点且 `capture_mouse/capture_keys` 时启用 SDL3 相对鼠标与指针锁定，向 `on_runner_update(_, input)` 写入 `look_dx/look_dy`（相对鼠标像素/缩放后的角度输入）以及 `move_forward/move_back/move_left/move_right/jump`（WASD/方向键/空格）；ESC 释放捕获，左键点击可恢复；窗口失焦时自动释放。`runner.first_person` 通过固定回放验证相机日志、抓帧与 walker 前进/高度场，未在自动化中模拟真实 SDL 相对鼠标事件。该相机仅用于 UI 预览路径，尚未接管战斗活动相机。`RunnerInput` 中新增的五个字段在 LuaLS 类型声明里为可选（`boolean?`），运行时仍总会提供布尔值；这样游戏里手写的静态输入表不会因缺字段被静态检查拒绝。

<a name="玩家截图导出screenshot-export-v1"></a>

### 玩家截图导出（`screenshot-export-v1`）

`engine.screenshot_export_version() == 1` 仅在 Windows 桌面 Runner 可写截图时返回 1（无头/其他平台为 0）。`engine.request_screenshot(filename?, style?)` 仅请求下一帧窗口导出，返回 `true,nil` 表示已排队，并非文件已写成；同一帧重复请求返回 `screenshot_busy`，无能力返回 `screenshot_unsupported`，名称（默认 `postcard.png`，可省略 `.png` 后缀，1–64 字符且仅 `[A-Za-z0-9._-]`、不能以 `.` 开头或含 `..`）非法返回 `invalid_screenshot_name`。可选的 `style` 为 `ScreenshotStyle`：`caption`（≤120 字节 UTF-8）、`border_percent`（0–10，默认 3）、`band_percent`（0–30，有 caption 时默认 14）、`caption_size_px`（0–120）、`border_rgb/band_rgb/caption_rgb`；提供 `style` 即在原帧外加边框与底部文字条（Windows 桌面用 GDI+ 绘制 UTF-8 标题，其它桌面平台降级为无文字边框），非法字段返回 `invalid_screenshot_style`；省略 `style` 保持原帧 PNG。Runner 用 `Renderer::readPixels` + SDL PNG 写到 `save-dir/screenshots/<name>`，控制台输出 `RUNNER_SCREENSHOT_OK name=... path=... size=WxH framed=0|1` 或 `RUNNER_SCREENSHOT_FAIL`。验证：`script.screenshot_request`、`runner.screenshot_export`（含 1356×896 带中文标题明信片抓帧）；该接口仍为同步编码，不在 Android/headless 实现。

<a name="运行时文字位图与自适应音乐层"></a>

### 运行时文字位图与自适应音乐层

- `engine.text_texture_version() == 2`；`create_text_texture(options)` 生成确定性的 CPU 文字纹理并返回 `handle,width,height`。`options={text,font_size?,color?,background?,padding?,center?,max_width?,align?,line_height_percent?,outline?,outline_color?,outline_px?,font_id?}`：`text` 为 1–512 字节合法 UTF-8（允许 `\n`，拒绝控制字符/非法序列），`font_size` 8–64，颜色 `#RRGGBB[AA]`，`padding` 0–32，`max_width` 0–2048（含 padding 的像素宽上限，0=不限），`align` 为 `left`/`center`/`right`，`line_height_percent` 100–300（默认 120），`outline` 默认 false、`outline_px` 1–8、`outline_color` 默认 `#000000ff`。无 `font_id` 时仍用内置 5×7 ASCII 字形并保持旧单行尺寸/像素兼容；`max_width>0` 时按字形贪心换行（优先在 ASCII 空格断行）并支持多行对齐。最多 16 张 / 总计 1,048,576 像素，上限返回 `text_texture_limit`。`update_text_texture(handle,options)` 使用相同字段契约并递增 `version`，`release_text_texture(handle)` 释放，`text_texture_info(handle)` 返回 `{width,height,version,checksum}`；未知句柄返回 `text_texture_not_found`，非法参数/非法 UTF-8 返回 `invalid_text_texture`。
- `engine.text_font_version() == 1`；`load_text_font(id, rel_path)` 从项目数据根读取项目内相对 `.bdf` 位图字体（`id` 1–64 位 `[A-Za-z0-9._-]`，路径必须以 `.bdf` 结尾、禁止绝对路径/`..`/反斜杠/盘符，文件 ≤8 MiB），解析纯文本 BDF（`FONTBOUNDINGBOX`/`FONT_ASCENT`/`FONT_DESCENT`/`DWIDTH`/`BBX`/`ENCODING`/`BITMAP`）供 DJB/Unicode 码点查找；成功返回 `true,nil`，失败返回 `false,err`（`invalid_text_font`/`unsafe_or_unconfigured_font_path`/`text_font_not_found`/`text_font_too_large`/`invalid_text_font_bdf`）。最多驻留 4 套字体并按最近使用淘汰；`create/update_text_texture` 的 `font_id` 指向已加载字体，缺失字形回退内置 ASCII 或确定性 tofu 方框，未知 id 返回 `text_font_not_found`。引擎不内置第三方字体，授权 BDF 由项目提供；不含 SDF/MSDF 或 TTF/OTF 解析。验证：`script.text_texture`（含 `tests/fixtures/fonts/tiny_cjk.bdf` 的 CJK/日文、多行、居中/右对齐、描边正例及非法字体/路径/UTF-8 负例）。CPU 缓冲/句柄 API 的版本升为 2；`engine.text_card_version() == 1` 表示运行时文字贴图已接入 GPU 上传、3D 文字牌与 UI 动态引用（见下一条）。
- 文字贴图 GPU 与引用（`engine.text_card_version() == 1`，Windows 桌面 Runner）：同一文字句柄可同时用于世界文字牌与屏幕 UI `image` 命令，不再需要预烘焙 PNG。
  - **3D 文字牌**：`set_ui_frame(..., options.text_cards)` 为对象数组（每帧最多 64 项，`id` 1–65535 且当帧唯一，`texture` 必须为当前存活 `create_text_texture` 句柄）。字段：`x,y,z`（米，`x/z` ±200、`y` -80..100）、`width_cm/height_cm`（1–5000，默认 100/50）、`yaw_deg`（±360）、`pitch_deg/roll_deg`（±180）、`opacity_percent`（0–100，默认 100）、`billboard`（默认 `false`；真时绕 Y 轴始终朝向相机）、`visible`（默认 `true`）。运行时由 `text_card.mat` 以 unlit/transparent 材质绘制并绑定 `textMap`/`colorFactor`，不创建模拟实体；每帧为全量快照，移出数组或 `visible=false` 即隐藏。桌面 Runner 用 `Texture::setImage` 将 CPU RGBA（首行为顶部）上传为 `SRGB8_A8` 纹理；`update_text_texture` 版本变化在同一 GPU 纹理上重新上传，尺寸变化才重建纹理，句柄释放后先解绑文字牌再销毁 GPU 纹理。单纹理尺寸上限 2048，受既有 16 张/1,048,576 像素句柄预算约束。未知/已释放句柄在运行时跳过绘制；解析阶段未知句柄返回 `text_texture_not_found`，其余字段/重复 `id`/数量越界返回 `invalid_text_cards`。无 3D 项目的纯 UI/菜单帧不会绘制世界文字牌，Runner 输出 `RUNNER_TEXT_CARDS cues= visible= gpu_textures= uploads= updates=`（验证模式）。
  - **屏幕 UI 引用**：`image` 命令的 `asset` 除已有 `ui_images` 静态资源 id 外，还接受保留形式 `"text:<handle>"`（十进制正整数，例如 `"text:1"`）；`ui_images` 未登记也可使用。句柄未知或已释放返回 `text_texture_not_found`，格式非法返回 `invalid_ui_image_id`。Windows HUD 把该句柄的 RGBA 缓冲按 `handle+version` 缓存为 GDI+ 位图并沿用既有 UI 图像缓存预算（24 项/32 MiB 解码上限），`update_text_texture` 后自动重绘；`fit/crop/radius/color` 等既有 `image` 字段语义不变。
  - 边界：支持 UTF-8 多行与 BDF 位图字体（含描边/对齐），未实现 SDF/MSDF 或 TTF/OTF 解析；屏幕 HUD 的 `text` 命令仍用系统字体支持中文。
- `engine.set_audio_layers(layers, fade_ms?)` 请求一组与 BGM 总线同步循环的命名 WAV 层（`layers` 为 `{ [name]=0..1 }`，1–16 项，名称字符 `[A-Za-z0-9._-]`；`fade_ms` 0–5000，默认 0）；缺少的登记音层由桌面 Runner 记录 `RUNNER_AUDIO_LAYER_MISSING` 并跳过，返回 `true,nil` 只代表请求接受；非法参数返回 `invalid_audio_layers`。桌面 `AudioPlayer` 以同一采样时钟混合各层并按线性淡入淡出切换（`desktop_audio_test` 验证）。
- `engine.music_beat_version() == 1`：`music_beat_configure(bpm, beats_per_bar?)`（BPM 20–400、拍号 1–16，默认 4）、`music_beat_define_state(id, layers, fade_ms?)`（图层音量 0–1、图层数 ≤16、淡入淡出 0–5000 ms、状态 ≤32）、`music_beat_set_state(id, quantize?)`（`immediate`/`beat`/`bar`，默认 `bar`）、`music_beat_stinger(id, options?)`（`{duck_gain?,duck_ms?,quantize?}`，`duck_gain` 0–1 默认 0.72、`duck_ms` 0–5000 默认 260、量化默认 `immediate`）。纯 C++ `MusicDirector` 按 sample 精确计算下一拍/小节边界并合并待处理切换；桌面 `AudioPlayer` 将状态切换映射到图层交叉淡化、stinger 作为 SFX 声部并 duck BGM/图层；Lua 命令队列每帧最多 64（满返回 `music_beat_queue_full`）。错误码：`invalid_music_beat_config`/`invalid_music_beat_state`/`invalid_music_beat_request`。验证：`audio.music_director`（输出 `MUSIC_DIRECTOR_OK`）、`desktop.audio_wav`（含节拍切换/80 ms 交叉淡化/stinger duck 包络）、`script.text_texture` Lua 正负例。

<a name="动态场景节点扩展scene_models_version1"></a>

### 动态场景节点扩展（`scene_models_version()==1`）

`UiFrameOptions.scene_models` 每帧最多 **4096** 个稳定 `id` 实例（仍要求 `preview_*`，不创建模拟实体）。在原有 `id,model,x,y,z,yaw_deg,scale,clip,tick,loop,pbr` 外新增：`pitch_deg/roll_deg`（±180）、`tint_rgb`（0..0xffffff，仅乘实例 `baseColorFactor`，不重编译 shader）、`visible`（默认 `true`；`false` 时为作者隐藏，移出场景但保留实例与动画状态，重新显示无需重载 GLB）。桌面 `sync_scene_models` 将同 `model+pbr` 的 cue 共享一个 GLB 资产池（独立实例/姿态/动画），每帧最多上传 2 个新 GLB 资产、最多新建 512 个实例（超出预算的新实例分帧出现，池内空闲实例复用不占预算），并按当帧相机视锥对实例包围球做 CPU 剔除（移出/加回场景，不改作者 `visible` 与动画时间）。验证日志 `RUNNER_RENDER_BUDGET cues= loaded= visible= new_uploads= renderables= transforms=` 后追加 `drawn= culled= upload_bytes= pools= pool_bytes=`（`visible` 仍为作者可见数；`drawn` 为场景内数、`culled` 为被视锥剔除数）。碰撞代理与关卡级数据文件尚未接入，当前仍为预览/表现层节点。presentation 角色定义可选整数 `lod1_distance_cm` / `lod2_distance_cm`（默认 5000/12000，范围 1..100000 且 `lod2 > lod1`）：对无贴图、无 skin/morph、非 alpha/doubleSided、仅 `baseColorFactor` 的静态 GLB，桌面走 GPU 实例化批处理路径（`scene_instanced.mat`，每 64 实例一个 chunk，运行时顶点聚类生成 LOD0/1/2，可选 `lod1_distance_cm`/`lod2_distance_cm` 按实例中心到相机距离选 LOD，支持 per-instance `tint_rgb`）；不满足条件的 GLB 回退 gltfio 逐实例路径并输出 `RUNNER_SCENE_MODEL_FALLBACK role=… reason=…`。批处理池首帧创建全部实例槽位、不占 512/帧 gltfio 实例创建预算。验证日志 `RUNNER_RENDER_BUDGET` 末尾追加 `gpu_instanced= batches= lod0= lod1= lod2= region_culled= visible_triangles= resident_triangles= scene_triangles=`（`gpu_instanced` 为是否启用批处理，`batches` 为当前活跃 chunk 数，`lod0/1/2` 为三档 LOD 的可见实例数，`visible_triangles` 为当前绘制实例按 LOD 计的三角形总数，`resident_triangles` 为驻留批处理资产池的唯一 LOD0 三角形数，`scene_triangles` 为全部已加载批处理实例按 LOD0 计的场景总三角形数）。帧预算内的分帧上传/实例创建与区域切换卸载构成协作式分帧流送（非后台线程异步加载）。命名区域剔除（W1-d）：`set_ui_frame` 的 `UiFrameOptions.scene_region` 可选字符串（空/省略=不过滤；非空须 1..64 位 ASCII 字母/数字/`_`/`-`，非法返回 `invalid_ui_preview`）；`presentation.json` 的 `characters.<id>.region` 可选同规则区域名（空=全局，所有区域可见）。当 `scene_region` 非空时，带不同非空 `region` 的 `scene_models` cue 不加载、不绘制（作者 `visible` 不计），对应槽位被释放、仅服务非活动区域的 GLB 池被卸载（可再次切回时重传）；验证日志末尾再追加 `region_culled=`（当前区域过滤掉的 cue 数），区域切换也会触发一条预算日志。GPU 实例化仅覆盖上述静态 GLB；带贴图/骨骼/动态动画资产仍逐实例渲染，无离线烘焙 LOD/过渡淡入。验证：`script.scene_models`、`runner.scene_models`；场景协议与压力验证 `scene.batch_lod`（`tests/scene_batch_test.cpp`：126,002 三角资产 LOD0→LOD1 450→LOD2 98，48 实例 `scene_triangles=6,048,096`，10 近距 LOD0 + 38 远距 LOD2 组合可见 1,263,744 三角；另构建目录 `build/T3-scene-stress` 实跑 Runner 日志 `scene_triangles=6048096`、稳定帧 `visible_triangles=1391408`）。

<a name="环境扩展雨量湿面与昼夜"></a>

### 环境扩展：雨量、湿面与昼夜

`environment` 新增可选 `minute_of_day`（0–1439，分钟，仅表现时钟；默认 -1 表示不启用），`weather` 新增可选 `rain_percent` 与 `wetness_percent`（0–100，默认 0）、`rain_rgb`（sRGB 24bit，默认 `#b8c6d4`）、`rain_speed_percent`（40–250，默认 100）、`rain_streak_length_percent`（40–300，默认 100）、`rain_curtain_percent`（0–100，默认 50），并新增可选 `water={level_cm,size_cm,color_rgb,opacity_percent,ripple_percent}`（旧项目零变化）；W3 起 `water` 扩展可选 `center_x_cm/center_z_cm`（默认 0，范围 ±100000）、`reflection_percent`（0–100，默认 60）、`reflection_scale_percent`（仅 25/50/100，默认 50）、`reflection_interval_frames`（1–4，默认 1）、`wave_amplitude_cm`（0–30，默认 4）、`wave_scale_cm`（50–5000，默认 300）、`flow_yaw_deg`（±360，默认 0）、`flow_speed_percent`（0–400，默认 100）、`foam_percent`（0–100，默认 15）、`absorption_percent`（0–100，默认 55）、`reflection_clip_below_water`（布尔，默认 true：镜像相机斜裁剪面剔除水面以下几何）。`SceneWeatherSample` 输出 `rain/wetness/rain_rgb/rain_speed/rain_streak_length/rain_curtain/surface_roughness/surface_reflectance`，`scene_daylight_sample(minute)` 给出昼夜 `daylight`/天空混合/灯光缩放，桌面 `filament_environment` 在 `minute_of_day>=0` 且 `sky_gradient` 时混向夜空渐变；`RUNNER_WEATHER` 记录雨/湿面/闪电，`RUNNER_TIME_OF_DAY` 记录设置值。桌面 Runner 战斗 `feedback()` 路径按采样确定性绘制最多 48 条雨丝 billboard、4 个雨幕；preview 路径尚未接入雨丝/雨幕。`environment.water` 自 W3 `water-surface-v1` 起由 `FilamentWater`（`src/desktop/filament_water.hpp` + `water.mat`）渲染：72×72 细分波面、确定性 tick 驱动多层流动法线/顶点波（顶点与片元均加 `getWorldOffset()` 还原真实世界坐标，避免 Filament 相机相对坐标导致波纹随相机漂移）、Fresnel + 镜像相机平面反射（可配 25/50/100% 分辨率与每 N 帧重绘，相机低于水面或材质缺失时退回纯色/旧 VFX disc）、镜像相机把水面平面替换为近裁剪面（斜裁剪面裁剪水下几何，可用 `reflection_clip_below_water` 关闭；反射结果与是否裁剪在证据测试中 A/B 可辨）、场景深度吸收与浅岸泡沫、太阳细高光、线性雾；在 preview 与战斗相机均生效，材质参数在任何 `renderer.render()` 之前提交。`RUNNER_WATER`/`RUNNER_WATER_DEPTH`/`RUNNER_WATER_REFLECTION` 记录配置、深度绑定与反射目标尺寸/频率（含 `clip_below_water`）；`water.filamat` 缺失时战斗路径保留旧 VFX disc 回退。限制：无物理光学折射/Gerstner 波谱，见 `docs/REPLICATION_RESEARCH.md` W3。验证：`scene_weather_test`（雨/湿面/昼夜/夜空/water 默认值与正负例）、`runner.water_surface`（反射开/关、斜裁剪面开/关、波幅、暂停预览像素确定性、非法分辨率/隔帧拒绝与日志）、`runner.water_second_scene`（atmosphere-preview 第二场景、逐像素复播与 1280×720 回放帧工作耗时 P95 过滤）。

**W3 双高度水域与水下光学（Windows Runner）**：单 `environment.water` 与 `environment.water_surfaces`（1–3 个旧 `water` 同结构对象）互斥；每个水面可独立设置位置、高度、波和反射。可选 `refraction_percent` / `underwater_percent`（0–100，默认 0）控制真实场景颜色＋深度折射以及浸没相机的吸收和散射；水下选择相机水平坐标覆盖的最高启用水面，深度限定可见水域，不染 UI。每水面最多 8 个 `ripple_sources`，按固定模拟 tick 重播，详见 [水面作者说明](AUTHORING_ENVIRONMENT.md#water-optics-and-timed-ripples)。折射只在启用时额外共享半分辨率源；平面反射仍带旧斜近面裁剪，多水面每帧最多更新一个，每个水面的间隔以轮转槽计算。折射不替代 SSR 或探针，也不改变碰撞、移动或物理；无有效颜色/深度源时回退到旧水面路径。Android 未验证。

**W4 草地与农田专用风（Windows Runner）**：`environment.effects.wind.profile` 可选 `legacy`（默认，不改变原场景）、`grass`（低位扎根的独立叶片摆动）或 `crop`（沿风向传播的成排起伏）。颜色、投影和需要时的软深度读取同一材质顶点变形，同样保持 `getWorldOffset()` 真实世界坐标；`grass`/`crop` 只为活跃 Toon 批次加入投影和被请求的场景深度，非批次 Toon 复用顶点波。角色和不适用的 PBR 材质不新增风。配置和参照见 [植被作者说明](AUTHORING_ENVIRONMENT.md#rooted-grass-and-crop-wind-windows)。

**CG-WE-08 局部光阴影（Windows Runner）**：`--build-info` 的 `local-light-shadows-v1` 对应 `environment.pbr.local_lights` 下的点光与聚光阴影、离散的发光/阴影面预算和主光阴影距离。原 `point_lights` 和按旧配置开的方向光像素不迁移；[作者字段、优先级和降级](AUTHORING_ENVIRONMENT.md#windows-local-light-shadows)。没有新增 Lua 签名。

**CG-WE-09 环境光遮蔽（Windows OpenGL）**：`--build-info` 的 `stable-gtao-opengl-v1` 表示 `environment.effects.ao` 开启 GTAO 后保留接触遮蔽，但屏幕弯曲法线即使请求 `true` 也走标量 AO，以免金属边缘过暗。SAO、关闭路径、Studio Hero 缺省 AO 及 Android 不变；`--desktop-smoke` 日志列出请求和生效值。范围、最小示例和兼容说明见[环境参数](AUTHORING_ENVIRONMENT.md#tone-mapping-and-view-effects-hero-imaging-stage)。

**CG-WE-10 门口反射混合与盒投影（Windows）**：`desktop-probe-blend-v1` 支持 `environment.reflection_probe_blend_cm`（0–400 cm，默认0即旧优先级切换）；`desktop-box-probe-coat-v1` 支持每探针的 `capture_box` 与显式命名的 `WE_BOX_PROBE_…` 不透明、无纹理 PBR 关卡材质，`WE_RAW_PROBE_…` 可比较原方向。线性预滤 mip 逐级混合、逐表面射线投影；不对全部 glTF 材质自动替换，不能把它当实时反射或光照贴图。同尺寸限制、回退、步骤与负例见[反射区工作流](AUTHORING_ENVIRONMENT.md#continuous-doorways-and-authored-box-receivers-windows)。

**作者预览的逐物体快门（Windows Runner）**：`--build-info` 的 `object-shutter-v1` 对应可选 `environment.effects.motion_blur.objects`，默认 false。以同一相机的快门早端和当前世界颜色混合，支持采样的 GLB 动画和 GPU 碎屑，不移动 HUD、推进模拟或依赖 Filament 刚体速度缓冲。已有 camera-only `motion_blur.enabled` 保留原语义；[字段、开销和限制](AUTHORING_ENVIRONMENT.md#windows-object-shutter-in-author-previews)。

**CG-WE-06 实例化碎屑（Windows Runner）**：`--build-info` 提供 `gpu-debris-instances-v1`，`environment.effects.gpu_debris` 以应用视觉的 60 Hz 刻执行单次、有预算的确定性碎屑，默认不实例化、不上传、不提交；不是同步战斗事件、刚体或可碰撞角色技能。见[作者字段与降级](AUTHORING_ENVIRONMENT.md#windows-instanced-cinematic-debris)。没有新 Lua 签名。

**W5 树冠落花区域（Windows Runner）**：`environment.effects.ambient_particles` 可选 `regions`（1–4 个有界世界区域）、`quality=low/balanced/high`（每区最多 8/16/24，合计≤96）、近/中/远密度和 `reflect_in_water`。定时脱落采样离枝前后的风：风改变离枝时点并决定离枝速度。到达场景水面时漂浮，陆地积花在 `accumulation_ticks` 内可按 tick 完全复现；场景指定高度，不是物理地面检测。默认新区域只进主视图，不进平面反射和折射源。省略 `regions` 保持原 ambient 行为。可运行范例与字段见 [作者说明](AUTHORING_ENVIRONMENT.md#canopy-petals-and-bounded-scene-regions-windows)。

<a name="画布输入和预览"></a>

### 画布、输入和预览

`set_ui_frame(commands,hide_legacy,options)` 提交有序画布命令，1–128 条。画布默认设计尺寸 **1280×720**；窗口逻辑点、framebuffer 像素、设计单位各不等同。交互 ID **1–255**；颜色数值为 RGBA（或 `#RRGGBB[AA]`），与 JSON 的 24bit RGB 区分。可从 [缩放说明](AUTHORED_UI_SCALING.md) 查 `fit/balanced`、`safe/viewport`、裁切、选择和列表；图片引用已登记的 asset ID 而非任意文件。使用每页不同且页内稳定的 `layout_id`。

`engine.ui_primitives_version() == 1` 新增三种纯显示图元（不参与焦点/命中）：`polyline`（`points` 2–256 个归一化 `{u,v}`、`closed`、可选 `fill_color`）、`circle`（填满/圆弧/扇形，可选 `fill_color`、`start_deg`/`end_deg` 差值 ≤360）和 `polygon`（3–256 点，`color` 为填充、可选 `stroke` 描边）。`color` 为描边/填充主色，`line_width` 0.5–64 设计像素（默认 2）；每帧点总数上限 2048，超出返回 `ui_primitive_budget_exceeded`。Windows 桌面 `HudOverlay` 已用 GDI+ 绘制并通过 `runner.screenshot_export` 抓帧；其他宿主可解析该命令，未确认绘制能力的旧/移动端渲染器可能只保留命令不显示。正负例见 `script.ui_primitives`。

~~~lua
local count = 0
function on_runner_update(state, input)
    local e = input.ui_event
    -- 用同一激活来源；不要再把兼容 menu_item 算成第二次激活。
    if e and e.kind == 3 and e.id == 1 then count = count + 1 end
    assert(engine.set_ui_frame({
        {kind="button",id=1,focus=true,x=32,y=32,w=260,h=50,color="#30465EFF"},
        {kind="text",x=48,y=38,w=224,h=38,size=20,text="Count: "..count,color="#FFFFFFFF"}
    }, true, {layout_id="example_counter"}))
end
~~~

`kind=1/2/3/4` 是 focus / press / activate / cancel。焦点可用于高亮，不等于提交。出界松开、旧布局取消、禁用按钮不是激活；一个非法命令会拒绝整份 UI 帧，检查 `invalid_ui_command` 等诊断。握住的战斗键也不因为 UI 键变动而获得新边沿。需要局部禁用战斗输入用 `block_battle_controls`，不把它当模拟暂停。`set_hud_state` 是旧基础 HUD（HP/Mana 比值 0–1）；`set_menu_state` 是旧行式选择；新多页用画布。

预览用 `preview_arena` / `preview_fighter`，不启动模拟。异步预览需同时用 `preview_fighter` 与 `preview_deferred`；阅读 `input.preview_visible_fighter` / `preview_failed_fighter`，不要把目标与实际呈现混为一体。设为不同 `preview_epoch` 可清同场 cue，不强制重载模型；`preview_paused` 的暂停是预览粒子年龄，不是比赛。指针与布料详细输入、范围、老版退化见 [预览说明](RUNNER_PREVIEW_INSPECTION.md)。


<a name="windows-设置候选窗口握手和拖条"></a>

#### Windows 设置候选：窗口握手和拖条

Windows 隔离候选已有窗口化模式 **1600×900 提交并回到 1280×720**，以及拖条事件、取消、保存再开验证。未据此验收可见无边框全屏的实际尺寸、所有失败路径或其它宿主，也不宣布 SDK/正式游戏已包含这些接口。

- 仅在 `input.desktop_window` 存在时显示窗口配置。一次性提交 `UiFrameOptions.desktop_window`：非零 32 位 `serial`，加 `fullscreen`；窗口化需要 `width`、`height`（输入边界为 640–7680、360–4320），无边框全屏则不传宽高。等待相同 `serial` 的反馈，检查 `error`、实际逻辑宽高和 `pixel_width/pixel_height`；不能把请求通过或 SDL flag 等同实际尺寸。可用最大宽高由宿主反馈。
- 在已验证同版中，稳定 `layout_id` 配 `kind="button",slider=true,value=0.0..1.0`。拖动事件 `ui_event.kind=5` 携带 `value`，不是 `activate/menu_item`；应用持续变化但仅对提交动作做保存。对于没有功能证据的旧版，退化为两枚普通按钮，不赌未知字段会被忽略。


<a name="项目数据与保存"></a>

### 项目数据与保存

`read_json` 读取项目根内安全相对 `.json` 原文（≤1 MiB）；`read_json_table` 解析严格 JSON 对象/数组，数组索引从 1 开始。作者数据用整数、布尔、字符串、表；不要把小数或 `null` 当成必填的稳定 DTO 值。越界、缺失与无效数据会给 `unsafe_or_*`、`json_read_failed` 或 `invalid_json` 等诊断；可在初始化读一次，不要在绘制时反复 IO。

`engine.read_json_table` 支持单键对象 `{"$ref":"child.json"}`，相对当前文件，支持项目内父目录，不支持片段或跨项目；循环、越界、缺文件、非法引用返回 `invalid_json_ref`（Runner 配置报具体文件和 JSON 路径）。原文接口 `engine.read_json` 不展开。Windows / Android 共用加载器源码，本次验证为 Windows。新旧版能力可在测试项目中用一个最小引用文件探测；规则、限制、作者工具与可运行正反例见 [JSON authoring](../tools/inspector/JSON_AUTHORING.md#runtime-semantics) 和 [runner.json_refs](../tests/game_runner.cmake)。


`save_kv(slot,payload)` 是本地存档槽（字符串≤64 KiB，无换行）；用 `load_kv` 读回。宿主必须配置保存位置，测试用独立 `--save-dir`。`save_kv_corrupt_or_missing` 目前不区分首启与损坏；使用中立的默认值提示，不自动删用户存档。这是带校验的本地保存而非云存储、秘钥仓库或公开存档格式。

<a name="对局请求与提示"></a>

### 对局请求与提示

`start_match(p1,p2,level_id,mode,cpu?,duel_intro_steps?)` 的角色为已注册正整数 ID、模式 `versus/practice`、CPU 选择槽 1–5（缺省 3/1）；第 5 槽为可选能力，实际规则及可用档位由原生提供方决定，旧提供方可能在处理请求时拒绝，不会静默改用别档。`restart_match`、`return_to_menu`、`pause_match` 都是流程请求。仅在流程运行中可入队，每帧至多一次；等待下次 `RunnerState.mode/phase/round/paused/error`，不能预先宣布成功。纯 Lua 项目的按钮能工作，但尝试 start_match 仍会被无 native 提供方明确拒绝。`load_level` 是入口场景请求，不替代开局/选场；`emit_hint` 和 `get_entity_health` 属已有基础引导/实体读法，后者仅接受宿主提供的有效句柄和代数。

[战斗 HUD 数据](RUNNER_COMBAT_HUD.md)：可选的本机输入席、角色头顶/身体投影和按受击席分组的权威连段。老宿主及没有提供方的模式可不返回这些字段。 Windows 实窗提供可选 `state.head_ui_anchors`，纯显示的 `head_seat` 命令可以使用本帧头顶投影。旧 Runner 与无头模式请保留原有布局或省略这类标签。

<a name="镜头动画音频与-vfx"></a>

### 镜头、动画、音频与 VFX

<a name="windows-3d-演出绝对寻址"></a>

#### Windows 3D 演出绝对寻址
`engine.set_ui_frame(..., {preview_arena="id", cinema_tick=120, cinema_focus_model=2})` 将纯预览场景采样到 60 Hz 的显式时间。实际调用签名仍是 `engine.set_ui_frame(commands, hide_legacy, options)`。`cinema_tick` 是 0..216000 整数；关卡没有 `show_timeline` 时安全退回旧关卡相机。 `cinema_focus_model` 可选，是 1..65535 的稳定 `scene_models[].id`，不是 character 资产号；当实例可见/已载入且位于镜头前时跟焦到包围盒中心，否则用镜头的 `focus_cm`。不可与 `preview_fighter` 或 `first_person` 同用；缺 arena、非法 tick 或缺 tick 的独立跟焦返回 `invalid_cinema_preview`。未传新字段的旧场景、战斗相机、以及独立 `set_camera_cue` 契约不变。读取关卡时间线与确认光学、动画资产和重播的方法见 [场景和演出配置](API_PROJECT.md)。

- `set_camera_cue(shake,fov_delta_deg,duration_ms,options?)`：基本时长毫秒 0–60,000，FOV 以度；绝对/相对镜头的点位是世界米，导演选项用表现 ticks。Windows Runner 另接受可选镜头字段 `focal_length_mm`（1–300，需同时给 `fstop`）、`fstop`（0.8–32）、`focus_distance_m`（0.05–1000）与 `shutter_degrees`（1–360），对应 `WEShow.sample_camera` 的 `focal_mm`/`fstop`/`focus_m`/`shutter_deg`；带 `fstop` 的 cue 会自动启用物理 DOF 并在结束后恢复环境档与默认曝光，`shutter_degrees` 仅覆盖已开启的运动模糊快门角，非法字段或空选项返回 `invalid_camera_cue_options`（回归 `runner.camera_lens`）。先验证你的场景是否实际消费；不用于改玩家方向或碰撞。[镜头/输入 JSON](RUNNER_DESKTOP_CONTROLS.md)
- `play_anim(actor_id,clip_name,fade_ms,options?)`：淡入 0–5,000ms，片段起终为 0–1 且起点小于终点，速度倍数 0.01–8；具体角色命名和座位由消费方说明。不能从 clip、淡入或图片推断命中、击停、根位移或规则。
- Windows 离线 `versus` 显式启用 `duel_intro_steps` 时，冻结战斗期间仍可按 `frame.duel_intro_step` 一次性调用 `play_audio_cue` 播放 3/2/1 等开场提示；模拟命中音保持原确认规则。未启用开场、练习与联机不走这条展示时钟，暂停/最小化不会出声。

- `set_audio_mix(bgm,sfx,muted?)`：两项增益 0–1，省略 `muted` 保留已有状态。`play_audio_cue(cue_id,volume)` 用登记 ID，音量有限值并裁到 0–1。实际混音和缺失资源另验。
- `spawn_vfx(id,x,y,z,yaw)`：米、Y 向上，yaw 弧度；每次 drain 前最多 128 请求，渲染池更小。Lua 预览提示在激活边沿发一次。真实战斗命中用提供者稳定事件和 JSON `combat_feedback` / `skill_feedback`，不要 Lua 再发同一击。定位 fallback 可能是视觉挂点/座位估计，不是权威接触点。[效果与验收](RUNNER_PRESENTATION_EFFECTS.md)
