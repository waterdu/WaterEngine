#include "waterengine/animation/pose_blend.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <numbers>
#include <string_view>
#include <vector>

using namespace waterengine::animation;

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

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

bool near_vec3(Vec3 a, Vec3 b, double eps = 1e-5) {
    return std::abs(double(a.x) - b.x) < eps &&
           std::abs(double(a.y) - b.y) < eps &&
           std::abs(double(a.z) - b.z) < eps;
}

double quat_norm(Quaternion q) {
    return std::sqrt(double(q.x) * q.x + double(q.y) * q.y +
                     double(q.z) * q.z + double(q.w) * q.w);
}

double angle_between(Quaternion a, Quaternion b) {
    const double na = quat_norm(a);
    const double nb = quat_norm(b);
    const double d = std::abs(
        (double(a.x) * b.x + double(a.y) * b.y +
         double(a.z) * b.z + double(a.w) * b.w) / (na * nb));
    return 2.0 * std::acos(std::min(1.0, d));
}

Quaternion axis_angle(Vec3 axis, double radians) {
    const double len = std::sqrt(double(axis.x) * axis.x +
                                 double(axis.y) * axis.y +
                                 double(axis.z) * axis.z);
    const double half = 0.5 * radians;
    const double s = std::sin(half) / len;
    return {float(axis.x * s), float(axis.y * s), float(axis.z * s), float(std::cos(half))};
}

void basic() {
    std::array<LocalPose, 2> a{};
    std::array<LocalPose, 2> b{};
    a[0] = {{1, -2, 3}, {0, 0, 0, 2}, {1, 2, -1}};
    b[0] = {{5, 6, -1}, {0, 0, 2, 2}, {3, -2, 3}};
    a[1] = {{-10, 0, 4}, {0, 1, 0, 1}, {0.5f, 0.5f, 0.5f}};
    b[1] = {{10, 8, 4}, {0, 1, 0, 1}, {2.5f, 1.5f, 0.5f}};

    std::array<LocalPose, 3> out{};
    out[2].translation = {99, 88, 77};
    out[2].scale = {4, 5, 6};

    // alpha = 0 -> normalized pose a, tail untouched.
    CHECK(blend_local_poses(a, b, 0.0f, out));
    CHECK(near_vec3(out[0].translation, a[0].translation));
    CHECK(near_vec3(out[0].scale, a[0].scale));
    CHECK(angle_between(out[0].rotation, a[0].rotation) < 1e-6);
    CHECK(std::abs(quat_norm(out[0].rotation) - 1.0) < 1e-6);
    CHECK(out[2].translation.x == 99 && out[2].scale.z == 6);

    // alpha = 1 -> normalized pose b.
    CHECK(blend_local_poses(a, b, 1.0f, out));
    CHECK(near_vec3(out[0].translation, b[0].translation));
    CHECK(near_vec3(out[0].scale, b[0].scale));
    CHECK(angle_between(out[0].rotation, b[0].rotation) < 1e-6);
    CHECK(std::abs(quat_norm(out[0].rotation) - 1.0) < 1e-6);

    // alpha = 0.25 -> linear T/S, 22.5 deg Z rotation for bone 0.
    CHECK(blend_local_poses(a, b, 0.25f, out));
    CHECK(near_vec3(out[0].translation, {2, 0, 2}));
    CHECK(near_vec3(out[0].scale, {1.5f, 1.0f, 0.0f}));
    CHECK(angle_between(out[0].rotation, axis_angle({0, 0, 1}, std::numbers::pi / 8.0)) < 1e-6);
    CHECK(near_vec3(out[1].translation, {-5, 2, 4}));
    CHECK(near_vec3(out[1].scale, {1.0f, 0.75f, 0.5f}));

    // Empty spans succeed vacuously when alpha is valid and weights is empty.
    CHECK(blend_local_poses({}, {}, 0.5f, {}));

    // Aliasing out with a or b produces identical results.
    std::array<LocalPose, 2> expected{};
    CHECK(blend_local_poses(a, b, 0.5f, expected));
    auto alias_a = a;
    CHECK(blend_local_poses(alias_a, b, 0.5f, alias_a));
    auto alias_b = b;
    CHECK(blend_local_poses(a, alias_b, 0.5f, alias_b));
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(near_vec3(alias_a[i].translation, expected[i].translation));
        CHECK(near_vec3(alias_a[i].scale, expected[i].scale));
        CHECK(angle_between(alias_a[i].rotation, expected[i].rotation) < 1e-6);
        CHECK(near_vec3(alias_b[i].translation, expected[i].translation));
        CHECK(near_vec3(alias_b[i].scale, expected[i].scale));
        CHECK(angle_between(alias_b[i].rotation, expected[i].rotation) < 1e-6);
    }
}

void rotation() {
    // 1. Shortest-arc sweep with negated target quaternion (antipodal hemisphere).
    const Vec3 axis{1, 2, -3};
    const double total_angle = 2.4; // ~137.5 deg
    const Quaternion qa = axis_angle(axis, 0.0);
    const Quaternion qb_pos = axis_angle(axis, total_angle);
    const Quaternion qb_neg{-qb_pos.x, -qb_pos.y, -qb_pos.z, -qb_pos.w};

    std::array<LocalPose, 1> a{{{{}, qa, {1, 1, 1}}}};
    std::array<LocalPose, 1> b_pos{{{{}, qb_pos, {1, 1, 1}}}};
    std::array<LocalPose, 1> b_neg{{{{}, qb_neg, {1, 1, 1}}}};
    std::array<LocalPose, 1> out_pos{};
    std::array<LocalPose, 1> out_neg{};

    double max_angle_rad = 0.0;
    double max_norm_error = 0.0;
    for (int i = 0; i <= 1024; ++i) {
        const float alpha = float(double(i) / 1024.0);
        CHECK(blend_local_poses(a, b_pos, alpha, out_pos));
        CHECK(blend_local_poses(a, b_neg, alpha, out_neg));

        const Quaternion ref = axis_angle(axis, double(alpha) * total_angle);
        max_angle_rad = std::max(max_angle_rad, angle_between(out_pos[0].rotation, ref));
        max_angle_rad = std::max(max_angle_rad, angle_between(out_neg[0].rotation, ref));
        max_norm_error = std::max(max_norm_error, std::abs(quat_norm(out_pos[0].rotation) - 1.0));
        max_norm_error = std::max(max_norm_error, std::abs(quat_norm(out_neg[0].rotation) - 1.0));
    }

    // 2. Near-collinear NLERP path (cosine >= 0.9995, both same and opposite signs).
    const Quaternion q_tiny = axis_angle({0, 1, 0}, 1e-4);
    const Quaternion q_tiny_neg{-q_tiny.x, -q_tiny.y, -q_tiny.z, -q_tiny.w};
    a[0].rotation = {0, 0, 0, 1};
    b_pos[0].rotation = q_tiny;
    b_neg[0].rotation = q_tiny_neg;
    CHECK(blend_local_poses(a, b_pos, 0.5f, out_pos));
    CHECK(blend_local_poses(a, b_neg, 0.5f, out_neg));
    const Quaternion ref_tiny = axis_angle({0, 1, 0}, 0.5e-4);
    max_angle_rad = std::max(max_angle_rad, angle_between(out_pos[0].rotation, ref_tiny));
    max_angle_rad = std::max(max_angle_rad, angle_between(out_neg[0].rotation, ref_tiny));
    max_norm_error = std::max(max_norm_error, std::abs(quat_norm(out_pos[0].rotation) - 1.0));
    max_norm_error = std::max(max_norm_error, std::abs(quat_norm(out_neg[0].rotation) - 1.0));

    // 3. Exact antipodal equivalent (q vs -q): must stay on same orientation.
    a[0].rotation = qb_pos;
    b_neg[0].rotation = qb_neg;
    CHECK(blend_local_poses(a, b_neg, 0.5f, out_neg));
    max_angle_rad = std::max(max_angle_rad, angle_between(out_neg[0].rotation, qb_pos));
    max_norm_error = std::max(max_norm_error, std::abs(quat_norm(out_neg[0].rotation) - 1.0));

    // 4. Symmetry: blend(a, b, u) == blend(b, a, 1 - u).
    a[0].rotation = axis_angle({1, 0, 0}, 0.7);
    b_pos[0].rotation = axis_angle({0, 1, 1}, -1.9);
    CHECK(blend_local_poses(a, b_pos, 0.3f, out_pos));
    CHECK(blend_local_poses(b_pos, a, 0.7f, out_neg));
    CHECK(angle_between(out_pos[0].rotation, out_neg[0].rotation) < 1e-5);

    std::printf("samples=1025 max_angle_rad=%.10g max_norm_error=%.10g\n",
                max_angle_rad, max_norm_error);
    CHECK(max_angle_rad < 2e-6);
    CHECK(max_norm_error < 1e-6);
}

void weights() {
    std::array<LocalPose, 4> a{};
    std::array<LocalPose, 4> b{};
    for (std::size_t i = 0; i < 4; ++i) {
        a[i] = {{0, 0, 0}, {0, 0, 0, 1}, {1, 1, 1}};
        b[i] = {{10, 20, 30}, axis_angle({0, 0, 1}, std::numbers::pi / 2.0), {3, 5, 7}};
    }

    const std::array<float, 4> mask{0.0f, 0.25f, 0.5f, 1.0f};
    std::array<LocalPose, 4> out{};
    CHECK(blend_local_poses(a, b, 0.8f, out, mask));

    // Effective t_i = 0.8 * mask[i] = {0.0, 0.2, 0.4, 0.8}.
    const std::array<double, 4> expected_t{0.0, 0.2, 0.4, 0.8};
    for (std::size_t i = 0; i < 4; ++i) {
        const double t = expected_t[i];
        CHECK(near_vec3(out[i].translation, {float(10 * t), float(20 * t), float(30 * t)}));
        CHECK(near_vec3(out[i].scale, {float(1 + 2 * t), float(1 + 4 * t), float(1 + 6 * t)}));
        CHECK(angle_between(out[i].rotation, axis_angle({0, 0, 1}, t * std::numbers::pi / 2.0)) < 1e-6);
    }

    // Empty weights matches all-1.0 weights.
    const std::array<float, 4> ones{1.0f, 1.0f, 1.0f, 1.0f};
    std::array<LocalPose, 4> out_empty{};
    std::array<LocalPose, 4> out_ones{};
    CHECK(blend_local_poses(a, b, 0.35f, out_empty));
    CHECK(blend_local_poses(a, b, 0.35f, out_ones, ones));
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(near_vec3(out_empty[i].translation, out_ones[i].translation, 1e-6));
        CHECK(near_vec3(out_empty[i].scale, out_ones[i].scale, 1e-6));
        CHECK(angle_between(out_empty[i].rotation, out_ones[i].rotation) < 1e-6);
    }
}

void invalid() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    std::array<LocalPose, 2> a{};
    std::array<LocalPose, 2> b{};
    std::array<LocalPose, 2> out{};
    auto reset_sentinel = [&]() {
        out[0].translation = {11, 22, 33};
        out[1].translation = {44, 55, 66};
    };
    auto check_untouched = [&]() {
        CHECK(out[0].translation.x == 11 && out[0].translation.y == 22 && out[0].translation.z == 33);
        CHECK(out[1].translation.x == 44 && out[1].translation.y == 55 && out[1].translation.z == 66);
    };

    // Size mismatches.
    reset_sentinel();
    CHECK(!blend_local_poses(std::span(a).first(1), b, 0.5f, out));
    check_untouched();

    CHECK(!blend_local_poses(a, b, 0.5f, std::span(out).first(1)));
    check_untouched();

    const std::array<float, 1> short_w{0.5f};
    const std::array<float, 3> long_w{0.5f, 0.5f, 0.5f};
    CHECK(!blend_local_poses(a, b, 0.5f, out, short_w));
    check_untouched();
    CHECK(!blend_local_poses(a, b, 0.5f, out, long_w));
    check_untouched();
    CHECK(!blend_local_poses({}, {}, 0.5f, {}, short_w));

    // Invalid alpha.
    for (float bad_alpha : {-0.001f, 1.001f, nan, inf, -inf}) {
        reset_sentinel();
        CHECK(!blend_local_poses(a, b, bad_alpha, out));
        check_untouched();
    }

    // Invalid weight on second bone (must not dirty bone 0).
    for (float bad_w : {-0.001f, 1.001f, nan, inf, -inf}) {
        reset_sentinel();
        const std::array<float, 2> w{0.5f, bad_w};
        CHECK(!blend_local_poses(a, b, 0.5f, out, w));
        check_untouched();
    }

    // Non-finite translation / scale / rotation on last bone (must not dirty bone 0).
    for (float bad : {nan, inf, -inf}) {
        auto bad_a = a;
        bad_a[1].translation.z = bad;
        reset_sentinel();
        CHECK(!blend_local_poses(bad_a, b, 0.5f, out));
        check_untouched();

        auto bad_b = b;
        bad_b[1].scale.y = bad;
        reset_sentinel();
        CHECK(!blend_local_poses(a, bad_b, 0.5f, out));
        check_untouched();

        bad_b = b;
        bad_b[1].rotation.w = bad;
        reset_sentinel();
        CHECK(!blend_local_poses(a, bad_b, 0.5f, out));
        check_untouched();
    }

    // Zero-norm and sub-threshold (< 1e-8) quaternions in a or b.
    for (Quaternion bad_q : {Quaternion{0, 0, 0, 0}, Quaternion{1e-9f, 0, 0, 0}}) {
        auto bad_a = a;
        bad_a[1].rotation = bad_q;
        reset_sentinel();
        CHECK(!blend_local_poses(bad_a, b, 0.5f, out));
        check_untouched();

        auto bad_b = b;
        bad_b[1].rotation = bad_q;
        reset_sentinel();
        CHECK(!blend_local_poses(a, bad_b, 0.5f, out));
        check_untouched();
    }
}

void zero_allocations() {
    constexpr std::size_t kBones = 256;
    constexpr int kFrames = 5000;
    std::vector<LocalPose> a(kBones);
    std::vector<LocalPose> b(kBones);
    std::vector<LocalPose> out(kBones);
    std::vector<float> mask(kBones);

    for (std::size_t i = 0; i < kBones; ++i) {
        const float f = float(i);
        a[i] = {{f * 0.01f, -f * 0.02f, 0.5f},
                axis_angle({1, 0, 0}, double(i) * 0.01),
                {1.0f, 1.0f, 1.0f}};
        b[i] = {{-f * 0.01f, f * 0.03f, -0.5f},
                axis_angle({0, 1, 1}, double(i) * 0.02 + 0.5),
                {1.5f, 0.75f, 1.25f}};
        mask[i] = float(i % 5) * 0.25f;
    }

    const std::size_t before = allocations;
    double checksum = 0.0;
    for (int f = 0; f < kFrames; ++f) {
        const float alpha = float(double(f % 101) / 100.0);
        const std::span<const float> w = (f & 1) ? std::span<const float>(mask) : std::span<const float>{};
        CHECK(blend_local_poses(a, b, alpha, out, w));
        const auto& p = out[std::size_t(f) % kBones];
        checksum += double(p.translation.x) + double(p.rotation.w) + double(p.scale.y);
    }
    const std::size_t delta = allocations - before;
    std::printf("bones=%zu frames=%d allocations=%zu checksum=%.6f\n",
                kBones, kFrames, delta, checksum);
    CHECK(delta == 0);
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view suite = argc > 1 ? argv[1] : "all";
    auto run = [&](std::string_view name, void (*fn)()) {
        if (suite == "all" || suite == name) fn();
    };
    run("basic", basic);
    run("rotation", rotation);
    run("weights", weights);
    run("invalid", invalid);
    run("allocations", zero_allocations);
    return 0;
}
