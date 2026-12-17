#include "waterengine/animation/local_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <numbers>
#include <string_view>
#include <utility>

using namespace waterengine::animation;

namespace {
std::size_t allocations = 0;
}

// Count ordinary C++ allocations in this single-threaded test executable.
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
#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

constexpr double pi = std::numbers::pi;
constexpr double inf = std::numeric_limits<double>::infinity();
constexpr double nan_value = std::numeric_limits<double>::quiet_NaN();

bool near(Vec3 a, Vec3 b) {
    return std::abs(a.x-b.x) < 1e-6 && std::abs(a.y-b.y) < 1e-6 && std::abs(a.z-b.z) < 1e-6;
}

LocalClip example() {
    LocalClip c;
    c.duration_seconds = 4;
    c.bind_pose = {{3,4,5}, {0,0,2,0}, {2,3,4}};
    c.translation.keys = {{0,{0,1,2}}, {1,{4,5,6}}, {4,{10,-1,0}}};
    c.rotation.keys = {{0,{}}, {4,{0,3,0,0}}};
    c.scale.keys = {{0.5,{1,2,3}}, {2.5,{3,0,-1}}};
    return c;
}

void tracks() {
    auto c = example();
    const auto sampler = LocalSampler::create(c).value();
    c.translation.keys.clear();
    CHECK(near(sampler.sample(0.25)->translation, {1,2,3}));
    CHECK(near(sampler.sample(1)->translation, {4,5,6}));
    CHECK(near(sampler.sample(2.5)->translation, {7,2,3}));
    CHECK(near(sampler.sample(0)->scale, {1,2,3}));
    CHECK(near(sampler.sample(1.5)->scale, {2,1,1}));
    CHECK(near(sampler.sample(4)->scale, {3,0,-1}));
    c.rotation.keys.clear();
    c.scale.keys.clear();
    auto pose = LocalSampler::create(c)->sample(2).value();
    CHECK(near(pose.translation, c.bind_pose.translation));
    CHECK(near(pose.scale, c.bind_pose.scale));
    CHECK(pose.rotation.z == 1 && pose.rotation.w == 0);
    c.scale.keys = {{2,{0,1,-2}}};
    const auto single = LocalSampler::create(c).value();
    for (double t : {0., 2., 4.}) CHECK(near(single.sample(t)->scale, {0,1,-2}));
    c = example();
    c.translation.interpolation = Interpolation::Step;
    c.rotation.interpolation = Interpolation::Step;
    const auto step = LocalSampler::create(c).value();
    CHECK(step.sample(std::nextafter(1., 0.))->translation.x == 0);
    CHECK(step.sample(1)->translation.x == 4);
    CHECK(step.sample(3.9)->rotation.w == 1);
    CHECK(step.sample(4)->rotation.y == 1);
    CHECK(step.sample(1.5)->scale.x == 2);
    const float big = std::numeric_limits<float>::max();
    c.scale.keys = {{0,{-big,0,0}}, {4,{big,0,0}}};
    CHECK(LocalSampler::create(c)->sample(2)->scale.x == 0);
}

void playback() {
    const auto s = LocalSampler::create(example()).value();
    CHECK(s.sample(-1)->translation.x == 0);
    CHECK(s.sample(4)->translation.x == 10);
    CHECK(s.sample(1e100)->translation.x == 10);
    for (double t : {-8., 0., 4., 12.}) CHECK(s.sample(t, Playback::Loop)->translation.x == 0);
    CHECK(s.sample(-1, Playback::Loop)->translation.x == 8);
    CHECK(s.sample(9, Playback::Loop)->translation.x == 4);
    auto c = example();
    c.translation.interpolation = Interpolation::Step;
    CHECK(LocalSampler::create(c)->sample(-1e-20, Playback::Loop)->translation.x == 4);
    LocalClip frozen;
    frozen.translation.keys = {{0,{7,8,9}}};
    const auto zero = LocalSampler::create(frozen).value();
    for (auto mode : {Playback::Loop, Playback::Hold}) {
        for (double t : {-5.,0.,5.}) CHECK(zero.sample(t, mode)->translation.x == 7);
    }
}

void rotation() {
    const auto mid = LocalSampler::create(example())->sample(2)->rotation;
    CHECK(std::abs(mid.y - std::sqrt(0.5)) < 1e-6 && std::abs(mid.w - mid.y) < 1e-6);
    auto c = example();
    c.rotation.keys = {{0,{1,2,3,4}}, {4,{-2,-4,-6,-8}}};
    const auto same = LocalSampler::create(c).value();
    CHECK(std::abs(same.sample(2)->rotation.x - 1/std::sqrt(30.)) < 1e-7);
    CHECK(same.sample(4)->rotation.w > 0);
    // Analytic rotation around (1,2,-2)/3. 270 degrees must take the -90 degree arc.
    double max_angle = 0, max_norm = 0;
    for (double end : {0., 0.001, 0.062, 0.064, 1.3, pi, 1.5*pi}) {
        const double k = std::sin(end/2)/3;
        c.rotation.keys = {{0,{}}, {4,{float(k),float(2*k),float(-2*k),float(std::cos(end/2))}}};
        const auto s = LocalSampler::create(c).value();
        for (int i=0; i<=1024; ++i) {
            const double u = i/1024.;
            const auto q = s.sample(4*u)->rotation;
            const double h = (end > pi ? end-2*pi : end)*u/2;
            const double v = std::sin(h)/3;
            const double n = std::hypot(std::hypot(double(q.x),double(q.y)), std::hypot(double(q.z),double(q.w)));
            const double cosine = (v*(q.x + 2.*q.y - 2.*q.z) + std::cos(h)*q.w)/n;
            CHECK(std::isfinite(cosine));
            max_norm = std::max(max_norm, std::abs(n-1));
            max_angle = std::max(max_angle, 2*std::acos(std::min(1.,std::abs(cosine))));
        }
    }
    std::printf("samples=7175 max_angle_rad=%.10g max_norm_error=%.10g\n", max_angle, max_norm);
    CHECK(max_angle < 2e-6 && max_norm < 1e-7);
}

void invalid() {
    const auto valid = LocalSampler::create(example()).value();
    CHECK(!valid.sample(1, static_cast<Playback>(42)));
    for (double t : {inf,-inf,nan_value}) CHECK(!valid.sample(t));
    for (double t : {-1.,inf,-inf,nan_value}) {
        auto c = example();
        c.duration_seconds = t;
        CHECK(!LocalSampler::create(c));
    }
    for (double t : {-1.,0.,4.,5.,inf,nan_value}) {
        auto c = example();
        c.translation.keys[1].seconds = t;
        CHECK(!LocalSampler::create(c));
    }
    for (float v : {float(inf),float(-inf),float(nan_value)}) {
        auto c = example();
        c.scale.keys.back().value.z = v;
        CHECK(!LocalSampler::create(c));
        c = example();
        c.bind_pose.translation.x = v;
        CHECK(!LocalSampler::create(c));
    }
    for (float w : {0.f,1e-12f,float(inf),float(nan_value)}) {
        auto c = example();
        c.rotation.keys.back().value = {0,0,0,w};
        CHECK(!LocalSampler::create(c));
        c.rotation.keys.clear();
        c.bind_pose.rotation = {0,0,0,w};
        CHECK(!LocalSampler::create(c));
    }
    auto c = example();
    c.rotation.interpolation = static_cast<Interpolation>(42);
    CHECK(!LocalSampler::create(c));
    LocalClip zero;
    zero.scale.keys = {{0.1,{}}};
    CHECK(!LocalSampler::create(zero));
}

void allocation_test() {
    auto c = example();
    c.translation.keys.clear();
    for (int i=0; i<=4096; ++i) c.translation.keys.push_back({i/1024.,{float(i),0,0}});
    const auto s = LocalSampler::create(std::move(c)).value();
    const auto before = allocations;
    double checksum = 0;
    for (int i=0; i<100000; ++i) {
        const auto p = s.sample(i/60., Playback::Loop).value();
        checksum += p.translation.x + p.rotation.y + p.scale.x;
    }
    const auto count = allocations-before;
    std::printf("samples=100000 allocations=%zu checksum=%.6f\n", count, checksum);
    CHECK(count == 0 && checksum > 0);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view suite(argv[1]);
    if (suite == "tracks") tracks();
    else if (suite == "playback") playback();
    else if (suite == "rotation") rotation();
    else if (suite == "invalid") invalid();
    else if (suite == "allocations") allocation_test();
    else return 2;
}
