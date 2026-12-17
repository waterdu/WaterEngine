#include "waterengine/animation/skinning.hpp"

#include <cmath>
#include <cstddef>

namespace waterengine::animation {
namespace {

bool is_finite_affine(const Affine3x4& a) noexcept {
    for (const auto& row : a.m) {
        for (float v : row) {
            if (!std::isfinite(v)) {
                return false;
            }
        }
    }
    return true;
}

Affine3x4 multiply_affine(const Affine3x4& lhs, const Affine3x4& rhs) noexcept {
    Affine3x4 out{};
    for (int r = 0; r < 3; ++r) {
        const auto& row = lhs.m[r];
        for (int c = 0; c < 4; ++c) {
            out.m[r][c] = row[0] * rhs.m[0][c] +
                          row[1] * rhs.m[1][c] +
                          row[2] * rhs.m[2][c];
        }
        out.m[r][3] += row[3];
    }
    return out;
}

void store_col_major(const Affine3x4& a, float* dst) noexcept {
    // Column 0
    dst[0] = a.m[0][0];
    dst[1] = a.m[1][0];
    dst[2] = a.m[2][0];
    dst[3] = 0.0f;
    // Column 1
    dst[4] = a.m[0][1];
    dst[5] = a.m[1][1];
    dst[6] = a.m[2][1];
    dst[7] = 0.0f;
    // Column 2
    dst[8] = a.m[0][2];
    dst[9] = a.m[1][2];
    dst[10] = a.m[2][2];
    dst[11] = 0.0f;
    // Column 3
    dst[12] = a.m[0][3];
    dst[13] = a.m[1][3];
    dst[14] = a.m[2][3];
    dst[15] = 1.0f;
}

bool validate_skin_inputs(std::span<const Affine3x4> model_poses,
                          std::span<const Affine3x4> inverse_bind,
                          std::span<const int> joint_map) noexcept {
    const std::size_t skin_count = inverse_bind.size();
    const bool use_map = !joint_map.empty();
    if (use_map) {
        if (joint_map.size() != skin_count) {
            return false;
        }
    } else {
        if (model_poses.size() != skin_count) {
            return false;
        }
    }

    for (std::size_t j = 0; j < skin_count; ++j) {
        std::size_t model_idx = j;
        if (use_map) {
            const int mapped = joint_map[j];
            if (mapped < 0 || static_cast<std::size_t>(mapped) >= model_poses.size()) {
                return false;
            }
            model_idx = static_cast<std::size_t>(mapped);
        }
        const Affine3x4& model = model_poses[model_idx];
        const Affine3x4& ibm = inverse_bind[j];
        if (!is_finite_affine(model) || !is_finite_affine(ibm)) {
            return false;
        }
        const Affine3x4 product = multiply_affine(model, ibm);
        if (!is_finite_affine(product)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool compute_skin_palette(std::span<const Affine3x4> model_poses,
                          std::span<const Affine3x4> inverse_bind,
                          std::span<Affine3x4> out_affine,
                          std::span<const int> joint_map) noexcept {
    const std::size_t skin_count = inverse_bind.size();
    if (out_affine.size() < skin_count) {
        return false;
    }
    if (!validate_skin_inputs(model_poses, inverse_bind, joint_map)) {
        return false;
    }

    const bool use_map = !joint_map.empty();
    for (std::size_t j = 0; j < skin_count; ++j) {
        const std::size_t model_idx = use_map ? static_cast<std::size_t>(joint_map[j]) : j;
        const Affine3x4 model = model_poses[model_idx];
        const Affine3x4 ibm = inverse_bind[j];
        out_affine[j] = multiply_affine(model, ibm);
    }
    return true;
}

bool write_skin_mat4_col_major(std::span<const Affine3x4> skin_palette,
                               std::span<float> out_mat4) noexcept {
    const std::size_t count = skin_palette.size();
    if (out_mat4.size() / 16 < count) {
        return false;
    }
    for (std::size_t j = 0; j < count; ++j) {
        if (!is_finite_affine(skin_palette[j])) {
            return false;
        }
    }
    for (std::size_t j = 0; j < count; ++j) {
        store_col_major(skin_palette[j], out_mat4.data() + j * 16);
    }
    return true;
}

bool write_skin_mat4_col_major(std::span<const Affine3x4> model_poses,
                               std::span<const Affine3x4> inverse_bind,
                               std::span<float> out_mat4,
                               std::span<const int> joint_map) noexcept {
    const std::size_t skin_count = inverse_bind.size();
    if (out_mat4.size() / 16 < skin_count) {
        return false;
    }
    if (!validate_skin_inputs(model_poses, inverse_bind, joint_map)) {
        return false;
    }

    const bool use_map = !joint_map.empty();
    for (std::size_t j = 0; j < skin_count; ++j) {
        const std::size_t model_idx = use_map ? static_cast<std::size_t>(joint_map[j]) : j;
        const Affine3x4 product = multiply_affine(model_poses[model_idx], inverse_bind[j]);
        store_col_major(product, out_mat4.data() + j * 16);
    }
    return true;
}

} // namespace waterengine::animation
