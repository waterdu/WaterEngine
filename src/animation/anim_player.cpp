#include "waterengine/animation/anim_player.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace waterengine::animation {
namespace {

bool is_finite_affine(const Affine3x4& a) noexcept {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!std::isfinite(a.m[r][c])) return false;
        }
    }
    return true;
}

Affine3x4 local_to_affine(const LocalPose& pose) noexcept {
    const auto [x, y, z, w] = pose.rotation;
    const auto [sx, sy, sz] = pose.scale;
    const auto [tx, ty, tz] = pose.translation;
    const float k = 2.0f / (x * x + y * y + z * z + w * w);
    return {{{(1.0f - k * (y * y + z * z)) * sx, k * (x * y - z * w) * sy, k * (x * z + y * w) * sz, tx},
             {k * (x * y + z * w) * sx, (1.0f - k * (x * x + z * z)) * sy, k * (y * z - x * w) * sz, ty},
             {k * (x * z - y * w) * sx, k * (y * z + x * w) * sy, (1.0f - k * (x * x + y * y)) * sz, tz}}};
}

Affine3x4 compose_affine(const Affine3x4& parent, const Affine3x4& local) noexcept {
    Affine3x4 result;
    for (int row = 0; row < 3; ++row) {
        const auto& p = parent.m[row];
        for (int col = 0; col < 4; ++col) {
            result.m[row][col] = p[0] * local.m[0][col] + p[1] * local.m[1][col] + p[2] * local.m[2][col];
        }
        result.m[row][3] += p[3];
    }
    return result;
}

} // namespace

std::optional<AnimPlayer> AnimPlayer::create(
    std::span<const Bone> bones, std::vector<AnimClip> clips) {
    if (bones.empty() || clips.empty()) return std::nullopt;

    auto base_skel = Skeleton::create(bones, 0.0);
    if (!base_skel) return std::nullopt;

    const std::size_t n = bones.size();
    for (const auto& c : clips) {
        if (c.skeleton.size() != n || !std::isfinite(c.duration_seconds) || c.duration_seconds < 0.0) {
            return std::nullopt;
        }
    }

    AnimPlayer player;
    player.parents_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        player.parents_[i] = bones[i].parent;
    }
    const auto ord = base_skel->traversal_order();
    player.order_.assign(ord.begin(), ord.end());
    player.clips_ = std::move(clips);
    player.scratch_local_a_.resize(n);
    player.scratch_local_b_.resize(n);
    player.scratch_model_a_.resize(n);
    player.scratch_model_b_.resize(n);
    return player;
}

std::optional<AnimPlayer> AnimPlayer::from_glb(const GlbAsset& asset) {
    if (asset.bones.empty()) return std::nullopt;

    std::vector<AnimClip> clips;
    if (asset.animations.empty()) {
        auto skel = Skeleton::create(asset.bones, 0.0);
        if (!skel) return std::nullopt;
        clips.push_back(AnimClip{"bind_pose", std::move(*skel), 0.0, Playback::Hold});
    } else {
        clips.reserve(asset.animations.size());
        for (const auto& anim : asset.animations) {
            auto skel = Skeleton::create(asset.bones, anim.duration_seconds, anim.tracks);
            if (!skel) return std::nullopt;
            clips.push_back(AnimClip{anim.name, std::move(*skel), anim.duration_seconds, Playback::Loop});
        }
    }
    return create(asset.bones, std::move(clips));
}

bool AnimPlayer::evaluate(
    const AnimQuery& query,
    std::span<LocalPose> out_local,
    std::span<Affine3x4> out_model) noexcept {
    const std::size_t n = parents_.size();
    if (n == 0 || out_local.size() < n || out_model.size() < n) return false;
    if (query.current_clip >= clips_.size()) return false;

    if (!query.blending) {
        return clips_[query.current_clip].skeleton.sample(
            query.current_seconds, out_local.first(n), out_model.first(n), query.current_playback);
    }

    if (query.previous_clip >= clips_.size()) return false;
    if (!std::isfinite(query.blend_alpha) || query.blend_alpha < 0.0f || query.blend_alpha > 1.0f) {
        return false;
    }
    if (!query.bone_weights.empty() && query.bone_weights.size() != n) {
        return false;
    }

    if (!clips_[query.previous_clip].skeleton.sample(
            query.previous_seconds, scratch_local_a_, scratch_model_a_, query.previous_playback)) {
        return false;
    }
    if (!clips_[query.current_clip].skeleton.sample(
            query.current_seconds, scratch_local_b_, scratch_model_b_, query.current_playback)) {
        return false;
    }

    if (!blend_local_poses(
            scratch_local_a_, scratch_local_b_, query.blend_alpha,
            scratch_local_a_, query.bone_weights)) {
        return false;
    }

    for (const int idx : order_) {
        const auto u = static_cast<std::size_t>(idx);
        const Affine3x4 local = local_to_affine(scratch_local_a_[u]);
        const int parent = parents_[u];
        const Affine3x4 model = (parent >= 0)
            ? compose_affine(scratch_model_a_[static_cast<std::size_t>(parent)], local)
            : local;
        if (!is_finite_affine(model)) return false;
        scratch_model_a_[u] = model;
    }

    for (std::size_t i = 0; i < n; ++i) {
        out_local[i] = scratch_local_a_[i];
        out_model[i] = scratch_model_a_[i];
    }
    return true;
}

bool AnimPlayer::evaluate_skin_mat4(
    const AnimQuery& query,
    std::span<const Affine3x4> inverse_bind,
    std::span<float> out_mat4,
    std::span<const int> joint_map) noexcept {
    if (!evaluate(query, scratch_local_b_, scratch_model_b_)) return false;
    return write_skin_mat4_col_major(scratch_model_b_, inverse_bind, out_mat4, joint_map);
}

} // namespace waterengine::animation
