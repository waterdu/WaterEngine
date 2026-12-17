#pragma once

#include "waterengine/animation/spring_bone.hpp"

#include <filament/Engine.h>
#include <filament/TransformManager.h>
#include <utils/Entity.h>

#include <cstddef>
#include <span>
#include <vector>

namespace desktop {

// Bridges waterengine::animation::SpringBoneChain with Filament's gltfio::Animator / TransformManager.
// Usage per frame (presentation only):
//   1. animator->applyAnimation(...) / applyCrossFade(...)
//   2. springAdapter.update(engine, dt, colliders, externalAccel)
//   3. animator->updateBoneMatrices()
// Supports optional paired outline entities so backface outline meshes stay 100% synced with body hair/cloth.
class FilamentSpringBoneAdapter {
public:
    struct BoundChain {
        utils::Entity root_entity;                       // Fixed parent anchor bone in body instance
        std::vector<utils::Entity> bone_entities;        // Chain bones in body instance (size == chain.size())
        std::vector<utils::Entity> outline_entities;     // Optional paired bones in outline instance (empty or same size)
        waterengine::animation::SpringBoneChain chain;
    };

    // Registers a validated spring chain bound to Filament bone entities.
    // Returns false if root is null, bone_entities is empty, sizes do not match config.nodes,
    // or outline_entities is non-empty with mismatched size.
    bool add_chain(utils::Entity root_entity,
                   std::vector<utils::Entity> bone_entities,
                   waterengine::animation::SpringChainConfig config,
                   std::vector<utils::Entity> outline_entities = {});

    [[nodiscard]] std::size_t chain_count() const noexcept { return chains_.size(); }

    // Resets all registered chains to the current TransformManager world pose.
    void reset_all(filament::Engine& engine) noexcept;

    // Steps all registered chains and writes local rotation deltas back to TransformManager
    // for both body and paired outline entities before animator->updateBoneMatrices().
    void update(filament::Engine& engine,
                float dt_seconds,
                std::span<const waterengine::animation::SpringCollider> colliders = {},
                waterengine::animation::Vec3 external_accel = {}) noexcept;

    void clear() noexcept { chains_.clear(); }

private:
    std::vector<BoundChain> chains_;
};

} // namespace desktop
