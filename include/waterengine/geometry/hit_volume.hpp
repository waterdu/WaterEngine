#pragma once

#include "waterengine/geometry/capsule.hpp"
#include "waterengine/geometry/overlap.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace waterengine::geometry {

// Fixed-point Q14 scaling for deterministic integer basis vectors and quaternions.
// 1.0 == 16384 (1 << 14). Pure integer arithmetic: no floats, no sqrt, no heap allocation.
inline constexpr std::int32_t kFixedShift = 14;
inline constexpr std::int32_t kFixedOne = 1 << kFixedShift; // 16384

// Safe closed bounds guaranteeing zero 64-bit overflow across transforms and queries.
// Exceeds typical fighting/action arena bounds (+/-60,000) by >800x.
inline constexpr std::int32_t kHitVolumeMaxCoord = 50'000'000;
inline constexpr std::int32_t kHitVolumeMaxRadius = 50'000'000;
inline constexpr std::int32_t kHitVolumeMaxScale = 16 * kFixedOne; // up to 16x per axis

// Q14 fixed-point 3D vector (used for basis axes, normals, and scale factors).
struct FixedVec3 {
    std::int32_t x{}, y{}, z{};
};

// Column-basis affine transform in deterministic integer space:
//   world(p) = translation + round_even((basis_x * p.x + basis_y * p.y + basis_z * p.z) / kFixedOne)
struct FixedTransform {
    Point3 translation{};
    FixedVec3 basis_x{kFixedOne, 0, 0};
    FixedVec3 basis_y{0, kFixedOne, 0};
    FixedVec3 basis_z{0, 0, kFixedOne};
};

// Closed oriented bounding box in integer space.
// Axes must be non-zero and orthogonal (within Q14 rounding tolerance); half_extents >= 0.
struct Obb {
    Point3 center{};
    FixedVec3 axis_x{kFixedOne, 0, 0};
    FixedVec3 axis_y{0, kFixedOne, 0};
    FixedVec3 axis_z{0, 0, kFixedOne};
    Point3 half_extents{};
};

// Closed half-space plane: dot(normal, P) <= offset.
// `normal` must be non-zero with each component in [-kHitVolumeMaxScale, kHitVolumeMaxScale].
struct HalfSpace {
    FixedVec3 normal{};
    std::int64_t offset{};
};

// Closed convex polyhedron defined as intersection of half-spaces.
// Suitable for deterministic convex hit volumes (e.g. prisms, wedges, rotated boxes).
inline constexpr std::size_t kMaxConvexPlanes = 16;
struct ConvexHull {
    std::uint8_t plane_count{}; // Valid range: [1, kMaxConvexPlanes]
    HalfSpace planes[kMaxConvexPlanes]{};
};

enum class VolumeShapeKind : std::uint8_t {
    Sphere = 0,
    Capsule = 1,
    Obb = 2,
    ConvexHull = 3
};

// Bone-attached local volume definition.
struct AttachedVolume {
    std::int32_t bone_index{-1};
    VolumeShapeKind kind{VolumeShapeKind::Sphere};
    std::uint32_t layer_mask{1u};
    std::uint32_t tag{0u};
    std::int32_t priority{0};
    bool active{true};

    Sphere sphere{};
    Capsule capsule{};
    Obb obb{};
    ConvexHull hull{};
};

// World-space baked volume ready for overlap queries.
struct WorldVolume {
    VolumeShapeKind kind{VolumeShapeKind::Sphere};
    std::uint32_t layer_mask{1u};
    std::uint32_t tag{0u};
    std::int32_t priority{0};
    std::size_t source_index{0};

    Sphere sphere{};
    Capsule capsule{};
    Obb obb{};
    ConvexHull hull{};
};

// Deterministic overlap match entry written into caller-owned buffer.
struct VolumeHit {
    std::size_t attacker_index{0};
    std::size_t defender_index{0};
    std::uint32_t attacker_tag{0};
    std::uint32_t defender_tag{0};
    std::int32_t priority{0};
};

enum class QueryStatus : std::uint8_t {
    Ok = 0,
    InvalidInput = 1,
    BufferTooSmall = 2
};

// Transform validation and deterministic integer helpers.
[[nodiscard]] bool is_valid_transform(const FixedTransform& xf) noexcept;
[[nodiscard]] bool is_orthogonal_basis(const FixedVec3& bx,
                                       const FixedVec3& by,
                                       const FixedVec3& bz) noexcept;
[[nodiscard]] bool transform_point(const FixedTransform& xf,
                                   const Point3& local,
                                   Point3& out_world) noexcept;
[[nodiscard]] bool compose_transform(const FixedTransform& parent,
                                     const FixedTransform& local,
                                     FixedTransform& out_world) noexcept;

// Construct FixedTransform from Q14 quaternion (qx, qy, qz, qw) and optional Q14 per-axis scale.
// Returns false if quaternion is zero or out of range, or scale/translation is invalid.
[[nodiscard]] bool make_transform_q14(const Point3& translation,
                                      std::int32_t qx,
                                      std::int32_t qy,
                                      std::int32_t qz,
                                      std::int32_t qw,
                                      FixedTransform& out_xf,
                                      std::int32_t scale_x = kFixedOne,
                                      std::int32_t scale_y = kFixedOne,
                                      std::int32_t scale_z = kFixedOne) noexcept;

// Pure-integer convex hull factories (no floating point or <cmath>).
// `sides` supports 4, 6, 8, or 12; produces a closed vertical elliptic prism hull.
[[nodiscard]] bool make_box_hull(const Point3& center,
                                 const Point3& half_extents,
                                 ConvexHull& out_hull) noexcept;
[[nodiscard]] bool make_prism_hull(const Point3& center,
                                   std::int32_t radius_x,
                                   std::int32_t radius_z,
                                   std::int32_t half_height_y,
                                   std::uint8_t sides,
                                   ConvexHull& out_hull) noexcept;

// Shape-level deterministic overlap queries. Closed shapes: tangency counts as Overlapping.
// Invalid inputs take precedence over separation and return Overlap::Invalid.
[[nodiscard]] Overlap overlap(const Sphere& sphere, const Obb& obb) noexcept;
[[nodiscard]] inline Overlap overlap(const Obb& obb, const Sphere& sphere) noexcept {
    return overlap(sphere, obb);
}

[[nodiscard]] Overlap overlap(const Sphere& sphere, const ConvexHull& hull) noexcept;
[[nodiscard]] inline Overlap overlap(const ConvexHull& hull, const Sphere& sphere) noexcept {
    return overlap(sphere, hull);
}

[[nodiscard]] Overlap overlap(const Capsule& capsule, const Obb& obb) noexcept;
[[nodiscard]] inline Overlap overlap(const Obb& obb, const Capsule& capsule) noexcept {
    return overlap(capsule, obb);
}

[[nodiscard]] Overlap overlap(const Capsule& capsule, const ConvexHull& hull) noexcept;
[[nodiscard]] inline Overlap overlap(const ConvexHull& hull, const Capsule& capsule) noexcept {
    return overlap(capsule, hull);
}

[[nodiscard]] Overlap overlap(const Obb& a, const Obb& b) noexcept;
[[nodiscard]] Overlap overlap(const WorldVolume& a, const WorldVolume& b) noexcept;

// Bake active bone-attached local volumes into world space using `pose`.
// Atomic failure: on InvalidInput or BufferTooSmall, `out_count` is set to 0.
// Supports Sphere (uniform/max-axis scale), Capsule (uniform/non-uniform axis transform),
// Obb (orthogonal transforms; rejects sheared/degenerate basis), and ConvexHull
// (arbitrary non-singular transforms via integer cofactor normals).
[[nodiscard]] QueryStatus bake_world_volumes(
    std::span<const FixedTransform> pose,
    std::span<const AttachedVolume> local_volumes,
    std::span<WorldVolume> out_world,
    std::size_t& out_count) noexcept;

// Query all overlapping pairs between attacker and defender world volumes whose
// `(attacker.layer_mask & defender.layer_mask & required_mask) != 0` (if required_mask == 0,
// checks `(attacker.layer_mask & defender.layer_mask) != 0`).
// Results are deterministically sorted by descending `priority`, then ascending
// `attacker_index`, then ascending `defender_index`.
// Atomic failure: on InvalidInput or BufferTooSmall, `out_count` is set to 0.
[[nodiscard]] QueryStatus query_overlaps(
    std::span<const WorldVolume> attackers,
    std::span<const WorldVolume> defenders,
    std::uint32_t required_mask,
    std::span<VolumeHit> out_hits,
    std::size_t& out_count) noexcept;

// Combined zero-allocation rig query using caller-provided scratch buffers.
[[nodiscard]] QueryStatus query_rig_overlaps(
    std::span<const FixedTransform> attacker_pose,
    std::span<const AttachedVolume> attacker_volumes,
    std::span<const FixedTransform> defender_pose,
    std::span<const AttachedVolume> defender_volumes,
    std::uint32_t required_mask,
    std::span<WorldVolume> attacker_scratch,
    std::span<WorldVolume> defender_scratch,
    std::span<VolumeHit> out_hits,
    std::size_t& out_count) noexcept;

} // namespace waterengine::geometry
