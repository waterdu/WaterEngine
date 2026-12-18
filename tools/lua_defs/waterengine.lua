---@meta
-- AUTO-GENERATED from src/script/api_manifest.json (sha256=35dbc18be7b7867189ef269feba30d885e53e2e521c9b65e41f84ca4df4d3da3). Do not edit manually.

---@class UiPoint (exact)
---@field x number
---@field y number

---@class UiCrop (exact)
---@field x number
---@field y number
---@field w number
---@field h number

---@class CameraPoint (exact)
---@field x number
---@field y number
---@field z number

---@class UiInputEvent (exact)
---@field id integer
---@field kind 1|2|3|4|5
---@field value number?

---@class UiCommand (exact)
---@field kind "rect"|"text"|"image"|"button"|"progress"
---@field x number
---@field y number
---@field w number
---@field h number
---@field color string?
---@field radius number?
---@field to string?
---@field stroke string?
---@field size number?
---@field text string?
---@field align ("left"|"center"|"right")?
---@field id integer?
---@field asset string?
---@field fit ("contain"|"cover"|"stretch")?
---@field crop UiCrop?
---@field anchor UiPoint?
---@field pivot UiPoint?
---@field space ("design"|"safe"|"viewport")?
---@field focus boolean?
---@field slider boolean?
---@field disabled boolean?
---@field value number?
---@field bold boolean?
---@field overflow ("clip"|"ellipsis"|"wrap")?
---@field font_family ("system"|"sans"|"serif"|"mono")?
---@field hover_color string?
---@field press_color string?
---@field focus_color string?
---@field disabled_color string?
---@field reverse boolean?
---@field fill_to string?
---@field region integer?

---@class UiRegion (exact)
---@field id integer
---@field parent integer?
---@field x number
---@field y number
---@field w number
---@field h number
---@field content_w number?
---@field content_h number?
---@field anchor UiPoint?
---@field pivot UiPoint?
---@field space ("design"|"safe")?

---@class MaterialFabric (exact)
---@field seat integer?
---@field slot string
---@field optical_depth number
---@field edge number?
---@field sheen number?
---@field roughness number?
---@field cap number?
---@field min_nv number?
---@field lining_rgb integer?
---@field mask_from_base_alpha boolean?
---@field alpha_scale number?

---@class PreviewRotation (exact)
---@field yaw_deg number?
---@field pitch_deg number?
---@field pivot_y number?

---@class PreviewPointerRegion (exact)
---@field x number
---@field y number
---@field w number
---@field h number

---@class PreviewPointerEvent (exact)
---@field kind "down"|"move"|"up"|"cancel"|"wheel"
---@field touch boolean
---@field x number
---@field y number
---@field dx number
---@field dy number
---@field wheel number
---@field view_x number
---@field view_y number
---@field aspect number

---@class DesktopWindowRequest (exact)
---@field serial integer
---@field fullscreen boolean
---@field width integer?
---@field height integer?

---@class DesktopWindowState (exact)
---@field serial integer
---@field fullscreen boolean
---@field width integer
---@field height integer
---@field pixel_width integer
---@field pixel_height integer
---@field max_width integer
---@field max_height integer
---@field error string?

---@class SceneModelCue (exact)
---@field id integer
---@field model integer
---@field x number
---@field y number
---@field z number
---@field yaw_deg number?
---@field scale number?
---@field clip string?
---@field tick integer?
---@field loop boolean?
---@field pbr boolean?

---@class UiFrameOptions (exact)
---@field preview_fighter integer?
---@field preview_pointer PreviewPointerRegion?
---@field preview_rotation PreviewRotation?
---@field material_fabric MaterialFabric[]?
---@field preview_arena string?
---@field scene_models SceneModelCue[]?
---@field preview_epoch integer?
---@field preview_paused boolean?
---@field preview_deferred boolean?
---@field scale_mode ("fit"|"balanced")?
---@field block_battle_controls boolean?
---@field desktop_window DesktopWindowRequest?
---@field layout_id string?
---@field regions UiRegion[]?
---@field locale string?

---@class CameraCueOptions (exact)
---@field mode ("offset"|"absolute")?
---@field eye CameraPoint?
---@field target CameraPoint?
---@field fov_deg number?
---@field duration_ticks integer?
---@field hold_ticks integer?
---@field easing ("linear"|"smoothstep")?

---@class CameraOverlayOptions (exact)
---@field shake_intensity number?
---@field shake_ms integer?
---@field fov_delta_deg number?
---@field fov_ms integer?
---@field easing ("linear"|"smoothstep")?

---@class ScreenFxOptions (exact)
---@field exposure number?
---@field contrast number?
---@field saturation number?
---@field filter_r number?
---@field filter_g number?
---@field filter_b number?
---@field vignette number?
---@field chromatic number?
---@field lens_distortion number?
---@field grain number?
---@field flash_rgb integer?
---@field flash_alpha number?
---@field weight number?

---@class AudioFilterOptions (exact)
---@field lowpass_hz number?
---@field gain_percent number?
---@field attack_ms integer?
---@field release_ms integer?

---@class AnimCueOptions (exact)
---@field start number?
---@field finish number?
---@field speed number?
---@field loop boolean?

---@class SimSummary (exact)
---@field rules_version integer
---@field tick integer
---@field p1_hp integer
---@field p1_max_hp integer
---@field p2_hp integer
---@field p2_max_hp integer
---@field p1_mana integer
---@field health integer

---@class RunnerAction (exact)
---@field pose "idle"|"walk"|"attack"|"hit"|"ko"|"guard"|"attack_2"|"attack_3"|"attack_4"|"cast"|"dodge"|"rise"|"down"|"charge"
---@field chain_stage integer?
---@field skill_slot integer?
---@field serial integer
---@field action_tick integer
---@field contact boolean
---@field dodge boolean
---@field perfect_dodge boolean

---@class RunnerHudPoint (exact)
---@field x number
---@field y number

---@class RunnerHudBox (exact)
---@field left number
---@field top number
---@field right number
---@field bottom number

---@class RunnerCombo (exact)
---@field tick integer
---@field damage integer
---@field hits integer
---@field rate_bp integer
---@field limit_percent integer
---@field source integer
---@field counter boolean
---@field limit_break boolean

---@class RunnerState (exact)
---@field direct_available boolean
---@field mode string
---@field phase string
---@field level_id string
---@field error string
---@field tick integer
---@field round integer
---@field p1 integer
---@field p2 integer
---@field paused boolean
---@field p1_buttons integer?
---@field p2_buttons integer?
---@field p1_mana integer?
---@field p2_mana integer?
---@field local_seat integer?
---@field p1_head RunnerHudPoint?
---@field p2_head RunnerHudPoint?
---@field p1_body RunnerHudBox?
---@field p2_body RunnerHudBox?
---@field p1_received RunnerCombo?
---@field p2_received RunnerCombo?
---@field p1_screen_x number?
---@field p1_screen_y number?
---@field p2_screen_x number?
---@field p2_screen_y number?
---@field p1_action RunnerAction?
---@field p2_action RunnerAction?
---@field p1_motion RunnerActorMotion?
---@field p2_motion RunnerActorMotion?

---@class RunnerActorMotion (exact)
---@field x integer
---@field z integer
---@field y integer?
---@field locomotion integer?
---@field grounded boolean?

---@class AuthorUiInput (exact)
---@field first integer?
---@field failed integer?
---@field window DesktopWindowState?
---@field touch boolean

---@class RunnerInput (exact)
---@field touch_preview boolean?
---@field up boolean
---@field down boolean
---@field left boolean
---@field right boolean
---@field confirm boolean
---@field back boolean
---@field restart boolean
---@field menu_item integer?
---@field ui_event UiInputEvent?
---@field preview_pointer PreviewPointerEvent[]?
---@field preview_visible_fighter integer?
---@field preview_failed_fighter integer?
---@field desktop_window DesktopWindowState?

---@class CameraHudInput (exact)
---@field locked boolean
---@field distance_cm integer
---@field in_manual_grace boolean

---@class WaterEngineHostApi (exact)
engine = {}

---@param step_id string
---@param message string
---@param resource_id string
---@return boolean ok
---@return string? err
function engine.emit_hint(step_id, message, resource_id) end

---@param handle_id integer
---@param generation integer
---@return integer? health
---@return string? err
function engine.get_entity_health(handle_id, generation) end

---@param title string
---@param hp_text string
---@param hp_ratio number
---@param mana_text string
---@param mana_ratio number
---@param lock_badge string
---@param alert_text string
---@param disabled_text string
---@param alert_active boolean
---@param disabled_badge_visible boolean?
---@return boolean ok
---@return string? err
function engine.set_hud_state(title, hp_text, hp_ratio, mana_text, mana_ratio, lock_badge, alert_text, disabled_text, alert_active, disabled_badge_visible) end

---@param scale number
---@return boolean ok
---@return string? err
function engine.set_camera_look_scale(scale) end

---@param bgm number
---@param sfx number
---@param muted boolean?
---@return boolean ok
---@return string? err
function engine.set_audio_mix(bgm, sfx, muted) end

---@param cue_id string
---@param volume number
---@return boolean ok
---@return string? err
function engine.play_audio_cue(cue_id, volume) end

---@param shake_intensity number
---@param fov_delta_deg number
---@param duration_ms integer
---@param options CameraCueOptions?
---@return boolean ok
---@return string? err
function engine.set_camera_cue(shake_intensity, fov_delta_deg, duration_ms, options) end

---@param options CameraOverlayOptions?
---@return boolean ok
---@return string? err
function engine.set_camera_overlay(options) end

---@param options ScreenFxOptions?
---@return boolean ok
---@return string? err
function engine.set_screen_fx(options) end

---@param options AudioFilterOptions?
---@return boolean ok
---@return string? err
function engine.set_audio_filter(options) end

---@param vfx_id string
---@param x number
---@param y number
---@param z number
---@param yaw number
---@return boolean ok
---@return string? err
function engine.spawn_vfx(vfx_id, x, y, z, yaw) end

---@param level_id string
---@return boolean ok
---@return string? err
function engine.load_level(level_id) end

---@param actor_id integer
---@param clip_name string
---@param fade_ms integer
---@param options AnimCueOptions?
---@return boolean ok
---@return string? err
function engine.play_anim(actor_id, clip_name, fade_ms, options) end

---@param rel_path string
---@return string? json_text
---@return string? err
function engine.read_json(rel_path) end

---@param slot string
---@param payload string
---@return boolean ok
---@return string? err
function engine.save_kv(slot, payload) end

---@param rel_path string
---@return table? value
---@return string? err
function engine.read_json_table(rel_path) end

---@param title string
---@param subtitle string
---@param rows string[]
---@param selected integer
---@param footer string
---@param show_hud boolean?
---@return boolean ok
---@return string? err
function engine.set_menu_state(title, subtitle, rows, selected, footer, show_hud) end

---@return integer version
function engine.material_fabric_version() end

---@return integer version
function engine.scene_models_version() end

---@return integer version
function engine.preview_stream_version() end

---@return integer version
function engine.preview_pointer_version() end

---@return integer version
function engine.ui_layout_version() end

---@param commands UiCommand[]
---@param hide_legacy boolean?
---@param options UiFrameOptions?
---@return boolean ok
---@return string? err
function engine.set_ui_frame(commands, hide_legacy, options) end

---@param p1 integer
---@param p2 integer
---@param level_id string
---@param mode "versus"|"practice"
---@param cpu integer?
---@return boolean ok
---@return string? err
function engine.start_match(p1, p2, level_id, mode, cpu) end

---@param role string
---@param address string
---@param port integer
---@param p1 integer
---@param p2 integer
---@param level_id string
---@return boolean ok
---@return string? err
function engine.start_direct_match(role, address, port, p1, p2, level_id) end

---@return boolean ok
---@return string? err
function engine.restart_match() end

---@return boolean ok
---@return string? err
function engine.return_to_menu() end

---@param paused boolean
---@return boolean ok
---@return string? err
function engine.pause_match(paused) end

---@param slot string
---@return string? payload
---@return string? err
function engine.load_kv(slot) end

