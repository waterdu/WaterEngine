#include "waterengine/animation/pose_blend.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace waterengine::animation {
namespace {

struct QuatD {
    double x{}, y{}, z{}, w{1.0};
};

bool finite(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool valid_weight(float w) noexcept {
    return std::isfinite(w) && w >= 0.0f && w <= 1.0f;
}

bool valid_quaternion(Quaternion q) noexcept {
    if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
        !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return false;
    }
    const double squared = double(q.x) * q.x + double(q.y) * q.y +
                           double(q.z) * q.z + double(q.w) * q.w;
    return std::isfinite(squared) && squared >= 1e-16;
}

bool valid_pose(const LocalPose& pose) noexcept {
    return finite(pose.translation) && finite(pose.scale) &&
           valid_quaternion(pose.rotation);
}

QuatD normalize_double(Quaternion q) noexcept {
    const double x = double(q.x);
    const double y = double(q.y);
    const double z = double(q.z);
    const double w = double(q.w);
    const double inv = 1.0 / std::sqrt(x * x + y * y + z * z + w * w);
    return {x * inv, y * inv, z * inv, w * inv};
}

Vec3 lerp_vec3(Vec3 a, Vec3 b, double t) noexcept {
    return {float(std::lerp(double(a.x), double(b.x), t)),
            float(std::lerp(double(a.y), double(b.y), t)),
            float(std::lerp(double(a.z), double(b.z), t))};
}

Quaternion slerp_shortest(Quaternion qa_in, Quaternion qb_in, double t) noexcept {
    const QuatD qa = normalize_double(qa_in);
    QuatD qb = normalize_double(qb_in);

    double cosine = qa.x * qb.x + qa.y * qb.y + qa.z * qb.z + qa.w * qb.w;
    if (cosine < 0.0) {
        qb = {-qb.x, -qb.y, -qb.z, -qb.w};
        cosine = -cosine;
    }
    cosine = std::min(cosine, 1.0);

    double left = 1.0 - t;
    double right = t;
    if (cosine < 0.9995) {
        const double angle = std::acos(cosine);
        const double inv_sine = 1.0 / std::sin(angle);
        left = std::sin(left * angle) * inv_sine;
        right = std::sin(right * angle) * inv_sine;
    }

    const double rx = left * qa.x + right * qb.x;
    const double ry = left * qa.y + right * qb.y;
    const double rz = left * qa.z + right * qb.z;
    const double rw = left * qa.w + right * qb.w;
    const double inv = 1.0 / std::sqrt(rx * rx + ry * ry + rz * rz + rw * rw);
    return {float(rx * inv), float(ry * inv), float(rz * inv), float(rw * inv)};
}

} // namespace

bool blend_local_poses(std::span<const LocalPose> a,
                       std::span<const LocalPose> b,
                       float alpha,
                       std::span<LocalPose> out,
                       std::span<const float> weights) noexcept {
    const std::size_t count = a.size();
    if (b.size() != count || out.size() < count || !valid_weight(alpha)) {
        return false;
    }
    const bool has_weights = !weights.empty();
    if (has_weights && weights.size() != count) {
        return false;
    }

    // Pass 1: validate all inputs before writing so failure never dirties out.
    for (std::size_t i = 0; i < count; ++i) {
        if (!valid_pose(a[i]) || !valid_pose(b[i])) {
            return false;
        }
        if (has_weights && !valid_weight(weights[i])) {
            return false;
        }
    }

    // Pass 2: blend per bone. Copy inputs to locals so aliasing out with a/b is safe.
    const double global_alpha = double(alpha);
    for (std::size_t i = 0; i < count; ++i) {
        const LocalPose pose_a = a[i];
        const LocalPose pose_b = b[i];
        const double t = has_weights ? (global_alpha * double(weights[i])) : global_alpha;
        out[i] = {
            lerp_vec3(pose_a.translation, pose_b.translation, t),
            slerp_shortest(pose_a.rotation, pose_b.rotation, t),
            lerp_vec3(pose_a.scale, pose_b.scale, t)
        };
    }
    return true;
}

} // namespace waterengine::animation
