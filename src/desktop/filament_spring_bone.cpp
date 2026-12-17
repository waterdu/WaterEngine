#include "filament_spring_bone.hpp"

#include <math/mat4.h>
#include <math/quat.h>

#include <utility>

namespace desktop {
namespace {

using namespace filament;
using namespace filament::math;
using waterengine::animation::Affine3x4;
using waterengine::animation::Quaternion;

Affine3x4 to_affine3x4(const mat4f& m) noexcept {
    // Filament mat4f is column-major: m[col][row]. Affine3x4 is row-major: m[row][col].
    Affine3x4 out{};
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            out.m[r][c] = m[c][r];
        }
    }
    return out;
}

mat4f quat_to_mat4f(const Quaternion& q) noexcept {
    const quatf fq{q.w, q.x, q.y, q.z};
    return mat4f(fq);
}

} // namespace

bool FilamentSpringBoneAdapter::add_chain(utils::Entity root_entity,
                                          std::vector<utils::Entity> bone_entities,
                                          waterengine::animation::SpringChainConfig config,
                                          std::vector<utils::Entity> outline_entities) {
    if (root_entity.isNull() || bone_entities.empty() || bone_entities.size() != config.nodes.size()) {
        return false;
    }
    if (!outline_entities.empty() && outline_entities.size() != bone_entities.size()) {
        return false;
    }
    for (const auto& e : bone_entities) {
        if (e.isNull()) return false;
    }
    for (const auto& e : outline_entities) {
        if (e.isNull()) return false;
    }

    auto chain = waterengine::animation::SpringBoneChain::create(std::move(config));
    if (!chain.has_value()) return false;

    chains_.push_back(BoundChain{
        root_entity,
        std::move(bone_entities),
        std::move(outline_entities),
        std::move(*chain)
    });
    return true;
}

void FilamentSpringBoneAdapter::reset_all(Engine& engine) noexcept {
    auto& tm = engine.getTransformManager();
    for (auto& bound : chains_) {
        const auto rootInst = tm.getInstance(bound.root_entity);
        if (!rootInst) continue;
        const mat4f worldM = tm.getWorldTransform(rootInst);
        (void)bound.chain.reset(to_affine3x4(worldM));
    }
}

void FilamentSpringBoneAdapter::update(Engine& engine,
                                       float dt_seconds,
                                       std::span<const waterengine::animation::SpringCollider> colliders,
                                       waterengine::animation::Vec3 external_accel) noexcept {
    auto& tm = engine.getTransformManager();
    tm.openLocalTransformTransaction();
    for (auto& bound : chains_) {
        const auto rootInst = tm.getInstance(bound.root_entity);
        if (!rootInst) continue;

        const mat4f rootWorld = tm.getWorldTransform(rootInst);
        if (!bound.chain.step(to_affine3x4(rootWorld), dt_seconds, colliders, external_accel)) {
            continue;
        }

        const auto deltas = bound.chain.local_delta_rotations();
        for (std::size_t i = 0; i < bound.bone_entities.size(); ++i) {
            const mat4f deltaRot = quat_to_mat4f(deltas[i]);

            const auto bodyInst = tm.getInstance(bound.bone_entities[i]);
            if (bodyInst) {
                const mat4f baseLocal = tm.getTransform(bodyInst);
                // Apply spring local rotation delta around the bone's pivot (preserve local translation).
                mat4f updated = baseLocal * deltaRot;
                updated[3] = baseLocal[3];
                tm.setTransform(bodyInst, updated);
            }

            if (i < bound.outline_entities.size()) {
                const auto outInst = tm.getInstance(bound.outline_entities[i]);
                if (outInst) {
                    const mat4f baseOut = tm.getTransform(outInst);
                    mat4f updatedOut = baseOut * deltaRot;
                    updatedOut[3] = baseOut[3];
                    tm.setTransform(outInst, updatedOut);
                }
            }
        }
    }
    tm.commitLocalTransformTransaction();
}

} // namespace desktop
