#include "waterengine/geometry/overlap.hpp"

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
constexpr Aabb box{{-10,-10,-10},{10,10,10}};

template<class A, class B>
void check(const A& a, const B& b, Overlap want, int line, int trial = -1) {
    const auto ab = overlap(a,b);
    const auto ba = overlap(b,a);
    if (ab != want || ba != want) {
        std::fprintf(stderr, "line=%d trial=%d expected=%d actual=%d reversed=%d\n",
                     line, trial, int(want), int(ab), int(ba));
        std::exit(1);
    }
}

void spheres() {
    const Sphere a{{-5,-4,-3},2};
    check(a, Sphere{{-2,0,-3},3}, hit, __LINE__); // 3-4-5
    check(a, Sphere{{-2,0,-2},3}, miss, __LINE__); // squared distance +1
    check(a, Sphere{{0,-4,-3},3}, hit, __LINE__);
    check(a, Sphere{{1,-4,-3},3}, miss, __LINE__);
    check(a, Sphere{a.center,0}, hit, __LINE__);
    check(Sphere{}, Sphere{}, hit, __LINE__);
    check(Sphere{}, Sphere{{0,0,-1},0}, miss, __LINE__);
}

void sphere_box() {
    check(Sphere{}, box, hit, __LINE__);
    check(Sphere{{-10,10,-10},0}, box, hit, __LINE__);
    check(Sphere{{-15,1,3},5}, box, hit, __LINE__);
    check(Sphere{{-16,1,3},5}, box, miss, __LINE__);
    check(Sphere{{13,-14,0},5}, box, hit, __LINE__);
    check(Sphere{{13,-15,0},5}, box, miss, __LINE__);
    check(Sphere{{11,-12,12},3}, box, hit, __LINE__); // 1^2+2^2+2^2=9
    check(Sphere{{11,-12,13},3}, box, miss, __LINE__);
    check(Sphere{{0,0,5},5}, Aabb{{-1,-1,0},{1,1,0}}, hit, __LINE__);
    check(Sphere{{3,4,0},5}, Aabb{}, hit, __LINE__);
}

void boxes() {
    check(box, box, hit, __LINE__);
    check(box, Aabb{}, hit, __LINE__);
    check(box, Aabb{{10,0,0},{20,1,1}}, hit, __LINE__);
    check(box, Aabb{{10,10,0},{12,12,1}}, hit, __LINE__);
    check(box, Aabb{{10,10,10},{12,12,12}}, hit, __LINE__);
    check(box, Aabb{{10,10,11},{12,12,12}}, miss, __LINE__);
    check(box, Aabb{{-12,0,0},{-11,1,1}}, miss, __LINE__);
    check(Aabb{{0,-5,0},{0,5,0}}, Aabb{{-2,0,0},{2,0,0}}, hit, __LINE__);
}

void invalid() {
    for (I r : {-1,lo}) {
        check(Sphere{{hi,0,0},r}, Sphere{}, bad, __LINE__);
        check(Sphere{{hi,0,0},r}, box, bad, __LINE__);
    }
    for (auto min : {Point3{1,0,0}, Point3{0,1,0}, Point3{0,0,1}, Point3{hi,hi,hi}}) {
        check(Aabb{min,{}}, Sphere{{lo,lo,lo},0}, bad, __LINE__);
        check(Aabb{min,{}}, Aabb{{lo,lo,lo},{lo,lo,lo}}, bad, __LINE__);
    }
}

void extremes() {
    const Sphere a{{lo,lo,lo},hi};
    check(a, Sphere{{hi-1,lo,lo},hi}, hit, __LINE__);
    check(a, Sphere{{hi,lo,lo},hi}, miss, __LINE__);
    check(a, Sphere{{hi-1,lo,lo+1},hi}, miss, __LINE__);
    check(a, Sphere{{hi,hi,hi},hi}, miss, __LINE__);
    check(a, Sphere{{hi-1,hi-1,lo},hi}, miss, __LINE__);
    check(a, Aabb{{-1,lo,lo},{hi,hi,hi}}, hit, __LINE__);
    check(a, Aabb{{0,lo,lo},{hi,hi,hi}}, miss, __LINE__);
    check(a, Aabb{{hi,hi,hi},{hi,hi,hi}}, miss, __LINE__);
    check(Aabb{{lo,lo,lo},{hi,hi,hi}}, Aabb{{hi,hi,hi},{hi,hi,hi}}, hit, __LINE__);
    check(Aabb{{lo,lo,lo},{lo,lo,lo}}, Aabb{{hi,hi,hi},{hi,hi,hi}}, miss, __LINE__);
}

Point3 shift(Point3 p, Point3 d) { return {p.x+d.x,p.y+d.y,p.z+d.z}; }
Sphere shift(Sphere s, Point3 d) { return {shift(s.center,d),s.radius}; }
Aabb shift(Aabb b, Point3 d) { return {shift(b.min,d),shift(b.max,d)}; }

// Independent bounded-domain oracle. The sum fits int64_t here, even
// though the implementation under test must also support full-range inputs.
std::int64_t square(std::int64_t v) { return v*v; }
I gap(I x, I a, I b) { return std::max({a-x,x-b,0}); }
bool separated(I a, I b, I c, I d) { return std::max(a,c) > std::min(b,d); }

void properties() {
    std::mt19937 rng(0x57454235u);
    auto coord = [&]() { return I(rng()%120001u)-60000; };
    auto point = [&]() { return Point3{coord(),coord(),coord()}; };
    auto make_box = [&]() {
        const auto p=point(), q=point();
        return Aabb{{std::min(p.x,q.x),std::min(p.y,q.y),std::min(p.z,q.z)},
                    {std::max(p.x,q.x),std::max(p.y,q.y),std::max(p.z,q.z)}};
    };
    std::uint64_t fingerprint = 0;
    for (int i=0; i<50000; ++i) {
        const auto p=point(), q=point();
        const Sphere a{p,I(rng()%60001u)}, b{q,I(rng()%60001u)};
        const auto c=make_box(), d=make_box();
        const auto ss = square(p.x-q.x)+square(p.y-q.y)+square(p.z-q.z)
                        <= square(a.radius+b.radius) ? hit : miss;
        const auto sb = square(gap(p.x,c.min.x,c.max.x))+square(gap(p.y,c.min.y,c.max.y))
                        +square(gap(p.z,c.min.z,c.max.z)) <= square(a.radius) ? hit : miss;
        const auto bb = separated(c.min.x,c.max.x,d.min.x,d.max.x) ||
                        separated(c.min.y,c.max.y,d.min.y,d.max.y) ||
                        separated(c.min.z,c.max.z,d.min.z,d.max.z) ? miss : hit;
        for (auto delta : {Point3{},point(),Point3{hi-60000,lo+60000,hi-60000}}) {
            check(shift(a,delta),shift(b,delta),ss,__LINE__,i);
            check(shift(a,delta),shift(c,delta),sb,__LINE__,i);
            check(shift(c,delta),shift(d,delta),bb,__LINE__,i);
        }
        fingerprint = fingerprint*131u + unsigned(ss)*9u + unsigned(sb)*3u + unsigned(bb);
    }
    std::printf("seed=57454235 cases=50000 queries=900000 fingerprint=%llx\n",
                static_cast<unsigned long long>(fingerprint));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view suite = argv[1];
    if (suite == "spheres") spheres();
    else if (suite == "sphere_box") sphere_box();
    else if (suite == "boxes") boxes();
    else if (suite == "invalid") invalid();
    else if (suite == "extremes") extremes();
    else if (suite == "properties") properties();
    else return 2;
}
