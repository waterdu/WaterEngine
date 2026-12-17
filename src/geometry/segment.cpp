#include "waterengine/geometry/segment.hpp"

namespace waterengine::geometry {
namespace {

bool valid(const Aabb& box) noexcept {
    return box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z;
}

// Clips the running parameter interval [t_min, t_max] <= [0, 1] against a single
// closed slab [box_min, box_max]. All numerators and denominators stay in
// [0, 2^32 - 1], so cross-multiplications are bounded by (2^32 - 1)^2 < 2^64.
bool clip_axis(std::int32_t start,
               std::int32_t end,
               std::int32_t box_min,
               std::int32_t box_max,
               std::uint64_t& t_min_num,
               std::uint64_t& t_min_den,
               std::uint64_t& t_max_num,
               std::uint64_t& t_max_den) noexcept {
    const std::int64_t delta = std::int64_t{end} - start;
    if (delta == 0) {
        return start >= box_min && start <= box_max;
    }

    const std::int64_t lo = std::int64_t{box_min} - start;
    const std::int64_t hi = std::int64_t{box_max} - start;

    std::uint64_t den{};
    std::int64_t enter{};
    std::int64_t exit{};
    if (delta > 0) {
        den = static_cast<std::uint64_t>(delta);
        enter = lo;
        exit = hi;
    } else {
        den = static_cast<std::uint64_t>(-delta);
        enter = -hi;
        exit = -lo;
    }

    if (exit < 0 || enter > static_cast<std::int64_t>(den)) {
        return false;
    }

    const std::uint64_t a = enter > 0 ? static_cast<std::uint64_t>(enter) : 0;
    const std::uint64_t b =
        exit < static_cast<std::int64_t>(den) ? static_cast<std::uint64_t>(exit) : den;

    if (a * t_min_den > t_min_num * den) {
        t_min_num = a;
        t_min_den = den;
    }
    if (b * t_max_den < t_max_num * den) {
        t_max_num = b;
        t_max_den = den;
    }

    return t_min_num * t_max_den <= t_max_num * t_min_den;
}

} // namespace

Overlap overlap(const Segment& segment, const Aabb& box) noexcept {
    if (!valid(box)) {
        return Overlap::Invalid;
    }

    std::uint64_t t_min_num = 0;
    std::uint64_t t_min_den = 1;
    std::uint64_t t_max_num = 1;
    std::uint64_t t_max_den = 1;

    if (!clip_axis(segment.start.x, segment.end.x, box.min.x, box.max.x,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return Overlap::Disjoint;
    }
    if (!clip_axis(segment.start.y, segment.end.y, box.min.y, box.max.y,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return Overlap::Disjoint;
    }
    if (!clip_axis(segment.start.z, segment.end.z, box.min.z, box.max.z,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return Overlap::Disjoint;
    }

    return Overlap::Overlapping;
}

} // namespace waterengine::geometry
