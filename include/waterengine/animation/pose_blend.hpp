#pragma once

#include "waterengine/animation/local_sampler.hpp"

#include <span>

namespace waterengine::animation {

// Pure dual-pose local TRS blend with optional per-bone weight mask.
// - Translation and scale use linear interpolation; rotation uses shortest-arc
//   SLERP (falling back to NLERP when near-collinear) and outputs unit quaternions.
// - alpha must be finite in [0, 1]. If weights is non-empty, it must match
//   a.size() with every weight finite in [0, 1]; bone i blends with
//   t_i = alpha * weights[i]. When weights is empty, every bone uses alpha.
// - a.size() must equal b.size(), and out.size() must be at least a.size()
//   (elements beyond a.size() are untouched). Safe when out aliases a or b.
// - Rejects non-finite inputs, zero/sub-threshold rotations (norm < 1e-8), and
//   invalid sizes/weights without modifying out. Zero dynamic allocations.
[[nodiscard]] bool blend_local_poses(
    std::span<const LocalPose> a,
    std::span<const LocalPose> b,
    float alpha,
    std::span<LocalPose> out,
    std::span<const float> weights = {}) noexcept;

} // namespace waterengine::animation
