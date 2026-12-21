# 电影感实时特效：作者推荐工作流 / Cinematic VFX workflow

这是可选的 Windows 桌面作者流程，不是新项目门禁，也不改变旧项目。先验证一镜的画面，再决定是否需要新渲染能力。目标是用独立项目验证素材、局部受光和时间，不是把线下影片贴进运行时。

[English workflow](#english-workflow)

## 推荐顺序

1. **先锁轴线和时间**。用原创或已授权资产，写 3–5 个拍点：入势、触点、亮峰、回落、余光。运动、墙面命中、主闪和余火各有归属。剪辑镜头可自行切机位；战斗默认不夺镜头，不用渲染位置替代权威碰撞。参考与产物分目录。
2. **先分开材质与灯，再加颗粒**。看路径与剪影是否可读：窄白亮芯、可辨轮廓的彩边、低亮余丝；Bloom 由强度差产生，不是把整屏过曝。选择显式环境、固定曝光和色调映射。在真实接触处放局部点光，点亮近处人物和地面。PBR 角色可受局部光，普通场景点灯不会自动照亮默认自算主光的 Toon；不要把发光贴片称为实际光照。只有确有生产缺口，才新增有预算、可关闭、默认不改变旧内容的 Toon 补光或挂点尾迹能力。
3. **用标准资产打通第一版**。Blender 或脚本生成原创 GLB 及普通变换动画；能量尾迹可用有限历史样本，分叉用有根有去向的 3D 细分带。空气散射先试少量低透明密度卡；需要深度淡出再另测。GLB 扩展需实机验证：本轮 PBR 镜头验证的是 [HDR 自发光强度](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_emissive_strength/README.md) 和 [点光源](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_lights_punctual/README.md)；点光强度单位 candela 不等于环境 JSON 的 lumens。同一变量只留一个调节点。离线可以烘序列贴图；不假设普通 GLB 能直接读 Houdini 缓存、Alembic、OpenVDB 或顶点动画贴图。
4. **Lua 统管时钟，不每帧重复触发命中**。60 Hz 整数表现步选择镜位和 GLB 采样；播放/重播清掉旧事件和粒子。定长回放用 `scene_models` 的 `tick` 和 `loop=false`，场地和角色分离，局部灯的节点随轨迹变换。纯镜头事件由导演时钟触发一次；战斗用确认事件 ID 去重，因果、击退和帧窗不可由 VFX 代码引入。减闪方案优先减发光强度、漫射补光和宽晕，不删关键形状、反复闪屏或只靠颜色区分事件。
5. **用同机位/时间/曝光验证**。输出亮起前、峰值、回落三张；强度开关之外所有条件相同。推荐另做一组仅移除局部点光、保留几何和发光不变的对照，在衣料和地面取无叠片区域；这样才能区分真受光和 Bloom。GPU A/B 与 PNG 抓图分开；优先 ABBA 顺序，记录设备、驱动、实际分辨率、画面段和 Filament GPU 样本/P95。注明暖机排除、样本不足、显示交换节律和动态频率等限制。若关特效的数值反而更大，报告原样，不能称性能提高。不要用显式同步等待或编码速度冒充 GPU 时间，不能外推 Android 所在设备表现。
6. **先能重现，再交付**。按固定步逐帧取图；十秒@60 FPS 需 600 个连续原生帧，不以重复/插帧补齐。检查编码后宽高、帧率、帧数、时长，整段解码，保留回放和关键帧。只有本机 `--build-info` 提供逐步捕捉能力才用 `--capture-stride 1`；默认每两步一图的旧 Runner 直接按 60 FPS 编码并不满足。把作者要复跑的入口、版本和降级情况留在项目 README。

## English workflow

1. **Storyboard the event, not a filter.** Lock spatial continuity and mark approach, contact, maximum brightness and recovery. Keep close flash, travelling trail and environmental impact as separate authored events. Use original or cleared assets; never embed reference footage.
2. **Build the silhouette first.** Work with a narrow bright core, visible color separation, limited bloom and a fixed exposure. Use PBR with a local punctual light for real response in nearby costumes and scenery. Existing Toon materials may solve lighting independently. Do not claim that a glow card is a light.
3. **Use simple reusable assets first.** An animated GLB can carry bounded geometry, trails and punctual light positions. Keep shaders and camera settings shared; only add new engine features after showing why meshes, materials or the built-in effects are insufficient. For more complex emissive motion, test atlas/flipbook support before committing; ordinary GLB does not import simulation-cache formats by itself.
4. **Lock presentation to an explicit integer clock.** Place timing and cameras in Lua/JSON; register reusable authored models with `scene_models`. Reset all event state during replay. In gameplay, only consume deduplicated confirmed events and never alter hit logic or physics from the effect. Provide a reduced-flash variant lowering peak, halo and spill without erasing the defining motion or point of contact.
5. **Verify with matching pairs.** Frame the before, peak and after at matching ticks/cameras and exposure. For real lighting, compare the same effect with only its punctual light removed. For GPU comparisons, time separate runs without image readback; retain the raw Filament measurements, exclusions and run order, and avoid drawing conclusions below the run-to-run spread.
6. **Record from the engine.** Use explicit, fixed-step capture. For a 10-second 60 fps shot, require 600 consecutive original images (no interpolation), verify dimension, duration and decode, retain the input replay, and note the Runner build. Use `--capture-stride 1` only if that binary advertises the feature; the legacy default saves every second step. Keep the replayable project and a human-readable results record alongside the clip.

## 已有作者入口 / existing authoring entry points

- [Lua 预览多实例与定时采样](AUTHORING_SCENE_MODELS.md) · [镜头和环境](AUTHORING_ENVIRONMENT.md) · [档位与曝光](STUDIO_3D_PROFILE.md)
- [表现请求、确认事件和回放计时](RUNNER_PRESENTATION_EFFECTS.md) · [公开 API](PUBLIC_API.md)
- 本流程已在独立的碰刃和分叉电弧 10 秒实机镜头验证素材导入、PBR 受光、正常/减闪、重播与真实渲染序列。验证是 Windows 桌面，不承诺所有显卡、Android、电影画面逐像素等同，或默认开启新渲染技术。

- [三维流带](AUTHORING_FLOW_RIBBON.md) 适用于连续发光路径与运行时换点；不是体积或折射。
