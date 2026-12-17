#include "waterengine/geometry/segment_cast.hpp"

#include <algorithm>

namespace waterengine::geometry {
namespace {

bool valid(const Aabb& box) noexcept {
    return box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z;
}

int status_rank(Overlap status) noexcept {
    switch (status) {
    case Overlap::Overlapping: return 0;
    case Overlap::Disjoint:    return 1;
    case Overlap::Invalid:     return 2;
    }
    return 2;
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

SegmentHit cast_segment(const Segment& segment, const Aabb& box) noexcept {
    if (!valid(box)) {
        return {Overlap::Invalid, 0, 1};
    }

    std::uint64_t t_min_num = 0;
    std::uint64_t t_min_den = 1;
    std::uint64_t t_max_num = 1;
    std::uint64_t t_max_den = 1;

    if (!clip_axis(segment.start.x, segment.end.x, box.min.x, box.max.x,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return {Overlap::Disjoint, 0, 1};
    }
    if (!clip_axis(segment.start.y, segment.end.y, box.min.y, box.max.y,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return {Overlap::Disjoint, 0, 1};
    }
    if (!clip_axis(segment.start.z, segment.end.z, box.min.z, box.max.z,
                   t_min_num, t_min_den, t_max_num, t_max_den)) {
        return {Overlap::Disjoint, 0, 1};
    }

    if (t_min_num == 0) {
        t_min_den = 1;
    } else if (t_min_num == t_min_den) {
        t_min_num = 1;
        t_min_den = 1;
    }

    return {Overlap::Overlapping, t_min_num, t_min_den};
}

int compare_hit_time(const SegmentHit& a, const SegmentHit& b) noexcept {
    const int ra = status_rank(a.status);
    const int rb = status_rank(b.status);
    if (ra != rb) {
        return ra < rb ? -1 : 1;
    }
    if (a.status != Overlap::Overlapping) {
        return 0;
    }

    const std::uint64_t lhs = a.t_num * b.t_den;
    const std::uint64_t rhs = b.t_num * a.t_den;
    if (lhs < rhs) return -1;
    if (lhs > rhs) return 1;
    return 0;
}

bool cast_segment_sorted(const Segment& segment,
                         std::span<const Aabb> boxes,
                         std::span<SegmentCandidate> out_hits,
                         std::size_t& out_count) noexcept {
    // Pass 1: validate all boxes and verify capacity before modifying out_hits.
    std::size_t hits = 0;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const SegmentHit h = cast_segment(segment, boxes[i]);
        if (h.status == Overlap::Invalid) {
            out_count = 0;
            return false;
        }
        if (h.status == Overlap::Overlapping) {
            ++hits;
        }
    }
    if (hits > out_hits.size()) {
        out_count = 0;
        return false;
    }

    // Pass 2: collect hits and sort deterministically in-place (zero allocation).
    std::size_t written = 0;
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const SegmentHit h = cast_segment(segment, boxes[i]);
        if (h.status == Overlap::Overlapping) {
            out_hits[written++] = {i, h};
        }
    }

    std::sort(out_hits.begin(), out_hits.begin() + static_cast<std::ptrdiff_t>(written),
              [](const SegmentCandidate& lhs, const SegmentCandidate& rhs) noexcept {
                  const int cmp = compare_hit_time(lhs.hit, rhs.hit);
                  return cmp != 0 ? (cmp < 0) : (lhs.index < rhs.index);
              });

    out_count = written;
    return true;
}

} // namespace waterengine::geometry
