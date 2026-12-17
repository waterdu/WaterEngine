#pragma once

#include "waterengine/animation/skeleton.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace waterengine::animation {

// Presentation-only CPU secondary motion (hair / ribbons / skirts).
// Must NOT enter 60Hz deterministic gameplay simulation or rollback snapshots.

enum class SpringColliderKind : std::uint8_t {
    Sphere = 0,
    Capsule = 1
};

// World-space analytical collider used to push spring bone particles out of the character body.
struct SpringCollider {
    SpringColliderKind kind{SpringColliderKind::Sphere};
    Vec3 point_a{};        // Sphere center, or capsule start
    Vec3 point_b{};        // Capsule end (ignored for Sphere)
    float radius{0.0f};    // Must be >= 0 and finite

    [[nodiscard]] static constexpr SpringCollider make_sphere(Vec3 center, float r) noexcept {
        return SpringCollider{SpringColliderKind::Sphere, center, center, r};
    }

    [[nodiscard]] static constexpr SpringCollider make_capsule(Vec3 a, Vec3 b, float r) noexcept {
        return SpringCollider{SpringColliderKind::Capsule, a, b, r};
    }
};

// Per-node spring configuration along a bone chain (excluding the fixed root anchor).
struct SpringBoneNodeConfig {
    Vec3 local_rest_direction{0.0f, -1.0f, 0.0f}; // Non-zero rest vector in parent-local space
    float bone_length{0.1f};                      // Distance from parent node (> 0)
    float stiffness{0.25f};                       // Pull toward animated rest direction [0, 1]
    float drag{0.15f};                            // Velocity damping per 60Hz step [0, 1]
    float radius{0.02f};                          // Particle collision radius (>= 0)
    float max_angle_rad{0.0f};                    // Optional cone limit in (0, pi]; 0 = unlimited
};

// Chain-level solver settings.
struct SpringChainConfig {
    std::vector<SpringBoneNodeConfig> nodes;
    Vec3 gravity{0.0f, -9.81f, 0.0f};
    float gravity_scale{1.0f};
    int substeps{1};                 // Valid range: [1, 8]
    float teleport_distance{1.5f};   // Root jump > threshold shifts history; 0 disables
};

// Animator-agnostic Verlet spring bone chain solver.
// Zero heap allocations in reset() and step().
class SpringBoneChain {
public:
    // Validates all configuration values (finite, non-empty, positive bone lengths, valid ranges).
    // Returns std::nullopt on any invalid parameter.
    [[nodiscard]] static std::optional<SpringBoneChain> create(SpringChainConfig config);

    [[nodiscard]] std::size_t size() const noexcept { return nodes_.size(); }
    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }

    // Immediately snaps all chain particles to the animated rest pose with zero velocity.
    // Returns false if root_world_transform contains non-finite values or a degenerate basis.
    bool reset(const Affine3x4& root_world_transform) noexcept;

    // Advances the chain by `dt_seconds` (presentation time).
    // On first call before reset(), automatically initializes from `root_world_transform`.
    // Returns false (without mutating state) on invalid transform, negative/non-finite dt,
    // non-finite external acceleration, or invalid colliders.
    bool step(const Affine3x4& root_world_transform,
              float dt_seconds,
              std::span<const SpringCollider> colliders = {},
              Vec3 external_accel = {}) noexcept;

    // World-space tail positions of each simulated node (size() == nodes.size()).
    [[nodiscard]] std::span<const Vec3> world_positions() const noexcept { return curr_pos_; }

    // World-space orientation of each simulated node.
    [[nodiscard]] std::span<const Quaternion> world_rotations() const noexcept { return world_rot_; }

    // Rotation delta relative to each node's parent animated frame (identity at exact rest).
    [[nodiscard]] std::span<const Quaternion> local_delta_rotations() const noexcept { return local_delta_rot_; }

private:
    SpringBoneChain() = default;

    struct NodeData {
        Vec3 rest_dir_local{}; // Normalized at creation time
        float bone_length{};
        float stiffness{};
        float drag{};
        float radius{};
        float cos_max_angle{-2.0f}; // < -1 means unlimited
        float sin_max_angle{0.0f};
    };

    std::vector<NodeData> nodes_;
    Vec3 gravity_{};
    float gravity_scale_{1.0f};
    int substeps_{1};
    float teleport_distance_{1.5f};

    bool initialized_{false};
    Vec3 prev_root_pos_{};
    std::vector<Vec3> curr_pos_;
    std::vector<Vec3> prev_pos_;
    std::vector<Quaternion> world_rot_;
    std::vector<Quaternion> local_delta_rot_;
};

} // namespace waterengine::animation
