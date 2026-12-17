#include "waterengine/geometry/segment_cast.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <random>
#include <string_view>
#include <vector>

namespace {
std::size_t allocations = 0;
}

// Single-threaded test executable: count ordinary heap allocations after setup.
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
constexpr I kMin = std::numeric_limits<I>::min();
constexpr I kMax = std::numeric_limits<I>::max();
constexpr std::uint64_t kMaxDen = 0xFFFFFFFFull; // 2^32 - 1

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

void check_hit(const Segment& seg, const Aabb& box, Overlap want_status,
               std::uint64_t want_num, std::uint64_t want_den, int line) {
    const SegmentHit h = cast_segment(seg, box);
    if (h.status != want_status) {
        std::fprintf(stderr, "line=%d status expected=%d actual=%d\n",
                     line, int(want_status), int(h.status));
        std::exit(1);
    }
    if (h.t_den == 0 || h.t_den > kMaxDen || h.t_num > h.t_den) {
        std::fprintf(stderr, "line=%d invalid fraction %llu/%llu\n",
                     line, static_cast<unsigned long long>(h.t_num),
                     static_cast<unsigned long long>(h.t_den));
        std::exit(1);
    }
    if (want_status == Overlap::Overlapping) {
        if (h.t_num * want_den != want_num * h.t_den) {
            std::fprintf(stderr, "line=%d t expected=%llu/%llu actual=%llu/%llu\n",
                         line,
                         static_cast<unsigned long long>(want_num),
                         static_cast<unsigned long long>(want_den),
                         static_cast<unsigned long long>(h.t_num),
                         static_cast<unsigned long long>(h.t_den));
            std::exit(1);
        }
    } else {
        if (h.t_num != 0 || h.t_den != 1) {
            std::fprintf(stderr, "line=%d non-hit fraction %llu/%llu\n",
                         line, static_cast<unsigned long long>(h.t_num),
                         static_cast<unsigned long long>(h.t_den));
            std::exit(1);
        }
    }
    // Must always agree with B6 overlap().
    CHECK(overlap(seg, box) == h.status);
}

void basic() {
    const Aabb box{{-10, -10, -10}, {10, 10, 10}};

    // Entry at t = 1/4 along +X.
    check_hit({{-20, 0, 0}, {20, 0, 0}}, box, Overlap::Overlapping, 1, 4, __LINE__);
    // Reversed segment enters at x = 10 -> t = 1/4 as well.
    check_hit({{20, 0, 0}, {-20, 0, 0}}, box, Overlap::Overlapping, 1, 4, __LINE__);

    // Start strictly inside or on boundary -> exact 0/1.
    const SegmentHit inside = cast_segment({{0, 0, 0}, {50, 60, 70}}, box);
    CHECK(inside.status == Overlap::Overlapping && inside.t_num == 0 && inside.t_den == 1);
    const SegmentHit on_face = cast_segment({{-10, 5, -5}, {20, 5, -5}}, box);
    CHECK(on_face.status == Overlap::Overlapping && on_face.t_num == 0 && on_face.t_den == 1);

    // Entry at endpoint t = 1 -> canonical 1/1.
    const SegmentHit at_end = cast_segment({{-20, 0, 0}, {-10, 0, 0}}, box);
    CHECK(at_end.status == Overlap::Overlapping && at_end.t_num == 1 && at_end.t_den == 1);

    // Off-by-one miss.
    check_hit({{-20, 0, 0}, {-11, 0, 0}}, box, Overlap::Disjoint, 0, 1, __LINE__);

    // 3D diagonal entry determined by latest slab (Z enters at 3/7, X at 2/7, Y at 1/7).
    const Aabb target{{2, 1, 3}, {6, 6, 6}};
    check_hit({{0, 0, 0}, {7, 7, 7}}, target, Overlap::Overlapping, 3, 7, __LINE__);

    // Negative direction along multiple axes.
    check_hit({{10, 10, 10}, {0, 0, 0}}, Aabb{{0, 0, 0}, {7, 8, 9}},
              Overlap::Overlapping, 3, 10, __LINE__);
}

void tangent_and_degenerate() {
    const Aabb box{{-10, -10, -10}, {10, 10, 10}};

    // Edge tangency at t = 1/2.
    check_hit({{0, 20, 0}, {20, 0, 0}}, box, Overlap::Overlapping, 1, 2, __LINE__);
    // Corner tangency at t = 1/2.
    check_hit({{0, 20, 20}, {20, 0, 0}}, box, Overlap::Overlapping, 1, 2, __LINE__);
    // Tangency along face from t = 1/4 to 3/4.
    check_hit({{10, -20, 0}, {10, 20, 0}}, box, Overlap::Overlapping, 1, 4, __LINE__);
    // Zero-length segment inside vs outside.
    check_hit({{10, -10, 0}, {10, -10, 0}}, box, Overlap::Overlapping, 0, 1, __LINE__);
    check_hit({{11, 0, 0}, {11, 0, 0}}, box, Overlap::Disjoint, 0, 1, __LINE__);

    // 0D point box.
    const Aabb pt{{3, 6, 9}, {3, 6, 9}};
    check_hit({{0, 0, 0}, {9, 18, 27}}, pt, Overlap::Overlapping, 1, 3, __LINE__);
    check_hit({{0, 0, 0}, {9, 18, 28}}, pt, Overlap::Disjoint, 0, 1, __LINE__);

    // 1D line box.
    const Aabb line_box{{-5, 0, 0}, {5, 0, 0}};
    check_hit({{0, -10, 0}, {0, 10, 0}}, line_box, Overlap::Overlapping, 1, 2, __LINE__);

    // 2D flat plane box.
    const Aabb plane{{-5, -5, 0}, {5, 5, 0}};
    check_hit({{0, 0, -2}, {0, 0, 8}}, plane, Overlap::Overlapping, 1, 5, __LINE__);
}

void invalid_and_extremes() {
    // Invalid box takes precedence over separation on other axes.
    const Aabb bad_x{{1, 0, 0}, {0, 10, 10}};
    const Aabb bad_y{{0, 5, 0}, {10, 4, 10}};
    const Aabb bad_z{{0, 0, kMax}, {10, 10, kMin}};
    check_hit({{-100, -100, -100}, {-50, -50, -50}}, bad_x, Overlap::Invalid, 0, 1, __LINE__);
    check_hit({{0, 0, 0}, {0, 0, 0}}, bad_y, Overlap::Invalid, 0, 1, __LINE__);
    check_hit({{kMin, kMin, kMin}, {kMax, kMax, kMax}}, bad_z, Overlap::Invalid, 0, 1, __LINE__);

    // Full int32 span segment: den = 2^32 - 1 = 4294967295.
    const Segment full_span{{kMin, 0, 0}, {kMax, 0, 0}};
    // Box starting at kMax - 1 -> entry t = (2^32 - 2) / (2^32 - 1).
    const Aabb box_a{{kMax - 1, -1, -1}, {kMax, 1, 1}};
    check_hit(full_span, box_a, Overlap::Overlapping, kMaxDen - 1, kMaxDen, __LINE__);

    // Adjacent fraction test at maximum 32-bit denominator:
    // Segment 1: delta = M = 2^32 - 1, entry at (M - 1) / M.
    // Segment 2: delta = M - 1 = 2^32 - 2, entry at (M - 2) / (M - 1).
    // (M - 2) / (M - 1) < (M - 1) / M because (M - 2) * M = M^2 - 2M < M^2 - 2M + 1 = (M - 1)^2.
    const Segment seg_m1{{kMin, 0, 0}, {kMax, 0, 0}};
    const Segment seg_m2{{kMin + 1, 0, 0}, {kMax, 0, 0}};
    const SegmentHit h1 = cast_segment(seg_m1, Aabb{{kMax - 1, 0, 0}, {kMax, 0, 0}});
    const SegmentHit h2 = cast_segment(seg_m2, Aabb{{kMax - 1, 0, 0}, {kMax, 0, 0}});
    CHECK(h1.status == Overlap::Overlapping && h1.t_num == kMaxDen - 1 && h1.t_den == kMaxDen);
    CHECK(h2.status == Overlap::Overlapping && h2.t_num == kMaxDen - 2 && h2.t_den == kMaxDen - 1);
    CHECK(compare_hit_time(h2, h1) == -1);
    CHECK(compare_hit_time(h1, h2) == 1);
    CHECK(compare_hit_time(h1, h1) == 0);

    // Verify status total ordering: Overlapping < Disjoint < Invalid.
    const SegmentHit h_hit{Overlap::Overlapping, 1, 1};
    const SegmentHit h_miss{Overlap::Disjoint, 0, 1};
    const SegmentHit h_bad{Overlap::Invalid, 0, 1};
    CHECK(compare_hit_time(h_hit, h_miss) == -1);
    CHECK(compare_hit_time(h_miss, h_bad) == -1);
    CHECK(compare_hit_time(h_hit, h_bad) == -1);
    CHECK(compare_hit_time(h_bad, h_hit) == 1);
    CHECK(compare_hit_time(h_miss, h_miss) == 0);
    CHECK(compare_hit_time(h_bad, h_bad) == 0);
}

void sorting() {
    // 1. Multi-box near-distance sorting with extreme int32 denominators on one segment.
    // Segment from (kMin, kMin, 0) to (kMax, kMax - 1, 0):
    //   delta_x = M = 2^32 - 1
    //   delta_y = M - 1 = 2^32 - 2
    // Box 0 (enters via X at (M - 1) / M)
    // Box 1 (enters via Y at (M - 2) / (M - 1)) -> strictly earlier by 1 / (M * (M - 1))!
    // Box 2 (miss)
    // Box 3 (start inside -> 0/1)
    // Box 4 (tie with Box 1 via Y at (M - 2) / (M - 1)) -> must appear AFTER Box 1 by index!
    // Box 5 (entry at endpoint 1/1)
    const Segment seg{{kMin, kMin, 0}, {kMax, kMax - 1, 0}};
    const std::array<Aabb, 6> boxes{{
        {{kMax - 1, kMin, -1}, {kMax, kMax, 1}},         // idx 0: t = (M-1)/M
        {{kMin, kMax - 2, -1}, {kMax, kMax, 1}},         // idx 1: t = (M-2)/(M-1)
        {{0, 0, 5}, {10, 10, 10}},                       // idx 2: miss (z=5..10)
        {{kMin, kMin, -1}, {kMin + 10, kMin + 10, 1}},   // idx 3: t = 0/1
        {{kMin, kMax - 2, 0}, {kMax, kMax, 0}},          // idx 4: t = (M-2)/(M-1) (tie with 1)
        {{kMax, kMax - 1, 0}, {kMax, kMax - 1, 0}},      // idx 5: t = 1/1
    }};

    std::array<SegmentCandidate, 6> out{};
    out[5] = {999, {Overlap::Invalid, 0, 1}};
    std::size_t count = 123;
    CHECK(cast_segment_sorted(seg, boxes, out, count));
    CHECK(count == 5);
    CHECK(out[0].index == 3);
    CHECK(out[1].index == 1);
    CHECK(out[2].index == 4);
    CHECK(out[3].index == 0);
    CHECK(out[4].index == 5);
    CHECK(out[5].index == 999); // Tail untouched.

    // Verify strict non-decreasing order and exact tie on indices 1 and 4.
    CHECK(compare_hit_time(out[0].hit, out[1].hit) == -1);
    CHECK(compare_hit_time(out[1].hit, out[2].hit) == 0);
    CHECK(compare_hit_time(out[2].hit, out[3].hit) == -1);
    CHECK(compare_hit_time(out[3].hit, out[4].hit) == -1);

    // 2. Insufficient buffer fails cleanly without dirtying out.
    std::array<SegmentCandidate, 4> small_out{};
    small_out[0] = {777, {Overlap::Disjoint, 0, 1}};
    count = 99;
    CHECK(!cast_segment_sorted(seg, boxes, small_out, count));
    CHECK(count == 0);
    CHECK(small_out[0].index == 777);

    // 3. Any invalid box fails cleanly without dirtying out.
    auto bad_boxes = boxes;
    bad_boxes[2] = {{10, 0, 0}, {5, 0, 0}};
    out[0] = {888, {Overlap::Disjoint, 0, 1}};
    count = 99;
    CHECK(!cast_segment_sorted(seg, bad_boxes, out, count));
    CHECK(count == 0);
    CHECK(out[0].index == 888);
}

void properties_and_allocations() {
    // Deterministic fingerprint over 50,000 random (segment, box) pairs +
    // zero-allocation check for cast_segment and cast_segment_sorted.
    std::mt19937_64 rng(0x57454238ull); // "WEB8"
    auto rand_i32 = [&]() -> I {
        return static_cast<I>(static_cast<std::uint32_t>(rng()));
    };
    auto rand_small = [&]() -> I {
        return static_cast<I>(static_cast<std::int64_t>(rng() % 201) - 100);
    };

    std::vector<Aabb> batch_boxes(64);
    std::vector<SegmentCandidate> batch_out(64);

    const std::size_t before = allocations;
    std::uint64_t hash = 14695981039346656037ull;
    auto mix = [&](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ull;
    };

    std::size_t hits = 0;
    constexpr int kCases = 50000;
    for (int i = 0; i < kCases; ++i) {
        const bool small = (i % 3 != 0);
        auto coord = [&]() -> I { return small ? rand_small() : rand_i32(); };
        Segment seg{{coord(), coord(), coord()}, {coord(), coord(), coord()}};
        I x0 = coord(), x1 = coord();
        I y0 = coord(), y1 = coord();
        I z0 = coord(), z1 = coord();
        if (i % 20 != 0) {
            if (x0 > x1) std::swap(x0, x1);
            if (y0 > y1) std::swap(y0, y1);
            if (z0 > z1) std::swap(z0, z1);
        }
        const Aabb b{{x0, y0, z0}, {x1, y1, z1}};
        const SegmentHit h = cast_segment(seg, b);
        CHECK(h.status == overlap(seg, b));
        CHECK(h.t_den >= 1 && h.t_den <= kMaxDen && h.t_num <= h.t_den);
        if (h.status == Overlap::Overlapping) {
            ++hits;
            // Reversed segment must also overlap; if entry was t=0 and exit=t_rev,
            // both must report valid fractions.
            const SegmentHit h_rev = cast_segment({seg.end, seg.start}, b);
            CHECK(h_rev.status == Overlap::Overlapping);
            // Sum of entry parameters from both ends must be <= 1 (entry <= exit).
            // i.e. t_enter + t_rev_enter <= 1  <=>  t_num * r_den + r_num * t_den <= t_den * r_den
            // Use equivalent subtraction without overflow: t_num * r_den <= (r_den - r_num) * t_den.
            CHECK(h.t_num * h_rev.t_den <= (h_rev.t_den - h_rev.t_num) * h.t_den);
        }
        mix(static_cast<std::uint64_t>(h.status));
        mix(h.t_num);
        mix(h.t_den);
    }

    // Batch sorting zero-allocation check: 500 frames x 64 boxes.
    for (int f = 0; f < 500; ++f) {
        const Segment seg{{rand_small(), rand_small(), rand_small()},
                          {rand_small(), rand_small(), rand_small()}};
        for (auto& b : batch_boxes) {
            I x0 = rand_small(), x1 = rand_small();
            I y0 = rand_small(), y1 = rand_small();
            I z0 = rand_small(), z1 = rand_small();
            if (x0 > x1) std::swap(x0, x1);
            if (y0 > y1) std::swap(y0, y1);
            if (z0 > z1) std::swap(z0, z1);
            b = {{x0, y0, z0}, {x1, y1, z1}};
        }
        std::size_t out_count = 0;
        CHECK(cast_segment_sorted(seg, batch_boxes, batch_out, out_count));
        for (std::size_t k = 1; k < out_count; ++k) {
            const int cmp = compare_hit_time(batch_out[k - 1].hit, batch_out[k].hit);
            CHECK(cmp < 0 || (cmp == 0 && batch_out[k - 1].index < batch_out[k].index));
        }
        mix(out_count);
    }

    const std::size_t delta = allocations - before;
    std::printf("seed=57454238 cases=%d hits=%zu allocations=%zu fingerprint=%016llx\n",
                kCases, hits, delta, static_cast<unsigned long long>(hash));
    CHECK(delta == 0);
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view suite = argc > 1 ? argv[1] : "all";
    auto run = [&](std::string_view name, void (*fn)()) {
        if (suite == "all" || suite == name) fn();
    };
    run("basic", basic);
    run("tangent_and_degenerate", tangent_and_degenerate);
    run("invalid_and_extremes", invalid_and_extremes);
    run("sorting", sorting);
    run("properties", properties_and_allocations);
    return 0;
}
