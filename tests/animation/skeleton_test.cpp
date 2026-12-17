#include "waterengine/animation/skeleton.hpp"

#include <algorithm>
#include <array>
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

// This executable is single-threaded. Count ordinary allocations after setup.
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

bool near(Vec3 a, Vec3 b) {
    return std::abs(a.x-b.x) < 1e-5 && std::abs(a.y-b.y) < 1e-5 && std::abs(a.z-b.z) < 1e-5;
}

void hierarchy() {
    // 3 -> 2 -> 0 and 3 -> 4, plus independent root 1.
    std::array<Bone,5> bones{};
    bones[0] = {2, {{0,1,0}, {0,1,0,1}}};
    bones[1] = {-1, {{-4,0,0}}};
    bones[2] = {3, {{2,0,0}, {1,0,0,1}}};
    bones[3] = {-1, {{10,0,0}, {0,0,1,1}}};
    bones[4] = {3, {{0,5,0}}};
    const auto s = Skeleton::create(bones).value();
    CHECK(s.size() == bones.size());
    CHECK(std::ranges::equal(s.traversal_order(), std::array{3,2,0,1,4}));
    CHECK(std::ranges::equal(s.traversal_order(), Skeleton::create(bones)->traversal_order()));
    bones[3].bind_pose.translation = {}; // No references into caller input.
    std::array<LocalPose,6> local{};
    std::array<Affine3x4,6> model{};
    local[5].translation.x = model[5].m[0][3] = 123;
    CHECK(s.sample(10, local, model));
    CHECK(near(local[0].translation, {0,1,0}));
    CHECK(near(model[0].transform_point({}), {10,2,1}));
    CHECK(near(model[0].transform_point({1,2,3}), {9,5,3}));
    CHECK(near(model[1].transform_point({}), {-4,0,0}));
    CHECK(near(model[2].transform_point({}), {10,2,0}));
    CHECK(near(model[4].transform_point({}), {5,0,0}));
    CHECK(local[5].translation.x == 123 && model[5].m[0][3] == 123);
}

void affine() {
    std::array<Bone,2> bones{};
    bones[0].bind_pose = {{10,3,-2}, {}, {2,1,-3}};
    bones[1] = {0, {{1,2,3}, {}, {1,1,0.5f}}};
    std::vector<BoneTracks> tracks(2);
    tracks[1].rotation.keys = {{0,{}}, {1,{0,0,1,1}}};
    const auto s = Skeleton::create(bones, 1, std::move(tracks)).value();
    std::array<LocalPose,2> local{};
    std::array<Affine3x4,2> model{};
    double max_error = 0;
    for (int i = 0; i <= 1024; ++i) {
        const double u = i/1024.;
        CHECK(s.sample(u, local, model));
        // Independent double-precision reference: transform (1,2,4) in stages.
        const double angle = u * std::numbers::pi / 2;
        const double x = 12 + 2*(std::cos(angle) - 2*std::sin(angle));
        const double y = 5 + std::sin(angle) + 2*std::cos(angle);
        const auto p = model[1].transform_point({1,2,4});
        max_error = std::max({max_error, std::abs(p.x-x), std::abs(p.y-y), std::abs(p.z+17.)});
        if (i == 512) {
            // Columns are not orthogonal: collapsing to a model TRS would lose shear.
            const auto& m = model[1].m;
            CHECK(std::abs(m[0][0]*m[0][1] + m[1][0]*m[1][1] + 1.5) < 1e-5);
        }
    }
    std::printf("points=1025 max_component_error_m=%.10g\n", max_error);
    CHECK(max_error < 3e-6);
}

void sampling() {
    std::array<Bone,3> bones{};
    bones[0] = {2, {{1,0,0}, {}, {2,3,4}}};
    bones[1] = {0, {{1,0,0}}};
    bones[2].bind_pose.rotation = {0,0,2,2};
    std::vector<BoneTracks> tracks(3);
    tracks[2].translation.keys = {{0,{}}, {2,{4,0,0}}};
    tracks[0].scale.interpolation = Interpolation::Step;
    tracks[0].scale.keys = {{0,{2,3,4}}, {1,{5,3,4}}};
    const auto s = Skeleton::create(bones, 2, std::move(tracks)).value();
    std::array<LocalPose,3> local{};
    std::array<Affine3x4,3> model{};
    CHECK(s.sample(0.5, local, model));
    CHECK(near(model[1].transform_point({}), {1,3,0}));
    CHECK(s.sample(1, local, model));
    CHECK(near(local[0].translation, {1,0,0}));
    CHECK(near(local[1].translation, {1,0,0}));
    CHECK(near(local[2].translation, {2,0,0}));
    CHECK(std::abs(local[2].rotation.z - std::sqrt(0.5)) < 1e-6);
    CHECK(near(model[1].transform_point({}), {2,6,0}));
    CHECK(s.sample(2, local, model, Playback::Loop));
    CHECK(near(model[1].transform_point({}), {0,3,0}));
    CHECK(s.sample(-1, local, model, Playback::Loop));
    CHECK(near(model[1].transform_point({}), {2,6,0}));
    CHECK(s.sample(10, local, model));
    CHECK(near(model[1].transform_point({}), {4,6,0}));
}

void invalid() {
    CHECK(!Skeleton::create({}));
    for (int parent : {-2,0,1,std::numeric_limits<int>::max()}) {
        Bone b;
        b.parent = parent;
        CHECK(!Skeleton::create({&b,1}));
    }
    std::array<Bone,4> cycle{};
    cycle[1].parent = 3;
    cycle[3].parent = 2;
    cycle[2].parent = 1;
    CHECK(!Skeleton::create(cycle));
    std::array<Bone,2> bones{};
    CHECK(!Skeleton::create(bones, 1, std::vector<BoneTracks>(1)));
    CHECK(!Skeleton::create(bones, 1, std::vector<BoneTracks>(3)));
    CHECK(!Skeleton::create(bones, -1));
    std::vector<BoneTracks> tracks(2);
    tracks[0].translation.keys = {{1,{}}, {1,{}}};
    CHECK(!Skeleton::create(bones, 1, std::move(tracks)));
    bones[1].bind_pose.rotation = {0,0,0,0};
    CHECK(!Skeleton::create(bones));
    bones[1] = {};
    const auto s = Skeleton::create(bones).value();
    std::array<LocalPose,2> local{};
    std::array<Affine3x4,2> model{};
    local[0].translation.x = model[0].m[0][3] = 42;
    CHECK(!s.sample(0, std::span(local).first(1), model));
    CHECK(!s.sample(0, local, std::span(model).first(1)));
    CHECK(!s.sample(std::numeric_limits<double>::quiet_NaN(), local, model));
    CHECK(!s.sample(std::numeric_limits<double>::infinity(), local, model));
    CHECK(!s.sample(0, local, model, static_cast<Playback>(77)));
    CHECK(local[0].translation.x == 42 && model[0].m[0][3] == 42);
    bones[0].bind_pose.scale.x = std::numeric_limits<float>::max();
    bones[1].parent = 0;
    bones[1].bind_pose.translation.x = 2;
    CHECK(!Skeleton::create(bones)->sample(0, local, model));
}

void deep() {
    constexpr int count = 65536;
    std::vector<Bone> bones(count);
    for (int i = 0; i < count; ++i) {
        bones[i].parent = i+1 == count ? -1 : i+1;
        bones[i].bind_pose.translation.x = 1;
    }
    const auto s = Skeleton::create(bones).value();
    std::vector<LocalPose> local(count);
    std::vector<Affine3x4> model(count);
    CHECK(s.sample(0, local, model));
    CHECK(model[0].m[0][3] == count);
    bones.back().parent = 0;
    CHECK(!Skeleton::create(bones));
}

void allocation_test() {
    constexpr int count = 256;
    std::vector<Bone> bones(count);
    std::vector<BoneTracks> tracks(count);
    for (int i = 0; i < count; ++i) {
        bones[i].parent = i == 0 ? -1 : (i-1)/2;
        tracks[i].translation.keys = {{0,{}}, {1,{1,2,3}}};
        tracks[i].rotation.keys = {{0,{}}, {1,{0,1,0,1}}};
    }
    const auto s = Skeleton::create(bones, 1, std::move(tracks)).value();
    std::vector<LocalPose> local(count);
    std::vector<Affine3x4> model(count);
    double checksum = 0;
    const auto before = allocations;
    for (int i = 0; i < 2000; ++i) {
        CHECK(s.sample(i/60., local, model, Playback::Loop));
        checksum += model.back().m[1][3];
    }
    const auto delta = allocations - before;
    std::printf("bones=%d frames=2000 allocations=%zu checksum=%.6f\n", count, delta, checksum);
    CHECK(delta == 0 && checksum > 0);
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    const std::string_view suite(argv[1]);
    if (suite == "hierarchy") hierarchy();
    else if (suite == "affine") affine();
    else if (suite == "sampling") sampling();
    else if (suite == "invalid") invalid();
    else if (suite == "deep") deep();
    else if (suite == "allocations") allocation_test();
    else return 2;
}
