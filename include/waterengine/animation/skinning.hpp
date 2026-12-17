#pragma once

#include "waterengine/animation/skeleton.hpp"

#include <cstddef>
#include <span>

namespace waterengine::animation {

// Compute affine skinning matrix palette: skin[j] = model_poses[joint] * inverse_bind[j].
// - Preserves non-uniform scale and shear (no TRS decomposition).
// - When joint_map is empty, uses 1:1 mapping (joint = j) and requires
//   model_poses.size() == inverse_bind.size().
// - When joint_map is non-empty, requires joint_map.size() == inverse_bind.size()
//   and every joint_map[j] in [0, model_poses.size()).
// - out_affine.size() must be at least inverse_bind.size() (tail elements untouched).
// - Rejects out-of-range joint indices, size mismatches, non-finite inputs, and
//   finite-overflow products without modifying out_affine. Zero dynamic allocations.
[[nodiscard]] bool compute_skin_palette(
    std::span<const Affine3x4> model_poses,
    std::span<const Affine3x4> inverse_bind,
    std::span<Affine3x4> out_affine,
    std::span<const int> joint_map = {}) noexcept;

// Convert an affine skinning palette to tightly packed column-major 4x4 matrices
// (16 floats per matrix, implicit last row [0, 0, 0, 1]).
// - out_mat4.size() must be at least skin_palette.size() * 16 (tail elements untouched).
// - Rejects insufficient buffer size or non-finite entries without modifying out_mat4.
// - Zero dynamic allocations.
[[nodiscard]] bool write_skin_mat4_col_major(
    std::span<const Affine3x4> skin_palette,
    std::span<float> out_mat4) noexcept;

// Compute skinning matrices directly into tightly packed column-major 4x4 float storage
// (16 floats per joint, implicit last row [0, 0, 0, 1]) without an intermediate buffer.
// - Same mapping, validation, non-dirty-on-failure, and zero-allocation guarantees as
//   compute_skin_palette.
[[nodiscard]] bool write_skin_mat4_col_major(
    std::span<const Affine3x4> model_poses,
    std::span<const Affine3x4> inverse_bind,
    std::span<float> out_mat4,
    std::span<const int> joint_map = {}) noexcept;

} // namespace waterengine::animation
