#include "waterengine/animation/skinning.hpp"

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

bool near_float(float a, float b, float eps = 1e-5f) {
    return std::abs(a - b) < eps;
}

bool near_vec3(Vec3 a, Vec3 b, double eps = 1e-5) {
    return std::abs(double(a.x) - b.x) < eps &&
           std::abs(double(a.y) - b.y) < eps &&
           std::abs(double(a.z) - b.z) < eps;
}

bool near_affine(const Affine3x4& a, const Affine3x4& b, float eps = 1e-5f) {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            if (!near_float(a.m[r][c], b.m[r][c], eps)) {
                return false;
            }
        }
    }
    return true;
}

// Double-precision inverse of an invertible 3x4 affine matrix (test helper only).
Affine3x4 invert_affine_ref(const Affine3x4& a) {
    const double m00 = a.m[0][0], m01 = a.m[0][1], m02 = a.m[0][2], tx = a.m[0][3];
    const double m10 = a.m[1][0], m11 = a.m[1][1], m12 = a.m[1][2], ty = a.m[1][3];
    const double m20 = a.m[2][0], m21 = a.m[2][1], m22 = a.m[2][2], tz = a.m[2][3];

    const double c00 =  (m11 * m22 - m12 * m21);
    const double c01 = -(m10 * m22 - m12 * m20);
    const double c02 =  (m10 * m21 - m11 * m20);
    const double c10 = -(m01 * m22 - m02 * m21);
    const double c11 =  (m00 * m22 - m02 * m20);
    const double c12 = -(m00 * m21 - m01 * m20);
    const double c20 =  (m01 * m12 - m02 * m11);
    const double c21 = -(m00 * m12 - m02 * m10);
    const double c22 =  (m00 * m11 - m01 * m10);

    const double det = m00 * c00 + m01 * c01 + m02 * c02;
    CHECK(std::abs(det) > 1e-12);
    const double inv_det = 1.0 / det;

    // Adjugate = transpose of cofactor matrix.
    const double i00 = c00 * inv_det, i01 = c10 * inv_det, i02 = c20 * inv_det;
    const double i10 = c01 * inv_det, i11 = c11 * inv_det, i12 = c21 * inv_det;
    const double i20 = c02 * inv_det, i21 = c12 * inv_det, i22 = c22 * inv_det;

    const double itx = -(i00 * tx + i01 * ty + i02 * tz);
    const double ity = -(i10 * tx + i11 * ty + i12 * tz);
    const double itz = -(i20 * tx + i21 * ty + i22 * tz);

    return {{{float(i00), float(i01), float(i02), float(itx)},
             {float(i10), float(i11), float(i12), float(ity)},
             {float(i20), float(i21), float(i22), float(itz)}}};
}

Vec3 transform_col_major(const float* m, Vec3 p) {
    const float x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12];
    const float y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13];
    const float z = m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14];
    const float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
    CHECK(near_float(w, 1.0f, 1e-6f));
    return {x, y, z};
}

void basic() {
    // 2-bone chain with non-uniform scale + child rotation (produces shear).
    std::array<Bone, 2> bones{};
    bones[0].bind_pose = {{10, 3, -2}, {}, {2, 1, -3}};
    bones[1] = {0, {{1, 2, 3}, {0, 0, 0, 1}, {1, 1, 0.5f}}};

    std::vector<BoneTracks> tracks(2);
    tracks[1].rotation.keys = {{0.0, {0, 0, 0, 1}}, {1.0, {0, 0, 1, 1}}};
    const auto skeleton = Skeleton::create(bones, 1.0, std::move(tracks)).value();

    std::array<LocalPose, 2> local{};
    std::array<Affine3x4, 2> bind_model{};
    CHECK(skeleton.sample(0.0, local, bind_model));

    std::array<Affine3x4, 2> ibm{
        invert_affine_ref(bind_model[0]),
        invert_affine_ref(bind_model[1]),
    };

    // At bind pose (t = 0): skin[j] = bind_model[j] * inv(bind_model[j]) = I.
    std::array<Affine3x4, 3> skin{};
    skin[2].m[0][3] = 777.0f;
    CHECK(compute_skin_palette(bind_model, ibm, skin));
    const Affine3x4 identity{};
    CHECK(near_affine(skin[0], identity, 1e-5f));
    CHECK(near_affine(skin[1], identity, 1e-5f));
    CHECK(skin[2].m[0][3] == 777.0f); // Tail untouched.

    // At t = 0.5: verify deformed vertex matches double-precision analytical reference
    // and that shear is preserved (columns not orthogonal).
    std::array<Affine3x4, 2> anim_model{};
    CHECK(skeleton.sample(0.5, local, anim_model));
    CHECK(compute_skin_palette(anim_model, ibm, skin));

    // A bind-space vertex attached to bone 1: local point (1, 2, 4) -> bind-space point.
    const Vec3 local_pt{1.0f, 2.0f, 4.0f};
    const Vec3 bind_pt = bind_model[1].transform_point(local_pt);
    const Vec3 skinned_pt = skin[1].transform_point(bind_pt);
    const Vec3 expected_pt = anim_model[1].transform_point(local_pt);
    CHECK(near_vec3(skinned_pt, expected_pt, 1e-4));

    // Analytical reference at u = 0.5 (45 deg Z rotation under parent scale (2, 1, -3)).
    const double angle = std::numbers::pi / 4.0;
    const double rx = 12.0 + 2.0 * (std::cos(angle) - 2.0 * std::sin(angle));
    const double ry = 5.0 + std::sin(angle) + 2.0 * std::cos(angle);
    const double rz = -17.0;
    CHECK(near_vec3(skinned_pt, {float(rx), float(ry), float(rz)}, 1e-4));

    // Confirm shear preserved in skin[1] (non-zero dot between col0 and col1).
    const auto& s1 = skin[1].m;
    const double col01_dot = double(s1[0][0]) * s1[0][1] +
                             double(s1[1][0]) * s1[1][1] +
                             double(s1[2][0]) * s1[2][1];
    CHECK(std::abs(col01_dot) > 0.1);

    // Empty spans succeed vacuously.
    CHECK(compute_skin_palette({}, {}, {}));

    // Aliasing out_affine with inverse_bind is safe.
    auto aliased = ibm;
    CHECK(compute_skin_palette(anim_model, aliased, aliased));
    CHECK(near_affine(aliased[0], skin[0], 1e-6f));
    CHECK(near_affine(aliased[1], skin[1], 1e-6f));
}

void joint_map_suite() {
    // 256-bone skeleton with 176-joint skinning subset (out-of-order + duplicate slot).
    constexpr std::size_t kSkeletonBones = 256;
    constexpr std::size_t kSkinJoints = 176;

    std::vector<Bone> bones(kSkeletonBones);
    for (std::size_t i = 0; i < kSkeletonBones; ++i) {
        bones[i].parent = (i == 0) ? -1 : static_cast<int>((i - 1) / 2);
        bones[i].bind_pose = {
            {0.1f, 0.2f * float(i % 3), -0.05f},
            {0.0f, 0.0f, 0.0f, 1.0f},
            {1.0f, 1.0f, 1.0f}
        };
    }
    std::vector<BoneTracks> tracks(kSkeletonBones);
    tracks[0].translation.keys = {{0.0, {0, 0, 0}}, {1.0, {2, -1, 3}}};
    tracks[1].rotation.keys = {{0.0, {0, 0, 0, 1}}, {1.0, {0, 1, 0, 1}}};
    tracks[5].scale.keys = {{0.0, {1, 1, 1}}, {1.0, {1.5f, 0.75f, 1.25f}}};

    const auto skeleton = Skeleton::create(bones, 1.0, std::move(tracks)).value();
    std::vector<LocalPose> local(kSkeletonBones);
    std::vector<Affine3x4> bind_model(kSkeletonBones);
    std::vector<Affine3x4> anim_model(kSkeletonBones);
    CHECK(skeleton.sample(0.0, local, bind_model));
    CHECK(skeleton.sample(0.6, local, anim_model));

    std::vector<int> joint_map(kSkinJoints);
    std::vector<Affine3x4> ibm(kSkinJoints);
    for (std::size_t j = 0; j < kSkinJoints; ++j) {
        // Reverse-strided indices plus an intentional duplicate on last slot.
        const int node = (j == kSkinJoints - 1)
            ? joint_map[0]
            : static_cast<int>((kSkeletonBones - 1) - j);
        joint_map[j] = node;
        ibm[j] = invert_affine_ref(bind_model[static_cast<std::size_t>(node)]);
    }

    std::vector<Affine3x4> skin(kSkinJoints);
    CHECK(compute_skin_palette(anim_model, ibm, skin, joint_map));

    double max_err = 0.0;
    const Vec3 sample_local{0.25f, -0.5f, 0.75f};
    for (std::size_t j = 0; j < kSkinJoints; ++j) {
        const std::size_t node = static_cast<std::size_t>(joint_map[j]);
        const Vec3 bind_pt = bind_model[node].transform_point(sample_local);
        const Vec3 got = skin[j].transform_point(bind_pt);
        const Vec3 expected = anim_model[node].transform_point(sample_local);
        max_err = std::max({max_err,
                            std::abs(double(got.x) - expected.x),
                            std::abs(double(got.y) - expected.y),
                            std::abs(double(got.z) - expected.z)});
    }
    CHECK(near_affine(skin[kSkinJoints - 1], skin[0], 1e-6f));
    std::printf("joints=%zu max_vertex_error_m=%.10g\n", kSkinJoints, max_err);
    CHECK(max_err < 1e-4);
}

void col_major() {
    std::array<Affine3x4, 3> model{};
    model[0] = {{{1, 2, 3, 4}, {5, 6, 7, 8}, {9, 10, 11, 12}}};
    model[1] = {{{0, -1, 0, 2}, {2, 0, 0, -3}, {0, 0, 0.5f, 5}}};
    model[2] = {{{-2, 0.5f, 1, -1}, {0, 3, -1, 4}, {1, 0, 2, -2}}};

    std::array<Affine3x4, 2> ibm{};
    ibm[0] = {{{0.5f, 0, 0, -1}, {0, 2, 0, 0.5f}, {0, 0, -1, 3}}};
    ibm[1] = {{{1, 0.25f, 0, 2}, {-0.5f, 1, 0, -1}, {0, 0, 2, 0.5f}}};
    const std::array<int, 2> jmap{2, 0};

    std::array<Affine3x4, 2> palette{};
    CHECK(compute_skin_palette(model, ibm, palette, jmap));

    // Two-step conversion vs direct write must be bit-identical.
    std::array<float, 33> mat_from_palette{};
    std::array<float, 33> mat_direct{};
    mat_from_palette[32] = mat_direct[32] = -999.0f;

    CHECK(write_skin_mat4_col_major(palette, mat_from_palette));
    CHECK(write_skin_mat4_col_major(model, ibm, mat_direct, jmap));
    CHECK(mat_from_palette[32] == -999.0f && mat_direct[32] == -999.0f);

    for (std::size_t i = 0; i < 32; ++i) {
        CHECK(mat_from_palette[i] == mat_direct[i]);
    }

    // Verify exact column-major layout and point transform equivalence.
    const Vec3 p{1.5f, -2.0f, 3.25f};
    for (std::size_t j = 0; j < 2; ++j) {
        const float* m = mat_direct.data() + j * 16;
        const auto& a = palette[j].m;
        for (int c = 0; c < 4; ++c) {
            CHECK(m[c * 4 + 0] == a[0][c]);
            CHECK(m[c * 4 + 1] == a[1][c]);
            CHECK(m[c * 4 + 2] == a[2][c]);
            CHECK(m[c * 4 + 3] == (c == 3 ? 1.0f : 0.0f));
        }
        CHECK(near_vec3(transform_col_major(m, p), palette[j].transform_point(p), 1e-5));
    }

    // Empty spans succeed vacuously.
    CHECK(write_skin_mat4_col_major(std::span<const Affine3x4>{}, std::span<float>{}));
    CHECK(write_skin_mat4_col_major({}, {}, {}));
}

void invalid() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    std::array<Affine3x4, 2> model{};
    std::array<Affine3x4, 2> ibm{};
    std::array<Affine3x4, 2> out_aff{};
    std::array<float, 32> out_mat{};

    auto reset_sentinels = [&]() {
        out_aff[0].m[0][3] = 11.0f;
        out_aff[1].m[0][3] = 22.0f;
        out_mat.fill(33.0f);
    };
    auto check_untouched = [&]() {
        CHECK(out_aff[0].m[0][3] == 11.0f && out_aff[1].m[0][3] == 22.0f);
        for (float v : out_mat) CHECK(v == 33.0f);
    };

    // Size mismatches.
    reset_sentinels();
    CHECK(!compute_skin_palette(std::span(model).first(1), ibm, out_aff));
    CHECK(!write_skin_mat4_col_major(std::span(model).first(1), ibm, out_mat));
    check_untouched();

    // Insufficient output buffers.
    CHECK(!compute_skin_palette(model, ibm, std::span(out_aff).first(1)));
    CHECK(!write_skin_mat4_col_major(model, ibm, std::span(out_mat).first(31)));
    CHECK(!write_skin_mat4_col_major(model, std::span(out_mat).first(31)));
    check_untouched();

    // joint_map length mismatch.
    const std::array<int, 1> short_map{0};
    const std::array<int, 3> long_map{0, 1, 0};
    CHECK(!compute_skin_palette(model, ibm, out_aff, short_map));
    CHECK(!compute_skin_palette(model, ibm, out_aff, long_map));
    CHECK(!write_skin_mat4_col_major(model, ibm, out_mat, short_map));
    check_untouched();

    // Out-of-range joint_map indices on second slot (must not dirty slot 0).
    for (int bad_idx : {-1, -100, 2, std::numeric_limits<int>::max()}) {
        const std::array<int, 2> bad_map{0, bad_idx};
        reset_sentinels();
        CHECK(!compute_skin_palette(model, ibm, out_aff, bad_map));
        CHECK(!write_skin_mat4_col_major(model, ibm, out_mat, bad_map));
        check_untouched();
    }

    // Non-finite entries in model_poses, inverse_bind, or skin_palette (on last slot).
    for (float bad : {nan, inf, -inf}) {
        auto bad_model = model;
        bad_model[1].m[2][3] = bad;
        reset_sentinels();
        CHECK(!compute_skin_palette(bad_model, ibm, out_aff));
        CHECK(!write_skin_mat4_col_major(bad_model, ibm, out_mat));
        CHECK(!write_skin_mat4_col_major(bad_model, out_mat));
        check_untouched();

        auto bad_ibm = ibm;
        bad_ibm[1].m[1][2] = bad;
        reset_sentinels();
        CHECK(!compute_skin_palette(model, bad_ibm, out_aff));
        CHECK(!write_skin_mat4_col_major(model, bad_ibm, out_mat));
        check_untouched();
    }

    // Finite inputs whose product overflows float to infinity (on last slot, slot 0 untouched).
    auto huge_model = model;
    auto huge_ibm = ibm;
    huge_model[1].m[0][0] = 1e25f;
    huge_ibm[1].m[0][0] = 1e25f;
    reset_sentinels();
    CHECK(!compute_skin_palette(huge_model, huge_ibm, out_aff));
    CHECK(!write_skin_mat4_col_major(huge_model, huge_ibm, out_mat));
    check_untouched();
}

void zero_allocations() {
    constexpr std::size_t kBones = 256;
    constexpr int kFrames = 2000;

    std::vector<Affine3x4> model(kBones);
    std::vector<Affine3x4> ibm(kBones);
    std::vector<int> joint_map(kBones);
    std::vector<Affine3x4> out_affine(kBones);
    std::vector<float> out_mat4(kBones * 16);

    for (std::size_t i = 0; i < kBones; ++i) {
        const float f = float(i) * 0.01f;
        model[i] = {{{1.0f, 0.02f, -0.01f, f},
                     {-0.02f, 1.0f, 0.03f, -f},
                     {0.01f, -0.03f, 1.0f, 0.5f}}};
        ibm[i] = {{{1.0f, -0.01f, 0.0f, -0.5f * f},
                   {0.01f, 1.0f, -0.02f, 0.25f * f},
                   {0.0f, 0.02f, 1.0f, -0.25f}}};
        joint_map[i] = static_cast<int>((kBones - 1) - i);
    }

    const std::size_t before = allocations;
    double checksum = 0.0;
    for (int f = 0; f < kFrames; ++f) {
        model[0].m[0][3] = float(f) * 0.001f;
        CHECK(compute_skin_palette(model, ibm, out_affine, joint_map));
        CHECK(write_skin_mat4_col_major(model, ibm, out_mat4, joint_map));
        const std::size_t idx = static_cast<std::size_t>(f) % kBones;
        checksum += double(out_affine[idx].m[0][3]) + double(out_mat4[idx * 16 + 12]);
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
    run("joint_map", joint_map_suite);
    run("col_major", col_major);
    run("invalid", invalid);
    run("allocations", zero_allocations);
    return 0;
}
