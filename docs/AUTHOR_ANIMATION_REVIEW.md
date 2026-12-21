# 角色动画验收（仅作者工具，v1）

本流程只约束新增或修改的角色动作。现有游戏可以照常打开；Runner 和 Android 不附带 Blender、审核程序或布料模拟。环境、道具与场景 GLB 不是角色动画，不需要这份审核。新版项目在发布前还会验证主动绑定了角色动作的项目配置；没有角色动画的项目无需启动 Blender。新建 Studio 的静态球体展示不算角色动画，即便底层配置用角色槽摆放。

**蒙皮骨数预检**：admit 与 review gate 会读取 GLB 的 `skins[].joints`，任一 skin 超过 Filament 的 256 关节上限即阻止准入（`exceeds Filament limit 256`），需回到导出/网格拆分或裁剪未加权骨后重新导出；候选追加脚本 `append_animation_clip.py` 也会提前拒绝超限基座 GLB。

## 1. 先验部位，再动轨

1. 在 Animation Workspace 创建独立 Take，只输出候选。编辑源、身体／根骨、骨架和旧动作不覆盖。
2. 根据实际皮肤网格，在 authoring/character-animations 建 profile.json。明确参与的网格名字，必要时加真实顶点组和最小权重、材质。不要把发辫的贴合、衣服的相邻共享边，或看不见的内衬一概当严重穿模。确认同机位正侧参考与游戏镜头。
3. 先走原有 Guard（根骨、符号、有效窗等），再正式采样候选和相邻关键动作。至少每 1/60 秒候选一帧，再验证声明的前态／后态 0、25%、50%、75%、100% 混合。快速动作可用 1/120 秒。经得起人工原速／慢放复核才算通过。

示例配置（名字按项目填；过渡时点为各自片段起点后的秒）：

~~~json
{
  "schema": 1,
  "sample_step_seconds": 0.016666666666666666,
  "regions": {
    "outer-coat": {"meshes": ["Coat"], "weight_groups": ["Coat.Front"], "min_weight": 0.5},
    "torso": {"meshes": ["Body"], "weight_groups": ["Spine"], "min_weight": 0.5}
  },
  "pairs": {"coat-fit": ["outer-coat", "torso"]},
  "clips": {"Edited 0123456789ab": {}},
  "transitions": {
    "ready-to-edited": {"from": "Idle", "to": "Edited 0123456789ab", "from_s": 0.3, "to_s": 0.05}
  }
}
~~~

确实没有转接的独立演出可在 clips 对应项填写 standalone_reason；不能为了免审给所有动作填写。每个地区都必须命中真实三角面。

## 2. 候选 GLB 回读、签署、接入

用 Blender 4.5 LTS，而非在游戏中运行 Python。以下操作都在本机：

~~~powershell
blender --background --factory-startup --disable-autoexec --offline-mode --python-exit-code 3 --python <engine>/tools/blender/scan_character_animation.py -- --from-glb <project>/build/animation-workspace/<take>/candidate.glb --profile <project>/authoring/character-animations/profile.json --character <character-id> --output <project>/authoring/character-animations/scan.json --decision-template <project>/authoring/character-animations/decision.json
~~~

读 scan.json，核对正/侧、原速、慢放与实际游戏混合窗口。报告的数字是三角交形对，不是穿深或肉眼严重度。扫相交的每段需要单独人工结论：accepted_contact（正常叠层／贴合、隐藏面等，附理由）仍计为警告；visible_penetration 与任何未复核、缺截图、报告过期都会拦截。诊断结果绑定实际候选 GLB、区域配置和审核图片或视频的 SHA-256。剪辑/其他输入改变要重扫，不能靠挪用旧报告。无需插件或下载。

签署 decision.json 使用 schema=1、character、reviewer、reviewed_motion_and_blends=true、scan_sha256、evidence（path 为项目相对位置，sha256 为文件指纹）及 findings（键为该告警完整对象排序后的紧凑 UTF-8 JSON SHA-256；值是 status、reason）。空告警填 findings={}。decision-template 会写待填写的审核单，默认不签署。所有证据放 authoring/character-animations；它们不随玩家导出。

~~~powershell
python <engine>/tools/blender/admit_animation_review.py --project <project> --staged <take> --profile authoring/character-animations/profile.json --scan authoring/character-animations/scan.json --decision authoring/character-animations/decision.json
~~~

通过后回到 Animation Workspace 点 **Load exported clip**，仍需单独审查与确认游戏绑定。测试不替代制作人审阅，也不改变碰撞体、命中时机、位移、角色骨架或线上协议。如不通过，不导入；修正局部权重或衣发附属骨，再离线采样。未经审核可留在 build 内，不能进正式角色槽。

## 范围与兼容

- 只支持一套导出的骨架、明确标出的几何表面与已声明的混合。自动排查不是逐连续时间的物理碰撞证明；透明发片、双面重合、层件遮挡、目标角色互动、地面，以及引擎运行时布料/弹簧另验。某些证据需要两机位。
- CLI 拒绝路径跳转、借用不匹配的旧报告、未被复读的 Blender 缓存。无需新 Blender 版本或扩展；模拟结果仍要烘成受支持的骨骼轨或形态权重，现行工具的几何扫描支持回读后的可计算网格。
- 老工程没有 authoring/character_animation_review.json 时照常玩、可预览。走新版作者导入时仍要提交新动作审核；主动启用项目发布门禁后，可登记原角色模型及精确绑定为“未重新认证的旧基线”，变更时改为新报告。门禁是官方作者/打包流程，不是防止项目所有者手工改文件的安全隔离。
- 新建模板自动带空的项目角色审核政策。package_game.ps1 及 CI 可调用同一校验：python tools/blender/animation_review_gate.py --project <directory>。已注册的新资产缺报告不允许打包；不会把扫描或证据交给玩家。


项目打包政策示例：在 authoring/character_animation_review.json 的 characters 内键入对应角色 ID，字段 profile、scan、decision 指向上面三份 JSON。导入动作不会替其他角色签署。旧基线只允许原资产和原绑定完全一致（legacy.asset_sha256、legacy.original_routes），不能作为已经验收的证明。任何偏差都要补新报告。Windows 打包不会带走生成的窗口预览快捷方式，也不会带走角色审核的配置、画面证据。

工作台明确校验导入的 GLB 指纹，应用绑定前再校验一次。见测试目录的合成两平面夹具（普通间隙、故意接触、直接穿体和只在中间混合才穿体）。这些只是门禁回归，不是角色美术验收。

## English quick start

Animation Workspace now stages a candidate GLB under the export ID. It does not change player assets or bindings before approval. Declare the actual garment/body regions and neighboring transitions, reopen the candidate in Blender 4.5 with the scanner, then review the same poses and the normal/slow motion. The decision template is unsigned. Add a reviewer, the evidence paths and hashes, and individual findings. Intentional contact can be approved with a reason; visible penetration, incomplete review and stale evidence are blocked. Use the intake command above and then explicitly load/bind the checked version in the Workspace.

The default project policy covers animated character exports, not every GLB. Constant unskinned calibration props remain usable; older projects stay playable. The package check runs on the author's machine and excludes the evidence from player files. Automated triangle intersections cannot certify the absence of clipping and do not replace reviewing the actual game blend.