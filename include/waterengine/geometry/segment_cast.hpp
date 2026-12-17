#pragma once

#include "waterengine/geometry/segment.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace waterengine::geometry {

// Exact entry time t = t_num / t_den in [0, 1] for a closed segment against a closed AABB.
// - When status == Overlap::Overlapping:
//   0 <= t_num <= t_den <= 2^32 - 1, and t_den >= 1.
//   If segment.start lies inside or on the boundary of box, t_num == 0 and t_den == 1.
//   If entry occurs at segment.end, t_num == 1 and t_den == 1.
// - When status != Overlap::Overlapping (Disjoint or Invalid):
//   t_num == 0 and t_den == 1.
struct SegmentHit {
    Overlap status{Overlap::Disjoint};
    std::uint64_t t_num{0};
    std::uint64_t t_den{1};
};

// Candidate result entry for multi-AABB segment cast sorting.
struct SegmentCandidate {
    std::size_t index{0};
    SegmentHit hit{};
};

// Closed segment against closed AABB: returns exact entry parameter t in [0, 1].
// Tangency counts as Overlapping; invalid AABB (min > max on any axis) takes precedence.
// Pure integer arithmetic: no floating point, no 128-bit extensions, no heap allocation.
[[nodiscard]] SegmentHit cast_segment(const Segment& segment, const Aabb& box) noexcept;

// Exact float-free total ordering of SegmentHit values:
// - Status rank: Overlapping < Disjoint < Invalid.
// - Two Overlapping hits compare via exact 64-bit cross-multiplication:
//   a.t_num * b.t_den vs b.t_num * a.t_den.
//   Because cast_segment bounds numerators and denominators to [0, 2^32 - 1],
//   every product is <= (2^32 - 1)^2 = 18446744065119617025 < UINT64_MAX.
// Returns -1 if a < b, 0 if a == b, +1 if a > b.
[[nodiscard]] int compare_hit_time(const SegmentHit& a, const SegmentHit& b) noexcept;

// Cast segment against a span of boxes and write all Overlapping hits into out_hits
// sorted by ascending hit time (ties broken deterministically by original box index).
// - Fails (returning false, setting out_count = 0, leaving out_hits untouched) if any box
//   is invalid or if out_hits.size() is smaller than the number of overlapping boxes.
// - Pure integer arithmetic, zero dynamic memory allocation.
[[nodiscard]] bool cast_segment_sorted(const Segment& segment,
                                       std::span<const Aabb> boxes,
                                       std::span<SegmentCandidate> out_hits,
                                       std::size_t& out_count) noexcept;

} // namespace waterengine::geometry
