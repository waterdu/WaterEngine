# Lua API signatures

Generated from [the signature manifest](../src/script/api_manifest.json). Do not edit this page manually.
For platform support, behavior, errors, and examples see [Public API](PUBLIC_API.md).

Manifest schema: 1; pinned Lua: 5.4.9; manifest SHA-256 (LF): 35dbc18be7b7867189ef269feba30d885e53e2e521c9b65e41f84ca4df4d3da3.

## Functions

~~~text
engine.emit_hint(step_id: string, message: string, resource_id: string) -> ok: boolean, err: string?
engine.get_entity_health(handle_id: integer, generation: integer) -> health: integer?, err: string?
engine.set_hud_state(title: string, hp_text: string, hp_ratio: number, mana_text: string, mana_ratio: number, lock_badge: string, alert_text: string, disabled_text: string, alert_active: boolean, disabled_badge_visible: boolean?) -> ok: boolean, err: string?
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
engine.preview_stream_version() -> version: integer
engine.preview_pointer_version() -> version: integer
engine.ui_layout_version() -> version: integer
engine.set_ui_frame(commands: UiCommand[], hide_legacy: boolean?, options: UiFrameOptions?) -> ok: boolean, err: string?
engine.start_match(p1: integer, p2: integer, level_id: string, mode: "versus"|"practice", cpu: integer?) -> ok: boolean, err: string?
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
kind: "rect"|"text"|"image"|"button"|"progress"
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
focus: boolean?
slider: boolean?
disabled: boolean?
value: number?
bold: boolean?
overflow: ("clip"|"ellipsis"|"wrap")?
font_family: ("system"|"sans"|"serif"|"mono")?
hover_color: string?
press_color: string?
focus_color: string?
disabled_color: string?
reverse: boolean?
fill_to: string?
region: integer?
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

## SceneModelCue

~~~text
id: integer
model: integer
x: number
y: number
z: number
yaw_deg: number?
scale: number?
clip: string?
tick: integer?
loop: boolean?
pbr: boolean?
~~~

## UiFrameOptions

~~~text
preview_fighter: integer?
preview_pointer: PreviewPointerRegion?
preview_rotation: PreviewRotation?
material_fabric: MaterialFabric[]?
preview_arena: string?
scene_models: SceneModelCue[]?
preview_epoch: integer?
preview_paused: boolean?
preview_deferred: boolean?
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
