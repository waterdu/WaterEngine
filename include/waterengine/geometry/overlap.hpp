#pragma once

#include <cstdint>

namespace waterengine::geometry {

// One unit is one integer position step (as in move::Player). All axes and
// radii use the same unit. Coordinates span the full signed 32-bit range.
struct Point3 {
    std::int32_t x{}, y{}, z{};
};

struct Sphere {
    Point3 center{};
    std::int32_t radius{}; // [0, INT32_MAX]; zero denotes a point.
};

struct Aabb {
    Point3 min{}, max{}; // Inclusive on every axis. Flat boxes are valid.
};

// Closed shapes: tangency counts as overlap. A negative radius or any
// reversed interval takes precedence over separation on another axis.
enum class Overlap : std::uint8_t { Invalid, Disjoint, Overlapping };

[[nodiscard]] Overlap overlap(const Sphere& a, const Sphere& b) noexcept;
[[nodiscard]] Overlap overlap(const Sphere& sphere, const Aabb& box) noexcept;
[[nodiscard]] Overlap overlap(const Aabb& a, const Aabb& b) noexcept;

[[nodiscard]] inline Overlap overlap(const Aabb& box, const Sphere& sphere) noexcept {
    return overlap(sphere, box);
}

} // namespace waterengine::geometry
