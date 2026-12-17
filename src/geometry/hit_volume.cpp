#include "waterengine/geometry/hit_volume.hpp"

#include <algorithm>
#include <array>
#include <limits>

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

constexpr std::uint64_t abs_u64(std::int64_t v) noexcept {
    if (v >= 0) return static_cast<std::uint64_t>(v);
    return static_cast<std::uint64_t>(-(v + 1)) + 1ull;
}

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

constexpr bool le128(U128 a, U128 b) noexcept {
    return a.hi < b.hi || (a.hi == b.hi && a.lo <= b.lo);
}

constexpr bool gt128(U128 a, U128 b) noexcept {
    return a.hi > b.hi || (a.hi == b.hi && a.lo > b.lo);
}

constexpr U192 mul_u128_u64(U128 x, std::uint64_t y) noexcept {
    const U128 p0 = mul64(x.lo, y);
    const U128 p1 = mul64(x.hi, y);
    const std::uint64_t w0 = p0.lo;
    const std::uint64_t w1 = p0.hi + p1.lo;
    const std::uint64_t c1 = w1 < p0.hi ? 1ull : 0ull;
    const std::uint64_t w2 = p1.hi + c1;
    return {w2, w1, w0};
}

constexpr U192 add192(U192 a, U192 b) noexcept {
    const std::uint64_t w0 = a.w0 + b.w0;
    const std::uint64_t c0 = w0 < a.w0 ? 1ull : 0ull;
    const std::uint64_t w1_t = a.w1 + b.w1;
    const std::uint64_t c1a = w1_t < a.w1 ? 1ull : 0ull;
    const std::uint64_t w1 = w1_t + c0;
    const std::uint64_t c1b = w1 < w1_t ? 1ull : 0ull;
    const std::uint64_t w2 = a.w2 + b.w2 + c1a + c1b;
    return {w2, w1, w0};
}

constexpr bool le192(U192 a, U192 b) noexcept {
    if (a.w2 != b.w2) return a.w2 < b.w2;
    if (a.w1 != b.w1) return a.w1 < b.w1;
    return a.w0 <= b.w0;
}

// Deterministic round-half-to-even integer division for positive denominator.
constexpr std::int64_t round_div_even(std::int64_t num, std::int64_t den) noexcept {
    const std::uint64_t a = abs_u64(num);
    const std::uint64_t d = static_cast<std::uint64_t>(den);
    std::uint64_t q = a / d;
    const std::uint64_t r = a % d;
    if (r > d - r || (r == d - r && (q & 1ull) != 0ull)) {
        ++q;
    }
    if (num < 0) {
        return -static_cast<std::int64_t>(q);
    }
    return static_cast<std::int64_t>(q);
}

constexpr std::uint64_t isqrt64(std::uint64_t n) noexcept {
    std::uint64_t root = 0;
    for (std::uint64_t bit = 1ull << 62; bit != 0; bit >>= 2) {
        if (n >= root + bit) {
            n -= root + bit;
            root = (root >> 1) + bit;
        } else {
            root >>= 1;
        }
    }
    return root;
}

constexpr std::uint64_t isqrt_round64(std::uint64_t n) noexcept {
    const std::uint64_t r = isqrt64(n);
    const std::uint64_t rem = n - r * r;
    // Compare rem with r + 0.5 => rem > r.
    return rem > r ? (r + 1ull) : r;
}

constexpr bool coord_in_range(std::int64_t v) noexcept {
    return v >= -kHitVolumeMaxCoord && v <= kHitVolumeMaxCoord;
}

constexpr bool point_valid(const Point3& p) noexcept {
    return coord_in_range(p.x) && coord_in_range(p.y) && coord_in_range(p.z);
}

constexpr bool radius_valid(std::int32_t r) noexcept {
    return r >= 0 && r <= kHitVolumeMaxRadius;
}

constexpr bool scale_comp_valid(std::int32_t v) noexcept {
    return v >= -kHitVolumeMaxScale && v <= kHitVolumeMaxScale;
}

constexpr bool fixed_vec_valid(const FixedVec3& v) noexcept {
    return scale_comp_valid(v.x) && scale_comp_valid(v.y) && scale_comp_valid(v.z);
}

constexpr bool fixed_vec_nonzero(const FixedVec3& v) noexcept {
    return fixed_vec_valid(v) && (v.x != 0 || v.y != 0 || v.z != 0);
}

constexpr Vec3I64 to_i64(const FixedVec3& v) noexcept {
    return {v.x, v.y, v.z};
}

constexpr Vec3I64 to_i64(const Point3& p) noexcept {
    return {p.x, p.y, p.z};
}

constexpr Vec3I64 sub_v(const Vec3I64& a, const Vec3I64& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

constexpr std::int64_t dot_v(const Vec3I64& a, const Vec3I64& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

constexpr std::uint64_t norm_sq_v(const Vec3I64& v) noexcept {
    return static_cast<std::uint64_t>(v.x * v.x) +
           static_cast<std::uint64_t>(v.y * v.y) +
           static_cast<std::uint64_t>(v.z * v.z);
}

constexpr Vec3I64 cross_v(const Vec3I64& a, const Vec3I64& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

bool normalize_to_q14(const Vec3I64& v, FixedVec3& out) noexcept {
    // Downshift if components exceed 30 bits to keep norm_sq inside uint64_t.
    Vec3I64 s = v;
    while (abs_u64(s.x) > 0x1FFFFFFFull ||
           abs_u64(s.y) > 0x1FFFFFFFull ||
           abs_u64(s.z) > 0x1FFFFFFFull) {
        s.x /= 2;
        s.y /= 2;
        s.z /= 2;
    }
    const std::uint64_t lsq = norm_sq_v(s);
    if (lsq == 0) return false;
    const std::uint64_t len = isqrt_round64(lsq);
    if (len == 0) return false;
    const std::int64_t nx = round_div_even(s.x * kFixedOne, static_cast<std::int64_t>(len));
    const std::int64_t ny = round_div_even(s.y * kFixedOne, static_cast<std::int64_t>(len));
    const std::int64_t nz = round_div_even(s.z * kFixedOne, static_cast<std::int64_t>(len));
    if (!scale_comp_valid(static_cast<std::int32_t>(nx)) ||
        !scale_comp_valid(static_cast<std::int32_t>(ny)) ||
        !scale_comp_valid(static_cast<std::int32_t>(nz))) {
        return false;
    }
    out = {static_cast<std::int32_t>(nx),
           static_cast<std::int32_t>(ny),
           static_cast<std::int32_t>(nz)};
    return fixed_vec_nonzero(out);
}

bool sphere_valid(const Sphere& s) noexcept {
    return radius_valid(s.radius) && point_valid(s.center);
}

bool capsule_valid(const Capsule& c) noexcept {
    return radius_valid(c.radius) && point_valid(c.axis.start) && point_valid(c.axis.end);
}

bool obb_valid(const Obb& b) noexcept {
    return point_valid(b.center) &&
           b.half_extents.x >= 0 && b.half_extents.x <= kHitVolumeMaxRadius &&
           b.half_extents.y >= 0 && b.half_extents.y <= kHitVolumeMaxRadius &&
           b.half_extents.z >= 0 && b.half_extents.z <= kHitVolumeMaxRadius &&
           is_orthogonal_basis(b.axis_x, b.axis_y, b.axis_z);
}

bool hull_valid(const ConvexHull& h) noexcept {
    if (h.plane_count == 0 || h.plane_count > kMaxConvexPlanes) return false;
    // Max possible dot(normal, P) for |n_i| <= 262144 and |P_i| <= 5e7 is ~4e13.
    // Allow generous int64 plane offset bound well below overflow when subtracting dot(n, P).
    constexpr std::int64_t kMaxOffset = 1'000'000'000'000'000LL; // 1e15
    for (std::uint8_t i = 0; i < h.plane_count; ++i) {
        if (!fixed_vec_nonzero(h.planes[i].normal)) return false;
        if (h.planes[i].offset < -kMaxOffset || h.planes[i].offset > kMaxOffset) return false;
    }
    return true;
}

bool world_volume_valid(const WorldVolume& v) noexcept {
    switch (v.kind) {
    case VolumeShapeKind::Sphere:     return sphere_valid(v.sphere);
    case VolumeShapeKind::Capsule:    return capsule_valid(v.capsule);
    case VolumeShapeKind::Obb:        return obb_valid(v.obb);
    case VolumeShapeKind::ConvexHull: return hull_valid(v.hull);
    }
    return false;
}

// Compute squared distance from point P to OBB (exact numerator scaled by Lx^2 * Ly^2 * Lz^2).
// For ternary search over a segment, returns an exact monotonic Q16-scaled squared distance
// or directly tests sphere overlap.
Overlap sphere_vs_obb_impl(const Sphere& sphere, const Obb& obb) noexcept {
    const Vec3I64 d = sub_v(to_i64(sphere.center), to_i64(obb.center));
    const Vec3I64 axes[3] = {to_i64(obb.axis_x), to_i64(obb.axis_y), to_i64(obb.axis_z)};
    const std::int64_t extents[3] = {obb.half_extents.x, obb.half_extents.y, obb.half_extents.z};

    std::uint64_t lsq[3]{};
    std::uint64_t excess[3]{};
    const std::uint64_t r = static_cast<std::uint64_t>(sphere.radius);
    const std::uint64_t r2 = r * r;

    for (int i = 0; i < 3; ++i) {
        lsq[i] = norm_sq_v(axes[i]);
        const std::uint64_t len = isqrt_round64(lsq[i]);
        const std::uint64_t proj = abs_u64(dot_v(d, axes[i]));
        const std::uint64_t limit = static_cast<std::uint64_t>(extents[i]) * len;
        if (proj > limit) {
            excess[i] = proj - limit;
            // Fast single-axis separation: excess[i]^2 > r^2 * lsq[i]
            if (gt128(mul64(excess[i], excess[i]), mul64(r2, lsq[i]))) {
                return Overlap::Disjoint;
            }
        } else {
            excess[i] = 0;
        }
    }

    // Exact equal-length fast path (covers all axis-aligned and identical-length orthogonal bases).
    if (lsq[0] == lsq[1] && lsq[1] == lsq[2]) {
        const U128 sum = add128(add128(mul64(excess[0], excess[0]),
                                       mul64(excess[1], excess[1])),
                                mul64(excess[2], excess[2]));
        const U128 rhs = mul64(r2, lsq[0]);
        return le128(sum, rhs) ? Overlap::Overlapping : Overlap::Disjoint;
    }

    // General exact cross-multiplied comparison in U192:
    //   e0^2 * L1^2 * L2^2 + e1^2 * L0^2 * L2^2 + e2^2 * L0^2 * L1^2 <= r^2 * L0^2 * L1^2 * L2^2
    // Because each e_i^2 <= r^2 * L_i^2 (< 2^90) and L_j^2 < 2^38, every term < 2^166 << 2^192.
    const U128 e0_sq = mul64(excess[0], excess[0]);
    const U128 e1_sq = mul64(excess[1], excess[1]);
    const U128 e2_sq = mul64(excess[2], excess[2]);

    // Combine (e0^2 / L0^2 + e1^2 / L1^2 + e2^2 / L2^2) * L0^2 * L1^2 * L2^2.
    // Note: mul_u128_u64 requires first operand < 2^128 and product < 2^192.
    // Since e_i^2 < 2^90, we compute term_0 = ((e0^2 * L1^2) / 1) * L2^2 using exact U192:
    // Wait: L1^2 * L2^2 < 2^76 fits easily in U128, while e0^2 < 2^90.
    // Better order: first form U128 p_i = L_j^2 * L_k^2 (< 2^76), then multiply by excess_i^2?
    // Even simpler: compute (e0 * L1) (< 2^64? e0 <= 2.5e13, L1 <= 5e5 -> e0*L1 <= 1.25e19 may exceed 2^63).
    // Instead compute exact U192 product of U128 (e0^2 < 2^90) by uint64 (L1^2 < 2^38) -> fits in U128 (< 2^128)!
    const U192 e0_l1 = mul_u128_u64(e0_sq, lsq[1]);
    const U192 e1_l0 = mul_u128_u64(e1_sq, lsq[0]);
    const U192 e2_l0 = mul_u128_u64(e2_sq, lsq[0]);
    const U192 r2_l0 = mul_u128_u64(mul64(r2, lsq[0]), lsq[1]);

    // All four products above have w2 == 0 because < 2^128.
    const U192 t0 = mul_u128_u64({e0_l1.w1, e0_l1.w0}, lsq[2]);
    const U192 t1 = mul_u128_u64({e1_l0.w1, e1_l0.w0}, lsq[2]);
    const U192 t2 = mul_u128_u64({e2_l0.w1, e2_l0.w0}, lsq[1]);
    const U192 lhs = add192(add192(t0, t1), t2);
    const U192 rhs = mul_u128_u64({r2_l0.w1, r2_l0.w0}, lsq[2]);
    return le192(lhs, rhs) ? Overlap::Overlapping : Overlap::Disjoint;
}

// Monotonic proxy of squared distance from point P to OBB (for convex ternary search).
std::uint64_t approx_dist_sq_point_obb(const Point3& p, const Obb& obb) noexcept {
    const Vec3I64 d = sub_v(to_i64(p), to_i64(obb.center));
    const Vec3I64 axes[3] = {to_i64(obb.axis_x), to_i64(obb.axis_y), to_i64(obb.axis_z)};
    const std::int64_t extents[3] = {obb.half_extents.x, obb.half_extents.y, obb.half_extents.z};
    std::uint64_t sum = 0;
    for (int i = 0; i < 3; ++i) {
        const std::uint64_t len = isqrt_round64(norm_sq_v(axes[i]));
        const std::uint64_t proj = abs_u64(dot_v(d, axes[i]));
        const std::uint64_t limit = static_cast<std::uint64_t>(extents[i]) * len;
        if (proj > limit) {
            const std::uint64_t dist = (proj - limit) / len;
            sum += dist * dist;
        }
    }
    return sum;
}

// Check if point Q satisfies all half-spaces of `hull` within integer rounding slack `slack_num`.
bool point_inside_hull(const Vec3I64& q, const ConvexHull& hull, bool allow_round_slack) noexcept {
    for (std::uint8_t i = 0; i < hull.plane_count; ++i) {
        const Vec3I64 n = to_i64(hull.planes[i].normal);
        const std::int64_t slack = allow_round_slack
            ? static_cast<std::int64_t>(abs_u64(n.x) + abs_u64(n.y) + abs_u64(n.z))
            : 0;
        if (dot_v(n, q) > hull.planes[i].offset + slack) {
            return false;
        }
    }
    return true;
}

Overlap sphere_vs_hull_impl(const Sphere& sphere, const ConvexHull& hull) noexcept {
    const Vec3I64 c = to_i64(sphere.center);
    const std::uint64_t r = static_cast<std::uint64_t>(sphere.radius);
    const std::uint64_t r2 = r * r;

    std::int64_t signed_dist[kMaxConvexPlanes]{};
    std::uint64_t n_sq[kMaxConvexPlanes]{};
    std::uint8_t violated[kMaxConvexPlanes]{};
    std::uint8_t violated_count = 0;

    for (std::uint8_t i = 0; i < hull.plane_count; ++i) {
        const Vec3I64 n = to_i64(hull.planes[i].normal);
        n_sq[i] = norm_sq_v(n);
        const std::int64_t s = dot_v(n, c) - hull.planes[i].offset;
        signed_dist[i] = s;
        if (s > 0) {
            const std::uint64_t su = static_cast<std::uint64_t>(s);
            if (gt128(mul64(su, su), mul64(r2, n_sq[i]))) {
                return Overlap::Disjoint;
            }
            violated[violated_count++] = i;
        }
    }

    // Center is inside or on the boundary of the convex hull.
    if (violated_count == 0) {
        return Overlap::Overlapping;
    }

    // 1. Face projection check: project sphere center onto each violated plane.
    for (std::uint8_t vi = 0; vi < violated_count; ++vi) {
        const std::uint8_t idx = violated[vi];
        const Vec3I64 n = to_i64(hull.planes[idx].normal);
        const std::int64_t s = signed_dist[idx];
        const std::int64_t denom = static_cast<std::int64_t>(n_sq[idx]);
        const Vec3I64 q{
            c.x - round_div_even(s * n.x, denom),
            c.y - round_div_even(s * n.y, denom),
            c.z - round_div_even(s * n.z, denom)
        };
        if (point_inside_hull(q, hull, true)) {
            return Overlap::Overlapping;
        }
    }

    // Gather up to 6 closest planes (all violated planes first, then closest negative planes)
    // for edge (2-plane) and vertex (3-plane) projection checks.
    std::array<std::uint8_t, kMaxConvexPlanes> order{};
    for (std::uint8_t i = 0; i < hull.plane_count; ++i) order[i] = i;
    const auto plane_score_gt = [&](std::uint8_t a, std::uint8_t b) noexcept {
        // Higher signed_dist / ||n|| comes first.
        const std::int64_t sa = signed_dist[a];
        const std::int64_t sb = signed_dist[b];
        if ((sa > 0) != (sb > 0)) return sa > sb;
        const std::uint64_t la = isqrt_round64(n_sq[a]);
        const std::uint64_t lb = isqrt_round64(n_sq[b]);
        const U128 pa = mul64(abs_u64(sa), lb);
        const U128 pb = mul64(abs_u64(sb), la);
        return sa > 0 ? gt128(pa, pb) : gt128(pb, pa);
    };
    std::sort(order.begin(), order.begin() + hull.plane_count, plane_score_gt);
    const std::uint8_t cand_count = std::min<std::uint8_t>(hull.plane_count, 6);

    // 2. Edge projection check (intersection line of two non-parallel planes).
    for (std::uint8_t ia = 0; ia < cand_count; ++ia) {
        const std::uint8_t a = order[ia];
        const Vec3I64 na = to_i64(hull.planes[a].normal);
        const std::int64_t gaa = static_cast<std::int64_t>(n_sq[a]);
        const std::int64_t sa = signed_dist[a];
        for (std::uint8_t ib = static_cast<std::uint8_t>(ia + 1); ib < cand_count; ++ib) {
            const std::uint8_t b = order[ib];
            if (sa <= 0 && signed_dist[b] <= 0) continue;
            const Vec3I64 nb = to_i64(hull.planes[b].normal);
            const std::int64_t gbb = static_cast<std::int64_t>(n_sq[b]);
            const std::int64_t gab = dot_v(na, nb);
            const std::int64_t sb = signed_dist[b];

            // Scale down Gram matrix by 2^14 if needed to avoid overflow in det.
            const std::int64_t sgaa = gaa >> 10;
            const std::int64_t sgbb = gbb >> 10;
            const std::int64_t sgab = gab >> 10;
            const std::int64_t det = sgaa * sgbb - sgab * sgab;
            if (det <= 0) continue;

            // Solve: [gaa gab; gab gbb] * [alpha; beta] = [sa; sb]
            // Shift sa, sb by 10 to match shifted Gram matrix:
            const std::int64_t rhs_a = sa >> 10;
            const std::int64_t rhs_b = sb >> 10;
            // Check magnitude to keep products safely in int64:
            if (abs_u64(rhs_a) > 1'000'000'000ull || abs_u64(rhs_b) > 1'000'000'000ull) {
                continue;
            }
            const std::int64_t alpha_num = sgbb * rhs_a - sgab * rhs_b;
            const std::int64_t beta_num = sgaa * rhs_b - sgab * rhs_a;
            // Shift vector delta = (alpha_num * na + beta_num * nb) / det.
            // Keep numerator in int64 by downscaling alpha_num, beta_num, det together if needed.
            std::int64_t an = alpha_num;
            std::int64_t bn = beta_num;
            std::int64_t dn = det;
            while (abs_u64(an) > 10'000'000'000ull || abs_u64(bn) > 10'000'000'000ull) {
                an >>= 4;
                bn >>= 4;
                dn >>= 4;
            }
            if (dn <= 0) continue;
            const Vec3I64 delta{
                round_div_even(an * na.x + bn * nb.x, dn),
                round_div_even(an * na.y + bn * nb.y, dn),
                round_div_even(an * na.z + bn * nb.z, dn)
            };
            const Vec3I64 q = sub_v(c, delta);
            if (norm_sq_v(delta) <= r2 && point_inside_hull(q, hull, true)) {
                return Overlap::Overlapping;
            }
        }
    }

    // 3. Vertex check (3-plane intersection via integer Cramer's rule).
    for (std::uint8_t ia = 0; ia < cand_count; ++ia) {
        const std::uint8_t a = order[ia];
        const Vec3I64 na = to_i64(hull.planes[a].normal);
        for (std::uint8_t ib = static_cast<std::uint8_t>(ia + 1); ib < cand_count; ++ib) {
            const std::uint8_t b = order[ib];
            const Vec3I64 nb = to_i64(hull.planes[b].normal);
            const Vec3I64 nab = cross_v(na, nb);
            if (nab.x == 0 && nab.y == 0 && nab.z == 0) continue;
            for (std::uint8_t ic = static_cast<std::uint8_t>(ib + 1); ic < cand_count; ++ic) {
                const std::uint8_t cc = order[ic];
                if (signed_dist[a] <= 0 && signed_dist[b] <= 0 && signed_dist[cc] <= 0) continue;
                const Vec3I64 nc = to_i64(hull.planes[cc].normal);
                // Shift normals down to Q8 so triple product fits comfortably in int64.
                const Vec3I64 sa_n{na.x >> 6, na.y >> 6, na.z >> 6};
                const Vec3I64 sb_n{nb.x >> 6, nb.y >> 6, nb.z >> 6};
                const Vec3I64 sc_n{nc.x >> 6, nc.y >> 6, nc.z >> 6};
                const Vec3I64 bc = cross_v(sb_n, sc_n);
                const Vec3I64 ca = cross_v(sc_n, sa_n);
                const Vec3I64 ab = cross_v(sa_n, sb_n);
                const std::int64_t det = dot_v(sa_n, bc);
                if (det == 0) continue;

                // Solve relative to sphere center c:
                //   n_i . (v - c) = -signed_dist[i]
                const std::int64_t ra = -(signed_dist[a] >> 6);
                const std::int64_t rb = -(signed_dist[b] >> 6);
                const std::int64_t rc = -(signed_dist[cc] >> 6);
                if (abs_u64(ra) > 1'000'000'000ull ||
                    abs_u64(rb) > 1'000'000'000ull ||
                    abs_u64(rc) > 1'000'000'000ull) {
                    continue;
                }
                const std::int64_t sign = det < 0 ? -1 : 1;
                const std::int64_t abs_det = det < 0 ? -det : det;
                const Vec3I64 delta{
                    round_div_even(sign * (ra * bc.x + rb * ca.x + rc * ab.x), abs_det),
                    round_div_even(sign * (ra * bc.y + rb * ca.y + rc * ab.y), abs_det),
                    round_div_even(sign * (ra * bc.z + rb * ca.z + rc * ab.z), abs_det)
                };
                if (abs_u64(delta.x) > r + 2 || abs_u64(delta.y) > r + 2 || abs_u64(delta.z) > r + 2) {
                    continue;
                }
                const Vec3I64 v{c.x + delta.x, c.y + delta.y, c.z + delta.z};
                if (norm_sq_v(delta) <= r2 && point_inside_hull(v, hull, true)) {
                    return Overlap::Overlapping;
                }
            }
        }
    }

    return Overlap::Disjoint;
}

// Monotonic convex proxy of squared distance from point P to ConvexHull
// (sum of squared positive half-space violations, strictly decreases toward the closest region).
std::uint64_t approx_dist_sq_point_hull(const Point3& p, const ConvexHull& hull) noexcept {
    const Vec3I64 v = to_i64(p);
    std::uint64_t sum = 0;
    for (std::uint8_t i = 0; i < hull.plane_count; ++i) {
        const Vec3I64 n = to_i64(hull.planes[i].normal);
        const std::int64_t s = dot_v(n, v) - hull.planes[i].offset;
        if (s > 0) {
            const std::uint64_t len = isqrt_round64(norm_sq_v(n));
            const std::uint64_t d = static_cast<std::uint64_t>(s) / (len ? len : 1ull);
            const std::uint64_t d2 = d * d;
            // Saturate cleanly instead of wrapping.
            if (sum > std::numeric_limits<std::uint64_t>::max() - d2) {
                return std::numeric_limits<std::uint64_t>::max();
            }
            sum += d2;
        }
    }
    return sum;
}

// Clip a closed segment against a ConvexHull (exact rational interval [lo, hi] in [0, 1]).
// Returns true iff the segment intersects the closed hull.
bool segment_intersects_hull(const Segment& seg, const ConvexHull& hull) noexcept {
    // Rational bounds: t in [t_min_n / t_min_d, t_max_n / t_max_d]
    std::uint64_t min_n = 0, min_d = 1;
    std::uint64_t max_n = 1, max_d = 1;
    const Vec3I64 p0 = to_i64(seg.start);
    const Vec3I64 dir = sub_v(to_i64(seg.end), p0);

    for (std::uint8_t i = 0; i < hull.plane_count; ++i) {
        const Vec3I64 n = to_i64(hull.planes[i].normal);
        const std::int64_t num = hull.planes[i].offset - dot_v(n, p0); // need dot(n, dir) * t <= num
        const std::int64_t den = dot_v(n, dir);
        if (den == 0) {
            if (num < 0) return false;
        } else if (den > 0) {
            // t <= num / den
            if (num < 0) return false;
            const std::uint64_t nu = static_cast<std::uint64_t>(num);
            const std::uint64_t du = static_cast<std::uint64_t>(den);
            if (gt128(mul64(max_n, du), mul64(nu, max_d))) {
                max_n = nu;
                max_d = du;
            }
        } else {
            // den < 0 => t >= (-num) / (-den)
            if (num < 0) {
                const std::uint64_t nu = abs_u64(num);
                const std::uint64_t du = abs_u64(den);
                if (gt128(mul64(nu, min_d), mul64(min_n, du))) {
                    min_n = nu;
                    min_d = du;
                }
            }
        }
        if (gt128(mul64(min_n, max_d), mul64(max_n, min_d))) {
            return false;
        }
    }
    return true;
}

// Convert OBB to an equivalent 6-plane ConvexHull for segment clipping and hull interop.
bool obb_to_hull(const Obb& obb, ConvexHull& out_hull) noexcept {
    const Vec3I64 c = to_i64(obb.center);
    const FixedVec3 axes[3] = {obb.axis_x, obb.axis_y, obb.axis_z};
    const std::int64_t ext[3] = {obb.half_extents.x, obb.half_extents.y, obb.half_extents.z};
    out_hull = {};
    out_hull.plane_count = 6;
    for (int i = 0; i < 3; ++i) {
        const Vec3I64 a = to_i64(axes[i]);
        const std::uint64_t len = isqrt_round64(norm_sq_v(a));
        const std::int64_t center_proj = dot_v(a, c);
        const std::int64_t margin = static_cast<std::int64_t>(static_cast<std::uint64_t>(ext[i]) * len);
        out_hull.planes[2 * i] = {axes[i], center_proj + margin};
        out_hull.planes[2 * i + 1] = {{-axes[i].x, -axes[i].y, -axes[i].z}, -center_proj + margin};
    }
    return hull_valid(out_hull);
}

Point3 sample_segment_q16(const Segment& seg, std::int64_t t_q16) noexcept {
    constexpr std::int64_t kQ16 = 65536;
    const std::int64_t dx = std::int64_t{seg.end.x} - seg.start.x;
    const std::int64_t dy = std::int64_t{seg.end.y} - seg.start.y;
    const std::int64_t dz = std::int64_t{seg.end.z} - seg.start.z;
    return {
        static_cast<std::int32_t>(seg.start.x + round_div_even(dx * t_q16, kQ16)),
        static_cast<std::int32_t>(seg.start.y + round_div_even(dy * t_q16, kQ16)),
        static_cast<std::int32_t>(seg.start.z + round_div_even(dz * t_q16, kQ16))
    };
}

// Bake a local ConvexHull through an arbitrary non-singular FixedTransform using exact cofactor normals.
bool transform_hull(const FixedTransform& xf, const ConvexHull& local, ConvexHull& out) noexcept {
    const Vec3I64 bx = to_i64(xf.basis_x);
    const Vec3I64 by = to_i64(xf.basis_y);
    const Vec3I64 bz = to_i64(xf.basis_z);

    // Cofactor columns scaled down by kFixedOne to prevent overflow:
    // cof_x = (by x bz) / S, etc.
    const Vec3I64 raw_cx = cross_v(by, bz);
    const Vec3I64 raw_cy = cross_v(bz, bx);
    const Vec3I64 raw_cz = cross_v(bx, by);
    const Vec3I64 cx{round_div_even(raw_cx.x, kFixedOne),
                     round_div_even(raw_cx.y, kFixedOne),
                     round_div_even(raw_cx.z, kFixedOne)};
    const Vec3I64 cy{round_div_even(raw_cy.x, kFixedOne),
                     round_div_even(raw_cy.y, kFixedOne),
                     round_div_even(raw_cy.z, kFixedOne)};
    const Vec3I64 cz{round_div_even(raw_cz.x, kFixedOne),
                     round_div_even(raw_cz.y, kFixedOne),
                     round_div_even(raw_cz.z, kFixedOne)};

    const std::int64_t det_scaled = dot_v(bx, cx); // det(M) / S
    if (det_scaled == 0) {
        return false; // Singular / flattened transform
    }
    const std::int64_t sign = det_scaled < 0 ? -1 : 1;

    out = {};
    out.plane_count = local.plane_count;
    for (std::uint8_t i = 0; i < local.plane_count; ++i) {
        const Vec3I64 ln = to_i64(local.planes[i].normal);
        const std::uint64_t ln_sq = norm_sq_v(ln);
        if (ln_sq == 0) return false;

        // World normal direction W = sign * (cx * ln.x + cy * ln.y + cz * ln.z)
        const Vec3I64 wdir{
            sign * (cx.x * ln.x + cy.x * ln.y + cz.x * ln.z),
            sign * (cx.y * ln.x + cy.y * ln.y + cz.y * ln.z),
            sign * (cx.z * ln.x + cy.z * ln.y + cz.z * ln.z)
        };
        FixedVec3 wn{};
        if (!normalize_to_q14(wdir, wn)) return false;

        // Support point on local plane: p0 = round_even(d * ln / ||ln||^2), then transform_point.
        // Because |ln_i| <= 262144, ||ln||^2 <= 2.06e11. Check local.planes[i].offset magnitude.
        const std::int64_t d = local.planes[i].offset;
        const std::int64_t denom = static_cast<std::int64_t>(ln_sq);
        const std::int64_t px = round_div_even(d * ln.x, denom);
        const std::int64_t py = round_div_even(d * ln.y, denom);
        const std::int64_t pz = round_div_even(d * ln.z, denom);
        if (!coord_in_range(px) || !coord_in_range(py) || !coord_in_range(pz)) return false;

        Point3 wp{};
        if (!transform_point(xf, {static_cast<std::int32_t>(px),
                                  static_cast<std::int32_t>(py),
                                  static_cast<std::int32_t>(pz)}, wp)) {
            return false;
        }
        out.planes[i] = {wn, dot_v(to_i64(wn), to_i64(wp))};
    }
    return hull_valid(out);
}

// 15-axis SAT for OBB vs OBB in pure integer arithmetic.
Overlap obb_vs_obb_impl(const Obb& a, const Obb& b) noexcept {
    const Vec3I64 da = sub_v(to_i64(b.center), to_i64(a.center));
    const Vec3I64 ua[3] = {to_i64(a.axis_x), to_i64(a.axis_y), to_i64(a.axis_z)};
    const Vec3I64 ub[3] = {to_i64(b.axis_x), to_i64(b.axis_y), to_i64(b.axis_z)};
    const std::uint64_t la[3] = {isqrt_round64(norm_sq_v(ua[0])),
                                 isqrt_round64(norm_sq_v(ua[1])),
                                 isqrt_round64(norm_sq_v(ua[2]))};
    const std::uint64_t lb[3] = {isqrt_round64(norm_sq_v(ub[0])),
                                 isqrt_round64(norm_sq_v(ub[1])),
                                 isqrt_round64(norm_sq_v(ub[2]))};
    const std::int64_t ea[3] = {a.half_extents.x, a.half_extents.y, a.half_extents.z};
    const std::int64_t eb[3] = {b.half_extents.x, b.half_extents.y, b.half_extents.z};

    // Normalize candidate axis to Q14 so dot products stay strictly within int64 bounds.
    auto separated_on = [&](const Vec3I64& raw_axis) noexcept -> bool {
        FixedVec3 norm_axis{};
        if (!normalize_to_q14(raw_axis, norm_axis)) return false; // parallel cross-product
        const Vec3I64 l = to_i64(norm_axis);
        const std::uint64_t dist = abs_u64(dot_v(da, l));

        // Project half-extents of A and B onto l:
        // R_a = sum_i ea[i] * |dot(ua[i], l)| / la[i]
        // Use conservative ceiling division by la[i] so rounding never causes false separation.
        std::uint64_t ra = 0;
        std::uint64_t rb = 0;
        for (int i = 0; i < 3; ++i) {
            const std::uint64_t proj_a = abs_u64(dot_v(ua[i], l));
            const std::uint64_t proj_b = abs_u64(dot_v(ub[i], l));
            // Exact upper bound using mul64? ea[i] <= 5e7, proj_a <= 3 * 2.6e5 * 1.6e4 = 1.3e10.
            // Use (ea * proj_a + la - 1) / la via U128? Simpler: divide proj_a/la in Q14:
            // Since proj_a = |dot(ua[i], l)| <= 1.3e10 and la[i] >= 1,
            // split proj_a = q * la + rem so ea * q + (ea * rem + la - 1) / la never overflows!
            const std::uint64_t qa = proj_a / la[i];
            const std::uint64_t rema = proj_a % la[i];
            ra += static_cast<std::uint64_t>(ea[i]) * qa +
                  (static_cast<std::uint64_t>(ea[i]) * rema + la[i] - 1ull) / la[i];

            const std::uint64_t qb = proj_b / lb[i];
            const std::uint64_t remb = proj_b % lb[i];
            rb += static_cast<std::uint64_t>(eb[i]) * qb +
                  (static_cast<std::uint64_t>(eb[i]) * remb + lb[i] - 1ull) / lb[i];
        }
        return dist > ra + rb;
    };

    for (int i = 0; i < 3; ++i) {
        if (separated_on(ua[i])) return Overlap::Disjoint;
        if (separated_on(ub[i])) return Overlap::Disjoint;
    }
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (separated_on(cross_v(ua[i], ub[j]))) return Overlap::Disjoint;
        }
    }
    return Overlap::Overlapping;
}

// Conservative integer check for Hull vs Hull via half-space vertex sampling / support fallback.
// For deterministic combat, Hull-vs-Hull tests all vertices (3-plane intersections) of each hull
// against the other, plus center check.
Overlap hull_vs_hull_impl(const ConvexHull& a, const ConvexHull& b) noexcept {
    auto any_vertex_inside = [](const ConvexHull& src, const ConvexHull& dst) noexcept -> bool {
        // Test 3-plane intersections of `src` that are valid vertices of `src`.
        for (std::uint8_t i = 0; i < src.plane_count; ++i) {
            const Vec3I64 ni = to_i64(src.planes[i].normal);
            const Vec3I64 si{ni.x >> 6, ni.y >> 6, ni.z >> 6};
            const std::int64_t di = src.planes[i].offset >> 6;
            for (std::uint8_t j = static_cast<std::uint8_t>(i + 1); j < src.plane_count; ++j) {
                const Vec3I64 nj = to_i64(src.planes[j].normal);
                const Vec3I64 sj{nj.x >> 6, nj.y >> 6, nj.z >> 6};
                const std::int64_t dj = src.planes[j].offset >> 6;
                const Vec3I64 ij = cross_v(si, sj);
                if (ij.x == 0 && ij.y == 0 && ij.z == 0) continue;
                for (std::uint8_t k = static_cast<std::uint8_t>(j + 1); k < src.plane_count; ++k) {
                    const Vec3I64 nk = to_i64(src.planes[k].normal);
                    const Vec3I64 sk{nk.x >> 6, nk.y >> 6, nk.z >> 6};
                    const std::int64_t dk = src.planes[k].offset >> 6;
                    const Vec3I64 jk = cross_v(sj, sk);
                    const std::int64_t det = dot_v(si, jk);
                    if (det == 0) continue;
                    const Vec3I64 ki = cross_v(sk, si);
                    if (abs_u64(di) > 1'000'000'000ull ||
                        abs_u64(dj) > 1'000'000'000ull ||
                        abs_u64(dk) > 1'000'000'000ull) {
                        continue;
                    }
                    const std::int64_t sign = det < 0 ? -1 : 1;
                    const std::int64_t abs_det = det < 0 ? -det : det;
                    const Vec3I64 v{
                        round_div_even(sign * (di * jk.x + dj * ki.x + dk * ij.x), abs_det),
                        round_div_even(sign * (di * jk.y + dj * ki.y + dk * ij.y), abs_det),
                        round_div_even(sign * (di * jk.z + dj * ki.z + dk * ij.z), abs_det)
                    };
                    if (point_inside_hull(v, src, true) && point_inside_hull(v, dst, true)) {
                        return true;
                    }
                }
            }
        }
        return false;
    };

    if (any_vertex_inside(a, b) || any_vertex_inside(b, a)) {
        return Overlap::Overlapping;
    }
    return Overlap::Disjoint;
}

} // namespace

bool is_valid_transform(const FixedTransform& xf) noexcept {
    return point_valid(xf.translation) &&
           fixed_vec_valid(xf.basis_x) &&
           fixed_vec_valid(xf.basis_y) &&
           fixed_vec_valid(xf.basis_z);
}

bool is_orthogonal_basis(const FixedVec3& bx,
                         const FixedVec3& by,
                         const FixedVec3& bz) noexcept {
    if (!fixed_vec_nonzero(bx) || !fixed_vec_nonzero(by) || !fixed_vec_nonzero(bz)) {
        return false;
    }
    const Vec3I64 x = to_i64(bx);
    const Vec3I64 y = to_i64(by);
    const Vec3I64 z = to_i64(bz);
    const std::uint64_t lx = isqrt_round64(norm_sq_v(x));
    const std::uint64_t ly = isqrt_round64(norm_sq_v(y));
    const std::uint64_t lz = isqrt_round64(norm_sq_v(z));
    if (lx == 0 || ly == 0 || lz == 0) return false;

    // Allow <= 1/512 (~0.11 deg) cosine error for Q14 integer quaternion rounding;
    // strictly reject sheared or collapsed bases.
    auto pair_ortho = [](const Vec3I64& u, const Vec3I64& v,
                         std::uint64_t lu, std::uint64_t lv) noexcept -> bool {
        const std::uint64_t d = abs_u64(dot_v(u, v));
        return le128(mul64(d, 512ull), mul64(lu, lv));
    };
    return pair_ortho(x, y, lx, ly) &&
           pair_ortho(y, z, ly, lz) &&
           pair_ortho(z, x, lz, lx);
}

bool transform_point(const FixedTransform& xf,
                     const Point3& local,
                     Point3& out_world) noexcept {
    if (!is_valid_transform(xf) || !point_valid(local)) return false;
    const std::int64_t rx = std::int64_t{xf.basis_x.x} * local.x +
                            std::int64_t{xf.basis_y.x} * local.y +
                            std::int64_t{xf.basis_z.x} * local.z;
    const std::int64_t ry = std::int64_t{xf.basis_x.y} * local.x +
                            std::int64_t{xf.basis_y.y} * local.y +
                            std::int64_t{xf.basis_z.y} * local.z;
    const std::int64_t rz = std::int64_t{xf.basis_x.z} * local.x +
                            std::int64_t{xf.basis_y.z} * local.y +
                            std::int64_t{xf.basis_z.z} * local.z;

    const std::int64_t wx = std::int64_t{xf.translation.x} + round_div_even(rx, kFixedOne);
    const std::int64_t wy = std::int64_t{xf.translation.y} + round_div_even(ry, kFixedOne);
    const std::int64_t wz = std::int64_t{xf.translation.z} + round_div_even(rz, kFixedOne);
    if (!coord_in_range(wx) || !coord_in_range(wy) || !coord_in_range(wz)) return false;

    out_world = {static_cast<std::int32_t>(wx),
                 static_cast<std::int32_t>(wy),
                 static_cast<std::int32_t>(wz)};
    return true;
}

bool compose_transform(const FixedTransform& parent,
                       const FixedTransform& local,
                       FixedTransform& out_world) noexcept {
    if (!is_valid_transform(parent) || !is_valid_transform(local)) return false;
    Point3 wt{};
    if (!transform_point(parent, local.translation, wt)) return false;

    auto mul_col = [&](const FixedVec3& col, FixedVec3& dst) noexcept -> bool {
        const std::int64_t nx = round_div_even(
            std::int64_t{parent.basis_x.x} * col.x +
            std::int64_t{parent.basis_y.x} * col.y +
            std::int64_t{parent.basis_z.x} * col.z, kFixedOne);
        const std::int64_t ny = round_div_even(
            std::int64_t{parent.basis_x.y} * col.x +
            std::int64_t{parent.basis_y.y} * col.y +
            std::int64_t{parent.basis_z.y} * col.z, kFixedOne);
        const std::int64_t nz = round_div_even(
            std::int64_t{parent.basis_x.z} * col.x +
            std::int64_t{parent.basis_y.z} * col.y +
            std::int64_t{parent.basis_z.z} * col.z, kFixedOne);
        if (nx < -kHitVolumeMaxScale || nx > kHitVolumeMaxScale ||
            ny < -kHitVolumeMaxScale || ny > kHitVolumeMaxScale ||
            nz < -kHitVolumeMaxScale || nz > kHitVolumeMaxScale) {
            return false;
        }
        dst = {static_cast<std::int32_t>(nx),
               static_cast<std::int32_t>(ny),
               static_cast<std::int32_t>(nz)};
        return true;
    };

    FixedTransform res{};
    res.translation = wt;
    if (!mul_col(local.basis_x, res.basis_x) ||
        !mul_col(local.basis_y, res.basis_y) ||
        !mul_col(local.basis_z, res.basis_z)) {
        return false;
    }
    out_world = res;
    return true;
}

bool make_transform_q14(const Point3& translation,
                        std::int32_t qx,
                        std::int32_t qy,
                        std::int32_t qz,
                        std::int32_t qw,
                        FixedTransform& out_xf,
                        std::int32_t scale_x,
                        std::int32_t scale_y,
                        std::int32_t scale_z) noexcept {
    if (!point_valid(translation) ||
        !scale_comp_valid(scale_x) || !scale_comp_valid(scale_y) || !scale_comp_valid(scale_z)) {
        return false;
    }
    const std::int64_t x = qx, y = qy, z = qz, w = qw;
    if (abs_u64(x) > kHitVolumeMaxScale || abs_u64(y) > kHitVolumeMaxScale ||
        abs_u64(z) > kHitVolumeMaxScale || abs_u64(w) > kHitVolumeMaxScale) {
        return false;
    }
    const std::int64_t norm2 = x * x + y * y + z * z + w * w;
    if (norm2 <= 0) return false;

    // Exact rotation matrix elements R_ij * norm2:
    // col0 = [norm2 - 2(y^2+z^2), 2(xy+wz), 2(xz-wy)]
    // col1 = [2(xy-wz), norm2 - 2(x^2+z^2), 2(yz+wx)]
    // col2 = [2(xz+wy), 2(yz-wx), norm2 - 2(x^2+y^2)]
    auto build_col = [&](std::int64_t r0, std::int64_t r1, std::int64_t r2,
                         std::int32_t scale, FixedVec3& dst) noexcept -> bool {
        // Scale by `scale` (Q14) and divide by norm2 cleanly without overflow:
        // First convert R_ij to Q14 via round_div_even(r * kFixedOne, norm2), then apply scale.
        const std::int64_t u0 = round_div_even(r0 * kFixedOne, norm2);
        const std::int64_t u1 = round_div_even(r1 * kFixedOne, norm2);
        const std::int64_t u2 = round_div_even(r2 * kFixedOne, norm2);
        const std::int64_t c0 = round_div_even(u0 * scale, kFixedOne);
        const std::int64_t c1 = round_div_even(u1 * scale, kFixedOne);
        const std::int64_t c2 = round_div_even(u2 * scale, kFixedOne);
        if (c0 < -kHitVolumeMaxScale || c0 > kHitVolumeMaxScale ||
            c1 < -kHitVolumeMaxScale || c1 > kHitVolumeMaxScale ||
            c2 < -kHitVolumeMaxScale || c2 > kHitVolumeMaxScale) {
            return false;
        }
        dst = {static_cast<std::int32_t>(c0),
               static_cast<std::int32_t>(c1),
               static_cast<std::int32_t>(c2)};
        return true;
    };

    FixedTransform res{};
    res.translation = translation;
    if (!build_col(norm2 - 2 * (y * y + z * z), 2 * (x * y + w * z), 2 * (x * z - w * y), scale_x, res.basis_x) ||
        !build_col(2 * (x * y - w * z), norm2 - 2 * (x * x + z * z), 2 * (y * z + w * x), scale_y, res.basis_y) ||
        !build_col(2 * (x * z + w * y), 2 * (y * z - w * x), norm2 - 2 * (x * x + y * y), scale_z, res.basis_z)) {
        return false;
    }
    out_xf = res;
    return true;
}

bool make_box_hull(const Point3& center,
                   const Point3& half_extents,
                   ConvexHull& out_hull) noexcept {
    if (!point_valid(center) ||
        half_extents.x < 0 || half_extents.x > kHitVolumeMaxRadius ||
        half_extents.y < 0 || half_extents.y > kHitVolumeMaxRadius ||
        half_extents.z < 0 || half_extents.z > kHitVolumeMaxRadius) {
        return false;
    }
    Obb box{};
    box.center = center;
    box.half_extents = half_extents;
    return obb_to_hull(box, out_hull);
}

bool make_prism_hull(const Point3& center,
                     std::int32_t radius_x,
                     std::int32_t radius_z,
                     std::int32_t half_height_y,
                     std::uint8_t sides,
                     ConvexHull& out_hull) noexcept {
    if (!point_valid(center) ||
        radius_x <= 0 || radius_x > kHitVolumeMaxRadius ||
        radius_z <= 0 || radius_z > kHitVolumeMaxRadius ||
        half_height_y < 0 || half_height_y > kHitVolumeMaxRadius) {
        return false;
    }
    // Precomputed exact Q14 unit-circle directions (cos, sin) for 4, 6, 8, 12 sides.
    static constexpr std::pair<std::int32_t, std::int32_t> kDirs4[4] = {
        {16384, 0}, {0, 16384}, {-16384, 0}, {0, -16384}
    };
    static constexpr std::pair<std::int32_t, std::int32_t> kDirs6[6] = {
        {16384, 0}, {8192, 14189}, {-8192, 14189},
        {-16384, 0}, {-8192, -14189}, {8192, -14189}
    };
    static constexpr std::pair<std::int32_t, std::int32_t> kDirs8[8] = {
        {16384, 0}, {11585, 11585}, {0, 16384}, {-11585, 11585},
        {-16384, 0}, {-11585, -11585}, {0, -16384}, {11585, -11585}
    };
    static constexpr std::pair<std::int32_t, std::int32_t> kDirs12[12] = {
        {16384, 0}, {14189, 8192}, {8192, 14189}, {0, 16384},
        {-8192, 14189}, {-14189, 8192}, {-16384, 0}, {-14189, -8192},
        {-8192, -14189}, {0, -16384}, {8192, -14189}, {14189, -8192}
    };

    const std::pair<std::int32_t, std::int32_t>* dirs = nullptr;
    switch (sides) {
    case 4:  dirs = kDirs4;  break;
    case 6:  dirs = kDirs6;  break;
    case 8:  dirs = kDirs8;  break;
    case 12: dirs = kDirs12; break;
    default: return false;
    }

    out_hull = {};
    out_hull.plane_count = static_cast<std::uint8_t>(sides + 2);

    // Top and bottom caps along +/-Y.
    out_hull.planes[0] = {{0, kFixedOne, 0},
                          std::int64_t{kFixedOne} * (std::int64_t{center.y} + half_height_y)};
    out_hull.planes[1] = {{0, -kFixedOne, 0},
                          -std::int64_t{kFixedOne} * (std::int64_t{center.y} - half_height_y)};

    // Side planes tangent to the ellipse (x/rx)^2 + (z/rz)^2 = 1 at angle theta:
    // Support point p = center + (rx * cos, 0, rz * sin)
    // Outward normal proportional to (cos / rx, 0, sin / rz) => (rz * cos, 0, rx * sin)
    for (std::uint8_t i = 0; i < sides; ++i) {
        const std::int64_t cs = dirs[i].first;
        const std::int64_t sn = dirs[i].second;
        const Vec3I64 raw_n{std::int64_t{radius_z} * cs, 0, std::int64_t{radius_x} * sn};
        FixedVec3 n{};
        if (!normalize_to_q14(raw_n, n)) return false;

        const std::int64_t px = std::int64_t{center.x} + round_div_even(std::int64_t{radius_x} * cs, kFixedOne);
        const std::int64_t pz = std::int64_t{center.z} + round_div_even(std::int64_t{radius_z} * sn, kFixedOne);
        if (!coord_in_range(px) || !coord_in_range(pz)) return false;

        const Vec3I64 sup{px, center.y, pz};
        out_hull.planes[2 + i] = {n, dot_v(to_i64(n), sup)};
    }
    return hull_valid(out_hull);
}

Overlap overlap(const Sphere& sphere, const Obb& obb) noexcept {
    if (!sphere_valid(sphere) || !obb_valid(obb)) return Overlap::Invalid;
    return sphere_vs_obb_impl(sphere, obb);
}

Overlap overlap(const Sphere& sphere, const ConvexHull& hull) noexcept {
    if (!sphere_valid(sphere) || !hull_valid(hull)) return Overlap::Invalid;
    return sphere_vs_hull_impl(sphere, hull);
}

Overlap overlap(const Capsule& capsule, const Obb& obb) noexcept {
    if (!capsule_valid(capsule) || !obb_valid(obb)) return Overlap::Invalid;

    // Fast endpoint checks (also handles degenerate zero-length capsule).
    if (sphere_vs_obb_impl({capsule.axis.start, capsule.radius}, obb) == Overlap::Overlapping) {
        return Overlap::Overlapping;
    }
    if (capsule.axis.start.x == capsule.axis.end.x &&
        capsule.axis.start.y == capsule.axis.end.y &&
        capsule.axis.start.z == capsule.axis.end.z) {
        return Overlap::Disjoint;
    }
    if (sphere_vs_obb_impl({capsule.axis.end, capsule.radius}, obb) == Overlap::Overlapping) {
        return Overlap::Overlapping;
    }

    // Check if the capsule centerline intersects the OBB directly.
    ConvexHull box_hull{};
    if (obb_to_hull(obb, box_hull) && segment_intersects_hull(capsule.axis, box_hull)) {
        return Overlap::Overlapping;
    }

    // Distance^2(P(t), OBB) is convex on t in [0, 65536]. Ternary search finds global minimum.
    std::int64_t lo = 0;
    std::int64_t hi = 65536;
    while (hi - lo > 3) {
        const std::int64_t m1 = lo + (hi - lo) / 3;
        const std::int64_t m2 = hi - (hi - lo) / 3;
        const std::uint64_t d1 = approx_dist_sq_point_obb(sample_segment_q16(capsule.axis, m1), obb);
        const std::uint64_t d2 = approx_dist_sq_point_obb(sample_segment_q16(capsule.axis, m2), obb);
        if (d1 <= d2) hi = m2;
        else lo = m1;
    }
    for (std::int64_t t = lo; t <= hi; ++t) {
        if (sphere_vs_obb_impl({sample_segment_q16(capsule.axis, t), capsule.radius}, obb) == Overlap::Overlapping) {
            return Overlap::Overlapping;
        }
    }
    return Overlap::Disjoint;
}

Overlap overlap(const Capsule& capsule, const ConvexHull& hull) noexcept {
    if (!capsule_valid(capsule) || !hull_valid(hull)) return Overlap::Invalid;

    if (sphere_vs_hull_impl({capsule.axis.start, capsule.radius}, hull) == Overlap::Overlapping) {
        return Overlap::Overlapping;
    }
    if (capsule.axis.start.x == capsule.axis.end.x &&
        capsule.axis.start.y == capsule.axis.end.y &&
        capsule.axis.start.z == capsule.axis.end.z) {
        return Overlap::Disjoint;
    }
    if (sphere_vs_hull_impl({capsule.axis.end, capsule.radius}, hull) == Overlap::Overlapping) {
        return Overlap::Overlapping;
    }
    if (segment_intersects_hull(capsule.axis, hull)) {
        return Overlap::Overlapping;
    }

    std::int64_t lo = 0;
    std::int64_t hi = 65536;
    while (hi - lo > 3) {
        const std::int64_t m1 = lo + (hi - lo) / 3;
        const std::int64_t m2 = hi - (hi - lo) / 3;
        const std::uint64_t d1 = approx_dist_sq_point_hull(sample_segment_q16(capsule.axis, m1), hull);
        const std::uint64_t d2 = approx_dist_sq_point_hull(sample_segment_q16(capsule.axis, m2), hull);
        if (d1 <= d2) hi = m2;
        else lo = m1;
    }
    for (std::int64_t t = lo; t <= hi; ++t) {
        if (sphere_vs_hull_impl({sample_segment_q16(capsule.axis, t), capsule.radius}, hull) == Overlap::Overlapping) {
            return Overlap::Overlapping;
        }
    }
    return Overlap::Disjoint;
}

Overlap overlap(const Obb& a, const Obb& b) noexcept {
    if (!obb_valid(a) || !obb_valid(b)) return Overlap::Invalid;
    return obb_vs_obb_impl(a, b);
}

Overlap overlap(const WorldVolume& a, const WorldVolume& b) noexcept {
    if (!world_volume_valid(a) || !world_volume_valid(b)) return Overlap::Invalid;

    switch (a.kind) {
    case VolumeShapeKind::Sphere:
        switch (b.kind) {
        case VolumeShapeKind::Sphere:     return overlap(a.sphere, b.sphere);
        case VolumeShapeKind::Capsule:    return overlap(a.sphere, b.capsule);
        case VolumeShapeKind::Obb:        return overlap(a.sphere, b.obb);
        case VolumeShapeKind::ConvexHull: return overlap(a.sphere, b.hull);
        }
        break;
    case VolumeShapeKind::Capsule:
        switch (b.kind) {
        case VolumeShapeKind::Sphere:     return overlap(a.capsule, b.sphere);
        case VolumeShapeKind::Capsule:    return overlap(a.capsule, b.capsule);
        case VolumeShapeKind::Obb:        return overlap(a.capsule, b.obb);
        case VolumeShapeKind::ConvexHull: return overlap(a.capsule, b.hull);
        }
        break;
    case VolumeShapeKind::Obb:
        switch (b.kind) {
        case VolumeShapeKind::Sphere:     return overlap(a.obb, b.sphere);
        case VolumeShapeKind::Capsule:    return overlap(a.obb, b.capsule);
        case VolumeShapeKind::Obb:        return overlap(a.obb, b.obb);
        case VolumeShapeKind::ConvexHull: {
            ConvexHull ah{};
            if (!obb_to_hull(a.obb, ah)) return Overlap::Invalid;
            return hull_vs_hull_impl(ah, b.hull);
        }
        }
        break;
    case VolumeShapeKind::ConvexHull:
        switch (b.kind) {
        case VolumeShapeKind::Sphere:     return overlap(a.hull, b.sphere);
        case VolumeShapeKind::Capsule:    return overlap(a.hull, b.capsule);
        case VolumeShapeKind::Obb: {
            ConvexHull bh{};
            if (!obb_to_hull(b.obb, bh)) return Overlap::Invalid;
            return hull_vs_hull_impl(a.hull, bh);
        }
        case VolumeShapeKind::ConvexHull: return hull_vs_hull_impl(a.hull, b.hull);
        }
        break;
    }
    return Overlap::Invalid;
}

QueryStatus bake_world_volumes(
    std::span<const FixedTransform> pose,
    std::span<const AttachedVolume> local_volumes,
    std::span<WorldVolume> out_world,
    std::size_t& out_count) noexcept {
    out_count = 0;

    // Validate all pose entries that are referenced and count active outputs first (atomic failure).
    std::size_t active_needed = 0;
    for (std::size_t i = 0; i < local_volumes.size(); ++i) {
        const auto& lv = local_volumes[i];
        if (lv.bone_index < 0 || static_cast<std::size_t>(lv.bone_index) >= pose.size()) {
            return QueryStatus::InvalidInput;
        }
        const auto& xf = pose[static_cast<std::size_t>(lv.bone_index)];
        if (!is_valid_transform(xf)) {
            return QueryStatus::InvalidInput;
        }
        if (lv.active) {
            ++active_needed;
        }
    }
    if (active_needed > out_world.size()) {
        return QueryStatus::BufferTooSmall;
    }

    std::size_t written = 0;
    for (std::size_t i = 0; i < local_volumes.size(); ++i) {
        const auto& lv = local_volumes[i];
        if (!lv.active) continue;

        const auto& xf = pose[static_cast<std::size_t>(lv.bone_index)];
        const std::uint64_t lx = isqrt_round64(norm_sq_v(to_i64(xf.basis_x)));
        const std::uint64_t ly = isqrt_round64(norm_sq_v(to_i64(xf.basis_y)));
        const std::uint64_t lz = isqrt_round64(norm_sq_v(to_i64(xf.basis_z)));
        const std::uint64_t max_scale = std::max({lx, ly, lz});

        WorldVolume wv{};
        wv.kind = lv.kind;
        wv.layer_mask = lv.layer_mask;
        wv.tag = lv.tag;
        wv.priority = lv.priority;
        wv.source_index = i;

        switch (lv.kind) {
        case VolumeShapeKind::Sphere: {
            if (!sphere_valid(lv.sphere)) return QueryStatus::InvalidInput;
            if (!transform_point(xf, lv.sphere.center, wv.sphere.center)) {
                return QueryStatus::InvalidInput;
            }
            const std::int64_t sr = round_div_even(
                std::int64_t{lv.sphere.radius} * static_cast<std::int64_t>(max_scale), kFixedOne);
            if (sr < 0 || sr > kHitVolumeMaxRadius) return QueryStatus::InvalidInput;
            wv.sphere.radius = static_cast<std::int32_t>(sr);
            break;
        }
        case VolumeShapeKind::Capsule: {
            if (!capsule_valid(lv.capsule)) return QueryStatus::InvalidInput;
            if (!transform_point(xf, lv.capsule.axis.start, wv.capsule.axis.start) ||
                !transform_point(xf, lv.capsule.axis.end, wv.capsule.axis.end)) {
                return QueryStatus::InvalidInput;
            }
            const std::int64_t cr = round_div_even(
                std::int64_t{lv.capsule.radius} * static_cast<std::int64_t>(max_scale), kFixedOne);
            if (cr < 0 || cr > kHitVolumeMaxRadius) return QueryStatus::InvalidInput;
            wv.capsule.radius = static_cast<std::int32_t>(cr);
            break;
        }
        case VolumeShapeKind::Obb: {
            if (!obb_valid(lv.obb)) return QueryStatus::InvalidInput;
            // OBB requires an orthogonal world transform (non-uniform scale allowed if basis stays orthogonal).
            if (!is_orthogonal_basis(xf.basis_x, xf.basis_y, xf.basis_z)) {
                return QueryStatus::InvalidInput;
            }
            // Compose transform with OBB local frame.
            FixedTransform obb_local{};
            obb_local.translation = lv.obb.center;
            if (!normalize_to_q14(to_i64(lv.obb.axis_x), obb_local.basis_x) ||
                !normalize_to_q14(to_i64(lv.obb.axis_y), obb_local.basis_y) ||
                !normalize_to_q14(to_i64(lv.obb.axis_z), obb_local.basis_z)) {
                return QueryStatus::InvalidInput;
            }
            FixedTransform combined{};
            if (!compose_transform(xf, obb_local, combined)) {
                return QueryStatus::InvalidInput;
            }
            // Check combined basis remains orthogonal (rejects non-uniform scale combined with oblique local OBB rotation).
            if (!is_orthogonal_basis(combined.basis_x, combined.basis_y, combined.basis_z)) {
                return QueryStatus::InvalidInput;
            }
            wv.obb.center = combined.translation;
            const std::uint64_t cx_len = isqrt_round64(norm_sq_v(to_i64(combined.basis_x)));
            const std::uint64_t cy_len = isqrt_round64(norm_sq_v(to_i64(combined.basis_y)));
            const std::uint64_t cz_len = isqrt_round64(norm_sq_v(to_i64(combined.basis_z)));
            if (!normalize_to_q14(to_i64(combined.basis_x), wv.obb.axis_x) ||
                !normalize_to_q14(to_i64(combined.basis_y), wv.obb.axis_y) ||
                !normalize_to_q14(to_i64(combined.basis_z), wv.obb.axis_z)) {
                return QueryStatus::InvalidInput;
            }
            const std::int64_t hx = round_div_even(std::int64_t{lv.obb.half_extents.x} * static_cast<std::int64_t>(cx_len), kFixedOne);
            const std::int64_t hy = round_div_even(std::int64_t{lv.obb.half_extents.y} * static_cast<std::int64_t>(cy_len), kFixedOne);
            const std::int64_t hz = round_div_even(std::int64_t{lv.obb.half_extents.z} * static_cast<std::int64_t>(cz_len), kFixedOne);
            if (hx < 0 || hx > kHitVolumeMaxRadius ||
                hy < 0 || hy > kHitVolumeMaxRadius ||
                hz < 0 || hz > kHitVolumeMaxRadius) {
                return QueryStatus::InvalidInput;
            }
            wv.obb.half_extents = {static_cast<std::int32_t>(hx),
                                   static_cast<std::int32_t>(hy),
                                   static_cast<std::int32_t>(hz)};
            break;
        }
        case VolumeShapeKind::ConvexHull: {
            if (!hull_valid(lv.hull)) return QueryStatus::InvalidInput;
            if (!transform_hull(xf, lv.hull, wv.hull)) return QueryStatus::InvalidInput;
            break;
        }
        default:
            return QueryStatus::InvalidInput;
        }

        if (!world_volume_valid(wv)) return QueryStatus::InvalidInput;
        out_world[written++] = wv;
    }

    out_count = written;
    return QueryStatus::Ok;
}

QueryStatus query_overlaps(
    std::span<const WorldVolume> attackers,
    std::span<const WorldVolume> defenders,
    std::uint32_t required_mask,
    std::span<VolumeHit> out_hits,
    std::size_t& out_count) noexcept {
    out_count = 0;

    // Validate all inputs upfront so InvalidInput takes precedence over Disjoint/BufferTooSmall.
    for (const auto& a : attackers) {
        if (!world_volume_valid(a)) return QueryStatus::InvalidInput;
    }
    for (const auto& d : defenders) {
        if (!world_volume_valid(d)) return QueryStatus::InvalidInput;
    }

    std::size_t count = 0;
    for (std::size_t ai = 0; ai < attackers.size(); ++ai) {
        const auto& a = attackers[ai];
        for (std::size_t di = 0; di < defenders.size(); ++di) {
            const auto& d = defenders[di];
            const std::uint32_t common = a.layer_mask & d.layer_mask;
            if (required_mask != 0 ? ((common & required_mask) == 0) : (common == 0)) {
                continue;
            }
            const Overlap ov = overlap(a, d);
            if (ov == Overlap::Invalid) {
                out_count = 0;
                return QueryStatus::InvalidInput;
            }
            if (ov == Overlap::Overlapping) {
                if (count >= out_hits.size()) {
                    out_count = 0;
                    return QueryStatus::BufferTooSmall;
                }
                const std::int64_t prio = std::int64_t{a.priority} + std::int64_t{d.priority};
                const std::int32_t clamped_prio = static_cast<std::int32_t>(
                    std::clamp<std::int64_t>(prio,
                                             std::numeric_limits<std::int32_t>::min(),
                                             std::numeric_limits<std::int32_t>::max()));
                out_hits[count++] = VolumeHit{
                    a.source_index,
                    d.source_index,
                    a.tag,
                    d.tag,
                    clamped_prio
                };
            }
        }
    }

    // Deterministic sort: priority descending, then attacker_index ascending, then defender_index ascending.
    std::sort(out_hits.begin(), out_hits.begin() + static_cast<std::ptrdiff_t>(count),
              [](const VolumeHit& lhs, const VolumeHit& rhs) noexcept {
                  if (lhs.priority != rhs.priority) return lhs.priority > rhs.priority;
                  if (lhs.attacker_index != rhs.attacker_index) return lhs.attacker_index < rhs.attacker_index;
                  return lhs.defender_index < rhs.defender_index;
              });

    out_count = count;
    return QueryStatus::Ok;
}

QueryStatus query_rig_overlaps(
    std::span<const FixedTransform> attacker_pose,
    std::span<const AttachedVolume> attacker_volumes,
    std::span<const FixedTransform> defender_pose,
    std::span<const AttachedVolume> defender_volumes,
    std::uint32_t required_mask,
    std::span<WorldVolume> attacker_scratch,
    std::span<WorldVolume> defender_scratch,
    std::span<VolumeHit> out_hits,
    std::size_t& out_count) noexcept {
    out_count = 0;
    std::size_t a_count = 0;
    const QueryStatus a_status = bake_world_volumes(attacker_pose, attacker_volumes, attacker_scratch, a_count);
    if (a_status != QueryStatus::Ok) return a_status;

    std::size_t d_count = 0;
    const QueryStatus d_status = bake_world_volumes(defender_pose, defender_volumes, defender_scratch, d_count);
    if (d_status != QueryStatus::Ok) return d_status;

    return query_overlaps(attacker_scratch.first(a_count),
                          defender_scratch.first(d_count),
                          required_mask,
                          out_hits,
                          out_count);
}

} // namespace waterengine::geometry
