#include "waterengine/geometry/capsule.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <random>
#include <string_view>

namespace {
std::size_t allocations = 0;
}

void* operator new(std::size_t size) {
    ++allocations;
    if (void* p = std::malloc(size ? size : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace {
using namespace waterengine::geometry;
using I = std::int32_t;
constexpr I kC = kCapsuleMaxCoord;
constexpr I kR = kCapsuleMaxRadius;
constexpr auto kHit = Overlap::Overlapping;
constexpr auto kMiss = Overlap::Disjoint;
constexpr auto kBad = Overlap::Invalid;

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

void check_sc(const Sphere& s, const Capsule& c, Overlap want, int line) {
    const Capsule rev{{c.axis.end, c.axis.start}, c.radius};
    const auto ab = overlap(s, c);
    const auto ba = overlap(c, s);
    const auto rab = overlap(s, rev);
    const auto rba = overlap(rev, s);
    if (ab != want || ba != want || rab != want || rba != want) {
        std::fprintf(stderr,
                     "line=%d expected=%d actual=%d comm=%d rev=%d rev_comm=%d\n",
                     line, int(want), int(ab), int(ba), int(rab), int(rba));
        std::exit(1);
    }
    if (s.radius == 0) {
        CHECK(overlap(s.center, c) == want);
        CHECK(overlap(c, s.center) == want);
    }
}

void check_ss(const Segment& seg, const Sphere& s, Overlap want, int line) {
    const Segment rev{seg.end, seg.start};
    const auto ab = overlap(seg, s);
    const auto ba = overlap(s, seg);
    const auto rab = overlap(rev, s);
    const auto rba = overlap(s, rev);
    if (ab != want || ba != want || rab != want || rba != want) {
        std::fprintf(stderr,
                     "line=%d seg-sph expected=%d actual=%d comm=%d rev=%d rev_comm=%d\n",
                     line, int(want), int(ab), int(ba), int(rab), int(rba));
        std::exit(1);
    }
    CHECK(overlap(s, Capsule{seg, 0}) == want);
}

void check_cc(const Capsule& a, const Capsule& b, Overlap want, int line) {
    const Capsule ar{{a.axis.end, a.axis.start}, a.radius};
    const Capsule br{{b.axis.end, b.axis.start}, b.radius};
    const auto r0 = overlap(a, b);
    const auto r1 = overlap(b, a);
    const auto r2 = overlap(ar, b);
    const auto r3 = overlap(a, br);
    const auto r4 = overlap(ar, br);
    const auto r5 = overlap(br, ar);
    if (r0 != want || r1 != want || r2 != want || r3 != want || r4 != want || r5 != want) {
        std::fprintf(stderr,
                     "line=%d cap-cap expected=%d got=%d,%d,%d,%d,%d,%d\n",
                     line, int(want), int(r0), int(r1), int(r2), int(r3), int(r4), int(r5));
        std::exit(1);
    }
}

void basic_and_tangent() {
    const Capsule cap{{{-10, 0, 0}, {10, 0, 0}}, 5};

    check_sc({{0, 8, 0}, 3}, cap, kHit, __LINE__);
    check_sc({{0, 9, 0}, 3}, cap, kMiss, __LINE__);
    check_sc({{-10, 0, -8}, 3}, cap, kHit, __LINE__);
    check_sc({{-10, 0, -9}, 3}, cap, kMiss, __LINE__);

    check_sc({{13, 4, 0}, 0}, cap, kHit, __LINE__);
    check_sc({{13, 5, 0}, 0}, cap, kMiss, __LINE__);
    check_sc({{14, 3, 0}, 0}, cap, kHit, __LINE__);
    check_sc({{-15, 0, 0}, 0}, cap, kHit, __LINE__);
    check_sc({{-16, 0, 0}, 0}, cap, kMiss, __LINE__);

    check_sc({{2, 0, 0}, 0}, cap, kHit, __LINE__);
    check_sc({{2, 1, -1}, 1}, cap, kHit, __LINE__);

    const Capsule diag{{{0, 0, 0}, {30, 40, 0}}, 2};
    check_sc({{11, 23, 0}, 3}, diag, kHit, __LINE__);
    check_sc({{10, 23, 0}, 3}, diag, kMiss, __LINE__);

    const Capsule c_zero{{{0, 0, 0}, {10, 10, 0}}, 0};
    check_sc({{5, 6, 0}, 0}, c_zero, kMiss, __LINE__);
    check_sc({{5, 6, 0}, 1}, c_zero, kHit, __LINE__);
    check_sc({{5, 5, 0}, 0}, c_zero, kHit, __LINE__);
}

void degenerate() {
    const Capsule cap_pt{{{3, -4, 5}, {3, -4, 5}}, 7};
    const Sphere as_sphere{{3, -4, 5}, 7};

    const Sphere tests[] = {
        {{3, -4, 5}, 0},
        {{13, -4, 5}, 3},
        {{14, -4, 5}, 3},
        {{9, 4, 5}, 3},
        {{9, 5, 5}, 3},
        {{-100, 200, -300}, 50},
    };
    for (const auto& s : tests) {
        check_sc(s, cap_pt, overlap(s, as_sphere), __LINE__);
    }

    const Capsule pt0{{{42, -17, 9}, {42, -17, 9}}, 0};
    check_sc({{42, -17, 9}, 0}, pt0, kHit, __LINE__);
    check_sc({{42, -17, 10}, 0}, pt0, kMiss, __LINE__);
}

void invalid_and_extremes() {
    const Capsule ok_cap{{{0, 0, 0}, {10, 0, 0}}, 5};
    const Sphere ok_sph{{0, 0, 0}, 5};

    check_sc({{1000, 1000, 1000}, -1}, ok_cap, kBad, __LINE__);
    check_sc({{1000, 1000, 1000}, std::numeric_limits<I>::min()}, ok_cap, kBad, __LINE__);
    check_sc({{1000, 1000, 1000}, 1}, {{{0, 0, 0}, {10, 0, 0}}, -1}, kBad, __LINE__);
    check_sc({{1000, 1000, 1000}, 1}, {{{0, 0, 0}, {10, 0, 0}}, std::numeric_limits<I>::min()}, kBad, __LINE__);

    check_sc({{0, 0, 0}, kR + 1}, ok_cap, kBad, __LINE__);
    check_sc(ok_sph, {{{0, 0, 0}, {10, 0, 0}}, kR + 1}, kBad, __LINE__);
    check_sc({{0, 0, 0}, std::numeric_limits<I>::max()}, ok_cap, kBad, __LINE__);

    const I bad_coords[] = {kC + 1, -kC - 1, std::numeric_limits<I>::max(), std::numeric_limits<I>::min()};
    for (I bc : bad_coords) {
        check_sc({{bc, 0, 0}, 0}, ok_cap, kBad, __LINE__);
        check_sc({{0, bc, 0}, 0}, ok_cap, kBad, __LINE__);
        check_sc({{0, 0, bc}, 0}, ok_cap, kBad, __LINE__);
        check_sc(ok_sph, {{{bc, 0, 0}, {0, 0, 0}}, 0}, kBad, __LINE__);
        check_sc(ok_sph, {{{0, bc, 0}, {0, 0, 0}}, 0}, kBad, __LINE__);
        check_sc(ok_sph, {{{0, 0, bc}, {0, 0, 0}}, 0}, kBad, __LINE__);
        check_sc(ok_sph, {{{0, 0, 0}, {bc, 0, 0}}, 0}, kBad, __LINE__);
        check_sc(ok_sph, {{{0, 0, 0}, {0, bc, 0}}, 0}, kBad, __LINE__);
        check_sc(ok_sph, {{{0, 0, 0}, {0, 0, bc}}, 0}, kBad, __LINE__);
    }

    const Capsule max_diag{{{-kC, -kC, -kC}, {kC, kC, kC}}, kR};
    check_sc({{0, 0, 0}, kR}, max_diag, kHit, __LINE__);
    check_sc({{kC, -kC, kC}, kR}, max_diag, kHit, __LINE__);
    // dist^2 = (8/3) * kC^2, sqrt(8/3) * 10^8 ~= 163,299,316.1855.
    const Capsule diag_exact{{{-kC, -kC, -kC}, {kC, kC, kC}}, 100'000'000};
    check_sc({{kC, -kC, -kC}, 63'299'316}, diag_exact, kMiss, __LINE__);
    check_sc({{kC, -kC, -kC}, 63'299'317}, diag_exact, kHit, __LINE__);
}

void properties_and_allocations() {
    std::mt19937_64 rng(0x57454237ull); // "WEB7"
    auto rand_range = [&](I lo, I hi) -> I {
        const std::uint64_t span = static_cast<std::uint64_t>(std::int64_t{hi} - lo) + 1ull;
        return static_cast<I>(std::int64_t{lo} + static_cast<std::int64_t>(rng() % span));
    };

    const std::size_t before = allocations;
    std::uint64_t hash = 14695981039346656037ull;
    auto mix = [&](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ull;
    };

    std::size_t hits = 0;
    constexpr int kCases = 50000;
    for (int i = 0; i < kCases; ++i) {
        const I lim = (i % 3 == 0) ? kC : (i % 3 == 1 ? 500 : 20);
        const I rlim = (i % 3 == 0) ? kR : (i % 3 == 1 ? 200 : 10);
        const Sphere s{{rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)},
                       rand_range(0, rlim)};
        const Capsule c{{{rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)},
                         {rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)}},
                        rand_range(0, rlim)};
        const Overlap r1 = overlap(s, c);
        const Overlap r2 = overlap(c, s);
        const Overlap r3 = overlap(s, Capsule{{c.axis.end, c.axis.start}, c.radius});
        CHECK(r1 == r2 && r1 == r3);
        CHECK(r1 != kBad);
        if (r1 == kHit) ++hits;
        mix(static_cast<std::uint64_t>(r1));
    }

    const std::size_t delta = allocations - before;
    std::printf("seed=57454237 cases=%d hits=%zu allocations=%zu fingerprint=%016llx\n",
                kCases, hits, delta, static_cast<unsigned long long>(hash));
    CHECK(delta == 0);
}

void segment_sphere() {
    const Segment seg{{-10, 0, 0}, {10, 0, 0}};
    check_ss(seg, {{0, 5, 0}, 5}, kHit, __LINE__);
    check_ss(seg, {{0, 6, 0}, 5}, kMiss, __LINE__);
    check_ss(seg, {{13, 4, 0}, 5}, kHit, __LINE__);
    check_ss(seg, {{13, 5, 0}, 5}, kMiss, __LINE__);
    check_ss({{4, 4, 4}, {4, 4, 4}}, {{7, 8, 4}, 5}, kHit, __LINE__);
    check_ss({{4, 4, 4}, {4, 4, 4}}, {{7, 8, 4}, 4}, kMiss, __LINE__);

    // Invalid precedence over separation.
    check_ss({{0, 0, 0}, {10, 0, 0}}, {{1000, 1000, 1000}, -1}, kBad, __LINE__);
    check_ss({{kC + 1, 0, 0}, {0, 0, 0}}, {{0, 0, 0}, 10}, kBad, __LINE__);
    check_ss({{0, 0, 0}, {0, 0, 0}}, {{0, 0, 0}, kR + 1}, kBad, __LINE__);
}

void capsule_capsule() {
    // 1. Skew orthogonal segments: X-axis [-10..10] at z=0 vs Y-axis [-10..10] at z=10.
    // Exact interior closest distance = 10 at (0,0,0) and (0,0,10).
    const Capsule cx{{{-10, 0, 0}, {10, 0, 0}}, 4};
    const Capsule cy{{{0, -10, 10}, {0, 10, 10}}, 6};
    const Capsule cy_miss{{{0, -10, 10}, {0, 10, 10}}, 5};
    check_cc(cx, cy, kHit, __LINE__);
    check_cc(cx, cy_miss, kMiss, __LINE__);

    // 2. Non-orthogonal skew segments with rational interior distance:
    // s1: (0,0,0) -> (10,10,0), d1 = (10,10,0)
    // s2: (10,0,7) -> (0,10,7), d2 = (-10,10,0) -> cross at (5,5,0) & (5,5,7), dist = 7.
    check_cc({{{0, 0, 0}, {10, 10, 0}}, 3}, {{{10, 0, 7}, {0, 10, 7}}, 4}, kHit, __LINE__);
    check_cc({{{0, 0, 0}, {10, 10, 0}}, 3}, {{{10, 0, 8}, {0, 10, 8}}, 4}, kMiss, __LINE__);

    // 3. Skew lines whose closest points lie OUTSIDE segment bounds (constrained to endpoint):
    // s1: (0,0,0) -> (10,0,0), s2: (20,5,0) -> (20,15,0) -> closest pair is (10,0,0)-(20,5,0), dist^2 = 125.
    // 11^2 = 121 < 125 < 144 = 12^2.
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 5}, {{{20, 5, 0}, {20, 15, 0}}, 6}, kMiss, __LINE__);
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 6}, {{{20, 5, 0}, {20, 15, 0}}, 6}, kHit, __LINE__);

    // 4. Parallel overlapping in projection (side-by-side).
    check_cc({{{-10, 0, 0}, {10, 0, 0}}, 3}, {{{-5, 8, 0}, {15, 8, 0}}, 5}, kHit, __LINE__);
    check_cc({{{-10, 0, 0}, {10, 0, 0}}, 3}, {{{-5, 9, 0}, {15, 9, 0}}, 5}, kMiss, __LINE__);

    // 5. Parallel disjoint in projection (endpoint-to-endpoint 3-4-5).
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 2}, {{{13, 4, 0}, {23, 4, 0}}, 3}, kHit, __LINE__);
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 2}, {{{13, 5, 0}, {23, 5, 0}}, 3}, kMiss, __LINE__);

    // 6. Collinear touching, overlapping, and separated by 1.
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 2}, {{{15, 0, 0}, {25, 0, 0}}, 3}, kHit, __LINE__);
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 2}, {{{16, 0, 0}, {25, 0, 0}}, 3}, kMiss, __LINE__);
    check_cc({{{0, 0, 0}, {10, 0, 0}}, 0}, {{{5, 0, 0}, {15, 0, 0}}, 0}, kHit, __LINE__);

    // 7. Zero-length capsules (both degenerate = sphere-sphere, one degenerate = sphere-capsule).
    check_cc({{{0, 0, 0}, {0, 0, 0}}, 4}, {{{3, 4, 0}, {3, 4, 0}}, 1}, kHit, __LINE__);
    check_cc({{{0, 0, 0}, {0, 0, 0}}, 4}, {{{3, 5, 0}, {3, 5, 0}}, 1}, kMiss, __LINE__);
    check_cc({{{0, 0, 0}, {0, 0, 0}}, 3}, cx, kHit, __LINE__);
    check_cc({{{0, 8, 0}, {0, 8, 0}}, 3}, cx, kMiss, __LINE__);

    // 8. Coplanar intersecting zero-radius segments.
    check_cc({{{-10, -10, 5}, {10, 10, 5}}, 0}, {{{-10, 10, 5}, {10, -10, 5}}, 0}, kHit, __LINE__);
    check_cc({{{-10, -10, 5}, {10, 10, 5}}, 0}, {{{-10, 10, 6}, {10, -10, 6}}, 0}, kMiss, __LINE__);
}

void capsule_extremes() {
    const Capsule ok{{{0, 0, 0}, {10, 0, 0}}, 5};

    // Invalid precedence.
    check_cc(ok, {{{1000, 1000, 1000}, {1010, 1000, 1000}}, -1}, kBad, __LINE__);
    check_cc(ok, {{{0, 0, 0}, {10, 0, 0}}, kR + 1}, kBad, __LINE__);
    check_cc({{{kC + 1, 0, 0}, {0, 0, 0}}, 0}, ok, kBad, __LINE__);
    check_cc(ok, {{{0, 0, 0}, {0, -kC - 1, 0}}, 0}, kBad, __LINE__);

    // Extreme skew capsules spanning full [-kC, kC] box to stress U192 arithmetic:
    // s1: (-kC, -kC, -kC) -> (kC, kC, -kC)  (diagonal on z = -kC)
    // s2: (-kC,  kC,  kC) -> (kC, -kC, kC)  (anti-diagonal on z = +kC)
    // Closest points are (0,0,-kC) and (0,0,+kC), exact distance = 2*kC = 200,000,000!
    // radius_sum = 2*kC -> Hit, radius_sum = 2*kC - 1 -> Miss!
    const Segment s1{{-kC, -kC, -kC}, {kC, kC, -kC}};
    const Segment s2{{-kC, kC, kC}, {kC, -kC, kC}};
    check_cc({s1, kR}, {s2, kR}, kHit, __LINE__);
    check_cc({s1, kR}, {s2, kR - 1}, kMiss, __LINE__);

    // Max-magnitude 3D non-orthogonal skew pair (maximal |r . (d1 x d2)| near 2^86):
    // d1 = (2kC, 2kC, 0), d2 = (2kC, 0, 2kC), n = (4kC^2, -4kC^2, -4kC^2), ||n||^2 = 48*kC^4.
    // s1: (-kC, -kC, -kC) -> (kC, kC, -kC)
    // s2: (-kC,  kC, -kC) -> (kC, kC,  kC)
    // r = (0, -2kC, 0), r . n = 8*kC^3, (r.n)^2 / ||n||^2 = 64/48 * kC^2 = (4/3) * kC^2.
    // Note: s* = (b*f - c*e)/delta: a = 8kC^2, e = 8kC^2, b = 4kC^2, c = -4kC^2, f = 0, delta = 48kC^4
    // => s* = 32/48 = 2/3, t* = 16/48 = 1/3 (both strictly in (0, 1)!).
    // sqrt(4/3) * 10^8 ~= 115,470,053.8379 -> sum 115,470,053 misses, 115,470,054 hits!
    const Segment skew1{{-kC, -kC, -kC}, {kC, kC, -kC}};
    const Segment skew2{{-kC, kC, -kC}, {kC, kC, kC}};
    check_cc({skew1, 100'000'000}, {skew2, 15'470'053}, kMiss, __LINE__);
    check_cc({skew1, 100'000'000}, {skew2, 15'470'054}, kHit, __LINE__);
}

void capsule_properties() {
    std::mt19937_64 rng(0x5745427Bull); // "WEB7b"
    auto rand_range = [&](I lo, I hi) -> I {
        const std::uint64_t span = static_cast<std::uint64_t>(std::int64_t{hi} - lo) + 1ull;
        return static_cast<I>(std::int64_t{lo} + static_cast<std::int64_t>(rng() % span));
    };

    const std::size_t before = allocations;
    std::uint64_t hash = 14695981039346656037ull;
    auto mix = [&](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ull;
    };

    std::size_t hits = 0;
    constexpr int kCases = 50000;
    for (int i = 0; i < kCases; ++i) {
        const I lim = (i % 4 == 0) ? kC : (i % 4 == 1 ? 1000 : (i % 4 == 2 ? 50 : 10));
        const I rlim = (i % 4 == 0) ? kR : (i % 4 == 1 ? 300 : (i % 4 == 2 ? 15 : 4));
        const Capsule a{{{rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)},
                         {rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)}},
                        rand_range(0, rlim)};
        Capsule b{{{rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)},
                   {rand_range(-lim, lim), rand_range(-lim, lim), rand_range(-lim, lim)}},
                  rand_range(0, rlim)};
        if (i % 11 == 0) {
            // Force parallel axis.
            const I dx = a.axis.end.x - a.axis.start.x;
            const I dy = a.axis.end.y - a.axis.start.y;
            const I dz = a.axis.end.z - a.axis.start.z;
            b.axis.end = {
                std::clamp<I>(static_cast<I>(std::clamp<std::int64_t>(std::int64_t{b.axis.start.x} + dx, -kC, kC)), -kC, kC),
                std::clamp<I>(static_cast<I>(std::clamp<std::int64_t>(std::int64_t{b.axis.start.y} + dy, -kC, kC)), -kC, kC),
                std::clamp<I>(static_cast<I>(std::clamp<std::int64_t>(std::int64_t{b.axis.start.z} + dz, -kC, kC)), -kC, kC),
            };
        }
        const Overlap r0 = overlap(a, b);
        const Overlap r1 = overlap(b, a);
        const Overlap r2 = overlap(Capsule{{a.axis.end, a.axis.start}, a.radius}, b);
        CHECK(r0 == r1 && r0 == r2 && r0 != kBad);
        if (r0 == kHit) ++hits;
        mix(static_cast<std::uint64_t>(r0));
    }

    const std::size_t delta = allocations - before;
    std::printf("seed=5745427b cases=%d hits=%zu allocations=%zu fingerprint=%016llx\n",
                kCases, hits, delta, static_cast<unsigned long long>(hash));
    CHECK(delta == 0);
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view suite = argc > 1 ? argv[1] : "all";
    auto run = [&](std::string_view name, void (*fn)()) {
        if (suite == "all" || suite == name) fn();
    };
    run("basic_and_tangent", basic_and_tangent);
    run("degenerate", degenerate);
    run("invalid_and_extremes", invalid_and_extremes);
    run("properties", properties_and_allocations);
    run("segment_sphere", segment_sphere);
    run("capsule_capsule", capsule_capsule);
    run("capsule_extremes", capsule_extremes);
    run("capsule_properties", capsule_properties);
    return 0;
}
