#pragma once

#include "waterengine/animation/glb_clip.hpp"
#include "waterengine/animation/pose_blend.hpp"
#include "waterengine/animation/skeleton.hpp"
#include "waterengine/animation/skinning.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace waterengine::animation {

struct AnimClip {
    std::string name;
    Skeleton skeleton;
    double duration_seconds{0.0};
    Playback default_playback{Playback::Loop};
    std::vector<MorphTrack> morph_tracks{};
};

// Stateless, rollback-safe animation evaluation query.
// When blending is true and blend_alpha is in [0, 1), smoothly cross-fades from
// previous_clip (alpha=0) to current_clip (alpha=1) with optional per-bone weights.
struct AnimQuery {
    std::size_t current_clip{0};
    double current_seconds{0.0};
    Playback current_playback{Playback::Loop};

    bool blending{false};
    std::size_t previous_clip{0};
    double previous_seconds{0.0};
    Playback previous_playback{Playback::Hold};
    float blend_alpha{1.0f};
    std::span<const float> bone_weights{};
};

[[nodiscard]] constexpr double ticks_to_seconds(std::uint32_t tick, std::uint32_t tick_rate_hz = 60u) noexcept {
    return tick_rate_hz == 0u ? 0.0 : static_cast<double>(tick) / static_cast<double>(tick_rate_hz);
}

// Deterministic, zero-allocation hot-path animation player supporting multi-clip
// sampling, rollback time jumps, cross-fade blending, and direct skin matrix export.
class AnimPlayer {
public:
    [[nodiscard]] static std::optional<AnimPlayer> create(
        std::span<const Bone> bones, std::vector<AnimClip> clips);

    [[nodiscard]] static std::optional<AnimPlayer> from_glb(const GlbAsset& asset);

    [[nodiscard]] std::size_t bone_count() const noexcept { return parents_.size(); }
    [[nodiscard]] std::size_t clip_count() const noexcept { return clips_.size(); }
    [[nodiscard]] const AnimClip* clip(std::size_t index) const noexcept {
        return index < clips_.size() ? &clips_[index] : nullptr;
    }

    // Evaluates local TRS poses and model-space affine transforms into caller spans.
    // Both spans must have at least bone_count() entries. Zero dynamic allocations.
    [[nodiscard]] bool evaluate(
        const AnimQuery& query,
        std::span<LocalPose> out_local,
        std::span<Affine3x4> out_model) noexcept;

    // Use the same query as evaluate. Unkeyed clips use caller-supplied node/mesh defaults.
    [[nodiscard]] bool evaluate_morph(const AnimQuery& query, std::size_t node,
        std::span<const float> defaults, std::span<float> output) noexcept;

    // Evaluates directly into tightly packed column-major 4x4 skinning matrices
    // (16 floats per joint). Zero dynamic allocations.
    [[nodiscard]] bool evaluate_skin_mat4(
        const AnimQuery& query,
        std::span<const Affine3x4> inverse_bind,
        std::span<float> out_mat4,
        std::span<const int> joint_map = {}) noexcept;

private:
    AnimPlayer() = default;

    std::vector<int> parents_;
    std::vector<int> order_;
    std::vector<AnimClip> clips_;
    std::vector<float> scratch_morph_;

    // Pre-allocated scratch buffers for zero-allocation hot-path evaluation.
    std::vector<LocalPose> scratch_local_a_;
    std::vector<LocalPose> scratch_local_b_;
    std::vector<Affine3x4> scratch_model_a_;
    std::vector<Affine3x4> scratch_model_b_;
};

} // namespace waterengine::animation
