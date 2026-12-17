#pragma once

#include "waterengine/geometry/segment.hpp"

#include <cstdint>

namespace waterengine::geometry {

// Safe closed bounds for deterministic integer capsule/segment-sphere queries
// (pure 64-bit standard C++20 arithmetic, no floats, no sqrt, no 128-bit extensions).
// Exceeds the default arena (+/-60,000) by >1,600x and move::Config max radius
// (6,000,000) by >16x. Inputs outside these bounds return Overlap::Invalid.
inline constexpr std::int32_t kCapsuleMaxCoord = 100'000'000;
inline constexpr std::int32_t kCapsuleMaxRadius = 100'000'000;

// Closed capsule swept by a sphere of `radius` along `axis` (t in [0, 1]).
// axis.start == axis.end is a valid degenerate capsule (equivalent to a Sphere).
struct Capsule {
    Segment axis{};
    std::int32_t radius{}; // [0, kCapsuleMaxRadius]
};

// Closed sphere vs closed capsule: tangency counts as Overlapping.
// Invalid inputs (negative radius, radius > kCapsuleMaxRadius, or any coordinate
// outside [-kCapsuleMaxCoord, kCapsuleMaxCoord]) take precedence over separation.
[[nodiscard]] Overlap overlap(const Sphere& sphere, const Capsule& capsule) noexcept;

[[nodiscard]] inline Overlap overlap(const Capsule& capsule, const Sphere& sphere) noexcept {
    return overlap(sphere, capsule);
}

[[nodiscard]] inline Overlap overlap(const Point3& point, const Capsule& capsule) noexcept {
    return overlap(Sphere{point, 0}, capsule);
}

[[nodiscard]] inline Overlap overlap(const Capsule& capsule, const Point3& point) noexcept {
    return overlap(Sphere{point, 0}, capsule);
}

// Closed segment vs closed sphere (equivalent to Capsule{segment, 0} vs sphere).
// Uses the same safe coordinate/radius bounds as Capsule queries.
[[nodiscard]] Overlap overlap(const Segment& segment, const Sphere& sphere) noexcept;

[[nodiscard]] inline Overlap overlap(const Sphere& sphere, const Segment& segment) noexcept {
    return overlap(segment, sphere);
}

// Closed capsule vs closed capsule: tangency counts as Overlapping.
// Invalid inputs (negative/out-of-range radius or out-of-range endpoint coordinates)
// take precedence over separation.
[[nodiscard]] Overlap overlap(const Capsule& a, const Capsule& b) noexcept;

} // namespace waterengine::geometry
