#pragma once

#include "waterengine/geometry/overlap.hpp"

namespace waterengine::geometry {

// Closed line segment P(t) = start + t * (end - start), t in [0, 1].
// Coordinates span the full signed 32-bit range; start == end is a valid point.
struct Segment {
    Point3 start{};
    Point3 end{};
};

// Closed segment against closed AABB: tangency counts as Overlapping.
// An invalid AABB (min > max on any axis) takes precedence over separation.
[[nodiscard]] Overlap overlap(const Segment& segment, const Aabb& box) noexcept;

[[nodiscard]] inline Overlap overlap(const Aabb& box, const Segment& segment) noexcept {
    return overlap(segment, box);
}

} // namespace waterengine::geometry
