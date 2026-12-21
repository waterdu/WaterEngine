#pragma once
#include "declaration_schedule.hpp"
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <math/vec4.h>
#include <array>
#include <vector>
#include <unordered_set>

namespace desktop {

// Applies only to this stage instance's known glTF albedo parameters.
// Never touch a fighter, attached weapon, world projectile or UI material.
class StageDeclarationDim {
public:
    [[nodiscard]] bool bound() const noexcept {return bound_;}
    [[nodiscard]] size_t count() const noexcept {return base_.size();}
    void bind(filament::gltfio::FilamentAsset* stage,const std::array<filament::gltfio::FilamentAsset*,4>& protected_assets) {
        clear();bound_=true;
        if(!stage || !stage->getInstance())return;
        std::unordered_set<const filament::MaterialInstance*> unique;
        for(auto* object:protected_assets) if(object && object->getInstance()) {
            const auto* instance=object->getInstance();
            for(size_t i=0;i<instance->getMaterialInstanceCount();++i)
                unique.insert(instance->getMaterialInstances()[i]);
        }
        auto* instance=stage->getInstance();
        for(size_t i=0;i<instance->getMaterialInstanceCount();++i) {
            auto* m=instance->getMaterialInstances()[i];
            if(!m || !m->getMaterial()->hasParameter("baseColorFactor") || !unique.insert(m).second) continue;
            const auto rgba=m->getParameter<filament::math::float4>("baseColorFactor");
            if (!std::isfinite(rgba.r) || !std::isfinite(rgba.g) || !std::isfinite(rgba.b) || !std::isfinite(rgba.a)) continue;
            base_.push_back({m,rgba});
        }
    }
    void set(float factor) noexcept {
        if(factor==factor_)return;
        factor_=factor;
        for(const auto& item:base_)
            item.material->setParameter("baseColorFactor",
                filament::math::float4{item.color.r*factor,item.color.g*factor,item.color.b*factor,item.color.a});
    }
    void clear() noexcept {set(1.f);base_.clear();bound_=false;}
private:
    struct StageSurface {filament::MaterialInstance* material{};filament::math::float4 color{};};
    std::vector<StageSurface> base_;
    float factor_=1.f;
    bool bound_{};
};

} // namespace desktop
