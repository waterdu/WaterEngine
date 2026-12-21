# Lua API signatures

Generated from [the signature manifest](../src/script/api_manifest.json). Do not edit this page manually.
For platform support, behavior, errors, and examples see [Public API](PUBLIC_API.md).

Manifest schema: 1; pinned Lua: 5.4.9; manifest SHA-256 (LF): bdde1d4388d3dde536fdbfa51dff9697ee717f803b6c79529799929889b1daec.

## Functions

~~~text
engine.emit_hint(step_id: string, message: string, resource_id: string) -> ok: boolean, err: string?
engine.get_entity_health(handle_id: integer, generation: integer) -> health: integer?, err: string?
engine.set_hud_state(title: string, hp_text: string, hp_ratio: number, mana_text: string, mana_ratio: number, lock_badge: string, alert_text: string, disabled_text: string, alert_active: boolean, disabled_badge_visible: boolean?) -> ok: boolean, err: string?
engine.set_frame_rate_overlay(visible: boolean) -> ok: boolean, err: string?
engine.set_camera_look_scale(scale: number) -> ok: boolean, err: string?
engine.set_audio_mix(bgm: number, sfx: number, muted: boolean?) -> ok: boolean, err: string?
engine.play_audio_cue(cue_id: string, volume: number) -> ok: boolean, err: string?
engine.set_camera_cue(shake_intensity: number, fov_delta_deg: number, duration_ms: integer, options: CameraCueOptions?) -> ok: boolean, err: string?
engine.set_camera_overlay(options: CameraOverlayOptions?) -> ok: boolean, err: string?
engine.set_screen_fx(options: ScreenFxOptions?) -> ok: boolean, err: string?
engine.set_audio_filter(options: AudioFilterOptions?) -> ok: boolean, err: string?
engine.spawn_vfx(vfx_id: string, x: number, y: number, z: number, yaw: number) -> ok: boolean, err: string?
engine.load_level(level_id: string) -> ok: boolean, err: string?
engine.play_anim(actor_id: integer, clip_name: string, fade_ms: integer, options: AnimCueOptions?) -> ok: boolean, err: string?
engine.read_json(rel_path: string) -> json_text: string?, err: string?
engine.save_kv(slot: string, payload: string) -> ok: boolean, err: string?
engine.read_json_table(rel_path: string) -> value: table?, err: string?
engine.set_menu_state(title: string, subtitle: string, rows: string[], selected: integer, footer: string, show_hud: boolean?) -> ok: boolean, err: string?
engine.material_fabric_version() -> version: integer
engine.scene_models_version() -> version: integer
engine.flow_ribbons_version() -> version: integer
engine.preview_stream_version() -> version: integer
engine.preview_pointer_version() -> version: integer
engine.view_projection_version() -> version: integer
engine.world_to_view(camera: CameraLens, x: number, y: number, z: number) -> projection: CameraProjection?, err: string?
engine.screen_ray(camera: CameraLens, view_x: number, view_y: number, aspect: number?) -> ray: CameraRay?, err: string?
engine.view_to_plane(camera: CameraLens, view_x: number, view_y: number, plane_y: number, aspect: number?) -> hit: CameraPlaneHit?, err: string?
engine.ui_layout_version() -> version: integer
engine.ui_primitives_version() -> version: integer
engine.screenshot_export_version() -> version: integer
engine.request_screenshot(filename: string?, style: ScreenshotStyle?) -> ok: boolean?, err: string?
engine.set_audio_layers(layers: table<string, number>, fade_ms: integer?) -> ok: boolean?, err: string?
engine.music_beat_version() -> version: integer
engine.music_beat_configure(bpm: number, beats_per_bar: integer?) -> ok: boolean?, err: string?
engine.music_beat_define_state(id: string, layers: table<string, number>, fade_ms: integer?) -> ok: boolean?, err: string?
engine.music_beat_set_state(id: string, quantize: ("immediate"|"beat"|"bar")?) -> ok: boolean?, err: string?
engine.music_beat_stinger(id: string, options: MusicBeatStingerOptions?) -> ok: boolean?, err: string?
engine.text_texture_version() -> version: integer
engine.text_font_version() -> version: integer
engine.load_text_font(id: string, rel_path: string) -> ok: boolean?, err: string?
engine.text_card_version() -> version: integer
engine.create_text_texture(options: TextTextureOptions) -> handle: integer?, width: integer?, height: integer?, err: string?
engine.update_text_texture(handle: integer, options: TextTextureOptions) -> ok: boolean?, err: string?
engine.release_text_texture(handle: integer) -> ok: boolean?, err: string?
engine.text_texture_info(handle: integer) -> info: TextTextureInfo?, err: string?
engine.walker_version() -> version: integer
engine.walker_create(options: WalkerOptions) -> id: integer?, err: string?
engine.walker_destroy(id: integer) -> ok: boolean?, err: string?
engine.walker_add_box(id: integer, box: WalkerBox) -> ok: boolean?, err: string?
engine.walker_add_ramp(id: integer, ramp: WalkerRamp) -> ok: boolean?, err: string?
engine.walker_add_heightfield(id: integer, field: WalkerHeightfield) -> ok: boolean?, err: string?
engine.walker_add_mesh(id: integer, mesh: WalkerMesh) -> ok: boolean?, err: string?
engine.walker_add_dynamic_box(id: integer, box: WalkerBox, enabled: boolean?) -> handle: integer?, err: string?
engine.walker_update_dynamic_box(id: integer, handle: integer, box: WalkerBox, enabled: boolean?) -> ok: boolean?, err: string?
engine.walker_remove_dynamic_box(id: integer, handle: integer) -> ok: boolean?, err: string?
engine.walker_set_input(id: integer, input: WalkerInput) -> ok: boolean?, err: string?
engine.walker_step(id: integer, ticks: integer?) -> state: WalkerState?, err: string?
engine.walker_state(id: integer) -> state: WalkerState?, err: string?
engine.level_objects_version() -> version: integer
engine.level_objects_load(path: string) -> count: integer?, err: string?
engine.level_objects_info() -> objects: LevelObjectInfo[]?, err: string?
engine.level_objects_set_transform(id: string, x: integer, y: integer, z: integer) -> ok: boolean?, err: string?
engine.level_objects_set_collider_enabled(id: string, enabled: boolean) -> ok: boolean?, err: string?
engine.level_objects_query_sphere(x: integer, y: integer, z: integer, radius: integer, layer_mask: integer?) -> ids: string[]?, err: string?
engine.level_objects_cast_segment(x0: integer, y0: integer, z0: integer, x1: integer, y1: integer, z1: integer, layer_mask: integer?) -> hit: LevelObjectHit?, err: string?
engine.set_ui_frame(commands: UiCommand[], hide_legacy: boolean?, options: UiFrameOptions?) -> ok: boolean, err: string?
engine.start_match(p1: integer, p2: integer, level_id: string, mode: "versus"|"practice", cpu: integer?, duel_intro_steps: integer?) -> ok: boolean, err: string?
engine.start_direct_match(role: string, address: string, port: integer, p1: integer, p2: integer, level_id: string) -> ok: boolean, err: string?
engine.restart_match() -> ok: boolean, err: string?
engine.return_to_menu() -> ok: boolean, err: string?
engine.pause_match(paused: boolean) -> ok: boolean, err: string?
engine.load_kv(slot: string) -> payload: string?, err: string?
~~~

## UiPoint

~~~text
x: number
y: number
~~~

## UiCrop

~~~text
x: number
y: number
w: number
h: number
~~~

## CameraPoint

~~~text
x: number
y: number
z: number
~~~

## UiInputEvent

~~~text
id: integer
kind: 1|2|3|4|5
value: number?
~~~

## UiCommand

~~~text
kind: "rect"|"text"|"image"|"button"|"progress"|"polyline"|"circle"|"polygon"
x: number
y: number
w: number
h: number
color: string?
radius: number?
to: string?
stroke: string?
size: number?
text: string?
align: ("left"|"center"|"right")?
id: integer?
asset: string?
fit: ("contain"|"cover"|"stretch")?
crop: UiCrop?
anchor: UiPoint?
pivot: UiPoint?
space: ("design"|"safe"|"viewport")?
head_seat: (1|2)?
focus: boolean?
slider: boolean?
disabled: boolean?
value: number?
bold: boolean?
overflow: ("clip"|"ellipsis"|"wrap")?
font_family: ("system"|"sans"|"serif"|"mono")?
font_asset: string?
vertical_text: boolean?
highlight_count: integer?
highlight_color: string|nil
hover_color: string?
press_color: string?
focus_color: string?
disabled_color: string?
reverse: boolean?
fill_to: string?
region: integer?
points: UiPoint[]?
line_width: number?
closed: boolean?
fill_color: string?
start_deg: number?
end_deg: number?
~~~

## UiRegion

~~~text
id: integer
parent: integer?
x: number
y: number
w: number
h: number
content_w: number?
content_h: number?
anchor: UiPoint?
pivot: UiPoint?
space: ("design"|"safe")?
~~~

## MaterialFabric

~~~text
seat: integer?
slot: string
optical_depth: number
edge: number?
sheen: number?
roughness: number?
cap: number?
min_nv: number?
lining_rgb: integer?
mask_from_base_alpha: boolean?
alpha_scale: number?
~~~

## PreviewRotation

~~~text
yaw_deg: number?
pitch_deg: number?
pivot_y: number?
~~~

## PreviewPointerRegion

~~~text
x: number
y: number
w: number
h: number
~~~

## FirstPersonCamera

~~~text
eye: CameraPoint
target: CameraPoint
fov_deg: number?
capture_mouse: boolean?
capture_keys: boolean?
~~~

## PreviewPointerEvent

~~~text
kind: "down"|"move"|"up"|"cancel"|"wheel"
touch: boolean
x: number
y: number
dx: number
dy: number
wheel: number
view_x: number
view_y: number
aspect: number
~~~

## DesktopWindowRequest

~~~text
serial: integer
fullscreen: boolean
width: integer?
height: integer?
~~~

## DesktopWindowState

~~~text
serial: integer
fullscreen: boolean
width: integer
height: integer
pixel_width: integer
pixel_height: integer
max_width: integer
max_height: integer
error: string?
~~~

## StageSocketCue

~~~text
parent: integer
bone: string
inherit_rotation: boolean?
~~~

## StageLinkCue

~~~text
bone: string
other: integer
other_bone: string
preset: string
sag_cm: integer?
width_cm: integer?
samples: integer?
~~~

## StageBoneWeight

~~~text
bone: string
percent: integer
~~~

## StageContactTarget

~~~text
point: CameraPoint
bone: string?
~~~

## StageLimbContact

~~~text
upper: string
lower: string
tip: string
target: StageContactTarget
pole: CameraPoint
tip_axis: CameraPoint?
goal_axis: CameraPoint?
weight_percent: integer?
~~~

## StageAimContact

~~~text
bone: string
target: StageContactTarget
forward: CameraPoint
weight_percent: integer?
max_degrees: integer?
~~~

## StagePoseContacts

~~~text
limbs: StageLimbContact[]?
aim: StageAimContact?
~~~

## StagePoseCue

~~~text
layer_clip: string?
weights: StageBoneWeight[]?
phase_ticks: integer?
speed_percent: integer?
blend_percent: integer?
far_distance_cm: integer?
far_stride: integer?
phase_lock: boolean?
contacts: StagePoseContacts?
~~~

## SceneModelCue

~~~text
id: integer
model: integer
x: number
y: number
z: number
yaw_deg: number?
pitch_deg: number?
roll_deg: number?
scale: number?
tint_rgb: integer?
clip: string?
tick: integer?
loop: boolean?
pbr: boolean?
visible: boolean?
stage_pose: StagePoseCue?
stage_socket: StageSocketCue?
stage_links: StageLinkCue[]?
~~~

## TextCardCue

~~~text
id: integer
texture: integer
x: number
y: number
z: number
width_cm: number?
height_cm: number?
yaw_deg: number?
pitch_deg: number?
roll_deg: number?
opacity_percent: integer?
billboard: boolean?
visible: boolean?
~~~

## FlowRibbonPoint

~~~text
x: number
y: number
z: number
width: number?
opacity: number?
~~~

## FlowRibbonCue

~~~text
preset: string
tick: integer
tail: number?
head: number?
gain: number?
points: FlowRibbonPoint[]?
speed: number?
phase: number?
~~~

## EffectTimelineCue

~~~text
id: integer
at: integer
effect: string
x: number
y: number
z: number
yaw_deg: number?
gain: number?
~~~

## EffectTimeline

~~~text
tick: integer
reduced_flash: boolean?
cues: EffectTimelineCue[]
~~~

## TextTextureOptions

~~~text
text: string
font_size: integer?
color: string?
background: string?
padding: integer?
center: boolean?
max_width: integer?
align: ("left"|"center"|"right")?
line_height_percent: integer?
outline: boolean?
outline_color: string?
outline_px: integer?
font_id: string?
~~~

## TextTextureInfo

~~~text
width: integer
height: integer
version: integer
checksum: integer
~~~

## ScreenshotStyle

~~~text
caption: string?
border_percent: integer?
band_percent: integer?
caption_size_px: integer?
border_rgb: integer?
band_rgb: integer?
caption_rgb: integer?
~~~

## CinemaLookOptions

~~~text
yaw_deg: number?
pitch_deg: number?
pan_m: number?
zoom: number?
~~~

## UiFrameOptions

~~~text
preview_fighter: integer?
preview_pointer: PreviewPointerRegion?
preview_rotation: PreviewRotation?
first_person: FirstPersonCamera?
material_fabric: MaterialFabric[]?
preview_arena: string?
scene_region: string?
scene_models: SceneModelCue[]?
text_cards: TextCardCue[]?
flow_ribbons: FlowRibbonCue[]?
vfx_timeline: EffectTimeline?
preview_epoch: integer?
cinema_tick: integer?
cinema_focus_model: integer?
cinema_audio: boolean?
cinema_look: CinemaLookOptions?
preview_paused: boolean?
preview_deferred: boolean?
preview_standin: integer?
scale_mode: ("fit"|"balanced")?
block_battle_controls: boolean?
desktop_window: DesktopWindowRequest?
layout_id: string?
regions: UiRegion[]?
locale: string?
~~~

## CameraCueOptions

~~~text
mode: ("offset"|"absolute")?
eye: CameraPoint?
target: CameraPoint?
fov_deg: number?
focal_length_mm: number?
fstop: number?
focus_distance_m: number?
shutter_degrees: number?
duration_ticks: integer?
hold_ticks: integer?
easing: ("linear"|"smoothstep")?
~~~

## CameraOverlayOptions

~~~text
shake_intensity: number?
shake_ms: integer?
fov_delta_deg: number?
fov_ms: integer?
easing: ("linear"|"smoothstep")?
~~~

## ScreenFxOptions

~~~text
exposure: number?
contrast: number?
saturation: number?
filter_r: number?
filter_g: number?
filter_b: number?
vignette: number?
chromatic: number?
lens_distortion: number?
grain: number?
flash_rgb: integer?
flash_alpha: number?
weight: number?
~~~

## AudioFilterOptions

~~~text
lowpass_hz: number?
gain_percent: number?
attack_ms: integer?
release_ms: integer?
~~~

## MusicBeatStingerOptions

~~~text
duck_gain: number?
duck_ms: integer?
quantize: ("immediate"|"beat"|"bar")?
~~~

## AnimCueOptions

~~~text
start: number?
finish: number?
speed: number?
loop: boolean?
~~~

## SimSummary

~~~text
rules_version: integer
tick: integer
p1_hp: integer
p1_max_hp: integer
p2_hp: integer
p2_max_hp: integer
p1_mana: integer
health: integer
~~~

## RunnerAction

~~~text
pose: "idle"|"walk"|"attack"|"hit"|"ko"|"guard"|"attack_2"|"attack_3"|"attack_4"|"cast"|"dodge"|"rise"|"down"|"charge"
chain_stage: integer?
skill_slot: integer?
serial: integer
action_tick: integer
contact: boolean
dodge: boolean
perfect_dodge: boolean
~~~

## RunnerHudPoint

~~~text
x: number
y: number
~~~

## RunnerHudBox

~~~text
left: number
top: number
right: number
bottom: number
~~~

## RunnerCombo

~~~text
tick: integer
damage: integer
hits: integer
rate_bp: integer
limit_percent: integer
source: integer
counter: boolean
limit_break: boolean
~~~

## RunnerState

~~~text
direct_available: boolean
head_ui_anchors: boolean?
duel_intro_step: integer?
mode: string
phase: string
level_id: string
error: string
tick: integer
round: integer
p1: integer
p2: integer
paused: boolean
p1_buttons: integer?
p2_buttons: integer?
combat_tick: integer?
p1_mana: integer?
p2_mana: integer?
local_seat: integer?
p1_head: RunnerHudPoint?
p2_head: RunnerHudPoint?
p1_body: RunnerHudBox?
p2_body: RunnerHudBox?
p1_received: RunnerCombo?
p2_received: RunnerCombo?
p1_screen_x: number?
p1_screen_y: number?
p2_screen_x: number?
p2_screen_y: number?
p1_action: RunnerAction?
p2_action: RunnerAction?
p1_motion: RunnerActorMotion?
p2_motion: RunnerActorMotion?
~~~

## RunnerActorMotion

~~~text
x: integer
z: integer
y: integer?
locomotion: integer?
grounded: boolean?
~~~

## AuthorUiInput

~~~text
first: integer?
failed: integer?
window: DesktopWindowState?
touch: boolean
~~~

## RunnerInput

~~~text
touch_preview: boolean?
up: boolean
down: boolean
left: boolean
right: boolean
confirm: boolean
back: boolean
restart: boolean
look_dx: number?
look_dy: number?
move_forward: boolean?
move_back: boolean?
move_left: boolean?
move_right: boolean?
jump: boolean?
menu_item: integer?
ui_event: UiInputEvent?
preview_pointer: PreviewPointerEvent[]?
preview_visible_fighter: integer?
preview_failed_fighter: integer?
desktop_window: DesktopWindowState?
~~~

## CameraHudInput

~~~text
locked: boolean
distance_cm: integer
in_manual_grace: boolean
~~~

## CameraLens

~~~text
eye: number[]
target: number[]
fov: number
near: number?
aspect: number?
~~~

## CameraProjection

~~~text
x: number
y: number
depth: number
visible: boolean
~~~

## CameraRay

~~~text
ox: number
oy: number
oz: number
dx: number
dy: number
dz: number
~~~

## CameraPlaneHit

~~~text
x: number
y: number
z: number
depth: number
~~~

## WalkerOptions

~~~text
x: number?
y: number?
z: number?
yaw_deg: number?
pitch_deg: number?
radius: number?
height: number?
eye_height: number?
speed: number?
gravity: number?
jump_speed: number?
max_step: number?
max_slope_deg: number?
ground_snap: number?
base_ground: number?
~~~

## WalkerBox

~~~text
min_x: number
min_y: number
min_z: number
max_x: number
max_y: number
max_z: number
~~~

## WalkerRamp

~~~text
min_x: number
min_z: number
max_x: number
max_z: number
y_min: number
y_max: number
axis: ("x"|"z")?
~~~

## WalkerHeightfield

~~~text
origin_x: number
origin_z: number
cell_size: number
width: integer
height: integer
heights: number[]
~~~

## WalkerMesh

~~~text
vertices: number[]
indices: integer[]
~~~

## WalkerInput

~~~text
forward: number?
strafe: number?
jump: boolean?
look_dx: number?
look_dy: number?
~~~

## WalkerState

~~~text
x: number
y: number
z: number
yaw_deg: number
pitch_deg: number
eye_x: number
eye_y: number
eye_z: number
vy: number
grounded: boolean
~~~

## LevelObjectInfo

~~~text
id: string
model: string
x: integer
y: integer
z: integer
yaw_deg: integer
pitch_deg: integer
roll_deg: integer
scale_percent: integer
visible: boolean
loop: boolean
clip: string?
collider_enabled: boolean
collider_shape: string
min_x: integer
min_y: integer
min_z: integer
max_x: integer
max_y: integer
max_z: integer
~~~

## LevelObjectHit

~~~text
id: string
t_num: integer
t_den: integer
~~~
