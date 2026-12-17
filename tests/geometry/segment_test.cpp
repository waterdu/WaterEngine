#include "waterengine/geometry/segment.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <random>
#include <string_view>

namespace {
using namespace waterengine::geometry;
using I = std::int32_t;
constexpr I lo = std::numeric_limits<I>::min();
constexpr I hi = std::numeric_limits<I>::max();
constexpr auto hit = Overlap::Overlapping;
constexpr auto miss = Overlap::Disjoint;
constexpr auto bad = Overlap::Invalid;
constexpr Aabb box{{-10, -10, -10}, {10, 10, 10}};

void check(const Segment& seg, const Aabb& b, Overlap want, int line, int trial = -1) {
    const Segment rev{seg.end, seg.start};
    const auto ab = overlap(seg, b);
    const auto ba = overlap(b, seg);
    const auto rab = overlap(rev, b);
    const auto rba = overlap(b, rev);
    if (ab != want || ba != want || rab != want || rba != want) {
        std::fprintf(stderr,
                     "line=%d trial=%d expected=%d actual=%d comm=%d rev=%d rev_comm=%d\n",
                     line, trial, int(want), int(ab), int(ba), int(rab), int(rba));
        std::exit(1);
    }
}

void basic() {
    // Pass through box in positive and negative directions.
    check({{-20, -20, -20}, {20, 20, 20}}, box, hit, __LINE__);
    check({{20, -15, 5}, {-20, 15, -5}}, box, hit, __LINE__);

    // Start inside, end outside; both inside.
    check({{0, 0, 0}, {50, 60, 70}}, box, hit, __LINE__);
    check({{-10, 10, -10}, {-100, 100, -100}}, box, hit, __LINE__);
    check({{-5, -5, -5}, {5, 5, 5}}, box, hit, __LINE__);

    // Completely outside.
    check({{-30, -30, -30}, {-20, -15, -11}}, box, miss, __LINE__);
    check({{11, -10, -10}, {20, 10, 10}}, box, miss, __LINE__);

    // Only infinite line / ray extension intersects box (t < 0 or t > 1).
    check({{-30, 0, 0}, {-11, 0, 0}}, box, miss, __LINE__);
    check({{11, 0, 0}, {30, 0, 0}}, box, miss, __LINE__);
    check({{-30, -30, -30}, {-11, -11, -11}}, box, miss, __LINE__);
    check({{11, 11, 11}, {30, 30, 30}}, box, miss, __LINE__);
    // Two slabs overlap in [0, 1] while the third overlaps only for t > 1.
    check({{0, 0, -20}, {0, 0, -11}}, box, miss, __LINE__);
    check({{-5, -5, -20}, {5, 5, -11}}, box, miss, __LINE__);

    // Off-by-one unit around face, edge, corner, and exact rational slope.
    check({{-20, 0, 0}, {-10, 0, 0}}, box, hit, __LINE__);
    check({{-20, 0, 0}, {-11, 0, 0}}, box, miss, __LINE__);
    check({{0, 20, 0}, {20, 0, 0}}, box, hit, __LINE__);  // hits edge (10,10,0) at t=1/2
    check({{0, 21, 0}, {20, 1, 0}}, box, miss, __LINE__); // shifted +1 in y
    check({{0, 20, 20}, {20, 0, 0}}, box, hit, __LINE__); // hits corner (10,10,10) at t=1/2
    check({{0, 20, 21}, {20, 0, 1}}, box, miss, __LINE__); // shifted +1 in z
    // Rational slope: (0,0,0)->(7,11,13) at x=3 has y=33/7 in (4,5), z=39/7 in (5,6).
    check({{0, 0, 0}, {7, 11, 13}}, Aabb{{3, 4, 5}, {3, 5, 6}}, hit, __LINE__);
    check({{0, 0, 0}, {7, 11, 13}}, Aabb{{3, 5, 5}, {3, 5, 6}}, miss, __LINE__);
    // High-denominator near miss: 1000000/1000003 != 1.
    check({{0, 0, 0}, {1000000, 1000000, 0}}, Aabb{{1000000, 1000000, 0}, {1000000, 1000000, 0}},
          hit, __LINE__);
    check({{0, 0, 0}, {1000003, 1000000, 0}}, Aabb{{1000000, 1000000, 0}, {1000000, 1000000, 0}},
          miss, __LINE__);
}

void tangent() {
    // Face tangency at t=0, t=1, and interior t in (0, 1).
    check({{10, 0, 0}, {20, 5, 5}}, box, hit, __LINE__);
    check({{20, 5, 5}, {10, 0, 0}}, box, hit, __LINE__);
    check({{10, -20, 0}, {10, 20, 0}}, box, hit, __LINE__);
    check({{11, -20, 0}, {11, 20, 0}}, box, miss, __LINE__);

    // Edge tangency at interior t and endpoint.
    check({{10, 10, -20}, {10, 10, 20}}, box, hit, __LINE__);
    check({{10, 11, -20}, {10, 11, 20}}, box, miss, __LINE__);
    check({{0, 20, 5}, {20, 0, 5}}, box, hit, __LINE__);
    check({{0, 21, 5}, {20, 1, 5}}, box, miss, __LINE__);

    // Corner tangency at endpoint and interior t.
    check({{10, 10, 10}, {20, 20, 20}}, box, hit, __LINE__);
    check({{11, 10, 10}, {20, 20, 20}}, box, miss, __LINE__);
    check({{5, 15, 10}, {15, 5, 10}}, box, hit, __LINE__);
    check({{5, 15, 11}, {15, 5, 11}}, box, miss, __LINE__);

    // Collinear along edge: touching vs separated by 1.
    check({{10, 10, -30}, {10, 10, -10}}, box, hit, __LINE__);
    check({{10, 10, -30}, {10, 10, -11}}, box, miss, __LINE__);
}

void degenerate() {
    // Point box (0D).
    const Aabb pt{{3, 6, 9}, {3, 6, 9}};
    check({{0, 0, 0}, {9, 18, 27}}, pt, hit, __LINE__);  // t = 1/3
    check({{0, 0, 0}, {9, 18, 28}}, pt, miss, __LINE__); // misses z by 1/3
    check({{3, 6, 9}, {3, 6, 9}}, pt, hit, __LINE__);
    check({{3, 6, 8}, {3, 6, 8}}, pt, miss, __LINE__);

    // Segment box (1D along X).
    const Aabb seg_box{{-5, 0, 0}, {5, 0, 0}};
    check({{0, -5, 0}, {0, 5, 0}}, seg_box, hit, __LINE__);
    check({{0, -5, 1}, {0, 5, 1}}, seg_box, miss, __LINE__);
    check({{-10, 0, 0}, {-5, 0, 0}}, seg_box, hit, __LINE__);
    check({{-10, 0, 0}, {-6, 0, 0}}, seg_box, miss, __LINE__);

    // Flat plane box (2D in XY plane, z=0).
    const Aabb plane{{-5, -5, 0}, {5, 5, 0}};
    check({{0, 0, -5}, {0, 0, 5}}, plane, hit, __LINE__);
    check({{-10, 0, 0}, {10, 0, 0}}, plane, hit, __LINE__);
    check({{-10, 0, 1}, {10, 0, 1}}, plane, miss, __LINE__);
    check({{0, 10, -5}, {10, 0, 5}}, plane, hit, __LINE__);  // pierces corner (5,5,0) at t=1/2
    check({{0, 11, -5}, {10, 1, 5}}, plane, miss, __LINE__); // misses corner by 1
}

void parallel_and_point() {
    // Zero-length segments.
    check({{0, 0, 0}, {0, 0, 0}}, box, hit, __LINE__);
    check({{-10, 10, -10}, {-10, 10, -10}}, box, hit, __LINE__);
    check({{-11, 10, -10}, {-11, 10, -10}}, box, miss, __LINE__);
    check({{-10, 11, -10}, {-10, 11, -10}}, box, miss, __LINE__);
    check({{-10, 10, -11}, {-10, 10, -11}}, box, miss, __LINE__);
    check(Segment{}, Aabb{}, hit, __LINE__);

    // Parallel to 2 axes (moving along 1 axis).
    check({{-20, 10, -10}, {20, 10, -10}}, box, hit, __LINE__);
    check({{-20, 11, -10}, {20, 11, -10}}, box, miss, __LINE__);
    check({{5, -20, 5}, {5, -10, 5}}, box, hit, __LINE__);
    check({{5, -20, 5}, {5, -11, 5}}, box, miss, __LINE__);
    check({{-10, -10, 10}, {-10, -10, 20}}, box, hit, __LINE__);
    check({{-10, -10, 11}, {-10, -10, 20}}, box, miss, __LINE__);

    // Parallel to 1 axis (moving in 2 axes).
    check({{-20, -20, 10}, {20, 20, 10}}, box, hit, __LINE__);
    check({{-20, -20, 11}, {20, 20, 11}}, box, miss, __LINE__);
    check({{-10, -20, -20}, {-10, 20, 20}}, box, hit, __LINE__);
    check({{-11, -20, -20}, {-11, 20, 20}}, box, miss, __LINE__);
}

void invalid() {
    const Segment disjoint{{100, 100, 100}, {200, 200, 200}};
    const Segment overlapping{{-100, -100, -100}, {100, 100, 100}};
    const Segment zero{{0, 0, 0}, {0, 0, 0}};
    const Segment extreme{{lo, lo, lo}, {hi, hi, hi}};
    for (auto min_pt : {Point3{1, 0, 0}, Point3{0, 1, 0}, Point3{0, 0, 1}, Point3{hi, hi, hi}}) {
        const Aabb invalid_box{min_pt, {0, 0, 0}};
        check(disjoint, invalid_box, bad, __LINE__);
        check(overlapping, invalid_box, bad, __LINE__);
        check(zero, invalid_box, bad, __LINE__);
        check(extreme, invalid_box, bad, __LINE__);
    }
    check(extreme, Aabb{{lo + 1, lo, lo}, {lo, hi, hi}}, bad, __LINE__);
    check(extreme, Aabb{{hi, hi, hi}, {lo, lo, lo}}, bad, __LINE__);
}

void extremes() {
    // Full int32_t span diagonal (delta = 2^32 - 1 on all 3 axes).
    const Segment full_diag{{lo, lo, lo}, {hi, hi, hi}};
    check(full_diag, Aabb{{0, 0, 0}, {0, 0, 0}}, hit, __LINE__);
    check(full_diag, Aabb{{0, 0, 1}, {0, 0, 1}}, miss, __LINE__);
    check(full_diag, Aabb{{lo, lo, lo}, {lo, lo, lo}}, hit, __LINE__);
    check(full_diag, Aabb{{hi, hi, hi}, {hi, hi, hi}}, hit, __LINE__);
    check(full_diag, Aabb{{lo, lo, lo}, {hi, hi, hi}}, hit, __LINE__);
    check(full_diag, Aabb{{hi, hi, hi - 1}, {hi, hi, hi - 1}}, miss, __LINE__);

    // Max-product cross-multiplication test:
    // delta_x = M = 2^32 - 1, delta_y = M - 1 = 2^32 - 2.
    // Box at x = hi - 1 gives t_x = (M - 1) / M.
    // Box at y = hi - 2 gives t_y = (M - 2) / (M - 1).
    // (M - 1)^2 - M*(M - 2) = 1, so t_x > t_y by 1 / (M*(M - 1)) ~ 5.4e-20.
    // Double precision cannot distinguish these; exact uint64_t cross-product can.
    const Segment max_prod{{lo, lo, lo}, {hi, hi - 1, lo}};
    check(max_prod, Aabb{{hi - 1, hi - 2, lo}, {hi - 1, hi - 2, lo}}, miss, __LINE__);
    check(max_prod, Aabb{{hi - 1, hi - 2, lo}, {hi - 1, hi - 1, lo}}, hit, __LINE__);
    // Same with opposite-sign max deltas (delta_x = -M, delta_y = -(M - 1)).
    const Segment max_prod_neg{{hi, hi, hi}, {lo, lo + 1, hi}};
    check(max_prod_neg, Aabb{{lo + 1, lo + 2, hi}, {lo + 1, lo + 2, hi}}, miss, __LINE__);
    check(max_prod_neg, Aabb{{lo + 1, lo + 1, hi}, {lo + 1, lo + 2, hi}}, hit, __LINE__);

    // Extreme point segments & extreme separation by 1 unit.
    check({{lo, lo, lo}, {lo, lo, lo}}, Aabb{{lo, lo, lo}, {lo, lo, lo}}, hit, __LINE__);
    check({{lo, lo, lo}, {lo, lo, lo}}, Aabb{{lo + 1, lo, lo}, {hi, hi, hi}}, miss, __LINE__);
    check({{hi, hi, hi}, {hi, hi, hi}}, Aabb{{lo, lo, lo}, {hi - 1, hi, hi}}, miss, __LINE__);
    // Only extension hits at extreme coordinates.
    check({{lo, lo, lo}, {0, 0, 0}}, Aabb{{1, 1, 1}, {hi, hi, hi}}, miss, __LINE__);
    check({{lo, lo, lo}, {1, 1, 1}}, Aabb{{1, 1, 1}, {hi, hi, hi}}, hit, __LINE__);
}

Point3 shift(Point3 p, Point3 d) { return {p.x + d.x, p.y + d.y, p.z + d.z}; }
Segment shift(Segment s, Point3 d) { return {shift(s.start, d), shift(s.end, d)}; }
Aabb shift(Aabb b, Point3 d) { return {shift(b.min, d), shift(b.max, d)}; }

// Independent bounded-domain oracle using 3D Separating Axis Theorem (SAT)
// scaled by 2 to remain exact in int64_t without sharing slab-clipping logic.
std::int64_t iabs64(std::int64_t v) { return v < 0 ? -v : v; }

Overlap sat_oracle(const Segment& s, const Aabb& b) {
    const std::int64_t px = (std::int64_t{s.start.x} + s.end.x) - (std::int64_t{b.min.x} + b.max.x);
    const std::int64_t py = (std::int64_t{s.start.y} + s.end.y) - (std::int64_t{b.min.y} + b.max.y);
    const std::int64_t pz = (std::int64_t{s.start.z} + s.end.z) - (std::int64_t{b.min.z} + b.max.z);

    const std::int64_t ux = std::int64_t{s.end.x} - s.start.x;
    const std::int64_t uy = std::int64_t{s.end.y} - s.start.y;
    const std::int64_t uz = std::int64_t{s.end.z} - s.start.z;

    const std::int64_t ex = std::int64_t{b.max.x} - b.min.x;
    const std::int64_t ey = std::int64_t{b.max.y} - b.min.y;
    const std::int64_t ez = std::int64_t{b.max.z} - b.min.z;

    const std::int64_t aux = iabs64(ux);
    const std::int64_t auy = iabs64(uy);
    const std::int64_t auz = iabs64(uz);

    if (iabs64(px) > ex + aux) return miss;
    if (iabs64(py) > ey + auy) return miss;
    if (iabs64(pz) > ez + auz) return miss;

    if (iabs64(py * uz - pz * uy) > ey * auz + ez * auy) return miss;
    if (iabs64(pz * ux - px * uz) > ez * aux + ex * auz) return miss;
    if (iabs64(px * uy - py * ux) > ex * auy + ey * aux) return miss;

    return hit;
}

void properties() {
    std::mt19937 rng(0x57454236u);
    auto coord = [&](int span) { return I(rng() % unsigned(2 * span + 1)) - span; };
    auto point = [&](int span) { return Point3{coord(span), coord(span), coord(span)}; };
    auto make_box = [&](int span) {
        const auto p = point(span), q = point(span);
        return Aabb{{std::min(p.x, q.x), std::min(p.y, q.y), std::min(p.z, q.z)},
                    {std::max(p.x, q.x), std::max(p.y, q.y), std::max(p.z, q.z)}};
    };

    std::uint64_t fingerprint = 0;
    std::uint64_t hits = 0;
    for (int i = 0; i < 60000; ++i) {
        // Mix tight boxes (to stress tangency/degenerate/off-by-one) and wider boxes.
        const int span = (i % 4 == 0) ? 12 : 40000;
        const Segment seg{point(span), point(span)};
        const Aabb b = make_box(span);
        const Overlap expected = sat_oracle(seg, b);
        if (expected == hit) ++hits;

        for (auto delta : {Point3{}, point(40000), Point3{hi - 40000, lo + 40000, hi - 40000}}) {
            check(shift(seg, delta), shift(b, delta), expected, __LINE__, i);
        }
        fingerprint = fingerprint * 131u + unsigned(expected);
    }
    std::printf("seed=57454236 cases=60000 hits=%llu queries=720000 fingerprint=%llx\n",
                static_cast<unsigned long long>(hits),
                static_cast<unsigned long long>(fingerprint));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view suite = argv[1];
    if (suite == "basic") basic();
    else if (suite == "tangent") tangent();
    else if (suite == "degenerate") degenerate();
    else if (suite == "parallel_and_point") parallel_and_point();
    else if (suite == "invalid") invalid();
    else if (suite == "extremes") extremes();
    else if (suite == "properties") properties();
    else return 2;
}
