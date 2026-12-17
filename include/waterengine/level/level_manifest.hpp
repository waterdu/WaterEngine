#pragma once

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

struct LevelManifest {
    std::int32_t schema_version{kLevelSchemaVersion};
    std::string id;
    std::string asset_path; // Relative asset path only; absolute paths and '..' are rejected
    geometry::Aabb bounds{};
    std::vector<SpawnPoint> spawns;
    std::vector<StaticCollider> colliders;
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

} // namespace waterengine::level
