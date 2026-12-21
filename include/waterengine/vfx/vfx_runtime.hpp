#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace waterengine::vfx {

// Generic lightweight VFX runtime core (WE-VFX-RUNTIME).
// Pure C++20 with zero graphics, platform, script VM, wall-clock, or global RNG
// dependencies, and zero dynamic heap allocation on all per-tick hot paths.

enum class PrimitiveKind : uint8_t {
    Billboard = 0,
    Mesh = 1,
    Trail = 2,
    Beam = 3,
};

enum class MeshShape : uint8_t {
    Quad = 0,
    Ring = 1,
    Crescent = 2,
    Octahedron = 3,
    Disc = 4,
    Prism4, Prism6, Prism8, Prism12, SlashTriple,
};

enum class BlendMode : uint8_t {
    Alpha = 0,
    Additive = 1,
};

enum class EaseKind : uint8_t {
    Linear = 0,
    EaseOut = 1,
    EaseIn = 2,
    Pulse = 3,
};

enum class FalloffMode : uint8_t {
    None = 0,     // Raw texture * color
    Radial = 1,   // Soft radial orb falloff (billboards / hit sparks)
    Ribbon = 2,   // Soft edge-faded ribbon (trails / beams)
    RingBand = 3, // Crisp inner-outer fade (rings / crescents)
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    bool operator==(const Vec3&) const = default;
};

struct Color4 {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
    bool operator==(const Color4&) const = default;
};

struct SpriteSheet {
    uint16_t cols = 1;
    uint16_t rows = 1;
    uint16_t frame_count = 1;
    bool loop = false;
    bool operator==(const SpriteSheet&) const = default;
};

struct VfxClipDef {
    uint32_t clip_id = 0;
    PrimitiveKind primitive = PrimitiveKind::Billboard;
    MeshShape shape = MeshShape::Quad;
    BlendMode blend = BlendMode::Alpha;
    FalloffMode falloff = FalloffMode::None;
    uint32_t duration_ticks = 12;
    SpriteSheet sheet{};
    Color4 color_start{1.0f, 1.0f, 1.0f, 1.0f};
    Color4 color_end{1.0f, 1.0f, 1.0f, 0.0f};
    Vec3 emissive_start{1.0f, 1.0f, 1.0f};
    Vec3 emissive_end{0.0f, 0.0f, 0.0f};
    Vec3 scale_start{1.0f, 1.0f, 1.0f};
    Vec3 scale_end{1.0f, 1.0f, 1.0f};
    float spin_rad_per_tick = 0.0f;
    float arc_sweep_rad = 0.0f;
    float screen_shake_meters = 0.0f;
    uint32_t shake_ticks = 0;
    EaseKind scale_ease = EaseKind::Linear;
    EaseKind alpha_ease = EaseKind::Linear;
    uint8_t priority = 0;
    uint16_t texture_slot = 0; // 0 = engine default white texture
};

// Unique rollback-safe identity for a tick-triggered VFX cue.
struct VfxCueKey {
    uint32_t tick = 0;
    uint32_t source_id = 0;
    uint32_t clip_id = 0;
    uint16_t sequence = 0;

    bool operator==(const VfxCueKey&) const = default;
};

struct VfxTransform {
    Vec3 position{};
    Vec3 direction{1.0f, 0.0f, 0.0f}; // Forward/beam/trail direction (unit or non-zero)
    Vec3 euler_rad{};                 // Local pitch(x), yaw(y), roll(z) offset
    Vec3 scale{1.0f, 1.0f, 1.0f};     // Multiplier applied on top of clip scale
    float length = 0.0f;              // Trail/beam length in meters (>0 overrides scale.x)
};

struct VfxCueParams {
    VfxTransform transform{};
    Color4 tint{1.0f, 1.0f, 1.0f, 1.0f};
    Vec3 emissive_scale{1.0f, 1.0f, 1.0f};
    uint32_t duration_override = 0; // 0 = use clip default
    float facing_sign = 1.0f;       // +1 or -1 for directional sweep mirroring
};

struct VfxDrawItem {
    uint32_t clip_id = 0;
    PrimitiveKind primitive = PrimitiveKind::Billboard;
    MeshShape shape = MeshShape::Quad;
    BlendMode blend = BlendMode::Alpha;
    FalloffMode falloff = FalloffMode::None;
    uint16_t texture_slot = 0;
    Vec3 position{};
    Vec3 direction{1.0f, 0.0f, 0.0f};
    Vec3 euler_rad{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    float length = 0.0f;
    Color4 color{1.0f, 1.0f, 1.0f, 1.0f};
    Vec3 emissive{0.0f, 0.0f, 0.0f};
    float uv_scale_x = 1.0f;
    float uv_scale_y = 1.0f;
    float uv_offset_x = 0.0f;
    float uv_offset_y = 0.0f;
    float normalized_age = 0.0f;
    // Optional explicit mesh orientation; zero vector keeps legacy Euler transforms.
    float rotation_xyzw[4]{};
    float soft_depth_m{}; // desktop, zero preserves normal composition
    bool main_view_only{}; // private renderer route; existing draws also occupy auxiliary views
};

struct VfxEvalStats {
    size_t draw_count = 0;
    size_t truncated_count = 0;
    float camera_shake_meters = 0.0f;
};

struct VfxRuntimeConfig {
    size_t max_active_cues = 64;
    size_t max_transients = 64;
    uint32_t dedup_window_ticks = 600;
};

struct VfxTelemetry {
    uint64_t submitted_cues = 0;
    uint64_t deduped_cues = 0;
    uint64_t evicted_cues = 0;
    uint64_t revoked_cues = 0;
    uint64_t rejected_inputs = 0;
    size_t active_cues = 0;
    size_t active_transients = 0;
    size_t confirmed_history = 0;
};

class VfxRuntime {
public:
    static constexpr size_t kMaxClips = 64;
    static constexpr size_t kMaxActiveCues = 128;
    static constexpr size_t kMaxTransients = 128;
    static constexpr size_t kMaxConfirmedDedup = 512;

    explicit VfxRuntime(VfxRuntimeConfig cfg = {}) noexcept;

    // Registers or updates a clip definition. Returns false on invalid parameters or full table.
    bool register_clip(const VfxClipDef& clip) noexcept;
    const VfxClipDef* find_clip(uint32_t clip_id) const noexcept;
    size_t clip_count() const noexcept { return clip_count_; }

    // Submits a rollback-safe tick-driven cue. Returns true if spawned, false if rejected or deduplicated.
    bool submit_cue(const VfxCueKey& key, const VfxCueParams& params = {}) noexcept;

    // Begins transient (state-driven continuous VFX) submission for the current presentation frame.
    void clear_transients() noexcept;

    // Submits a transient single-frame VFX item (e.g., active projectile, trail, charge aura, shield).
    // Automatically cleared on clear_transients() so it never leaks across rollbacks or round resets.
    bool submit_transient(uint32_t clip_id,
                          const VfxCueParams& params,
                          float normalized_age = 0.0f,
                          float age_ticks = 0.0f) noexcept;

    // Revokes all unconfirmed cue instances with key.tick >= rollback_to_tick.
    // Confirmed cues (key.tick <= confirmed_tick) are never revoked.
    size_t on_rollback(uint32_t rollback_to_tick) noexcept;

    // Marks all ticks <= confirmed_tick as authoritative; locks their keys into the bounded
    // deduplication ring and prunes entries strictly older than confirmed_tick - dedup_window_ticks.
    void on_confirmed_tick(uint32_t confirmed_tick) noexcept;

    // Evaluates all live cue instances + current transients at current_tick into caller's span.
    // Retires expired cue instances deterministically. Zero heap allocations.
    VfxEvalStats evaluate(uint32_t current_tick, std::span<VfxDrawItem> out_items) noexcept;

    // Clears all active cues, transients, confirmed history, and rollback cursors (keeps clip registry).
    void reset() noexcept;

    // Clears everything including registered clips.
    void reset_all() noexcept;

    uint32_t confirmed_tick() const noexcept { return confirmed_tick_; }
    bool has_confirmed_tick() const noexcept { return has_confirmed_tick_; }
    VfxTelemetry telemetry() const noexcept;

private:
    struct ActiveCue {
        bool occupied = false;
        VfxCueKey key{};
        VfxCueParams params{};
        uint32_t duration_ticks = 0;
        uint8_t priority = 0;
        uint32_t clip_index = 0;
    };

    struct TransientItem {
        uint32_t clip_index = 0;
        VfxCueParams params{};
        float normalized_age = 0.0f;
        float age_ticks = 0.0f;
    };

    struct ConfirmedEntry {
        bool occupied = false;
        VfxCueKey key{};
    };

    static bool is_valid_clip(const VfxClipDef& clip) noexcept;
    static bool is_valid_params(const VfxCueParams& params) noexcept;
    static float apply_ease(EaseKind ease, float t) noexcept;
    int find_clip_index(uint32_t clip_id) const noexcept;
    bool is_confirmed_dedup(const VfxCueKey& key) const noexcept;
    void record_confirmed(const VfxCueKey& key) noexcept;
    void prune_confirmed(uint32_t min_keep_tick) noexcept;
    VfxDrawItem build_draw_item(const VfxClipDef& clip,
                                const VfxCueParams& params,
                                float t,
                                float age_ticks) const noexcept;

    VfxRuntimeConfig cfg_{};
    std::array<VfxClipDef, kMaxClips> clips_{};
    size_t clip_count_ = 0;

    std::array<ActiveCue, kMaxActiveCues> cues_{};
    size_t active_cue_count_ = 0;

    std::array<TransientItem, kMaxTransients> transients_{};
    size_t transient_count_ = 0;

    std::array<ConfirmedEntry, kMaxConfirmedDedup> confirmed_{};
    size_t confirmed_cursor_ = 0;
    size_t confirmed_count_ = 0;

    bool has_confirmed_tick_ = false;
    uint32_t confirmed_tick_ = 0;

    uint64_t submitted_cues_ = 0;
    uint64_t deduped_cues_ = 0;
    uint64_t evicted_cues_ = 0;
    uint64_t revoked_cues_ = 0;
    uint64_t rejected_inputs_ = 0;
};

} // namespace waterengine::vfx
