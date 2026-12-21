---@meta
-- AUTO-GENERATED from src/script/api_manifest.json (sha256=bdde1d4388d3dde536fdbfa51dff9697ee717f803b6c79529799929889b1daec). Do not edit manually.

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
---@field kind "rect"|"text"|"image"|"button"|"progress"|"polyline"|"circle"|"polygon"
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
---@field head_seat (1|2)?
---@field focus boolean?
---@field slider boolean?
---@field disabled boolean?
---@field value number?
---@field bold boolean?
---@field overflow ("clip"|"ellipsis"|"wrap")?
---@field font_family ("system"|"sans"|"serif"|"mono")?
---@field font_asset string?
---@field vertical_text boolean?
---@field highlight_count integer?
---@field highlight_color string|nil
---@field hover_color string?
---@field press_color string?
---@field focus_color string?
---@field disabled_color string?
---@field reverse boolean?
---@field fill_to string?
---@field region integer?
---@field points UiPoint[]?
---@field line_width number?
---@field closed boolean?
---@field fill_color string?
---@field start_deg number?
---@field end_deg number?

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

---@class FirstPersonCamera (exact)
---@field eye CameraPoint
---@field target CameraPoint
---@field fov_deg number?
---@field capture_mouse boolean?
---@field capture_keys boolean?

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

---@class StageSocketCue (exact)
---@field parent integer
---@field bone string
---@field inherit_rotation boolean?

---@class StageLinkCue (exact)
---@field bone string
---@field other integer
---@field other_bone string
---@field preset string
---@field sag_cm integer?
---@field width_cm integer?
---@field samples integer?

---@class StageBoneWeight (exact)
---@field bone string
---@field percent integer

---@class StageContactTarget (exact)
---@field point CameraPoint
---@field bone string?

---@class StageLimbContact (exact)
---@field upper string
---@field lower string
---@field tip string
---@field target StageContactTarget
---@field pole CameraPoint
---@field tip_axis CameraPoint?
---@field goal_axis CameraPoint?
---@field weight_percent integer?

---@class StageAimContact (exact)
---@field bone string
---@field target StageContactTarget
---@field forward CameraPoint
---@field weight_percent integer?
---@field max_degrees integer?

---@class StagePoseContacts (exact)
---@field limbs StageLimbContact[]?
---@field aim StageAimContact?

---@class StagePoseCue (exact)
---@field layer_clip string?
---@field weights StageBoneWeight[]?
---@field phase_ticks integer?
---@field speed_percent integer?
---@field blend_percent integer?
---@field far_distance_cm integer?
---@field far_stride integer?
---@field phase_lock boolean?
---@field contacts StagePoseContacts?

---@class SceneModelCue (exact)
---@field id integer
---@field model integer
---@field x number
---@field y number
---@field z number
---@field yaw_deg number?
---@field pitch_deg number?
---@field roll_deg number?
---@field scale number?
---@field tint_rgb integer?
---@field clip string?
---@field tick integer?
---@field loop boolean?
---@field pbr boolean?
---@field visible boolean?
---@field stage_pose StagePoseCue?
---@field stage_socket StageSocketCue?
---@field stage_links StageLinkCue[]?

---@class TextCardCue (exact)
---@field id integer
---@field texture integer
---@field x number
---@field y number
---@field z number
---@field width_cm number?
---@field height_cm number?
---@field yaw_deg number?
---@field pitch_deg number?
---@field roll_deg number?
---@field opacity_percent integer?
---@field billboard boolean?
---@field visible boolean?

---@class FlowRibbonPoint (exact)
---@field x number
---@field y number
---@field z number
---@field width number?
---@field opacity number?

---@class FlowRibbonCue (exact)
---@field preset string
---@field tick integer
---@field tail number?
---@field head number?
---@field gain number?
---@field points FlowRibbonPoint[]?
---@field speed number?
---@field phase number?

---@class EffectTimelineCue (exact)
---@field id integer
---@field at integer
---@field effect string
---@field x number
---@field y number
---@field z number
---@field yaw_deg number?
---@field gain number?

---@class EffectTimeline (exact)
---@field tick integer
---@field reduced_flash boolean?
---@field cues EffectTimelineCue[]

---@class TextTextureOptions (exact)
---@field text string
---@field font_size integer?
---@field color string?
---@field background string?
---@field padding integer?
---@field center boolean?
---@field max_width integer?
---@field align ("left"|"center"|"right")?
---@field line_height_percent integer?
---@field outline boolean?
---@field outline_color string?
---@field outline_px integer?
---@field font_id string?

---@class TextTextureInfo (exact)
---@field width integer
---@field height integer
---@field version integer
---@field checksum integer

---@class ScreenshotStyle (exact)
---@field caption string?
---@field border_percent integer?
---@field band_percent integer?
---@field caption_size_px integer?
---@field border_rgb integer?
---@field band_rgb integer?
---@field caption_rgb integer?

---@class CinemaLookOptions
---@field yaw_deg number?
---@field pitch_deg number?
---@field pan_m number?
---@field zoom number?

---@class UiFrameOptions (exact)
---@field preview_fighter integer?
---@field preview_pointer PreviewPointerRegion?
---@field preview_rotation PreviewRotation?
---@field first_person FirstPersonCamera?
---@field material_fabric MaterialFabric[]?
---@field preview_arena string?
---@field scene_region string?
---@field scene_models SceneModelCue[]?
---@field text_cards TextCardCue[]?
---@field flow_ribbons FlowRibbonCue[]?
---@field vfx_timeline EffectTimeline?
---@field preview_epoch integer?
---@field cinema_tick integer?
---@field cinema_focus_model integer?
---@field cinema_audio boolean?
---@field cinema_look CinemaLookOptions?
---@field preview_paused boolean?
---@field preview_deferred boolean?
---@field preview_standin integer?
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
---@field focal_length_mm number?
---@field fstop number?
---@field focus_distance_m number?
---@field shutter_degrees number?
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

---@class MusicBeatStingerOptions (exact)
---@field duck_gain number?
---@field duck_ms integer?
---@field quantize ("immediate"|"beat"|"bar")?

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
---@field head_ui_anchors boolean?
---@field duel_intro_step integer?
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
---@field combat_tick integer?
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
---@field look_dx number?
---@field look_dy number?
---@field move_forward boolean?
---@field move_back boolean?
---@field move_left boolean?
---@field move_right boolean?
---@field jump boolean?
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

---@class CameraLens (exact)
---@field eye number[]
---@field target number[]
---@field fov number
---@field near number?
---@field aspect number?

---@class CameraProjection (exact)
---@field x number
---@field y number
---@field depth number
---@field visible boolean

---@class CameraRay (exact)
---@field ox number
---@field oy number
---@field oz number
---@field dx number
---@field dy number
---@field dz number

---@class CameraPlaneHit (exact)
---@field x number
---@field y number
---@field z number
---@field depth number

---@class WalkerOptions (exact)
---@field x number?
---@field y number?
---@field z number?
---@field yaw_deg number?
---@field pitch_deg number?
---@field radius number?
---@field height number?
---@field eye_height number?
---@field speed number?
---@field gravity number?
---@field jump_speed number?
---@field max_step number?
---@field max_slope_deg number?
---@field ground_snap number?
---@field base_ground number?

---@class WalkerBox (exact)
---@field min_x number
---@field min_y number
---@field min_z number
---@field max_x number
---@field max_y number
---@field max_z number

---@class WalkerRamp (exact)
---@field min_x number
---@field min_z number
---@field max_x number
---@field max_z number
---@field y_min number
---@field y_max number
---@field axis ("x"|"z")?

---@class WalkerHeightfield (exact)
---@field origin_x number
---@field origin_z number
---@field cell_size number
---@field width integer
---@field height integer
---@field heights number[]

---@class WalkerMesh (exact)
---@field vertices number[]
---@field indices integer[]

---@class WalkerInput (exact)
---@field forward number?
---@field strafe number?
---@field jump boolean?
---@field look_dx number?
---@field look_dy number?

---@class WalkerState (exact)
---@field x number
---@field y number
---@field z number
---@field yaw_deg number
---@field pitch_deg number
---@field eye_x number
---@field eye_y number
---@field eye_z number
---@field vy number
---@field grounded boolean

---@class LevelObjectInfo (exact)
---@field id string
---@field model string
---@field x integer
---@field y integer
---@field z integer
---@field yaw_deg integer
---@field pitch_deg integer
---@field roll_deg integer
---@field scale_percent integer
---@field visible boolean
---@field loop boolean
---@field clip string?
---@field collider_enabled boolean
---@field collider_shape string
---@field min_x integer
---@field min_y integer
---@field min_z integer
---@field max_x integer
---@field max_y integer
---@field max_z integer

---@class LevelObjectHit (exact)
---@field id string
---@field t_num integer
---@field t_den integer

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

---@param visible boolean
---@return boolean ok
---@return string? err
function engine.set_frame_rate_overlay(visible) end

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
function engine.flow_ribbons_version() end

---@return integer version
function engine.preview_stream_version() end

---@return integer version
function engine.preview_pointer_version() end

---@return integer version
function engine.view_projection_version() end

---@param camera CameraLens
---@param x number
---@param y number
---@param z number
---@return CameraProjection? projection
---@return string? err
function engine.world_to_view(camera, x, y, z) end

---@param camera CameraLens
---@param view_x number
---@param view_y number
---@param aspect number?
---@return CameraRay? ray
---@return string? err
function engine.screen_ray(camera, view_x, view_y, aspect) end

---@param camera CameraLens
---@param view_x number
---@param view_y number
---@param plane_y number
---@param aspect number?
---@return CameraPlaneHit? hit
---@return string? err
function engine.view_to_plane(camera, view_x, view_y, plane_y, aspect) end

---@return integer version
function engine.ui_layout_version() end

---@return integer version
function engine.ui_primitives_version() end

---@return integer version
function engine.screenshot_export_version() end

---@param filename string?
---@param style ScreenshotStyle?
---@return boolean? ok
---@return string? err
function engine.request_screenshot(filename, style) end

---@param layers table<string, number>
---@param fade_ms integer?
---@return boolean? ok
---@return string? err
function engine.set_audio_layers(layers, fade_ms) end

---@return integer version
function engine.music_beat_version() end

---@param bpm number
---@param beats_per_bar integer?
---@return boolean? ok
---@return string? err
function engine.music_beat_configure(bpm, beats_per_bar) end

---@param id string
---@param layers table<string, number>
---@param fade_ms integer?
---@return boolean? ok
---@return string? err
function engine.music_beat_define_state(id, layers, fade_ms) end

---@param id string
---@param quantize ("immediate"|"beat"|"bar")?
---@return boolean? ok
---@return string? err
function engine.music_beat_set_state(id, quantize) end

---@param id string
---@param options MusicBeatStingerOptions?
---@return boolean? ok
---@return string? err
function engine.music_beat_stinger(id, options) end

---@return integer version
function engine.text_texture_version() end

---@return integer version
function engine.text_font_version() end

---@param id string
---@param rel_path string
---@return boolean? ok
---@return string? err
function engine.load_text_font(id, rel_path) end

---@return integer version
function engine.text_card_version() end

---@param options TextTextureOptions
---@return integer? handle
---@return integer? width
---@return integer? height
---@return string? err
function engine.create_text_texture(options) end

---@param handle integer
---@param options TextTextureOptions
---@return boolean? ok
---@return string? err
function engine.update_text_texture(handle, options) end

---@param handle integer
---@return boolean? ok
---@return string? err
function engine.release_text_texture(handle) end

---@param handle integer
---@return TextTextureInfo? info
---@return string? err
function engine.text_texture_info(handle) end

---@return integer version
function engine.walker_version() end

---@param options WalkerOptions
---@return integer? id
---@return string? err
function engine.walker_create(options) end

---@param id integer
---@return boolean? ok
---@return string? err
function engine.walker_destroy(id) end

---@param id integer
---@param box WalkerBox
---@return boolean? ok
---@return string? err
function engine.walker_add_box(id, box) end

---@param id integer
---@param ramp WalkerRamp
---@return boolean? ok
---@return string? err
function engine.walker_add_ramp(id, ramp) end

---@param id integer
---@param field WalkerHeightfield
---@return boolean? ok
---@return string? err
function engine.walker_add_heightfield(id, field) end

---@param id integer
---@param mesh WalkerMesh
---@return boolean? ok
---@return string? err
function engine.walker_add_mesh(id, mesh) end

---@param id integer
---@param box WalkerBox
---@param enabled boolean?
---@return integer? handle
---@return string? err
function engine.walker_add_dynamic_box(id, box, enabled) end

---@param id integer
---@param handle integer
---@param box WalkerBox
---@param enabled boolean?
---@return boolean? ok
---@return string? err
function engine.walker_update_dynamic_box(id, handle, box, enabled) end

---@param id integer
---@param handle integer
---@return boolean? ok
---@return string? err
function engine.walker_remove_dynamic_box(id, handle) end

---@param id integer
---@param input WalkerInput
---@return boolean? ok
---@return string? err
function engine.walker_set_input(id, input) end

---@param id integer
---@param ticks integer?
---@return WalkerState? state
---@return string? err
function engine.walker_step(id, ticks) end

---@param id integer
---@return WalkerState? state
---@return string? err
function engine.walker_state(id) end

---@return integer version
function engine.level_objects_version() end

---@param path string
---@return integer? count
---@return string? err
function engine.level_objects_load(path) end

---@return LevelObjectInfo[]? objects
---@return string? err
function engine.level_objects_info() end

---@param id string
---@param x integer
---@param y integer
---@param z integer
---@return boolean? ok
---@return string? err
function engine.level_objects_set_transform(id, x, y, z) end

---@param id string
---@param enabled boolean
---@return boolean? ok
---@return string? err
function engine.level_objects_set_collider_enabled(id, enabled) end

---@param x integer
---@param y integer
---@param z integer
---@param radius integer
---@param layer_mask integer?
---@return string[]? ids
---@return string? err
function engine.level_objects_query_sphere(x, y, z, radius, layer_mask) end

---@param x0 integer
---@param y0 integer
---@param z0 integer
---@param x1 integer
---@param y1 integer
---@param z1 integer
---@param layer_mask integer?
---@return LevelObjectHit? hit
---@return string? err
function engine.level_objects_cast_segment(x0, y0, z0, x1, y1, z1, layer_mask) end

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
---@param duel_intro_steps integer?
---@return boolean ok
---@return string? err
function engine.start_match(p1, p2, level_id, mode, cpu, duel_intro_steps) end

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

