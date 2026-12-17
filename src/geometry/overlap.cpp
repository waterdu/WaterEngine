#include "waterengine/geometry/overlap.hpp"

#include <algorithm>

namespace waterengine::geometry {
namespace {

bool valid(const Aabb& box) noexcept {
    return box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z;
}

std::uint64_t squared_delta(std::int32_t a, std::int32_t b) noexcept {
    const std::int64_t delta = std::int64_t{a} - b;
    const auto magnitude = static_cast<std::uint64_t>(delta < 0 ? -delta : delta);
    return magnitude * magnitude;
}

// Each delta is at most 2^32-1 and the combined radius at most 2^32-2.
// Each square fits in uint64_t, but their sum need not. Subtract only
// after checking the remaining squared distance, preserving equality.
Overlap within(Point3 a, Point3 b, std::uint64_t radius) noexcept {
    auto remaining = radius * radius;
    const auto x = squared_delta(a.x, b.x);
    if (x > remaining) return Overlap::Disjoint;
    remaining -= x;
    const auto y = squared_delta(a.y, b.y);
    if (y > remaining) return Overlap::Disjoint;
    remaining -= y;
    return squared_delta(a.z, b.z) <= remaining ? Overlap::Overlapping : Overlap::Disjoint;
}

} // namespace

Overlap overlap(const Sphere& a, const Sphere& b) noexcept {
    if (a.radius < 0 || b.radius < 0) return Overlap::Invalid;
    const auto radius = static_cast<std::uint64_t>(a.radius) + static_cast<std::uint64_t>(b.radius);
    return within(a.center, b.center, radius);
}

Overlap overlap(const Sphere& sphere, const Aabb& box) noexcept {
    if (sphere.radius < 0 || !valid(box)) return Overlap::Invalid;
    const Point3 nearest{
        std::clamp(sphere.center.x, box.min.x, box.max.x),
        std::clamp(sphere.center.y, box.min.y, box.max.y),
        std::clamp(sphere.center.z, box.min.z, box.max.z)};
    return within(sphere.center, nearest, static_cast<std::uint64_t>(sphere.radius));
}

Overlap overlap(const Aabb& a, const Aabb& b) noexcept {
    if (!valid(a) || !valid(b)) return Overlap::Invalid;
    const bool hit = a.min.x <= b.max.x && b.min.x <= a.max.x &&
                     a.min.y <= b.max.y && b.min.y <= a.max.y &&
                     a.min.z <= b.max.z && b.min.z <= a.max.z;
    return hit ? Overlap::Overlapping : Overlap::Disjoint;
}

} // namespace waterengine::geometry
