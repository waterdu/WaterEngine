#include "waterengine/animation/skeleton.hpp"

#include <cmath>
#include <limits>
#include <utility>

namespace waterengine::animation {
namespace {

// Walk parent links iteratively. Starting each walk in input order gives a
// stable tie-break without sorting or building per-joint child lists.
bool build_order(std::span<const Bone> bones, std::vector<int>& order) {
    enum class Mark : unsigned char { New, Visiting, Done };
    std::vector<Mark> marks(bones.size(), Mark::New);
    std::vector<int> path;
    order.reserve(bones.size());
    const int count = static_cast<int>(bones.size());
    for (int start = 0; start < count; ++start) {
        int i = start;
        while (i != -1) {
            if (i < 0 || i >= count || marks[i] == Mark::Visiting) return false;
            if (marks[i] == Mark::Done) break;
            marks[i] = Mark::Visiting;
            path.push_back(i);
            i = bones[i].parent;
        }
        while (!path.empty()) {
            const int index = path.back();
            path.pop_back();
            marks[index] = Mark::Done;
            order.push_back(index);
        }
    }
    return true;
}

Affine3x4 to_affine(const LocalPose& pose) noexcept {
    const auto [x,y,z,w] = pose.rotation;
    const auto [sx,sy,sz] = pose.scale;
    const auto [tx,ty,tz] = pose.translation;
    // Scale the columns of the rotation matrix, not the translation.
    const float k = 2.0f / (x*x + y*y + z*z + w*w);
    return {{{(1-k*(y*y+z*z))*sx, k*(x*y-z*w)*sy, k*(x*z+y*w)*sz, tx},
             {k*(x*y+z*w)*sx, (1-k*(x*x+z*z))*sy, k*(y*z-x*w)*sz, ty},
             {k*(x*z-y*w)*sx, k*(y*z+x*w)*sy, (1-k*(x*x+y*y))*sz, tz}}};
}

Affine3x4 compose(const Affine3x4& parent, const Affine3x4& local) noexcept {
    Affine3x4 result;
    for (int row = 0; row < 3; ++row) {
        const auto& p = parent.m[row];
        for (int col = 0; col < 4; ++col) {
            result.m[row][col] = p[0]*local.m[0][col] + p[1]*local.m[1][col] + p[2]*local.m[2][col];
        }
        result.m[row][3] += p[3];
    }
    return result;
}

} // namespace

Vec3 Affine3x4::transform_point(Vec3 point) const noexcept {
    auto component = [&](int row) {
        return m[row][0]*point.x + m[row][1]*point.y + m[row][2]*point.z + m[row][3];
    };
    return {component(0), component(1), component(2)};
}

std::optional<Skeleton> Skeleton::create(std::span<const Bone> bones, double duration_seconds,
                                         std::vector<BoneTracks> tracks) {
    if (bones.empty() || bones.size() > std::numeric_limits<int>::max() ||
        (!tracks.empty() && tracks.size() != bones.size())) return std::nullopt;
    Skeleton result;
    if (!build_order(bones, result.order_)) return std::nullopt;
    result.joints_.reserve(bones.size());
    for (std::size_t i = 0; i < bones.size(); ++i) {
        LocalClip clip;
        clip.duration_seconds = duration_seconds;
        clip.bind_pose = bones[i].bind_pose;
        if (!tracks.empty()) {
            clip.translation = std::move(tracks[i].translation);
            clip.rotation = std::move(tracks[i].rotation);
            clip.scale = std::move(tracks[i].scale);
        }
        const bool animated = !clip.translation.keys.empty() || !clip.rotation.keys.empty() ||
                              !clip.scale.keys.empty();
        // Validate even static bones through the same TRS contract as animated ones.
        auto sampler = LocalSampler::create(std::move(clip));
        if (!sampler) return std::nullopt;
        Joint joint{bones[i].parent, -1, bones[i].bind_pose};
        if (animated) {
            joint.sampler = static_cast<int>(result.samplers_.size());
            result.samplers_.push_back(std::move(*sampler));
        } else {
            joint.bind_pose = *sampler->sample(0);
        }
        result.joints_.push_back(joint);
    }
    return result;
}

bool Skeleton::sample(double seconds, std::span<LocalPose> local, std::span<Affine3x4> model,
                      Playback playback) const noexcept {
    if (local.size() < size() || model.size() < size() || !std::isfinite(seconds) ||
        (playback != Playback::Hold && playback != Playback::Loop)) return false;
    for (int i : order_) {
        const Joint& joint = joints_[i];
        if (joint.sampler < 0) {
            local[i] = joint.bind_pose;
        } else {
            const auto pose = samplers_[joint.sampler].sample(seconds, playback);
            if (!pose) return false;
            local[i] = *pose;
        }
        const auto matrix = to_affine(local[i]);
        model[i] = joint.parent < 0 ? matrix : compose(model[joint.parent], matrix);
        for (const auto& row : model[i].m)
            for (float value : row)
                if (!std::isfinite(value)) return false;
    }
    return true;
}

} // namespace waterengine::animation
