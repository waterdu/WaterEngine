#pragma once

#include "waterengine/vfx/effect_track.hpp"
#include <filament/Engine.h>
#include <filament/LightManager.h>
#include <filament/MaterialInstance.h>
#include <filament/Scene.h>
#include <gltfio/FilamentAsset.h>
#include <gltfio/FilamentInstance.h>
#include <utils/EntityManager.h>
#include <array>

namespace desktop {

// Local render accents only. No shadow maps, simulation state or GLB reloads.
class VfxLightRig {
    using LocalEffectLight=waterengine::vfx::LocalEffectLight;
    static constexpr size_t limit=waterengine::vfx::LocalLightSlots::capacity;
    using Vec4=filament::math::float4;
public:
    VfxLightRig(filament::Engine& engine,filament::Scene& scene) : engine_(engine),scene_(scene) {}
    VfxLightRig(const VfxLightRig&)=delete;
    VfxLightRig& operator=(const VfxLightRig&)=delete;
    ~VfxLightRig() {
        clear();
        for(auto id:entities_)if(id){
            engine_.destroy(id);
            utils::EntityManager::get().destroy(id);
        }
    }

    bool sync(std::span<const LocalEffectLight> lights) noexcept {
        const bool update=count_ || !lights.empty();
        if(!update)return false;
        count_=lights.size();
        p_={}; c_={};
        for(size_t i=0;i<limit;++i) {
            if(i>=count_){
                if(visible_[i])scene_.remove(entities_[i]);
                visible_[i]=false;
                continue;
            }
            const auto& l=lights[i];
            p_[i]={l.pos.x,l.pos.y,l.pos.z,l.radius_m};
            c_[i]={l.rgb.x,l.rgb.y,l.rgb.z,l.strength};
            if(!ensure(i))continue;
            auto& m=engine_.getLightManager();
            const auto instance=m.getInstance(entities_[i]);
            m.setPosition(instance,{l.pos.x,l.pos.y,l.pos.z});
            m.setColor(instance,{l.rgb.x,l.rgb.y,l.rgb.z});
            m.setFalloff(instance,l.radius_m);
            m.setIntensityCandela(instance,1300.f*l.strength);
            if(!visible_[i])scene_.addEntity(entities_[i]);
            visible_[i]=true;
        }
        return update;
    }

    void bind(filament::gltfio::FilamentInstance* instance) const noexcept {
        if(!instance)return;
        const auto* ms=instance->getMaterialInstances();
        for(size_t i=0;i<instance->getMaterialInstanceCount();++i) {
            auto* m=ms[i];
            if(!m || !m->getMaterial()->hasParameter("fxLocalPosRange"))continue;
            m->setParameter("fxLocalPosRange",p_.data(),limit);
            m->setParameter("fxLocalRgbStrength",c_.data(),limit);
        }
    }
    void bind(filament::gltfio::FilamentAsset* asset) const noexcept {
        if(asset)bind(asset->getInstance());
    }
    void clear() noexcept { sync({}); }
private:
    bool ensure(size_t i) noexcept {
        if(entities_[i])return true;
        using filament::LightManager;
        auto id=utils::EntityManager::get().create();
        if(LightManager::Builder(LightManager::Type::POINT).intensity(0.f)
            .position({0,0,0}).falloff(1.f).castShadows(false).build(engine_,id)!=
                LightManager::Builder::Success){
            utils::EntityManager::get().destroy(id);
            return false;
        }
        entities_[i]=id;
        return true;
    }
    filament::Engine& engine_;
    filament::Scene& scene_;
    std::array<Vec4,limit> p_{},c_{};
    std::array<utils::Entity,limit> entities_{};
    std::array<bool,limit> visible_{};
    size_t count_{};
};

} // namespace desktop
