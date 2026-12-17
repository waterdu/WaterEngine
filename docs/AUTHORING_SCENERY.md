# WaterEngine 程序化内容制作：现状与补齐顺序

目标：让 AI 主要编写 Lua、JSON 和可审查资产，不为场景搭建、演出驱动或粒子配方反复改 C++。**当前不是运行时建模或材质编辑器**。先走已有的 JSON → 可验证资产 → Lua 调用链，把确实需要运行时的能力分层补齐。

## 现状：谁处理这些数据

| 领域 | 作者现在能做 | 目前不能保证 |
|---|---|---|
| 场景 | `presentation.json.levels[id]` 引用项目资产下的 GLB，可选模型缩放、偏航、垂直偏移、镜头和灯光/曝光配置。纯 Lua flow 可用 `set_ui_frame(...,{preview_arena=id})` 实际出图。原生比赛按既有 `start_match` / 地图契约切换；`load_level` 是请求，实际生效分支取决于 Runner（不是通用场景对象接口）。 | Lua 不能搜索、创建、销毁或逐物体移动场景节点；无通用 prefab/场景图、导航、按区流式加载。预览和有权威模拟的场景不是同一回事。 |
| 几何和碰撞 | GLB 是视觉网格；场地 schema-v1 单独描述整数 AABB、出生点、碰撞盒。离线 `asset_tool.py level --clear-spawns` 核验地面范围和出生点，通用几何核心已有形状/相交工具。新 `asset_tool.py scene` 可用 JSON 的盒子构造可渲染面板、地台、柱体或建筑草模。 | 作者 Lua 无顶点/索引上传、布尔建模、网格碰撞或动态物理 API。**生成的视觉网格不产生碰撞**，建模用厘米、glTF 用米；不能把任何游戏的模拟网格比例硬编码到视觉工具里。 |
| 材质 | 箱体编译器写 glTF metallic-roughness 及可选 emissive 数据；桌面 Toon 路径实际读取 GLB 的可用材质颜色。已有场景 `environment` 调整曝光、主光、补光等。 | 不能从 Lua 编译 shader、设置任意 uniform、切换某个对象材质每帧参数。材质中的 PBR 数据已生成 **不等于** 桌面 Toon 完全按标准 PBR 显示：本轮只有 base color 的帧对照，其他字段仅做数据层验证。 |
| 视觉效果 | `presentation.json.effects` 注册 `spark` / `ring` / `slash`（RGB、尺寸厘米、生命周期 ticks、上升量厘米）；`spawn_vfx(id,x,y,z,yaw)` 是表现请求（位置米，yaw 弧度），桌面活跃原生比赛在新步消费，池上限 32。镜头 `set_camera_cue` 的扩展表在预览也有真实消费。底层确定性 VFX core 已有 billboard/mesh/trail/beam、曲线、图集、去重和撤销；原生确认事件可走 v2 的项目静态映射。 | **Lua 接受 ≠ 粒子已出现**：当前纯场景预览会清掉排队的 script VFX 而不消费，无头模式也不画；没有任意发射器、速率/爆发、速度/重力、颜色/尺寸曲线、纹理配方或可用 socket 句柄。没有有效位置时只能用座席等显式回退；不能把按键、接触位或粗略目标位置当真实命中。 |

源程序可核对：`src/script/api_manifest.json`（唯一 Lua 声明源）、`src/script/lua_host.cpp`、`src/script/game_runner.cpp`、`src/script/runner_presentation.hpp`、`src/desktop/runner_desktop.cpp`、`src/desktop/filament_kit.cpp`、`include/waterengine/vfx/vfx_runtime.hpp`。Android 有不同渲染/输入路径，不能从 Windows 捕获推断功能齐平。

脚本只能用宿主公开接口。Lua 可计算小数，但作者数据经 `read_json_table` 或运行时清单解析时仍是整数 JSON；需要小数就采用厘米/千分数等定点值，过 Lua 边界后显式转换。不开放 `require`、`loadfile`、本机文件遍历或任意写入；`save_kv` 是受控的存档，不是资产生成通道。

## 已落地：静态程序化场景（schema 1）

源 `templates/lua-game/examples/procedural_scenery/scene.json` 只有整数 JSON，生成过程不需要 Blender、C++、私有素材或游戏模块。工具侧用 Python 3.10+ 标准库，**玩家和 Runner 不依赖 Python**。词法使用既有 strict JSON（UTF-8、拒绝重复键、无小数字面量、无非标准数字），作者输入上限 128 KiB。

- `materials` 为命名表，1..32 项。每项必填 `base_rgb`（十进制写入 0..16777215，解释为 sRGB RGB）；可选 `metallic_permille` 和 `roughness_permille`（0..1000，默认 0/700）、`emissive_rgb`。glTF `baseColorFactor` / `emissiveFactor` 写线性颜色。
- `objects` 为数组，1..128 项。每项 `id`、`shape:"box"`、已存在的 `material`、`center_cm:[x,y,z]`、`size_cm:[w,h,d]`，可选 `yaw_deg` 0/90/180/270。ID 用小写 ASCII、数字、_、-，首位字母，最长 48。X/Z 水平、Y 向上，中心各轴 ±100000 厘米，正尺寸 1..20000 厘米。场景单位与游戏逻辑坐标完全分开。
- 工具验证完整配方后只创建显式指定的文件，不覆盖旧制品、不接受配方提供的外部路径、不产生依赖资源。GLB 嵌入单位盒网格（24 硬面顶点 / 12 三角形），材质共享网格数据、每物体独立变换。输出报告含物体数、材质数、包围盒、大小、SHA-256。边界结构与颜色转换参照 [Khronos glTF 2.0 规范](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html)，没有把这一小工具当通用 glTF 验证器。

```text
python -B tools/assets/asset_tool.py scene templates/lua-game/examples/procedural_scenery/scene.json --out build/workshop.glb
python -B tools/assets/test_scene_compiler.py
```

浏览现有示例：将生成的 GLB 安装到任意干净 Lua 模板项目的 `assets/generated/workshop.glb`；将例子的 `presentation.json`、`preview.lua` 分别复制到 `data/presentation.json`、`scripts/preview.lua`；在原 `game.json` 加 `"presentation":"data/presentation.json"`、`"flow_script":"scripts/preview.lua"`。保留模板 `entry_script`。运行已启用脚本和桌面的 Windows Runner，不传 `--native`。例子按 Confirm 才送镜头和粒子探针，粒子在此预览出不来是已记录的负证据，不是素材缺失。

## 通用实施顺序

1. **先补“预览可见、可诊断”**：在已有桌面 presentation step（区别于战斗 tick）复用脚本 VFX 队列和预算，支持纯预览消费与清场；保持战斗分支只在有效新步消费。给诊断明确区分接收、资源缺失、超池、当前平台不支持、实际提交。用不含模块的场景、相同回放证明镜头和效果都出图；同一比赛黄金轨迹不变。暂不需要第二套 Lua 发射命令。
2. **把静态配方变成可复用的构建层**：在已经验证的单位/ID/限制基础上按需求添坡道、圆柱、复用模板和可选的显式碰撞声明；碰撞应各自生成可核验的 level manifest，不从视觉网格猜。离线数据验证、明确版本、字段限额、可重现哈希先于性能扩展；需要大量重复对象再做实例化/分批加载。保持不执行配方内代码，也不让运行时拥有构建写文件权限。
3. **运行时只暴露真正需要的表现修改**：提案，不是现有 API。场景白名单给稳定 visual-node ID，通过 Lua 只设置 transform/visible/material_variant；材质可先对安全 mask/tint/emissive 做少量强类型覆盖。返回失效句柄/未登记/能力不足等结构化原因，场景切换自动失效。碰撞和逻辑实体不与视觉句柄互相改写。先做同期回放验证，再补移动端；拒绝任意 shader 源、任意 GPU 缓冲或文件读写。
4. **让粒子成为数据而非特例**：新增独立 schema 的可验证 emitter/clip 配方，复用现有 VFX core 支持的 primitive、track、blend、atlas、duration 与预算。第一步仅有限 burst、内建速度和颜色/尺寸曲线，不先写 GPU 粒子语言。局内种子由稳定的确认事件 ID 决定，确认和预测分路，重复投递不再播、再战清池。未提供世界命中点时有明确无点字段，安全回退到目标座席；可验证的通用 socket 句柄再连接手、装备或轨迹。不要让纯表现参与回滚判定。

验收顺序是编译结果可复现 → Lua 能调用 → 后端真的消费 → 像素/音频证据 → 回放兼容。最终先在同一个游戏项目检验，不把示例的方块质量误作正式美术验收。



## 第 03 批：坡道、圆柱和重复放置

兼容 schema 1：`shape` 从 `box` 扩到 `ramp`、`cylinder`。旧盒体配方的 GLB
逐字节不变。新增类型仍共用 `center_cm`、`size_cm`、`yaw_deg` 和命名材质：

- **ramp**：实体直三棱柱，局部 -Z 是高边、+Z 是低边、Y 向上，8 三角形。刚性面使用硬法线，原宽/高/深是完整包围尺寸（偏航旋转后同步交换报告相应轴）。
- **cylinder**：沿 Y 的 24 段带封口圆柱，96 三角形；侧面法线连续、端面法线不与侧面混用。X 与 Z 尺寸可以不同，形成椭圆柱，不保证以后添加的曲面跟本版细分相同。
- **repeat**：可选 `{"count":6,"step_cm":[0,0,45]}`。1..64 个，含原件；中心为原中心加 `(i-1)*step_cm`（项目世界轴，不随物体偏航）。第一个为原 ID，此后 `name_2` 等，不可冲突。count>1 要求非零步长，展开中心与生成 ID 仍受原限制，全场展开不超过 128。重复对象共享既有网格+材质，生成独立 glTF node；不承诺后端硬件实例化减少绘制调用。报告区分配方行数、展开物体数和预计展示三角形数量。

组合演示见 `templates/lua-game/examples/procedural_scenery/{layered_scene.json,layered_game.json,layered_presentation.json,fixed_preview.lua}`。
在临时作者目录使用 `layered_game.json` 作 `game.json`、`layered_presentation.json` 作
`data/presentation.json`；复制 `fixed_preview.lua` 与模板原 `main.lua` 到 `scripts/`，
把下列命令的输出指到该项目的 `assets/generated/workshop.glb`：

```text
python -B tools/assets/asset_tool.py scene templates/lua-game/examples/procedural_scenery/layered_scene.json --out <game>/assets/generated/workshop.glb
```

两份固定输入以 `WE_MATCH_REPLAY_1` 为首行，随后 76 行，其中默认每行
`S 0 0 0 0 0 0 0 0 0 0`；仅粒子开启版将零基第 24 步改为
`S 0 0 0 0 0 0 0 0 16 0`。用同一个不带 `--native` 的 Runner 分别运行
`--desktop-flow-replay <文件> --capture-replay <空目录> --capture-from-step 14 --capture-count 30`。
只在同一机位的同一步比较粒子；旧版纯预览不消费粒子，支持版本以第 03 批交接的 Runner
指纹和实际截图为准。示例不写运行时新几何、不注册碰撞、也不修改项目默认玩法。

