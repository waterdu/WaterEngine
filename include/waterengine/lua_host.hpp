#pragma once

#include "waterengine/guide_config.hpp"
#include "waterengine/script_api_generated.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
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
    enum class Kind { rect, text, image, button, progress };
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
    std::optional<uint32_t> hover_color, press_color, focus_color, disabled_color, fill_to;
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
// Registered, visual-only instances in a level preview. Lua owns all game state.
struct SceneModelCue {
    uint32_t id{}, model{}, tick{};
    float x{}, y{}, z{}, yaw_deg{}, scale{1.f};
    std::string clip;
    bool loop=true, pbr=false;
    bool operator==(const SceneModelCue&) const = default;
};
struct UiFrame {
    enum class ScaleMode { fit, balanced };
    std::vector<UiCommand> commands;
    bool hide_legacy = true;
    std::optional<uint32_t> preview_fighter;
    std::optional<PreviewPointerRegion> preview_pointer;
    std::optional<PreviewRotation> preview_rotation;
    std::vector<MaterialFabric> material_fabric;
    std::vector<SceneModelCue> scene_models;
    std::string preview_arena, layout_id, locale;
    std::vector<UiRegion> regions;
    uint32_t preview_epoch = 0;
    bool preview_paused = false;
    bool preview_deferred = false;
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
    std::optional<float> p1_screen_x, p1_screen_y, p2_screen_x, p2_screen_y;
    std::array<std::optional<RunnerHudPoint>,2> screen_head;
    std::array<std::optional<RunnerHudBox>,2> screen_body;
    std::array<std::optional<RunnerCombo>,2> received;
    std::optional<uint32_t> local_seat;
    std::optional<RunnerAction> p1_action, p2_action;
    std::array<std::optional<RunnerActorMotion>,2> actor_motion{};
    bool direct_available = false;
};

struct RunnerRequest {
    enum class Kind { start, restart, menu, pause, direct };
    Kind kind;
    std::string level, mode;
    uint32_t p1 = 1, p2 = 1, cpu = 3;
    bool paused = false;
    uint32_t direct_port = 0;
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
    unsigned author_ui_touch_mode() const; // 0 none; 1 versus; 2 practice; 3 online fixture.
    std::string author_ui_label() const; // Internal metadata; no runtime Lua API registration.
    const RunnerMenuView& runner_menu() const { return runner_menu_; }
    const AudioMixState& audio_mix() const { return audio_mix_; }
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
    static int l_preview_pointer_version(lua_State* L);
    static int l_preview_stream_version(lua_State* L);
    static int l_scene_models_version(lua_State* L);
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
    bool flow_running_ = false;
    std::string pending_level_id_;
    std::string data_root_;
    std::string save_root_;
    std::string last_rejected_reason_;
    lua_State* L_ = nullptr;
};

} // namespace waterengine::script
