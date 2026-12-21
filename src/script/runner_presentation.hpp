#pragma once
#include "waterengine/runner/match_module.h"
#include "waterengine/vfx/flow_ribbon.hpp"
#include "waterengine/vfx/footstep_track.hpp"
#include "waterengine/runner/match_direct.h"
#include "waterengine/runner/seat_follow_surface.hpp"
#include "waterengine/runner/camera_occlusion.hpp"
#include "waterengine/runner/actor_motion.hpp"
#include "waterengine/runner/projectile_surface_cues.hpp"
#include "runner_environment.hpp"
#include "runner_cinema.hpp"
#include "runner_story_audio.hpp"
#include "runner_plate.hpp"
#include "runner_card_world.hpp"
#include "runner_cloud_sea.hpp"
#include "runner_style_front.hpp"
#include "waterengine/runner/world_pack.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace waterengine::runner {
inline constexpr std::array<const char*, WE_POSE_COUNT> animation_keys{
    "idle","walk","attack","hit","ko","guard","attack_2","attack_3","attack_4","cast","dodge","rise","down","charge"
};
struct ToonSlotOverride {
    std::optional<uint32_t> seat, tint_rgb, emissive_rgb;
    int emissive_strength_percent=100;
    // W2: 0..200; 0 disables, absent keeps the material default (off).
    std::optional<int> translucency_percent;
    // W2: 0..200 wet-surface darkening + glossy key highlight (0 disables).
    std::optional<int> wetness_percent;
    // W2: deterministic tick-driven emissive modulation (requires emissive_rgb).
    std::optional<int> surface_class; // 0 legacy, 1 foliage, 2 mineral, 3 wrap light
    std::optional<int> vertex_color_percent;
    std::optional<int> emissive_pulse_percent;
    int emissive_pulse_ticks = 60;
    // W2: 0..100 procedural UV alpha cutout (leaf/petal silhouette, no texture).
    std::optional<int> procedural_cutout_percent;
    // W2: 0..100 wrapped diffuse for skin/soft shading, 0..100 triplanar rock/ground.
    std::optional<int> skin_wrap_percent;
    std::optional<int> triplanar_rock_percent;
};
struct ModelDefinition {
    std::filesystem::path model;
    int scale_percent = 100;
    int yaw_degrees = 0;
    int offset_y_cm = 0;
    bool ground_to_bounds = false, footstep_grass = false;
    // W1-c: camera-distance thresholds for scene_models GPU-instanced LOD selection.
    int lod1_distance_cm = 5000, lod2_distance_cm = 12000;
    // W1-d: optional named region for scene_models region culling (empty = global).
    std::string region;
    std::map<std::string,ToonSlotOverride,std::less<>> material_overrides;
};
struct BattleCamera {
    int fov_degrees = 58;
    int minimum_distance_cm = 580;
    int maximum_distance_cm = 2600;
    int focus_height_cm = 155;
    int rise_percent = 48;
    bool fit_actors = false; // deliberately opt-in for existing presentation projects
    int horizontal_margin_percent = 9, vertical_margin_percent = 12;
    int motion_headroom_cm = 35, extra_actor_radius_cm = 30;
    int follow_percent = 22, wall_margin_cm = 65;
    std::optional<SeatFollowConfig> seat_follow;
    std::optional<SeatFollowSurface> follow_surface;
    std::optional<CameraOcclusionConfig> occlusion;
    bool interpolate_position=false;
};
struct LevelPreviewCamera {
    std::array<int,3> eye_cm{},target_cm{};
    int fov_degrees=50;
};
struct ProjectileSurfaceVisual {
    ProjectileSurfaceFace face;
    std::string material,cross_effect,skim_effect,audio;
    int gain_percent=65;
};
struct ShowFootsteps {
    std::vector<waterengine::vfx::footsteps::Event> events;
    uint32_t dust_rgb=0xb89e77, stamp_rgb=0x5e4329;
    uint32_t quality_percent=100, wind_follow_percent=65;
    bool enabled=true,dust=true,trample=true,stamps=true;
};
struct LevelVisual : ModelDefinition {
    std::vector<ProjectileSurfaceVisual> projectile_surfaces;
    bool projectile_surfaces_enabled=false;
    std::string bgm, bgm_intro, ambient_animation;
    std::optional<BattleCamera> camera;
    std::optional<LevelPreviewCamera> preview_camera;
    std::optional<CinemaShow> show_timeline;
    std::optional<PlateShow> plate_show;
    std::optional<WorldCards> world_cards;
    std::optional<CloudSea> cloud_sea;
    std::optional<bloom_style::Scene> style_front;
    std::optional<StoryAudio> show_audio;
    std::optional<ShowFootsteps> show_footsteps;
    std::optional<SceneEnvironment> environment;
};
struct AnimationPlayback {
    float start = 0, finish = 1, speed = 1;
    int fade_ms = 65;
    bool loop = false;
    bool operator==(const AnimationPlayback&) const = default;
};
struct EffectLayer {
    std::string effect;
    int delay_ticks = 0;
    int scale_percent = 100;
    int opacity_percent = 100;
    std::array<int,3> offset_cm{};
    int yaw_degrees = 0;
};
struct EffectDefinition {
    enum class Shape { spark, ring, slash, slash_triple, impact_burst, spark_spray, fragment_spray, sprite };
    Shape shape = Shape::spark;
    uint32_t rgb = 0xffffff, rgb_end = 0xffffff;
    int size_cm = 100, life_ticks = 15, rise_cm = 45;
    // Generic textured-sprite layer (W4). Horizontal strip of `frames` cells.
    std::filesystem::path texture;       // resolved asset path (PNG), empty for legacy shapes
    int frames = 1;            // 1..8
    int frame_ticks = 0;       // 0 = spread life_ticks evenly over frames
    float scale_start = 1.0f, scale_end = 1.0f;
    float alpha_start = 1.0f, alpha_end = 0.0f;
    bool additive = true;
    // W4 v2: multi-stop curves (percents across lifetime), optional velocity/stretch.
    std::vector<int> scale_curve, alpha_curve;
    std::array<int,3> velocity_cm{}; // cm per second
    bool stretch = false;
    std::vector<EffectLayer> layers; // up to 5, references other registered effects
    int soft_depth_cm=0; // 0 disables; one desktop pass only when a soft item is active
    struct LocalLight {
        uint32_t rgb{0xffffff};
        int radius_cm{250}, intensity_percent{100}, reduced_percent{32};
    };
    std::optional<LocalLight> local_light;
};
struct SocketAttachmentLocal {
    std::array<float,3> translation{},scale{1,1,1};
    std::array<float,4> rotation{0,0,0,1};
    std::optional<std::array<float,3>> grip,palm;
};
struct AttachmentDefinition : ModelDefinition {
    std::string socket;
    int pitch_degrees = 0;
    int grip_percent = 50;
    bool use_asset_pivot = false;
    bool trace_pose = false;
    std::optional<SocketAttachmentLocal> socket_local;
};
struct CharacterPreview {
    int yaw_degrees=-14, spin_degrees_per_second=0, fov_degrees=42;
    int target_height_percent=50, distance_percent=100;
    std::optional<int> screen_anchor_percent;
    std::string animation;
    bool loop=true, show_attachment=true;
};
struct CombatFeedback {
    std::string effect, audio;
    int gain_percent=80;
    bool gain_authored=false;
    std::optional<uint8_t> strength; // light=0, medium=1, heavy=2; visual only
    std::string socket;
    bool source_socket=false;
    // Migrated from Unity HitFeedbackProfile. Millisecond fields are authored
    // wall-clock durations consumed by the Lua presentation layer.
    int shake_amplitude_milli=350;   // 0..2000 (1.15 => 1150)
    int shake_duration_ms=120;       // 0..800
    uint32_t flash_rgb=0xffffff;
    int flash_alpha_percent=14;      // 0..100
    int flash_duration_ms=80;        // 0..800
    int chromatic_shift_percent=55;  // 0..100 (overlay-composited)
    int lens_distortion_percent=-22; // -100..100 (overlay-composited)
    int post_duration_ms=120;        // 0..800
    int hit_stop_extra_frames=0;     // 0..12
    int impact_particle_speed_percent=12; // 10..300
    int impact_slow_ms=80;           // 0..800
};
using SkillFeedback = std::array<std::optional<CombatFeedback>,WE_PRESENT_EVENT_GRAZE+1>;
// Pure presentation from the same live action clock as the animated clip.
struct ActionEffectCue {
    std::string effect;
    uint32_t start_tick=0;
    std::array<int,3> offset_cm{}; // right, up, forward
    std::array<float,4> rotation{0,0,0,1}; // local XYZW
    int sweep_degrees=0;
    int scale_percent=100;
    std::optional<int> opacity_percent; // absent preserves renderer defaults
};
struct ProjectileVisual {
    uint16_t texture=0, atlas_width=0;
    int width_cm=200, height_cm=140, pivot_y_cm=0;
    int frames=1, ticks_per_frame=3, roll_per_second=0;
    bool align_velocity=false;
    bool surface_cross=false;
    int surface_skim_cm=0;
    int visual_row_columns=0, visual_row_step_y_cm=0;
};
struct SpringBoneVisual {
    std::string root;
    std::vector<std::string> bones;
    int stiffness_percent=25;  // 0..100
    int drag_percent=15;       // 0..100
    int gravity_percent=100;   // 0..200
    int radius_cm=2;           // 0..50
    int max_angle_degrees=0;   // 0=unlimited, else 1..180
};
struct CharacterVisual : ModelDefinition {
    std::optional<AttachmentDefinition> attachment;
    std::array<std::string, WE_POSE_COUNT> animations;
    std::string dodge_right_animation; // opt-in alternate clip; same base rules
    std::vector<SpringBoneVisual> spring_bones;
    std::array<std::optional<AnimationPlayback>, WE_POSE_COUNT> animation_playback;
    std::optional<int> camera_radius_cm;
    std::optional<CharacterPreview> preview;
    std::map<uint32_t,std::string> skill_animations;
    std::vector<uint32_t> declaration_skills; // only confirmed cast starts, not weapon contacts
    std::array<std::string,WE_MOTION_COUNT> locomotion_animations;
    std::map<uint32_t,SkillFeedback> skill_feedback;
    std::map<uint32_t,std::vector<ActionEffectCue>> action_effects;
    bool action_effects_authority=false; // opt-in bright prism; decorative cues become afterimages
    std::map<uint32_t,ProjectileVisual> projectile_effects;
    uint32_t effect_rgb = 0; // zero disables optional project battle FX
};
struct WorldPackedModel {
    std::string chunk;
    std::optional<ModelDefinition> prop;
    std::array<std::filesystem::path,2> low;
    uint64_t source_bytes=0;
};
struct WorldPackVisual {
    bool enabled=true;
    world_pack::Limits limits;
    std::map<uint32_t,WorldPackedModel> models;
};
struct Presentation {
    std::optional<WorldPackVisual> world_pack;
    std::map<std::string, LevelVisual, std::less<>> levels;
    std::map<uint32_t, CharacterVisual> characters;
    std::map<std::string, std::filesystem::path, std::less<>> audio, ui_images, ui_fonts;
    std::map<std::string, EffectDefinition, std::less<>> effects;
    std::map<std::string, waterengine::vfx::FlowRibbon, std::less<>> flow_ribbons;
    std::map<std::filesystem::path,uint16_t> projectile_atlases;
    std::optional<std::array<uint32_t, 2>> seat_marker_rgb;
    std::string menu_bgm, menu_bgm_intro;
    std::array<CombatFeedback,WE_PRESENT_EVENT_GRAZE+1> combat_feedback;
    bool confirmed_contact_feedback=false; // opt-in outcome defaults + per-skill inheritance
    struct DeclarationDim { int percent=18, duration_ticks=12; bool enabled=true; };
    std::optional<DeclarationDim> declaration_dim;
    struct MeleeClashFeedback {
        std::string audio;
        int gain_percent=70;
        bool reduced_flash=false;
    };
    std::optional<MeleeClashFeedback> melee_clash_feedback;
};
struct VisualSelection {
    std::string level;
    std::array<uint32_t, 2> roster{1, 1};
    uint32_t generation = 0;
    bool active = true;
    std::optional<we_match_visual_v1> pose;
    std::optional<we_match_clock_v1> clock;
    bool paused=false;
    bool offline_duel_intro_locked=false; // host presentation, not an authoritative match step
    std::optional<we_match_presentation_v2> confirmed;
    std::optional<we_match_motion_v1> motion;
    std::optional<we_match_melee_v1> melee;
    std::optional<we_match_projectiles_v2> projectiles;
    uint32_t direct_seat{}; // 0 for ordinary authored camera/input
    std::optional<uint32_t> direct_confirmed_tick; // existing validated provider read, not predicted
    uint32_t direct_rtt_us{}; // measured local round trip only; zero if absent
    uint32_t direct_input_tick{}, direct_input_confirm_us{};
    uint64_t direct_confirm_observed_us{};
    std::optional<we_match_direct_startup_v1> direct_startup;
    uint64_t direct_startup_observed_us{};
};
} // namespace waterengine::runner
