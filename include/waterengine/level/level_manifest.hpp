#pragma once

#include "waterengine/geometry/capsule.hpp"
#include "waterengine/geometry/overlap.hpp"
#include "waterengine/geometry/segment_cast.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine::level {

// Deterministic integer level manifest and static collider query runtime.
// Pure C++20, zero graphics/OS dependency; safe for headless simulation and desktop/mobile loading.

inline constexpr std::int32_t kLevelMaxCoord = 24'576'000;
inline constexpr std::int32_t kLevelSchemaVersion = 1;
inline constexpr std::size_t kLevelMaxObjects = 512;
inline constexpr std::int32_t kLevelMaxObjectRadius = 1'000'000;

struct SpawnPoint {
    std::string id;
    geometry::Point3 position{};
    std::int8_t facing{1}; // Must be +1 or -1
};

struct StaticCollider {
    std::string id;
    geometry::Aabb box{};
    std::uint32_t layer_mask{1u};
};

// Optional dynamic scene objects authored inside the level manifest. Collider
// geometry is in object-local integer units and is translated by `position`
// when queried; rotation is presentation metadata and does not rotate proxies.
enum class ObjectColliderShape : std::uint8_t { None, Box, Sphere, Capsule };

struct ObjectCollider {
    ObjectColliderShape shape{ObjectColliderShape::None};
    geometry::Aabb box{};          // local box proxy (Box)
    geometry::Point3 center{};     // local sphere center (Sphere)
    geometry::Segment axis{};      // local capsule axis (Capsule)
    std::int32_t radius{};         // Sphere/Capsule radius
    std::uint32_t layer_mask{1u};
};

struct LevelObject {
    std::string id;
    std::string model_path;
    geometry::Point3 position{};
    std::int32_t yaw_deg{0};
    std::int32_t pitch_deg{0};
    std::int32_t roll_deg{0};
    std::int32_t scale_percent{100};
    bool visible{true};
    std::string clip;
    bool loop{false};
    bool collider_enabled{true};
    ObjectCollider collider;
};

struct LevelManifest {
    std::int32_t schema_version{kLevelSchemaVersion};
    std::string id;
    std::string asset_path; // Relative asset path only; absolute paths and '..' are rejected
    geometry::Aabb bounds{};
    std::vector<SpawnPoint> spawns;
    std::vector<StaticCollider> colliders;
    std::vector<LevelObject> objects;
};

struct ManifestError {
    std::string field;
    std::string reason;
};

// Atomic strict JSON parser: on error, returns false and leaves `out` untouched.
[[nodiscard]] bool parse_level_manifest(std::string_view json_text,
                                        LevelManifest& out,
                                        ManifestError& err);

[[nodiscard]] bool load_level_manifest_file(const std::string& path,
                                            LevelManifest& out,
                                            ManifestError& err);

// Clamps a world point into the closed arena bounds.
[[nodiscard]] geometry::Point3 clamp_to_bounds(const LevelManifest& level,
                                               const geometry::Point3& p) noexcept;

// Zero-allocation sphere overlap query against static colliders matching `layer_mask`
// (if layer_mask == 0, matches any non-zero collider mask).
// Returns false (setting out_count = 0) if sphere is invalid or output buffer is too small.
[[nodiscard]] bool query_sphere_colliders(const LevelManifest& level,
                                          const geometry::Sphere& sphere,
                                          std::uint32_t layer_mask,
                                          std::span<std::size_t> out_indices,
                                          std::size_t& out_count) noexcept;

// Zero-allocation segment cast against static colliders matching `layer_mask`.
// Returns true if any collider was hit, writing earliest hit and deterministic lowest index.
[[nodiscard]] bool cast_segment_colliders(const LevelManifest& level,
                                          const geometry::Segment& segment,
                                          std::uint32_t layer_mask,
                                          std::size_t& out_collider_index,
                                          geometry::SegmentHit& out_hit) noexcept;

// Enclosing world-space AABB of an object's active collider proxy (box exact;
// sphere/capsule enclosing bounds). Returns false for shape None.
[[nodiscard]] bool object_world_box(const LevelObject& object,
                                    geometry::Aabb& out) noexcept;

// Sphere overlap against enabled object colliders matching `layer_mask`.
// Box/sphere/capsule shapes are tested exactly with integer geometry.
[[nodiscard]] bool query_sphere_objects(const LevelManifest& level,
                                        const geometry::Sphere& sphere,
                                        std::uint32_t layer_mask,
                                        std::span<std::size_t> out_indices,
                                        std::size_t& out_count) noexcept;

// Segment cast against enabled object colliders matching `layer_mask`.
// Box proxies use exact segment-AABB casts; sphere/capsule proxies use their
// enclosing world AABB (documented broadphase approximation).
[[nodiscard]] bool cast_segment_objects(const LevelManifest& level,
                                        const geometry::Segment& segment,
                                        std::uint32_t layer_mask,
                                        std::size_t& out_object_index,
                                        geometry::SegmentHit& out_hit) noexcept;

} // namespace waterengine::level
