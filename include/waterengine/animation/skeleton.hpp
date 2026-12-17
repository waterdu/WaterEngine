#pragma once

#include "waterengine/animation/local_sampler.hpp"

#include <cstddef>
#include <span>

namespace waterengine::animation {

struct Bone {
    int parent = -1; // Original input index, -1 for any root.
    LocalPose bind_pose{};
};

struct BoneTracks {
    Track<Vec3> translation;
    Track<Quaternion> rotation;
    Track<Vec3> scale;
};

// Row-major affine matrix for column vectors. Implicit last row [0 0 0 1].
// Local = T * R * S, model = parent_model * local. Do not decompose shear.
struct Affine3x4 {
    float m[3][4]{{1,0,0,0}, {0,1,0,0}, {0,0,1,0}};

    [[nodiscard]] Vec3 transform_point(Vec3 point) const noexcept;
};

class Skeleton {
public:
    // A non-empty forest and one shared timeline. Omit tracks for a static
    // skeleton, otherwise supply one slot per bone, including empty slots.
    [[nodiscard]] static std::optional<Skeleton> create(
        std::span<const Bone> bones, double duration_seconds = 0,
        std::vector<BoneTracks> tracks = {});

    [[nodiscard]] std::size_t size() const noexcept { return order_.size(); }
    [[nodiscard]] std::span<const int> traversal_order() const noexcept { return order_; }

    // Both spans must have at least size() entries in original input order.
    // On failure discard both outputs (matrix overflow may leave a partial pose).
    [[nodiscard]] bool sample(double seconds, std::span<LocalPose> local,
                              std::span<Affine3x4> model,
                              Playback playback = Playback::Hold) const noexcept;

private:
    Skeleton() = default;
    struct Joint {
        int parent;
        int sampler; // -1 for a static bone
        LocalPose bind_pose;
    };
    std::vector<Joint> joints_;
    std::vector<int> order_;
    std::vector<LocalSampler> samplers_;
};

} // namespace waterengine::animation
