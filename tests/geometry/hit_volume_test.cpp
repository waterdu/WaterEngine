#include "waterengine/geometry/hit_volume.hpp"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <new>
#include <string_view>

namespace {

std::atomic<int> g_alloc_count{0};
bool g_track_allocs = false;

} // namespace

void* operator new(std::size_t size) {
    if (g_track_allocs) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(size ? size : 1)) {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

using namespace waterengine::geometry;

int g_failures = 0;

void expect(bool cond, const char* msg, int line) {
    if (!cond) {
        std::cerr << "FAIL line " << line << ": " << msg << '\n';
        ++g_failures;
    }
}

#define EXPECT(cond) expect((cond), #cond, __LINE__)

// Independent double-precision reference for Sphere vs OBB.
bool ref_sphere_obb(const Sphere& s, const Obb& b) {
    const double dx = double(s.center.x) - double(b.center.x);
    const double dy = double(s.center.y) - double(b.center.y);
    const double dz = double(s.center.z) - double(b.center.z);
    const FixedVec3 axes[3] = {b.axis_x, b.axis_y, b.axis_z};
    const double ext[3] = {double(b.half_extents.x), double(b.half_extents.y), double(b.half_extents.z)};
    double dist2 = 0.0;
    for (int i = 0; i < 3; ++i) {
        const double len = std::sqrt(double(axes[i].x) * axes[i].x +
                                     double(axes[i].y) * axes[i].y +
                                     double(axes[i].z) * axes[i].z);
        const double ux = axes[i].x / len;
        const double uy = axes[i].y / len;
        const double uz = axes[i].z / len;
        const double proj = std::abs(dx * ux + dy * uy + dz * uz);
        if (proj > ext[i]) {
            const double ex = proj - ext[i];
            dist2 += ex * ex;
        }
    }
    return dist2 <= double(s.radius) * double(s.radius) + 1e-6;
}

void test_transforms() {
    FixedTransform id{};
    EXPECT(is_valid_transform(id));
    EXPECT(is_orthogonal_basis(id.basis_x, id.basis_y, id.basis_z));

    Point3 out{};
    EXPECT(transform_point(id, {100, -200, 300}, out));
    EXPECT(out.x == 100 && out.y == -200 && out.z == 300);

    // 90 deg rotation around Y: q = (0, sin(45), 0, cos(45)) in Q14 => (0, 11585, 0, 11585).
    // +X maps to -Z, +Z maps to +X.
    FixedTransform rot90{};
    EXPECT(make_transform_q14({1000, 2000, 3000}, 0, 11585, 0, 11585, rot90));
    EXPECT(is_orthogonal_basis(rot90.basis_x, rot90.basis_y, rot90.basis_z));
    EXPECT(transform_point(rot90, {6000, 0, 0}, out));
    EXPECT(out.x == 1000 && out.y == 2000 && std::abs(out.z - (3000 - 6000)) <= 1);

    // Non-uniform scale with rotation stays orthogonal.
    FixedTransform scaled{};
    EXPECT(make_transform_q14({0, 0, 0}, 0, 11585, 0, 11585, scaled,
                              kFixedOne * 2, kFixedOne / 2, kFixedOne * 3));
    EXPECT(is_orthogonal_basis(scaled.basis_x, scaled.basis_y, scaled.basis_z));
    EXPECT(transform_point(scaled, {1000, 2000, 1000}, out));
    EXPECT(std::abs(out.x - 3000) <= 1 && out.y == 1000 && std::abs(out.z - (-2000)) <= 1);

    // Composition: parent translate + child translate/rotate.
    FixedTransform parent{};
    parent.translation = {500, 0, 0};
    FixedTransform composed{};
    EXPECT(compose_transform(parent, rot90, composed));
    EXPECT(transform_point(composed, {6000, 0, 0}, out));
    EXPECT(out.x == 1500 && out.y == 2000 && std::abs(out.z - (-3000)) <= 1);

    // Sheared basis must be rejected by is_orthogonal_basis.
    FixedTransform sheared{};
    sheared.basis_x = {kFixedOne, kFixedOne / 4, 0};
    EXPECT(!is_orthogonal_basis(sheared.basis_x, sheared.basis_y, sheared.basis_z));

    // Zero quaternion rejected.
    FixedTransform bad{};
    EXPECT(!make_transform_q14({0, 0, 0}, 0, 0, 0, 0, bad));
}

void test_sphere_obb() {
    // Axis-aligned OBB: center (0,0,0), half_extents (1000, 2000, 3000).
    Obb box{};
    box.half_extents = {1000, 2000, 3000};

    // Exact tangency and +/-1 unit along X face.
    EXPECT(overlap(Sphere{{1500, 0, 0}, 500}, box) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1501, 0, 0}, 500}, box) == Overlap::Disjoint);
    EXPECT(overlap(Sphere{{1499, 0, 0}, 500}, box) == Overlap::Overlapping);

    // Exact 3D corner tangency: corner (1000, 2000, 3000), offset (300, 400, 0) -> dist = 500.
    EXPECT(overlap(Sphere{{1300, 2400, 3000}, 500}, box) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1300, 2401, 3000}, 500}, box) == Overlap::Disjoint);

    // Exact 3D vertex tangency: offset (200, 300, 600) -> sqrt(4+9+36)*100 = 700.
    EXPECT(overlap(Sphere{{1200, 2300, 3600}, 700}, box) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1200, 2300, 3601}, 700}, box) == Overlap::Disjoint);

    // Exact Pythagorean rotated OBB (3-4-5 basis: (3,0,4), (0,5,0), (-4,0,3)).
    Obb rot_box{};
    rot_box.center = {1000, 500, -1000};
    rot_box.axis_x = {3000, 0, 4000};
    rot_box.axis_y = {0, 5000, 0};
    rot_box.axis_z = {-4000, 0, 3000};
    rot_box.half_extents = {500, 500, 500};

    // Along axis_x unit direction (0.6, 0, 0.8), face is at center + 500*(0.6,0,0.8) = (1300, 500, -600).
    // Sphere of radius 500 centered at center + 1000*(0.6,0,0.8) = (1600, 500, -200) is exactly tangent!
    EXPECT(overlap(Sphere{{1600, 500, -200}, 500}, rot_box) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1601, 500, -200}, 500}, rot_box) == Overlap::Disjoint);

    // Randomized comparison against double reference for rotated Q14 OBB (well away from 1-unit rounding edge).
    FixedTransform qxf{};
    // ~37 deg around Y: sin(18.5)=0.3173 -> 5199, cos(18.5)=0.9483 -> 15537
    EXPECT(make_transform_q14({2000, 1000, -500}, 0, 5199, 0, 15537, qxf));
    Obb qobb{};
    qobb.center = qxf.translation;
    qobb.axis_x = qxf.basis_x;
    qobb.axis_y = qxf.basis_y;
    qobb.axis_z = qxf.basis_z;
    qobb.half_extents = {3000, 1500, 2000};

    std::uint32_t rng = 0x12345678u;
    auto next_i32 = [&](std::int32_t lo, std::int32_t hi) {
        rng = rng * 1664525u + 1013904223u;
        return lo + static_cast<std::int32_t>(rng % static_cast<std::uint32_t>(hi - lo + 1));
    };
    for (int i = 0; i < 200; ++i) {
        const Sphere s{{next_i32(-5000, 9000), next_i32(-3000, 5000), next_i32(-6000, 5000)},
                       next_i32(100, 2000)};
        const bool ref_near = ref_sphere_obb(Sphere{s.center, s.radius + 5}, qobb);
        const bool ref_far = ref_sphere_obb(Sphere{s.center, s.radius > 5 ? s.radius - 5 : 0}, qobb);
        if (ref_near == ref_far) {
            const Overlap got = overlap(s, qobb);
            EXPECT((got == Overlap::Overlapping) == ref_near);
        }
    }
}

void test_sphere_hull() {
    // 1. Box hull exact face, edge, vertex boundaries.
    ConvexHull bh{};
    EXPECT(make_box_hull({0, 0, 0}, {1000, 2000, 3000}, bh));
    EXPECT(overlap(Sphere{{0, 0, 0}, 0}, bh) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1500, 0, 0}, 500}, bh) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1501, 0, 0}, 500}, bh) == Overlap::Disjoint);
    // Edge outside (X=+1300, Y=+2400 -> distance 500 to edge (1000,2000,0)).
    EXPECT(overlap(Sphere{{1300, 2400, 0}, 500}, bh) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1305, 2405, 0}, 500}, bh) == Overlap::Disjoint);
    // Corner outside (X=+1200, Y=+2300, Z=+3600 -> distance 700 to corner (1000,2000,3000)).
    EXPECT(overlap(Sphere{{1200, 2300, 3600}, 700}, bh) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{1210, 2310, 3610}, 700}, bh) == Overlap::Disjoint);

    // 2. Elliptic 8-sided prism hull (representative convex disc shape).
    ConvexHull prism{};
    EXPECT(make_prism_hull({0, 10000, 0}, 18000, 12000, 3000, 8, prism));
    EXPECT(prism.plane_count == 10);
    // Inside center.
    EXPECT(overlap(Sphere{{0, 10000, 0}, 500}, prism) == Overlap::Overlapping);
    // Along +X boundary (radius_x = 18000): sphere radius 1000 tangent at x = 19000.
    EXPECT(overlap(Sphere{{19000, 10000, 0}, 1000}, prism) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{19002, 10000, 0}, 1000}, prism) == Overlap::Disjoint);
    // Along +Z boundary (radius_z = 12000): sphere radius 1000 tangent at z = 13000.
    EXPECT(overlap(Sphere{{0, 10000, 13000}, 1000}, prism) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{0, 10000, 13002}, 1000}, prism) == Overlap::Disjoint);
    // Above +Y cap (y = 13000): sphere radius 1000 tangent at y = 14000.
    EXPECT(overlap(Sphere{{0, 14000, 0}, 1000}, prism) == Overlap::Overlapping);
    EXPECT(overlap(Sphere{{0, 14002, 0}, 1000}, prism) == Overlap::Disjoint);

    // 3. Transform ConvexHull with rotation + non-uniform scale + shear (supported via cofactor normals).
    FixedTransform xf{};
    xf.translation = {5000, 0, 0};
    xf.basis_x = {kFixedOne * 2, 0, 0};
    xf.basis_y = {kFixedOne / 2, kFixedOne, 0}; // Sheared Y!
    xf.basis_z = {0, 0, kFixedOne};
    AttachedVolume av{};
    av.bone_index = 0;
    av.kind = VolumeShapeKind::ConvexHull;
    av.hull = bh; // local half_extents (1000, 2000, 3000)

    std::array<FixedTransform, 1> pose{xf};
    std::array<AttachedVolume, 1> locals{av};
    std::array<WorldVolume, 1> baked{};
    std::size_t count = 0;
    EXPECT(bake_world_volumes(pose, locals, baked, count) == QueryStatus::Ok);
    EXPECT(count == 1);
    // Local point (1000, 2000, 0) transforms to (5000 + 2000 + 1000, 2000, 0) = (8000, 2000, 0).
    EXPECT(overlap(Sphere{{7900, 1900, 0}, 50}, baked[0].hull) == Overlap::Overlapping);
    // Point at (8500, 2000, 0) is strictly outside the sheared right face.
    EXPECT(overlap(Sphere{{8500, 2000, 0}, 50}, baked[0].hull) == Overlap::Disjoint);
}

void test_capsule_and_obb() {
    Obb box{};
    box.center = {0, 0, 0};
    box.half_extents = {1000, 1000, 1000};

    // Capsule parallel to X passing above box at Y = 1500 with radius 500 -> tangent.
    const Capsule cap_tan{{{-2000, 1500, 0}, {2000, 1500, 0}}, 500};
    const Capsule cap_sep{{{-2000, 1502, 0}, {2000, 1502, 0}}, 500};
    EXPECT(overlap(cap_tan, box) == Overlap::Overlapping);
    EXPECT(overlap(cap_sep, box) == Overlap::Disjoint);

    // Diagonal capsule grazing near corner of box.
    const Capsule cap_through{{{-3000, -3000, 0}, {3000, 3000, 0}}, 100};
    EXPECT(overlap(cap_through, box) == Overlap::Overlapping);

    // Degenerate zero-length capsule.
    const Capsule cap_deg{{{1500, 0, 0}, {1500, 0, 0}}, 500};
    EXPECT(overlap(cap_deg, box) == Overlap::Overlapping);

    // Capsule vs ConvexHull.
    ConvexHull prism{};
    EXPECT(make_prism_hull({0, 0, 0}, 2000, 2000, 1000, 8, prism));
    EXPECT(overlap(Capsule{{{-3000, 1500, 0}, {3000, 1500, 0}}, 500}, prism) == Overlap::Overlapping);
    EXPECT(overlap(Capsule{{{-3000, 1505, 0}, {3000, 1505, 0}}, 500}, prism) == Overlap::Disjoint);

    // OBB vs OBB (15-axis SAT).
    Obb a{};
    a.center = {0, 0, 0};
    a.half_extents = {1000, 1000, 1000};
    Obb b{};
    b.center = {2000, 0, 0};
    b.half_extents = {1000, 1000, 1000};
    EXPECT(overlap(a, b) == Overlap::Overlapping); // face tangent
    b.center.x = 2001;
    EXPECT(overlap(a, b) == Overlap::Disjoint);

    // Rotated 45 deg OBB around Y: half-diagonal along X is ~1414.
    FixedTransform rot45{};
    // sin(22.5)=0.38268 -> 6270, cos(22.5)=0.92388 -> 15137
    EXPECT(make_transform_q14({2410, 0, 0}, 0, 6270, 0, 15137, rot45));
    b.center = rot45.translation;
    b.axis_x = rot45.basis_x;
    b.axis_y = rot45.basis_y;
    b.axis_z = rot45.basis_z;
    EXPECT(overlap(a, b) == Overlap::Overlapping); // 1000 + 1414 = 2414 >= 2410
    b.center.x = 2420;
    EXPECT(overlap(a, b) == Overlap::Disjoint);
}

void test_rig_query() {
    // Build a synthetic 12-bone defender rig (e.g. head/chest/hips/legs/feet) and a 1-bone attacker prism hull.
    std::array<FixedTransform, 12> def_pose{};
    std::array<AttachedVolume, 12> def_vols{};
    for (int i = 0; i < 12; ++i) {
        def_pose[static_cast<std::size_t>(i)].translation = {15000, 1000 + i * 1200, 0};
        AttachedVolume v{};
        v.bone_index = i;
        v.kind = VolumeShapeKind::Sphere;
        v.layer_mask = (i == 0) ? 0x2u : 0x1u; // bone 0 on layer 2, others on layer 1
        v.tag = static_cast<std::uint32_t>(100 + i);
        v.priority = (i == 11) ? 50 : (i == 6 ? 20 : 10); // bone 11 highest priority (e.g. head)
        v.active = (i != 5); // bone 5 disabled (invulnerable/inactive)
        v.sphere = Sphere{{0, 0, 0}, 1000};
        def_vols[static_cast<std::size_t>(i)] = v;
    }

    std::array<FixedTransform, 1> atk_pose{};
    atk_pose[0].translation = {0, 10000, 0};
    AttachedVolume slash{};
    slash.bone_index = 0;
    slash.kind = VolumeShapeKind::ConvexHull;
    slash.layer_mask = 0x1u;
    slash.tag = 7;
    slash.priority = 5;
    EXPECT(make_prism_hull({0, 0, 0}, 18000, 12000, 5000, 8, slash.hull));
    std::array<AttachedVolume, 1> atk_vols{slash};

    std::array<WorldVolume, 4> atk_scratch{};
    std::array<WorldVolume, 12> def_scratch{};
    std::array<VolumeHit, 16> hits{};
    std::size_t hit_count = 0;

    EXPECT(query_rig_overlaps(atk_pose, atk_vols, def_pose, def_vols, 0x1u,
                              atk_scratch, def_scratch, hits, hit_count) == QueryStatus::Ok);
    // Slash covers y in [5000, 15000] +/- sphere radius 1000 => y in [4000, 16000].
    // Bone heights: i=3(4600), i=4(5800), i=5(7000, inactive!), i=6(8200, prio 20), ..., i=11(14200, prio 50).
    // Layer 1 excludes i=0. Active hits: i=3,4,6,7,8,9,10,11 => 8 hits!
    EXPECT(hit_count == 8);
    // First hit must be bone 11 (priority 50 + 5 = 55).
    EXPECT(hits[0].defender_index == 11 && hits[0].defender_tag == 111 && hits[0].priority == 55);
    // Second hit must be bone 6 (priority 20 + 5 = 25).
    EXPECT(hits[1].defender_index == 6 && hits[1].defender_tag == 106 && hits[1].priority == 25);
    // Remaining hits sorted by ascending defender_index (3, 4, 7, 8, 9, 10), never including inactive bone 5.
    EXPECT(hits[2].defender_index == 3 && hits[3].defender_index == 4 && hits[4].defender_index == 7);
}

void test_invalid_and_buffers() {
    // Negative radius takes precedence over separation.
    Obb far_box{};
    far_box.center = {100000, 0, 0};
    far_box.half_extents = {100, 100, 100};
    EXPECT(overlap(Sphere{{0, 0, 0}, -1}, far_box) == Overlap::Invalid);

    // Out-of-range coordinate.
    EXPECT(overlap(Sphere{{kHitVolumeMaxCoord + 1, 0, 0}, 10}, far_box) == Overlap::Invalid);

    // Invalid OBB (sheared basis) takes precedence over separation.
    Obb sheared = far_box;
    sheared.axis_x = {kFixedOne, kFixedOne / 2, 0};
    EXPECT(overlap(Sphere{{0, 0, 0}, 10}, sheared) == Overlap::Invalid);

    // Invalid hull (zero planes / zero normal).
    ConvexHull empty_hull{};
    EXPECT(overlap(Sphere{{0, 0, 0}, 10}, empty_hull) == Overlap::Invalid);
    empty_hull.plane_count = 1;
    empty_hull.planes[0] = {{0, 0, 0}, 0};
    EXPECT(overlap(Sphere{{0, 0, 0}, 10}, empty_hull) == Overlap::Invalid);

    // Invalid bone index in bake_world_volumes.
    std::array<FixedTransform, 1> pose{};
    AttachedVolume bad_bone{};
    bad_bone.bone_index = 2;
    bad_bone.kind = VolumeShapeKind::Sphere;
    bad_bone.sphere = {{0, 0, 0}, 100};
    std::array<AttachedVolume, 1> locals{bad_bone};
    std::array<WorldVolume, 1> out{};
    std::size_t count = 99;
    EXPECT(bake_world_volumes(pose, locals, out, count) == QueryStatus::InvalidInput);
    EXPECT(count == 0);

    // Sheared transform on OBB rejected in bake_world_volumes.
    FixedTransform shear_xf{};
    shear_xf.basis_x = {kFixedOne, kFixedOne / 4, 0};
    pose[0] = shear_xf;
    AttachedVolume obb_vol{};
    obb_vol.bone_index = 0;
    obb_vol.kind = VolumeShapeKind::Obb;
    obb_vol.obb.half_extents = {100, 100, 100};
    locals[0] = obb_vol;
    EXPECT(bake_world_volumes(pose, locals, out, count) == QueryStatus::InvalidInput);
    EXPECT(count == 0);

    // BufferTooSmall in bake_world_volumes and query_overlaps.
    pose[0] = FixedTransform{};
    std::array<AttachedVolume, 2> two{};
    two[0].bone_index = 0; two[0].sphere = {{0, 0, 0}, 500};
    two[1].bone_index = 0; two[1].sphere = {{100, 0, 0}, 500};
    EXPECT(bake_world_volumes(pose, two, out, count) == QueryStatus::BufferTooSmall);
    EXPECT(count == 0);

    std::array<WorldVolume, 2> w_a{}, w_d{};
    std::size_t ca = 0, cd = 0;
    EXPECT(bake_world_volumes(pose, two, w_a, ca) == QueryStatus::Ok);
    EXPECT(bake_world_volumes(pose, two, w_d, cd) == QueryStatus::Ok);
    std::array<VolumeHit, 2> tiny_hits{}; // 2x2 = 4 overlaps, buffer only holds 2.
    count = 99;
    EXPECT(query_overlaps(w_a, w_d, 1u, tiny_hits, count) == QueryStatus::BufferTooSmall);
    EXPECT(count == 0);
}

void test_allocations() {
    std::array<FixedTransform, 2> pose{};
    pose[1].translation = {500, 0, 0};
    std::array<AttachedVolume, 2> vols{};
    vols[0].bone_index = 0; vols[0].kind = VolumeShapeKind::Sphere; vols[0].sphere = {{0, 0, 0}, 600};
    vols[1].bone_index = 1; vols[1].kind = VolumeShapeKind::ConvexHull;
    EXPECT(make_prism_hull({0, 0, 0}, 800, 800, 400, 8, vols[1].hull));

    std::array<WorldVolume, 2> s1{}, s2{};
    std::array<VolumeHit, 4> hits{};
    std::size_t count = 0;

    g_alloc_count.store(0, std::memory_order_relaxed);
    g_track_allocs = true;
    const QueryStatus st = query_rig_overlaps(pose, vols, pose, vols, 1u, s1, s2, hits, count);
    g_track_allocs = false;

    EXPECT(st == QueryStatus::Ok);
    EXPECT(count == 4);
    EXPECT(g_alloc_count.load(std::memory_order_relaxed) == 0);
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view suite = argc > 1 ? std::string_view(argv[1]) : std::string_view("all");
    const auto run = [&](std::string_view name, void (*fn)()) {
        if (suite == "all" || suite == name) {
            fn();
        }
    };

    run("transforms", test_transforms);
    run("sphere_obb", test_sphere_obb);
    run("sphere_hull", test_sphere_hull);
    run("capsule_and_obb", test_capsule_and_obb);
    run("rig_query", test_rig_query);
    run("invalid_and_buffers", test_invalid_and_buffers);
    run("allocations", test_allocations);

    if (g_failures != 0) {
        std::cerr << "hit_volume_test failed: " << g_failures << " assertion(s)\n";
        return 1;
    }
    return 0;
}
