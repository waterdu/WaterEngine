#include "waterengine/animation/spring_bone.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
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

using namespace waterengine::animation;

constexpr float kPi = 3.14159265358979323846f;
int g_failures = 0;

void expect(bool cond, const char* msg, int line) {
    if (!cond) {
        std::cerr << "FAIL line " << line << ": " << msg << '\n';
        ++g_failures;
    }
}

#define EXPECT(cond) expect((cond), #cond, __LINE__)

float dist(Vec3 a, Vec3 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float quat_len(Quaternion q) {
    return std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
}

Affine3x4 make_translation(float x, float y, float z) {
    Affine3x4 xf{};
    xf.m[0][3] = x;
    xf.m[1][3] = y;
    xf.m[2][3] = z;
    return xf;
}

void test_rest_and_gravity() {
    // 1. Zero gravity + rest pose stays exactly at rest with identity local delta rotations.
    SpringChainConfig rest_cfg{};
    rest_cfg.gravity = {0.0f, 0.0f, 0.0f};
    rest_cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.25f, 0.3f, 0.2f, 0.02f, 0.0f},
        {{0.0f, -1.0f, 0.0f}, 0.25f, 0.3f, 0.2f, 0.02f, 0.0f},
        {{0.0f, -1.0f, 0.0f}, 0.25f, 0.3f, 0.2f, 0.02f, 0.0f}
    };
    auto chain = SpringBoneChain::create(rest_cfg);
    EXPECT(chain.has_value());
    const Affine3x4 root = make_translation(0.0f, 1.5f, 0.0f);
    EXPECT(chain->reset(root));
    for (int i = 0; i < 60; ++i) {
        EXPECT(chain->step(root, 1.0f / 60.0f));
    }
    const auto pos = chain->world_positions();
    const auto lrot = chain->local_delta_rotations();
    EXPECT(pos.size() == 3);
    EXPECT(dist(pos[0], {0.0f, 1.25f, 0.0f}) < 1e-4f);
    EXPECT(dist(pos[1], {0.0f, 1.00f, 0.0f}) < 1e-4f);
    EXPECT(dist(pos[2], {0.0f, 0.75f, 0.0f}) < 1e-4f);
    for (const auto& q : lrot) {
        EXPECT(std::abs(q.w - 1.0f) < 1e-4f && std::abs(q.x) < 1e-4f &&
               std::abs(q.y) < 1e-4f && std::abs(q.z) < 1e-4f);
    }

    // 2. Horizontal rest chain droops under gravity while preserving exact bone lengths.
    SpringChainConfig droop_cfg{};
    droop_cfg.gravity = {0.0f, -9.81f, 0.0f};
    droop_cfg.substeps = 2;
    droop_cfg.nodes = {
        {{1.0f, 0.0f, 0.0f}, 0.30f, 0.08f, 0.20f, 0.01f, 0.0f},
        {{1.0f, 0.0f, 0.0f}, 0.30f, 0.08f, 0.20f, 0.01f, 0.0f}
    };
    auto droop = SpringBoneChain::create(droop_cfg);
    EXPECT(droop.has_value());
    EXPECT(droop->reset(root));
    for (int i = 0; i < 120; ++i) {
        EXPECT(droop->step(root, 1.0f / 60.0f));
    }
    const auto dp = droop->world_positions();
    EXPECT(dp[0].y < 1.49f);
    EXPECT(dp[1].y < dp[0].y);
    EXPECT(std::abs(dist({0.0f, 1.5f, 0.0f}, dp[0]) - 0.30f) < 1e-4f);
    EXPECT(std::abs(dist(dp[0], dp[1]) - 0.30f) < 1e-4f);
    for (const auto& q : droop->world_rotations()) {
        EXPECT(std::abs(quat_len(q) - 1.0f) < 1e-4f);
    }
}

void test_external_force_and_cone() {
    SpringChainConfig cfg{};
    cfg.gravity = {0.0f, 0.0f, 0.0f};
    cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.50f, 0.02f, 0.15f, 0.01f, kPi * 0.25f} // max 45 deg cone
    };
    auto chain = SpringBoneChain::create(cfg);
    EXPECT(chain.has_value());
    const Affine3x4 root = make_translation(0.0f, 1.0f, 0.0f);
    EXPECT(chain->reset(root));

    // Strong horizontal wind pushing +X; cone must clamp angle <= 45 deg.
    for (int i = 0; i < 120; ++i) {
        EXPECT(chain->step(root, 1.0f / 60.0f, {}, {50.0f, 0.0f, 0.0f}));
        const Vec3 p = chain->world_positions()[0];
        const float dx = p.x - 0.0f;
        const float dy = p.y - 1.0f;
        const float len = std::sqrt(dx * dx + dy * dy);
        EXPECT(std::abs(len - 0.50f) < 1e-4f);
        // Dot with rest direction (0, -1, 0) is -dy / len; must be >= cos(45 deg) - eps.
        const float cos_ang = -dy / len;
        EXPECT(cos_ang >= std::cos(kPi * 0.25f) - 1e-3f);
    }
    // Confirm the wind actually deflected the chain significantly toward +X.
    EXPECT(chain->world_positions()[0].x > 0.30f);
}

void test_colliders() {
    // 1. Sphere collider directly blocking rest position pushes chain outward.
    SpringChainConfig cfg{};
    cfg.gravity = {0.0f, -9.81f, 0.0f};
    cfg.substeps = 2;
    cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.40f, 0.20f, 0.20f, 0.05f, 0.0f},
        {{0.0f, -1.0f, 0.0f}, 0.40f, 0.20f, 0.20f, 0.05f, 0.0f}
    };
    auto chain = SpringBoneChain::create(cfg);
    EXPECT(chain.has_value());
    const Affine3x4 root = make_translation(0.0f, 1.0f, 0.0f);
    EXPECT(chain->reset(root));

    const std::array<SpringCollider, 1> sphere_cols{
        SpringCollider::make_sphere({0.02f, 0.55f, 0.0f}, 0.20f)
    };
    for (int i = 0; i < 60; ++i) {
        EXPECT(chain->step(root, 1.0f / 60.0f, sphere_cols));
    }
    const auto sp = chain->world_positions();
    EXPECT(dist(sp[0], sphere_cols[0].point_a) >= 0.25f - 1e-3f);
    EXPECT(dist(sp[1], sphere_cols[0].point_a) >= 0.25f - 1e-3f);
    EXPECT(std::abs(dist({0.0f, 1.0f, 0.0f}, sp[0]) - 0.40f) < 1e-4f);
    EXPECT(std::abs(dist(sp[0], sp[1]) - 0.40f) < 1e-4f);

    // 2. Capsule collider (e.g. thigh/torso cylinder) keeps particle outside.
    EXPECT(chain->reset(root));
    const std::array<SpringCollider, 1> cap_cols{
        SpringCollider::make_capsule({-0.01f, 0.70f, 0.0f}, {-0.01f, 0.10f, 0.0f}, 0.18f)
    };
    for (int i = 0; i < 60; ++i) {
        EXPECT(chain->step(root, 1.0f / 60.0f, cap_cols));
    }
    const auto cp = chain->world_positions();
    for (const auto& p : cp) {
        const float clamped_y = std::clamp(p.y, 0.10f, 0.70f);
        const float d = dist(p, {-0.01f, clamped_y, 0.0f});
        EXPECT(d >= 0.23f - 1e-3f);
    }
}

void test_teleport_and_reset() {
    SpringChainConfig cfg{};
    cfg.gravity = {0.0f, -9.81f, 0.0f};
    cfg.teleport_distance = 1.0f;
    cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.30f, 0.20f, 0.10f, 0.01f, 0.0f}
    };
    auto chain = SpringBoneChain::create(cfg);
    EXPECT(chain.has_value());
    EXPECT(chain->reset(make_translation(0.0f, 1.0f, 0.0f)));
    EXPECT(chain->step(make_translation(0.0f, 1.0f, 0.0f), 1.0f / 60.0f));

    // Sudden 20-meter teleport: history shifts cleanly without swinging wildly to -X.
    const Affine3x4 far_root = make_translation(20.0f, 1.0f, 0.0f);
    EXPECT(chain->step(far_root, 1.0f / 60.0f));
    EXPECT(dist(chain->world_positions()[0], {20.0f, 0.70f, 0.0f}) < 1e-3f);

    // Next step after teleport also remains calm.
    EXPECT(chain->step(far_root, 1.0f / 60.0f));
    EXPECT(dist(chain->world_positions()[0], {20.0f, 0.70f, 0.0f}) < 1e-3f);
}

void test_reproducibility() {
    SpringChainConfig cfg{};
    cfg.gravity = {0.0f, -9.81f, 0.0f};
    cfg.substeps = 4;
    cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.20f, 0.25f, 0.15f, 0.02f, 0.0f},
        {{0.0f, -1.0f, 0.0f}, 0.20f, 0.20f, 0.15f, 0.02f, 0.0f},
        {{0.0f, -1.0f, 0.0f}, 0.20f, 0.15f, 0.15f, 0.02f, 0.0f}
    };
    auto a = SpringBoneChain::create(cfg);
    auto b = SpringBoneChain::create(cfg);
    EXPECT(a.has_value() && b.has_value());

    const std::array<SpringCollider, 1> cols{
        SpringCollider::make_sphere({0.1f, 0.7f, 0.0f}, 0.15f)
    };
    for (int t = 0; t < 120; ++t) {
        const float x = std::sin(static_cast<float>(t) * 0.12f) * 0.4f;
        const Affine3x4 root = make_translation(x, 1.2f, 0.0f);
        EXPECT(a->step(root, 1.0f / 60.0f, cols, {1.5f, 0.0f, 0.5f}));
        EXPECT(b->step(root, 1.0f / 60.0f, cols, {1.5f, 0.0f, 0.5f}));
    }
    for (std::size_t i = 0; i < a->size(); ++i) {
        EXPECT(a->world_positions()[i].x == b->world_positions()[i].x);
        EXPECT(a->world_positions()[i].y == b->world_positions()[i].y);
        EXPECT(a->world_positions()[i].z == b->world_positions()[i].z);
        EXPECT(a->local_delta_rotations()[i].x == b->local_delta_rotations()[i].x);
        EXPECT(a->local_delta_rotations()[i].y == b->local_delta_rotations()[i].y);
        EXPECT(a->local_delta_rotations()[i].z == b->local_delta_rotations()[i].z);
        EXPECT(a->local_delta_rotations()[i].w == b->local_delta_rotations()[i].w);
    }
}

void test_invalid() {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();

    // Empty chain rejected.
    EXPECT(!SpringBoneChain::create({}).has_value());

    SpringChainConfig good{};
    good.nodes = {{{0.0f, -1.0f, 0.0f}, 0.2f, 0.2f, 0.2f, 0.01f, 0.0f}};

    // Invalid bone length / rest direction / ranges.
    {
        auto c = good; c.nodes[0].bone_length = 0.0f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].bone_length = -0.1f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].local_rest_direction = {0.0f, 0.0f, 0.0f};
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].stiffness = 1.1f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].drag = -0.05f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].radius = -0.01f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.nodes[0].max_angle_rad = 4.0f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.substeps = 0;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.substeps = 9;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.teleport_distance = -1.0f;
        EXPECT(!SpringBoneChain::create(c).has_value());
    }
    {
        auto c = good; c.gravity = {nan, 0.0f, 0.0f};
        EXPECT(!SpringBoneChain::create(c).has_value());
    }

    // Runtime step rejects invalid inputs without mutating state.
    auto chain = SpringBoneChain::create(good);
    EXPECT(chain.has_value());
    const Affine3x4 root = make_translation(0.0f, 1.0f, 0.0f);
    EXPECT(chain->reset(root));
    const Vec3 before = chain->world_positions()[0];

    EXPECT(!chain->step(root, -0.01f));
    EXPECT(!chain->step(root, nan));
    EXPECT(!chain->step(root, inf));
    EXPECT(!chain->step(root, 1.0f / 60.0f, {}, {0.0f, nan, 0.0f}));

    Affine3x4 singular{};
    singular.m[0][0] = 0.0f; singular.m[1][1] = 0.0f; singular.m[2][2] = 0.0f;
    EXPECT(!chain->step(singular, 1.0f / 60.0f));
    EXPECT(!chain->reset(singular));

    const std::array<SpringCollider, 1> bad_col{
        SpringCollider::make_sphere({0.0f, 0.0f, 0.0f}, -0.1f)
    };
    EXPECT(!chain->step(root, 1.0f / 60.0f, bad_col));

    const Vec3 after = chain->world_positions()[0];
    EXPECT(before.x == after.x && before.y == after.y && before.z == after.z);
}

void test_allocations() {
    SpringChainConfig cfg{};
    cfg.substeps = 2;
    cfg.nodes = {
        {{0.0f, -1.0f, 0.0f}, 0.25f, 0.25f, 0.15f, 0.02f, 1.0f},
        {{0.0f, -1.0f, 0.0f}, 0.25f, 0.20f, 0.15f, 0.02f, 1.0f}
    };
    auto chain = SpringBoneChain::create(cfg);
    EXPECT(chain.has_value());
    const Affine3x4 root = make_translation(0.0f, 1.0f, 0.0f);
    const std::array<SpringCollider, 1> cols{
        SpringCollider::make_sphere({0.0f, 0.6f, 0.0f}, 0.1f)
    };

    g_alloc_count.store(0, std::memory_order_relaxed);
    g_track_allocs = true;
    EXPECT(chain->reset(root));
    for (int i = 0; i < 30; ++i) {
        EXPECT(chain->step(root, 1.0f / 60.0f, cols, {1.0f, 0.0f, 0.0f}));
    }
    g_track_allocs = false;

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

    run("rest_and_gravity", test_rest_and_gravity);
    run("external_force_and_cone", test_external_force_and_cone);
    run("colliders", test_colliders);
    run("teleport_and_reset", test_teleport_and_reset);
    run("reproducibility", test_reproducibility);
    run("invalid", test_invalid);
    run("allocations", test_allocations);

    if (g_failures != 0) {
        std::cerr << "spring_bone_test failed: " << g_failures << " assertion(s)\n";
        return 1;
    }
    return 0;
}
