#include "waterengine/animation/spring_bone.hpp"

#include <algorithm>
#include <cmath>

namespace waterengine::animation {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kEps = 1e-6f;
constexpr float kMaxDtSeconds = 0.1f; // Clamp extreme frame stalls cleanly

inline bool is_finite(float v) noexcept {
    return std::isfinite(v);
}

inline bool is_finite_vec(Vec3 v) noexcept {
    return is_finite(v.x) && is_finite(v.y) && is_finite(v.z);
}

inline Vec3 add(Vec3 a, Vec3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 sub(Vec3 a, Vec3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vec3 mul(Vec3 a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}

inline float dot(Vec3 a, Vec3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

inline float length_sq(Vec3 v) noexcept {
    return dot(v, v);
}

inline float length(Vec3 v) noexcept {
    return std::sqrt(length_sq(v));
}

inline bool normalize_vec(Vec3 v, Vec3& out) noexcept {
    const float lsq = length_sq(v);
    if (!is_finite(lsq) || lsq <= kEps * kEps) return false;
    const float inv = 1.0f / std::sqrt(lsq);
    out = {v.x * inv, v.y * inv, v.z * inv};
    return true;
}

inline Quaternion quat_normalize(Quaternion q) noexcept {
    const float lsq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
    if (!is_finite(lsq) || lsq <= kEps * kEps) {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    const float inv = 1.0f / std::sqrt(lsq);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

inline Quaternion quat_conjugate(Quaternion q) noexcept {
    return {-q.x, -q.y, -q.z, q.w};
}

inline Quaternion quat_mul(Quaternion a, Quaternion b) noexcept {
    return {
        a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
        a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
        a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
        a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z
    };
}

inline Vec3 quat_rotate(Quaternion q, Vec3 v) noexcept {
    const Vec3 u{q.x, q.y, q.z};
    const Vec3 t = mul(cross(u, v), 2.0f);
    return add(add(v, mul(t, q.w)), cross(u, t));
}

// Shortest-arc rotation mapping unit vector `from` to unit vector `to`.
Quaternion from_to_rotation(Vec3 from, Vec3 to) noexcept {
    const float d = std::clamp(dot(from, to), -1.0f, 1.0f);
    if (d >= 1.0f - 1e-6f) {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    if (d <= -1.0f + 1e-6f) {
        // 180-degree rotation around any axis orthogonal to `from`.
        Vec3 ortho = cross({1.0f, 0.0f, 0.0f}, from);
        if (length_sq(ortho) <= 1e-6f) {
            ortho = cross({0.0f, 1.0f, 0.0f}, from);
        }
        Vec3 axis{};
        if (!normalize_vec(ortho, axis)) {
            return {0.0f, 0.0f, 0.0f, 1.0f};
        }
        return {axis.x, axis.y, axis.z, 0.0f};
    }
    const Vec3 c = cross(from, to);
    const float s = std::sqrt((1.0f + d) * 2.0f);
    const float inv_s = 1.0f / s;
    return quat_normalize({c.x * inv_s, c.y * inv_s, c.z * inv_s, s * 0.5f});
}

// Extract world translation and orthonormal rotation quaternion from Affine3x4.
bool extract_root_pose(const Affine3x4& xf, Vec3& out_pos, Quaternion& out_rot) noexcept {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!is_finite(xf.m[r][c])) return false;
        }
    }
    out_pos = {xf.m[0][3], xf.m[1][3], xf.m[2][3]};

    // Orthonormalize columns via Gram-Schmidt so uniform/non-uniform scale does not corrupt rotation.
    Vec3 c0{xf.m[0][0], xf.m[1][0], xf.m[2][0]};
    Vec3 c1{xf.m[0][1], xf.m[1][1], xf.m[2][1]};
    Vec3 c2{xf.m[0][2], xf.m[1][2], xf.m[2][2]};

    Vec3 x{}, y{}, z{};
    if (!normalize_vec(c0, x)) return false;
    c1 = sub(c1, mul(x, dot(x, c1)));
    if (!normalize_vec(c1, y)) return false;
    z = cross(x, y);
    if (dot(z, c2) < 0.0f) {
        // Reflection in root transform: keep a right-handed basis for rotation extraction.
        z = mul(z, -1.0f);
    }

    // Convert 3x3 rotation matrix [x, y, z] (columns) to quaternion.
    const float m00 = x.x, m01 = y.x, m02 = z.x;
    const float m10 = x.y, m11 = y.y, m12 = z.y;
    const float m20 = x.z, m21 = y.z, m22 = z.z;

    const float trace = m00 + m11 + m22;
    Quaternion q{};
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }
    out_rot = quat_normalize(q);
    return true;
}

bool collider_valid(const SpringCollider& col) noexcept {
    if (!is_finite_vec(col.point_a) || !is_finite(col.radius) || col.radius < 0.0f) {
        return false;
    }
    if (col.kind == SpringColliderKind::Capsule) {
        return is_finite_vec(col.point_b);
    }
    return col.kind == SpringColliderKind::Sphere;
}

Vec3 push_out_of_sphere(Vec3 pos, Vec3 center, float min_dist, Vec3 fallback_dir) noexcept {
    const Vec3 diff = sub(pos, center);
    const float dsq = length_sq(diff);
    if (dsq >= min_dist * min_dist) {
        return pos;
    }
    Vec3 normal{};
    if (!normalize_vec(diff, normal)) {
        normal = fallback_dir;
    }
    return add(center, mul(normal, min_dist));
}

Vec3 resolve_collider(Vec3 pos, float node_radius, const SpringCollider& col, Vec3 fallback_dir) noexcept {
    const float min_dist = col.radius + node_radius;
    if (min_dist <= 0.0f) return pos;

    if (col.kind == SpringColliderKind::Sphere) {
        return push_out_of_sphere(pos, col.point_a, min_dist, fallback_dir);
    }

    // Capsule: find closest point on segment [point_a, point_b].
    const Vec3 ab = sub(col.point_b, col.point_a);
    const float ab_sq = length_sq(ab);
    Vec3 closest = col.point_a;
    if (ab_sq > kEps * kEps) {
        const float t = std::clamp(dot(sub(pos, col.point_a), ab) / ab_sq, 0.0f, 1.0f);
        closest = add(col.point_a, mul(ab, t));
    }
    return push_out_of_sphere(pos, closest, min_dist, fallback_dir);
}

} // namespace

std::optional<SpringBoneChain> SpringBoneChain::create(SpringChainConfig config) {
    if (config.nodes.empty()) return std::nullopt;
    if (!is_finite_vec(config.gravity) || !is_finite(config.gravity_scale)) return std::nullopt;
    if (config.substeps < 1 || config.substeps > 8) return std::nullopt;
    if (!is_finite(config.teleport_distance) || config.teleport_distance < 0.0f) return std::nullopt;

    SpringBoneChain chain;
    chain.gravity_ = config.gravity;
    chain.gravity_scale_ = config.gravity_scale;
    chain.substeps_ = config.substeps;
    chain.teleport_distance_ = config.teleport_distance;
    chain.nodes_.reserve(config.nodes.size());

    for (const auto& n : config.nodes) {
        Vec3 dir{};
        if (!is_finite_vec(n.local_rest_direction) || !normalize_vec(n.local_rest_direction, dir)) {
            return std::nullopt;
        }
        if (!is_finite(n.bone_length) || n.bone_length <= kEps) return std::nullopt;
        if (!is_finite(n.stiffness) || n.stiffness < 0.0f || n.stiffness > 1.0f) return std::nullopt;
        if (!is_finite(n.drag) || n.drag < 0.0f || n.drag > 1.0f) return std::nullopt;
        if (!is_finite(n.radius) || n.radius < 0.0f) return std::nullopt;
        if (!is_finite(n.max_angle_rad) || n.max_angle_rad < 0.0f || n.max_angle_rad > kPi + 1e-5f) {
            return std::nullopt;
        }

        NodeData nd{};
        nd.rest_dir_local = dir;
        nd.bone_length = n.bone_length;
        nd.stiffness = n.stiffness;
        nd.drag = n.drag;
        nd.radius = n.radius;
        if (n.max_angle_rad > 0.0f) {
            const float clamped = std::min(n.max_angle_rad, kPi);
            nd.cos_max_angle = std::cos(clamped);
            nd.sin_max_angle = std::sin(clamped);
        }
        chain.nodes_.push_back(nd);
    }

    const std::size_t count = chain.nodes_.size();
    chain.curr_pos_.resize(count);
    chain.prev_pos_.resize(count);
    chain.world_rot_.resize(count, Quaternion{0.0f, 0.0f, 0.0f, 1.0f});
    chain.local_delta_rot_.resize(count, Quaternion{0.0f, 0.0f, 0.0f, 1.0f});
    return chain;
}

bool SpringBoneChain::reset(const Affine3x4& root_world_transform) noexcept {
    Vec3 root_pos{};
    Quaternion root_rot{};
    if (!extract_root_pose(root_world_transform, root_pos, root_rot)) {
        return false;
    }

    prev_root_pos_ = root_pos;
    Vec3 parent_pos = root_pos;
    Quaternion parent_rot = root_rot;

    for (std::size_t i = 0; i < nodes_.size(); ++i) {
        const auto& nd = nodes_[i];
        const Vec3 rest_dir_world = quat_rotate(parent_rot, nd.rest_dir_local);
        const Vec3 p = add(parent_pos, mul(rest_dir_world, nd.bone_length));
        curr_pos_[i] = p;
        prev_pos_[i] = p;
        world_rot_[i] = parent_rot;
        local_delta_rot_[i] = {0.0f, 0.0f, 0.0f, 1.0f};
        parent_pos = p;
    }

    initialized_ = true;
    return true;
}

bool SpringBoneChain::step(const Affine3x4& root_world_transform,
                           float dt_seconds,
                           std::span<const SpringCollider> colliders,
                           Vec3 external_accel) noexcept {
    if (!is_finite(dt_seconds) || dt_seconds < 0.0f || !is_finite_vec(external_accel)) {
        return false;
    }
    for (const auto& col : colliders) {
        if (!collider_valid(col)) return false;
    }

    Vec3 root_pos{};
    Quaternion root_rot{};
    if (!extract_root_pose(root_world_transform, root_pos, root_rot)) {
        return false;
    }

    if (!initialized_) {
        return reset(root_world_transform);
    }

    if (dt_seconds <= 0.0f) {
        return true;
    }

    const float clamped_dt = std::min(dt_seconds, kMaxDtSeconds);

    // Teleport protection: if root jumps farther than threshold in one step, carry history along.
    const Vec3 root_delta = sub(root_pos, prev_root_pos_);
    if (teleport_distance_ > 0.0f &&
        length_sq(root_delta) > teleport_distance_ * teleport_distance_) {
        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            curr_pos_[i] = add(curr_pos_[i], root_delta);
            prev_pos_[i] = add(prev_pos_[i], root_delta);
        }
    }
    prev_root_pos_ = root_pos;

    const float h = clamped_dt / static_cast<float>(substeps_);
    const float h2 = h * h;
    const float rate_exp = h * 60.0f;
    const Vec3 total_accel = add(mul(gravity_, gravity_scale_), external_accel);

    for (int substep = 0; substep < substeps_; ++substep) {
        Vec3 parent_pos = root_pos;
        Quaternion parent_rot = root_rot;

        for (std::size_t i = 0; i < nodes_.size(); ++i) {
            const auto& nd = nodes_[i];
            const Vec3 rest_dir_world = quat_rotate(parent_rot, nd.rest_dir_local);
            const Vec3 rest_target = add(parent_pos, mul(rest_dir_world, nd.bone_length));

            // Frame-rate-independent damping and stiffness factors anchored at 60Hz.
            const float keep_vel = (nd.drag >= 1.0f) ? 0.0f : std::pow(1.0f - nd.drag, rate_exp);
            const float step_stiff = (nd.stiffness >= 1.0f) ? 1.0f
                                   : (nd.stiffness <= 0.0f ? 0.0f
                                      : 1.0f - std::pow(1.0f - nd.stiffness, rate_exp));

            const Vec3 vel = mul(sub(curr_pos_[i], prev_pos_[i]), keep_vel);
            Vec3 next = add(add(curr_pos_[i], vel), mul(total_accel, h2));
            next = add(next, mul(sub(rest_target, next), step_stiff));

            // Enforce collider separation.
            for (const auto& col : colliders) {
                next = resolve_collider(next, nd.radius, col, rest_dir_world);
            }

            // Direction vector from parent to simulated tail.
            Vec3 dir{};
            if (!normalize_vec(sub(next, parent_pos), dir)) {
                dir = rest_dir_world;
            }

            // Optional cone angle limit around animated rest direction.
            if (nd.cos_max_angle >= -1.0f) {
                const float cos_ang = std::clamp(dot(rest_dir_world, dir), -1.0f, 1.0f);
                if (cos_ang < nd.cos_max_angle) {
                    // Project `dir` onto the plane orthogonal to `rest_dir_world` and clamp to cone surface.
                    Vec3 tangent = sub(dir, mul(rest_dir_world, cos_ang));
                    Vec3 tan_unit{};
                    if (!normalize_vec(tangent, tan_unit)) {
                        // Antiparallel edge case: pick an arbitrary orthogonal axis.
                        Vec3 aux = cross({1.0f, 0.0f, 0.0f}, rest_dir_world);
                        if (length_sq(aux) <= kEps * kEps) {
                            aux = cross({0.0f, 1.0f, 0.0f}, rest_dir_world);
                        }
                        if (!normalize_vec(aux, tan_unit)) {
                            tan_unit = {0.0f, 0.0f, 1.0f};
                        }
                    }
                    dir = add(mul(rest_dir_world, nd.cos_max_angle), mul(tan_unit, nd.sin_max_angle));
                    (void)normalize_vec(dir, dir);
                }
            }

            // Exact bone length constraint.
            next = add(parent_pos, mul(dir, nd.bone_length));

            // Iteratively relax collider separation + bone length projection (up to 4 iterations,
            // exits immediately when collision-free) so tight sphere/capsule contacts stay outside.
            if (!colliders.empty()) {
                for (int iter = 0; iter < 4; ++iter) {
                    bool moved = false;
                    for (const auto& col : colliders) {
                        const Vec3 pushed = resolve_collider(next, nd.radius, col, rest_dir_world);
                        if (length_sq(sub(pushed, next)) > 1e-10f) {
                            Vec3 pushed_dir{};
                            if (normalize_vec(sub(pushed, parent_pos), pushed_dir)) {
                                dir = pushed_dir;
                                next = add(parent_pos, mul(dir, nd.bone_length));
                                moved = true;
                            }
                        }
                    }
                    if (!moved) break;
                }
            }

            prev_pos_[i] = curr_pos_[i];
            curr_pos_[i] = next;

            const Quaternion delta_world = from_to_rotation(rest_dir_world, dir);
            const Quaternion node_world_rot = quat_normalize(quat_mul(delta_world, parent_rot));
            world_rot_[i] = node_world_rot;
            local_delta_rot_[i] = quat_normalize(quat_mul(quat_conjugate(parent_rot), node_world_rot));

            parent_pos = next;
            parent_rot = node_world_rot;
        }
    }

    return true;
}

} // namespace waterengine::animation
