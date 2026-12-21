#pragma once

#include "waterengine/bitmap_text.hpp"
#include "waterengine/guide_config.hpp"
#include "waterengine/level/level_manifest.hpp"
#include "waterengine/walker.hpp"
#include "waterengine/vfx/flow_ribbon.hpp"
#include "waterengine/vfx/effect_track.hpp"
#include "waterengine/script_api_generated.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>
#include <utility>

struct lua_State;
struct lua_Debug;

namespace waterengine::script {

inline constexpr std::string_view kLuaVersion = api::kPinnedLuaVersion;

// Shared by project manifests and the Lua image binding; validates IDs, not file paths.
bool valid_ui_image_id(std::string_view id) noexcept;

// Dynamic text textures use the reserved UI image asset form "text:<handle>".
// Returns nullopt for any other id (or a malformed/non-positive handle).
inline std::optional<uint32_t> ui_text_texture_handle(std::string_view asset) noexcept {
    if (!asset.starts_with("text:") || asset.size() <= 5) return std::nullopt;
    uint64_t value = 0;
    for (const char c : asset.substr(5)) {
        if (c < '0' || c > '9') return std::nullopt;
        value = value * 10u + uint64_t(c - '0');
        if (value > UINT32_MAX) return std::nullopt;
    }
    return value ? std::optional<uint32_t>(uint32_t(value)) : std::nullopt;
}

struct HostLimits {
    size_t max_memory_bytes = 2u * 1024u * 1024u; // 2 MiB
    int max_instructions = 200000;                // per protected call
};

struct CallResult {
    bool ok = false;
    std::optional<std::string> prompt;
    std::string error;
};

struct EmittedHint {
    std::string step_id;
    std::string message;
    std::string resource_id;
};

struct EntityHandle {
    uint32_t id = 0;
    uint32_t generation = 0;
};

struct HudViewState {
    std::string title;
    std::string hp_text;
    float hp_ratio = 1.0f;
    std::string mana_text;
    float mana_ratio = 0.0f;
    std::string lock_badge;
    std::string alert_text;
    std::string disabled_text;
    bool alert_active = false;
    bool valid = false;
    bool disabled_badge_visible = true;

    bool operator==(const HudViewState&) const = default;
};

struct AudioMixState {
    float bgm = 1.0f, sfx = 1.0f;
    bool muted = false;
    bool operator==(const AudioMixState&) const = default;
};

struct AudioCueCommand {
    std::string cue_id;
    float volume = 1.0f;

    bool operator==(const AudioCueCommand&) const = default;
};
struct ScreenshotStyle {
    bool framed = false;
    std::string caption;
    int border_percent = 3, band_percent = 0, caption_size_px = 0;
    uint32_t border_rgb = 0xffffff, band_rgb = 0x101418, caption_rgb = 0xffffff;
    bool operator==(const ScreenshotStyle&) const = default;
};
struct AudioLayer {
    std::string id;
    float volume = 1.0f;
    bool operator==(const AudioLayer&) const = default;
};
struct AudioLayerState {
    std::vector<AudioLayer> layers;
    int fade_ms = 0;
    bool active = false;
    bool operator==(const AudioLayerState&) const = default;
};
struct MusicBeatStateDef {
    std::string id;
    std::vector<AudioLayer> layers;
    int fade_ms = 80;
    bool operator==(const MusicBeatStateDef&) const = default;
};
struct MusicBeatCommand {
    enum class Kind : uint8_t { Configure, DefineState, SetState, Stinger };
    Kind kind = Kind::Configure;
    double bpm = 120.0;
    int beats_per_bar = 4;
    MusicBeatStateDef state;
    // 0 immediate, 1 beat, 2 bar (mirrors waterengine::audio::MusicQuantize).
    int quantize = 1;
    float duck_gain = 0.72f;
    int duck_ms = 260;
    bool operator==(const MusicBeatCommand&) const = default;
};
struct TextTextureSlot {
    int width = 0, height = 0;
    uint32_t version = 1, checksum = 0;
    std::string text;
    std::vector<uint8_t> rgba;
};

struct CameraPoint {
    float x{}, y{}, z{};
    bool operator==(const CameraPoint&) const = default;
};

struct CameraCueOptions {
    enum class Mode { offset, absolute };
    enum class Easing { linear, smoothstep };
    Mode mode = Mode::offset;
    Easing easing = Easing::linear;
    std::optional<CameraPoint> eye, target;
    std::optional<float> fov_deg;
    // W8 lens-capable cue: per-cue physical lens (focal length / f-stop /
    // focus distance) and shutter angle. Absent fields keep the environment
    // baseline, so older cues behave exactly as before.
    std::optional<float> focal_length_mm;
    std::optional<float> fstop;
    std::optional<float> focus_distance_m;
    std::optional<float> shutter_degrees;
    uint32_t duration_ticks{}, hold_ticks{};
    bool operator==(const CameraCueOptions&) const = default;
};

struct CameraCueCommand {
    float shake_intensity = 0.0f;
    float fov_delta_deg = 0.0f;
    int32_t duration_ms = 0;
    bool active = false;
    std::optional<CameraCueOptions> options;

    bool operator==(const CameraCueCommand&) const = default;
};

// Layered camera overlay (shake + FOV pulse). Independent from the director
// camera cue so hit feedback never cancels a cinematic absolute shot.
struct CameraOverlayCommand {
    float shake_intensity = 0.0f;
    float fov_delta_deg = 0.0f;
    uint32_t shake_ms = 0;
    uint32_t fov_ms = 0;
    bool smoothstep = false;
    bool active = false;
    bool operator==(const CameraOverlayCommand&) const = default;
};

// Generic full-screen post/flash state. Neutral values (weight 0) must be a no-op.
struct ScreenFxState {
    float exposure = 0.0f;      // EV delta
    float contrast = 1.0f;      // multiplier, 1 neutral
    float saturation = 1.0f;    // multiplier, 1 neutral
    float filter_r = 1.0f, filter_g = 1.0f, filter_b = 1.0f;
    float vignette = 0.0f;      // 0..1
    float chromatic = 0.0f;     // 0..1 (carried for overlay-composited pipelines)
    float lens_distortion = 0.0f; // -1..1
    float grain = 0.0f;         // 0..1
    uint32_t flash_rgb = 0xffffff;
    float flash_alpha = 0.0f;   // 0..1
    float weight = 0.0f;        // 0..1 envelope
    bool active = false;
    bool operator==(const ScreenFxState&) const = default;
};

struct AudioFilterCommand {
    float lowpass_hz = 24000.0f;
    float gain = 1.0f;
    uint32_t attack_ms = 0;
    uint32_t release_ms = 0;
    bool active = false;
    bool operator==(const AudioFilterCommand&) const = default;
};

struct VfxSpawnCommand {
    std::string vfx_id;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float yaw = 0.0f;

    bool operator==(const VfxSpawnCommand&) const = default;
};

struct AnimCueOptions {
    float start = 0, finish = 1, speed = 1;
    bool loop = false;
    bool operator==(const AnimCueOptions&) const = default;
};

struct AnimCueCommand {
    int32_t actor_id = 0;
    std::string clip_name;
    int32_t fade_ms = 0;
    std::optional<AnimCueOptions> options;

    bool operator==(const AnimCueCommand&) const = default;
};

struct RunnerMenuView {
    std::string title, subtitle, footer;
    std::vector<std::string> rows;
    uint32_t selected = 0;
    bool show_hud = false;
};


struct UiPoint {
    float x{}, y{};
    bool operator==(const UiPoint&) const = default;
};
struct UiCrop {
    float x{}, y{}, w{1}, h{1};
    bool operator==(const UiCrop&) const = default;
};

struct UiCommand {
    enum class Kind { rect, text, image, button, progress, polyline, circle, polygon };
    enum class Fit { contain, cover, stretch };
    enum class Space { design, safe, viewport };
    enum class Overflow { clip, ellipsis, wrap };
    enum class Align { left, center, right };
    Kind kind = Kind::rect;
    Align align = Align::left;
    float x{}, y{}, w{}, h{}, radius{}, size{};
    uint32_t color{}, id{}, region{};
    std::optional<uint32_t> to, stroke;
    std::string text, asset;
    Fit fit = Fit::contain;
    Space space = Space::design;
    std::optional<UiCrop> crop;
    UiPoint anchor, pivot;
    bool disabled = false, focus = false, bold = true, reverse = false, slider = false;
    float value = 0;
    Overflow overflow = Overflow::clip;
    std::string font_family = "system";
    std::string font_asset;
    std::optional<uint32_t> highlight_color;
    uint32_t highlight_count=0;
    bool vertical_text=false;
    std::optional<uint32_t> hover_color, press_color, focus_color, disabled_color, fill_to, fill_color;
    std::vector<UiPoint> points; // normalized [0,1] within the command box
    float line_width = 2.0f;
    float start_deg = 0.0f, end_deg = 360.0f;
    bool closed = false;
    uint32_t head_seat{};  // visual-only desktop projection, zero means ordinary UI
    bool operator==(const UiCommand&) const = default;
};

struct UiRegion {
    uint32_t id{}, parent{};
    float x{}, y{}, w{}, h{}, content_w{}, content_h{};
    UiPoint anchor, pivot;
    UiCommand::Space space = UiCommand::Space::design;
    bool operator==(const UiRegion&) const = default;
};

struct PreviewRotation {
    float yaw_deg{}, pitch_deg{}, pivot_y{};
    bool operator==(const PreviewRotation&) const = default;
};
struct PreviewPointerRegion {
    float x{}, y{}, w{}, h{};
    bool operator==(const PreviewPointerRegion&) const = default;
};
struct FirstPersonCamera {
    CameraPoint eye, target;
    float fov_deg = 60.0f;
    bool capture_mouse = false;
    bool capture_keys = false;
    bool operator==(const FirstPersonCamera&) const = default;
};
struct MaterialFabric {
    uint32_t seat{1};
    std::string slot;
    float optical_depth{}, edge{}, sheen{}, roughness{.5f}, cap{1.f}, min_nv{.18f};
    uint32_t lining_rgb{0xffffffu};
    bool mask_from_base_alpha{};
    float alpha_scale{1.f};
    bool operator==(const MaterialFabric&) const = default;
};
struct DesktopWindowRequest {
    uint32_t serial{}, width{}, height{};
    bool fullscreen{};
    bool operator==(const DesktopWindowRequest&) const = default;
};
struct DesktopWindowState {
    uint32_t serial{}, width{}, height{}, pixel_width{}, pixel_height{}, max_width{}, max_height{};
    bool fullscreen{};
    std::string error;
};
// Bounded, visual-only layered bone pose evaluated at the SceneModelCue tick.
struct StageBoneWeight {
    std::string bone;
    uint32_t percent=100;
    bool operator==(const StageBoneWeight&) const = default;
};
// Optional visual position and aim constraints, sampled after clip blending.
// Model-space points are in meters; named nodes resolve their affine transform
// before any constraints are applied. They are not external gameplay targets.
struct StageContactVector {
    float x{}, y{}, z{};
    bool operator==(const StageContactVector&) const = default;
};
struct StageContactTarget {
    StageContactVector point;
    std::string bone;
    bool operator==(const StageContactTarget&) const = default;
};
struct StageLimbContact {
    std::string upper, lower, tip;
    StageContactTarget target;
    StageContactVector pole;
    std::optional<StageContactVector> tip_axis, goal_axis;
    uint32_t weight_percent=100;
    bool operator==(const StageLimbContact&) const = default;
};
struct StageAimContact {
    std::string bone;
    StageContactTarget target;
    StageContactVector forward;
    uint32_t weight_percent=100, max_degrees=75;
    bool operator==(const StageAimContact&) const = default;
};
struct StagePoseContacts {
    std::vector<StageLimbContact> limbs;
    std::optional<StageAimContact> aim;
    bool operator==(const StagePoseContacts&) const = default;
};
struct StagePoseCue {
    std::string layer_clip;
    std::vector<StageBoneWeight> weights;
    int32_t phase_ticks=0;
    uint32_t speed_percent=100, blend_percent=0, far_distance_cm=0, far_stride=1;
    bool phase_lock=true;
    std::optional<StagePoseContacts> contacts;
    bool operator==(const StagePoseCue&) const = default;
};
// Same-tick stage attachments are visual-only; one hop, no transform feedback.
struct StageSocketCue {
    uint32_t parent{};
    std::string bone;
    bool inherit_rotation=false;
    bool operator==(const StageSocketCue&) const = default;
};
struct StageLinkCue {
    uint32_t other{}, sag_cm=10, width_cm=2, samples=12;
    std::string bone, other_bone, preset;
    bool operator==(const StageLinkCue&) const = default;
};
// Registered, visual-only instances in a level preview. Lua owns all game state.
struct SceneModelCue {
    uint32_t id{}, model{}, tick{}, tint_rgb{0xffffffu};
    float x{}, y{}, z{}, yaw_deg{}, pitch_deg{}, roll_deg{}, scale{1.f};
    std::string clip;
    bool loop=true, pbr=false, visible=true;
    std::optional<StagePoseCue> stage_pose;
    std::optional<StageSocketCue> stage_socket;
    std::vector<StageLinkCue> stage_links;
    bool operator==(const SceneModelCue&) const = default;
};
// World-space unlit text card: binds a runtime text_texture handle to a 3D quad
// (CPU pixel data is uploaded to Filament in the desktop Runner).
struct TextCardCue {
    uint32_t id{}, texture{};
    float x{}, y{}, z{}, width_cm{100.f}, height_cm{50.f};
    float yaw_deg{}, pitch_deg{}, roll_deg{}, opacity{1.f};
    bool billboard=false, visible=true;
    bool operator==(const TextCardCue&) const = default;
};
struct CinemaLookOption {
    float yaw_deg{},pitch_deg{},pan_m{},zoom=1.f;
    bool operator==(const CinemaLookOption&)const=default;
};
struct UiFrame {
    enum class ScaleMode { fit, balanced };
    std::vector<UiCommand> commands;
    bool hide_legacy = true;
    std::optional<uint32_t> preview_fighter;
    std::optional<PreviewPointerRegion> preview_pointer;
    std::optional<PreviewRotation> preview_rotation;
    std::optional<FirstPersonCamera> first_person;
    std::vector<MaterialFabric> material_fabric;
    std::vector<SceneModelCue> scene_models;
    std::vector<TextCardCue> text_cards;
    std::optional<waterengine::vfx::EffectTrack> vfx_timeline;
    std::vector<waterengine::vfx::FlowRibbonCue> flow_ribbons;
    std::string preview_arena, scene_region, layout_id, locale;
    std::vector<UiRegion> regions;
    uint32_t preview_epoch = 0;
    std::optional<uint32_t> cinema_tick, cinema_focus_model;
    bool cinema_audio=false;
    std::optional<CinemaLookOption> cinema_look;
    bool preview_paused = false;
    bool preview_deferred = false;
    uint32_t preview_standin = 0; // One-based authored image index; desktop resolve at draw time.
    ScaleMode scale_mode = ScaleMode::fit;
    bool block_battle_controls = false;
    std::optional<DesktopWindowRequest> desktop_window;
    bool operator==(const UiFrame&) const = default;
};
struct UiInputEvent {
    enum class Kind : uint32_t { focus = 1, press = 2, activate = 3, cancel = 4, change = 5 };
    uint32_t id{};
    Kind kind = Kind::focus;
    float value{};
};

struct PreviewPointerEvent {
    enum class Kind { down, move, up, cancel, wheel };
    Kind kind = Kind::cancel;
    bool touch = false;
    // Region-relative ratios; captured coordinates can extend past its edges.
    float x{}, y{}, dx{}, dy{}, wheel{};
    // Framebuffer-relative coordinates, used for ray construction.
    float view_x{}, view_y{}, aspect{};
};
struct RunnerInput {
    bool up = false, down = false, left = false, right = false;
    bool confirm = false, back = false, restart = false;
    std::optional<uint32_t> menu_item;
    std::optional<UiInputEvent> ui_event;
    std::vector<PreviewPointerEvent> preview_pointer;
    std::optional<uint32_t> preview_visible_fighter, preview_failed_fighter;
    std::optional<DesktopWindowState> desktop_window;
    float look_dx = 0.0f, look_dy = 0.0f;
    bool move_forward = false, move_back = false, move_left = false, move_right = false, jump = false;
    bool touch_preview=false;
};

struct RunnerAction {
    std::string pose;
    std::optional<uint32_t> chain_stage;
    uint32_t serial{}, action_tick{};
    bool contact = false;
    std::optional<uint32_t> skill_slot;
    bool dodge = false;
    bool perfect_dodge = false;
};

struct RunnerActorMotion {
    int32_t x{},z{};
    std::optional<int32_t> y;
    std::optional<uint32_t> locomotion;
    std::optional<bool> grounded;
};

struct RunnerHudPoint { float x{}, y{}; };
struct RunnerHudBox { float left{}, top{}, right{}, bottom{}; };
struct RunnerCombo {
    uint32_t tick{}, damage{}, hits{}, rate_bp{}, limit_percent{}, source{};
    bool counter{}, limit_break{};
};

struct RunnerState {
    std::string mode = "menu", phase = "menu", level_id, error;
    uint32_t tick = 0, round = 0, p1 = 1, p2 = 1;
    bool paused = false;
    std::optional<uint32_t> p1_buttons, p2_buttons;
    std::optional<uint32_t> p1_mana, p2_mana;
    std::optional<uint32_t> combat_tick; // confirmed presentation seconds, when provided
    std::optional<float> p1_screen_x, p1_screen_y, p2_screen_x, p2_screen_y;
    std::array<std::optional<RunnerHudPoint>,2> screen_head;
    std::array<std::optional<RunnerHudBox>,2> screen_body;
    std::array<std::optional<RunnerCombo>,2> received;
    std::optional<uint32_t> local_seat;
    std::optional<RunnerAction> p1_action, p2_action;
    std::array<std::optional<RunnerActorMotion>,2> actor_motion{};
    bool direct_available = false;
    bool head_ui_anchors = false;
    std::optional<uint32_t> duel_intro_step;
};

struct RunnerRequest {
    enum class Kind { start, restart, menu, pause, direct };
    Kind kind;
    std::string level, mode;
    uint32_t p1 = 1, p2 = 1, cpu = 3;
    bool paused = false;
    uint32_t direct_port = 0;
    uint32_t duel_intro_steps = 0;
};

// Minimal pure-C-API sandboxed Lua 5.4 host. Simulation targets must never link this.
class LuaHost {
public:
    explicit LuaHost(HostLimits limits = {});
    ~LuaHost();

    LuaHost(const LuaHost&) = delete;
    LuaHost& operator=(const LuaHost&) = delete;

    bool valid() const { return L_ != nullptr; }
    size_t memory_used_bytes() const { return alloc_state_.used; }
    std::string lua_runtime_version() const;

    // Whitelisted resource IDs, sandboxed data/save roots, and C++-owned generational entity slots.
    void register_resource(std::string resource_id);
    void register_ui_image(std::string resource_id);
    void set_data_root(std::string path) { data_root_ = std::move(path); }
    void set_save_root(std::string path) { save_root_ = std::move(path); }
    EntityHandle create_entity(int32_t health);
    bool destroy_entity(EntityHandle handle);

    const std::vector<EmittedHint>& emitted_hints() const { return emitted_hints_; }
    void clear_emitted_hints() { emitted_hints_.clear(); }
    const HudViewState& hud_state() const { return hud_state_; }
    const UiFrame& ui_frame() const { return ui_frame_; }
    void set_screenshot_supported(bool supported) { screenshot_supported_ = supported; }
    const std::string& save_root() const { return save_root_; }
    std::optional<std::string> take_screenshot_request() {
        auto request = std::move(screenshot_request_);
        screenshot_request_.reset();
        return request;
    }
    ScreenshotStyle take_screenshot_style() { return std::move(screenshot_style_); }
    const AudioLayerState& audio_layers() const { return audio_layers_; }
    const std::vector<MusicBeatCommand>& music_beat_commands() const { return music_beat_commands_; }
    void clear_music_beat_commands() { music_beat_commands_.clear(); }
    size_t text_texture_count() const { return text_textures_.size(); }
    const TextTextureSlot* text_texture(uint32_t handle) const {
        const auto it = text_textures_.find(handle);
        return it == text_textures_.end() ? nullptr : &it->second;
    }
    const std::map<uint32_t, TextTextureSlot>& text_textures() const noexcept { return text_textures_; }
    void register_flow_ribbon(std::string name) { flow_ribbon_ids_.push_back(std::move(name)); }
    unsigned author_ui_touch_mode() const; // 0 none; 1 versus; 2 practice; 3 online fixture.
    std::string author_ui_label() const; // Internal metadata; no runtime Lua API registration.
    const RunnerMenuView& runner_menu() const { return runner_menu_; }
    const AudioMixState& audio_mix() const { return audio_mix_; }
    void configure_frame_rate_overlay() { frame_rate_available_=true; }
    std::optional<bool> frame_rate_visible() const { return frame_rate_visible_; }
    double camera_look_scale() const { return camera_look_scale_; }
    const std::vector<AudioCueCommand>& audio_cues() const { return audio_cues_; }
    void clear_audio_cues() { audio_cues_.clear(); }
    const CameraCueCommand& camera_cue() const { return camera_cue_; }
    void clear_camera_cue() { camera_cue_ = {}; }
    const CameraOverlayCommand& camera_overlay() const { return camera_overlay_; }
    void clear_camera_overlay() { camera_overlay_ = {}; }
    const ScreenFxState& screen_fx() const { return screen_fx_; }
    void clear_screen_fx() { screen_fx_ = {}; }
    const AudioFilterCommand& audio_filter() const { return audio_filter_; }
    void clear_audio_filter() { audio_filter_ = {}; }
    const std::vector<VfxSpawnCommand>& vfx_spawns() const { return vfx_spawns_; }
    void clear_vfx_spawns() { vfx_spawns_.clear(); }
    const std::vector<AnimCueCommand>& anim_cues() const { return anim_cues_; }
    void clear_anim_cues() { anim_cues_.clear(); }
    CallResult eval_runner_update(const RunnerState& state, const RunnerInput& input);
    std::optional<RunnerRequest> take_runner_request() {
        auto r = std::move(runner_request_); runner_request_.reset(); return r;
    }
    const std::string& pending_level_id() const { return pending_level_id_; }
    void clear_pending_level_id() { pending_level_id_.clear(); }
    const std::string& last_rejected_reason() const { return last_rejected_reason_; }

    CallResult load_chunk(std::string_view module_name, std::string_view source);
    CallResult load_file(const std::string& path);

    // Calls global on_sim_summary(summary) with a strictly read-only summary table.
    CallResult eval_summary(const config::SimSummary& summary);

    // Calls global on_hud_update(summary, camera) with read-only summary & camera tables.
    CallResult eval_hud(const config::SimSummary& summary,
                        bool locked,
                        int32_t distance_cm,
                        bool in_manual_grace);

private:
    struct AllocState {
        size_t used = 0;
        size_t limit = 0;
    };
    struct EntitySlot {
        uint32_t generation = 1;
        bool alive = false;
        int32_t health = 0;
    };

    static void* guarded_alloc(void* ud, void* ptr, size_t osize, size_t nsize);
    static void instruction_hook(lua_State* L, ::lua_Debug* ar);
    static int traceback_handler(lua_State* L);
    static int readonly_newindex(lua_State* L);
    static int l_emit_hint(lua_State* L);
    static int l_get_entity_health(lua_State* L);
    static int l_set_hud_state(lua_State* L);
    static int l_play_audio_cue(lua_State* L);
    static int l_set_audio_mix(lua_State* L);
    static int l_set_frame_rate_overlay(lua_State* L);
    static int l_set_camera_look_scale(lua_State* L);
    static int l_set_camera_cue(lua_State* L);
    static int l_set_camera_overlay(lua_State* L);
    static int l_set_screen_fx(lua_State* L);
    static int l_set_audio_filter(lua_State* L);
    static int l_spawn_vfx(lua_State* L);
    static int l_load_level(lua_State* L);
    static int l_play_anim(lua_State* L);
    static int l_read_json(lua_State* L);
    static int l_read_json_table(lua_State* L);
    static int l_start_match(lua_State* L);
    static int l_start_direct_match(lua_State* L);
    static int l_set_ui_frame(lua_State* L);
    static int l_ui_layout_version(lua_State* L);
    static int l_ui_primitives_version(lua_State* L);
    static int l_screenshot_export_version(lua_State* L);
    static int l_request_screenshot(lua_State* L);
    static int l_set_audio_layers(lua_State* L);
    static int l_music_beat_version(lua_State* L);
    static int l_music_beat_configure(lua_State* L);
    static int l_music_beat_define_state(lua_State* L);
    static int l_music_beat_set_state(lua_State* L);
    static int l_music_beat_stinger(lua_State* L);
    static int l_text_texture_version(lua_State* L);
    static int l_text_font_version(lua_State* L);
    static int l_load_text_font(lua_State* L);
    static int l_text_card_version(lua_State* L);
    static int l_create_text_texture(lua_State* L);
    static int l_update_text_texture(lua_State* L);
    static int l_release_text_texture(lua_State* L);
    static int l_text_texture_info(lua_State* L);
    static int l_walker_version(lua_State* L);
    static int l_walker_create(lua_State* L);
    static int l_walker_destroy(lua_State* L);
    static int l_walker_add_box(lua_State* L);
    static int l_walker_add_ramp(lua_State* L);
    static int l_walker_add_heightfield(lua_State* L);
    static int l_walker_add_mesh(lua_State* L);
    static int l_walker_add_dynamic_box(lua_State* L);
    static int l_walker_update_dynamic_box(lua_State* L);
    static int l_walker_remove_dynamic_box(lua_State* L);
    static int l_walker_set_input(lua_State* L);
    static int l_walker_step(lua_State* L);
    static int l_walker_state(lua_State* L);
    static int l_level_objects_version(lua_State* L);
    static int l_level_objects_load(lua_State* L);
    static int l_level_objects_info(lua_State* L);
    static int l_level_objects_set_transform(lua_State* L);
    static int l_level_objects_set_collider_enabled(lua_State* L);
    static int l_level_objects_query_sphere(lua_State* L);
    static int l_level_objects_cast_segment(lua_State* L);
    static int l_preview_pointer_version(lua_State* L);
    static int l_view_projection_version(lua_State* L);
    static int l_world_to_view(lua_State* L);
    static int l_screen_ray(lua_State* L);
    static int l_view_to_plane(lua_State* L);
    static int l_preview_stream_version(lua_State* L);
    static int l_scene_models_version(lua_State* L);
    static int l_flow_ribbons_version(lua_State* L);
    static int l_material_fabric_version(lua_State* L);
    static int l_set_menu_state(lua_State* L);
    static int l_restart_match(lua_State* L);
    static int l_return_to_menu(lua_State* L);
    static int l_pause_match(lua_State* L);
    static int l_save_kv(lua_State* L);
    static int l_load_kv(lua_State* L);

    void arm_hook();
    void disarm_hook();

    HostLimits limits_;
    AllocState alloc_state_;
    std::set<std::string> valid_resources_, ui_images_;
    std::vector<EntitySlot> entities_;
    std::vector<EmittedHint> emitted_hints_;
    HudViewState hud_state_;
    AudioMixState audio_mix_;
    bool frame_rate_available_{};
    std::optional<bool> frame_rate_visible_;
    double camera_look_scale_=1.;
    std::vector<AudioCueCommand> audio_cues_;
    CameraCueCommand camera_cue_;
    CameraOverlayCommand camera_overlay_;
    ScreenFxState screen_fx_;
    AudioFilterCommand audio_filter_;
    std::vector<VfxSpawnCommand> vfx_spawns_;
    std::vector<AnimCueCommand> anim_cues_;
    std::optional<RunnerRequest> runner_request_;
    RunnerMenuView runner_menu_;
    UiFrame ui_frame_;
    std::vector<std::string> flow_ribbon_ids_;
    bool flow_running_ = false;
    std::string pending_level_id_;
    std::string data_root_;
    std::string save_root_;
    bool screenshot_supported_ = false;
    std::optional<std::string> screenshot_request_;
    ScreenshotStyle screenshot_style_;
    AudioLayerState audio_layers_;
    std::vector<MusicBeatCommand> music_beat_commands_;
    std::map<uint32_t, TextTextureSlot> text_textures_;
    uint32_t next_text_texture_ = 1;
    size_t text_texture_pixels_ = 0;
    struct TextFontSlot {
        std::shared_ptr<BitmapGlyphSet> glyphs;
        uint64_t last_used = 0;
    };
    std::map<std::string, TextFontSlot, std::less<>> text_fonts_;
    uint64_t text_font_clock_ = 0;
    std::map<uint32_t, waterengine::Walker> walkers_;
    uint32_t next_walker_id_ = 1;
    waterengine::level::LevelManifest level_objects_;
    bool level_objects_loaded_ = false;
    std::string last_rejected_reason_;
    lua_State* L_ = nullptr;
};

} // namespace waterengine::script
