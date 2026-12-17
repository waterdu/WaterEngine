#include "waterengine/geometry/capsule.hpp"

namespace waterengine::geometry {
namespace {

struct Vec3I64 {
    std::int64_t x{}, y{}, z{};
};

struct U128 {
    std::uint64_t hi{0};
    std::uint64_t lo{0};
};

struct U192 {
    std::uint64_t w2{0};
    std::uint64_t w1{0};
    std::uint64_t w0{0};
};

constexpr bool coord_in_range(std::int32_t v) noexcept {
    return v >= -kCapsuleMaxCoord && v <= kCapsuleMaxCoord;
}

constexpr bool point_valid(const Point3& p) noexcept {
    return coord_in_range(p.x) && coord_in_range(p.y) && coord_in_range(p.z);
}

constexpr bool radius_valid(std::int32_t r) noexcept {
    return r >= 0 && r <= kCapsuleMaxRadius;
}

constexpr bool sphere_valid(const Sphere& s) noexcept {
    return radius_valid(s.radius) && point_valid(s.center);
}

constexpr bool capsule_valid(const Capsule& c) noexcept {
    return radius_valid(c.radius) && point_valid(c.axis.start) && point_valid(c.axis.end);
}

constexpr Vec3I64 sub_point(const Point3& a, const Point3& b) noexcept {
    return {
        std::int64_t{a.x} - b.x,
        std::int64_t{a.y} - b.y,
        std::int64_t{a.z} - b.z
    };
}

// For |a_i|, |b_i| <= 2 * kCapsuleMaxCoord = 2e8:
// |dot(a, b)| <= 3 * (2e8)^2 = 1.2e17 < 2^57 << INT64_MAX.
constexpr std::int64_t dot(const Vec3I64& a, const Vec3I64& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

constexpr std::uint64_t norm_sq(const Vec3I64& v) noexcept {
    return static_cast<std::uint64_t>(v.x * v.x + v.y * v.y + v.z * v.z);
}

// Each cross component: |a_i * b_j - a_j * b_i| <= 2 * (2e8)^2 = 8e16 < 2^57 << INT64_MAX.
constexpr Vec3I64 cross(const Vec3I64& a, const Vec3I64& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

constexpr std::uint64_t abs_u64(std::int64_t v) noexcept {
    return v < 0 ? static_cast<std::uint64_t>(-v) : static_cast<std::uint64_t>(v);
}

// Exact portable 64x64 -> 128 unsigned multiplication using 32-bit limbs.
constexpr U128 mul64(std::uint64_t a, std::uint64_t b) noexcept {
    const std::uint64_t a_lo = a & 0xFFFFFFFFull;
    const std::uint64_t a_hi = a >> 32;
    const std::uint64_t b_lo = b & 0xFFFFFFFFull;
    const std::uint64_t b_hi = b >> 32;

    const std::uint64_t p00 = a_lo * b_lo;
    const std::uint64_t p01 = a_lo * b_hi;
    const std::uint64_t p10 = a_hi * b_lo;
    const std::uint64_t p11 = a_hi * b_hi;

    const std::uint64_t mid = (p00 >> 32) + (p01 & 0xFFFFFFFFull) + (p10 & 0xFFFFFFFFull);
    const std::uint64_t lo = (p00 & 0xFFFFFFFFull) | (mid << 32);
    const std::uint64_t hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
    return {hi, lo};
}

constexpr U128 add128(U128 a, U128 b) noexcept {
    const std::uint64_t lo = a.lo + b.lo;
    const std::uint64_t carry = lo < a.lo ? 1ull : 0ull;
    return {a.hi + b.hi + carry, lo};
}

constexpr U128 sub128(U128 a, U128 b) noexcept {
    const std::uint64_t borrow = a.lo < b.lo ? 1ull : 0ull;
    return {a.hi - b.hi - borrow, a.lo - b.lo};
}

constexpr bool lt128(U128 a, U128 b) noexcept {
    return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo);
}

constexpr bool le128(U128 a, U128 b) noexcept {
    return a.hi < b.hi || (a.hi == b.hi && a.lo <= b.lo);
}

constexpr bool is_zero128(U128 a) noexcept {
    return a.hi == 0 && a.lo == 0;
}

constexpr U128 abs_diff128(U128 a, U128 b) noexcept {
    return lt128(a, b) ? sub128(b, a) : sub128(a, b);
}

// Multiply U128 (bounded by < 2^114) by uint64_t (bounded by < 2^56) -> exact U192 (< 2^170).
constexpr U192 mul_u128_u64(U128 x, std::uint64_t y) noexcept {
    const U128 p0 = mul64(x.lo, y);
    const U128 p1 = mul64(x.hi, y);
    const std::uint64_t w0 = p0.lo;
    const std::uint64_t w1 = p0.hi + p1.lo;
    const std::uint64_t c1 = w1 < p0.hi ? 1ull : 0ull;
    const std::uint64_t w2 = p1.hi + c1;
    return {w2, w1, w0};
}

// Square U128 v with v < 2^86 (v.hi < 2^22) -> exact U192 (< 2^172).
constexpr U192 square_u128(U128 v) noexcept {
    const U128 p00 = mul64(v.lo, v.lo);
    const U128 p01 = mul64(v.hi, v.lo); // < 2^86, so p01.hi < 2^22
    const U128 two_p01 = add128(p01, p01); // < 2^87, no overflow
    const std::uint64_t p11 = v.hi * v.hi; // < 2^44, fits in uint64_t

    const std::uint64_t w0 = p00.lo;
    const std::uint64_t w1 = p00.hi + two_p01.lo;
    const std::uint64_t c1 = w1 < p00.hi ? 1ull : 0ull;
    const std::uint64_t w2 = p11 + two_p01.hi + c1;
    return {w2, w1, w0};
}

constexpr bool le192(U192 a, U192 b) noexcept {
    if (a.w2 != b.w2) return a.w2 < b.w2;
    if (a.w1 != b.w1) return a.w1 < b.w1;
    return a.w0 <= b.w0;
}

// Checks whether 0 < (x1 * y1 - x2 * y2) < delta, where |x_i|, |y_i| <= 1.2e17 < 2^57
// and delta > 0 fits in U128 (< 2^114). Pure unsigned magnitude arithmetic, zero UB.
constexpr bool diff_prod_in_open_unit(std::int64_t x1, std::int64_t y1,
                                      std::int64_t x2, std::int64_t y2,
                                      U128 delta) noexcept {
    const U128 m1 = mul64(abs_u64(x1), abs_u64(y1));
    const U128 m2 = mul64(abs_u64(x2), abs_u64(y2));
    const bool neg1 = (x1 != 0 && y1 != 0) && ((x1 < 0) != (y1 < 0));
    // We are adding (-x2 * y2), so its sign is inverted from (x2 * y2).
    const bool neg2 = (x2 != 0 && y2 != 0) && ((x2 < 0) == (y2 < 0));

    U128 pos{0, 0};
    U128 neg{0, 0};
    if (neg1) neg = add128(neg, m1); else pos = add128(pos, m1);
    if (neg2) neg = add128(neg, m2); else pos = add128(pos, m2);

    if (!lt128(neg, pos)) {
        return false; // <= 0
    }
    const U128 value = sub128(pos, neg);
    return lt128(value, delta);
}

// Exact test: dist_sq(point, segment) <= radius_sum^2.
// Precondition: point, segment endpoints within [-kCapsuleMaxCoord, kCapsuleMaxCoord],
// radius_sum <= 2 * kCapsuleMaxRadius = 2e8.
bool point_segment_within(const Point3& q, const Segment& seg, std::uint64_t radius_sum) noexcept {
    const std::uint64_t r2 = radius_sum * radius_sum; // <= 4e16 < 2^56
    const Vec3I64 d = sub_point(seg.end, seg.start);
    const Vec3I64 w = sub_point(q, seg.start);
    const std::uint64_t len_sq = norm_sq(d); // <= 1.2e17 < 2^57

    if (len_sq == 0) {
        return norm_sq(w) <= r2;
    }

    const std::int64_t proj = dot(w, d); // |proj| <= 1.2e17 < 2^57
    if (proj <= 0) {
        return norm_sq(w) <= r2;
    }
    const std::uint64_t uproj = static_cast<std::uint64_t>(proj);
    if (uproj >= len_sq) {
        return norm_sq(sub_point(q, seg.end)) <= r2;
    }

    // Closest point lies strictly inside segment:
    // dist_sq = W - proj^2 / len_sq <= r2  <=>  W * len_sq <= r2 * len_sq + proj^2.
    // Max terms: W * len_sq <= 1.44e34 < 2^114, r2 * len_sq + proj^2 <= 1.92e34 < 2^114.
    const std::uint64_t w_sq = norm_sq(w);
    const U128 lhs = mul64(w_sq, len_sq);
    const U128 rhs = add128(mul64(r2, len_sq), mul64(uproj, uproj));
    return le128(lhs, rhs);
}

// Exact test: dist_sq(segment a, segment b) <= radius_sum^2.
// For a convex quadratic on [0, 1]^2, the global minimum is attained either on
// one of the 4 boundary edges (endpoint-to-segment) or at the unique strict
// interior stationary point (s*, t*) in (0, 1)^2 when delta = ||d1 x d2||^2 > 0.
bool segment_segment_within(const Segment& s1, const Segment& s2, std::uint64_t radius_sum) noexcept {
    // 1. Check all 4 boundary edges first.
    if (point_segment_within(s1.start, s2, radius_sum) ||
        point_segment_within(s1.end, s2, radius_sum) ||
        point_segment_within(s2.start, s1, radius_sum) ||
        point_segment_within(s2.end, s1, radius_sum)) {
        return true;
    }

    // 2. Check strict interior stationary point (only possible if skew/non-parallel).
    const Vec3I64 d1 = sub_point(s1.end, s1.start);
    const Vec3I64 d2 = sub_point(s2.end, s2.start);
    const Vec3I64 n = cross(d1, d2); // |n_i| <= 8e16 < 2^57

    // delta = ||d1 x d2||^2 = a*e - b^2 <= 1.44e34 < 2^114.
    const U128 delta = add128(
        add128(mul64(abs_u64(n.x), abs_u64(n.x)), mul64(abs_u64(n.y), abs_u64(n.y))),
        mul64(abs_u64(n.z), abs_u64(n.z)));
    if (is_zero128(delta)) {
        return false; // Parallel or degenerate: minimum lies on boundary (already checked).
    }

    const Vec3I64 r = sub_point(s1.start, s2.start);
    const std::int64_t a = static_cast<std::int64_t>(norm_sq(d1));
    const std::int64_t e = static_cast<std::int64_t>(norm_sq(d2));
    const std::int64_t b = dot(d1, d2);
    const std::int64_t c = dot(d1, r);
    const std::int64_t f = dot(d2, r);

    // Interior condition: 0 < (b*f - c*e) < delta AND 0 < (a*f - b*c) < delta.
    if (!diff_prod_in_open_unit(b, f, c, e, delta) ||
        !diff_prod_in_open_unit(a, f, b, c, delta)) {
        return false; // Constrained minimum lies on boundary (already checked).
    }

    // Exact skew-line distance squared: (r . n)^2 / delta <= r2  <=>  |r . n|^2 <= r2 * delta.
    // Each |r_i * n_i| <= 1.6e25 < 2^84, so |r . n| <= 4.8e25 < 2^86.
    U128 pos{0, 0};
    U128 neg{0, 0};
    auto accum = [&](std::int64_t ri, std::int64_t ni) noexcept {
        if (ri == 0 || ni == 0) return;
        const U128 term = mul64(abs_u64(ri), abs_u64(ni));
        if ((ri < 0) != (ni < 0)) neg = add128(neg, term);
        else pos = add128(pos, term);
    };
    accum(r.x, n.x);
    accum(r.y, n.y);
    accum(r.z, n.z);

    const U128 vol = abs_diff128(pos, neg); // < 2^86
    const std::uint64_t r2 = radius_sum * radius_sum; // <= 4e16 < 2^56
    const U192 lhs = square_u128(vol);        // < 2^172
    const U192 rhs = mul_u128_u64(delta, r2); // < 2^170
    return le192(lhs, rhs);
}

} // namespace

Overlap overlap(const Sphere& sphere, const Capsule& capsule) noexcept {
    if (!sphere_valid(sphere) || !capsule_valid(capsule)) {
        return Overlap::Invalid;
    }
    const std::uint64_t radius_sum =
        static_cast<std::uint64_t>(sphere.radius) + static_cast<std::uint64_t>(capsule.radius);
    return point_segment_within(sphere.center, capsule.axis, radius_sum)
        ? Overlap::Overlapping
        : Overlap::Disjoint;
}

Overlap overlap(const Segment& segment, const Sphere& sphere) noexcept {
    return overlap(sphere, Capsule{segment, 0});
}

Overlap overlap(const Capsule& a, const Capsule& b) noexcept {
    if (!capsule_valid(a) || !capsule_valid(b)) {
        return Overlap::Invalid;
    }
    const std::uint64_t radius_sum =
        static_cast<std::uint64_t>(a.radius) + static_cast<std::uint64_t>(b.radius);
    return segment_segment_within(a.axis, b.axis, radius_sum)
        ? Overlap::Overlapping
        : Overlap::Disjoint;
}

} // namespace waterengine::geometry
