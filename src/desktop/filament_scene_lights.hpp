
#pragma once

#include "filament_environment.hpp"

#include <filament/IndirectLight.h>
#include <filament/LightManager.h>
#include <filament/RenderableManager.h>
#include <gltfio/FilamentAsset.h>
#include <utils/EntityManager.h>

namespace desktop {

// The built-in glTF PBR provider is used only by opted-in level models.
// This helper owns that stage's fixed light budget, without touching the camera or simulation.
class FilamentSceneLights {
public:
    FilamentSceneLights(filament::Engine& engine, filament::Scene& scene) : engine_(engine),scene_(scene) {}
    FilamentSceneLights(const FilamentSceneLights&)=delete;
    FilamentSceneLights& operator=(const FilamentSceneLights&)=delete;
    ~FilamentSceneLights() { clear(); }

    [[nodiscard]] bool apply(const waterengine::runner::SceneEnvironment* environment) {
        clear();
        if (!environment || !environment->pbr) return true;
        const auto& spec=*environment->pbr;
        using namespace filament;
        using math::float3;
        auto& entities=utils::EntityManager::get();
        const auto rgb=environment_detail::linear_rgb(environment->fill_rgb);
        const float3 color{rgb[0],rgb[1],rgb[2]};
        const auto* radiance=environment->radiance ? &*environment->radiance : nullptr;
        const auto reflection_lux=radiance && !radiance->reflections.empty() ? radiance->reflection_intensity_lux : 0;
        if (reflection_lux) {
            reflection_=environment_detail::load_radiance(engine_,radiance->reflections,true);
            if (!reflection_) return false;
        }
        const float ibl_intensity=static_cast<float>(reflection_lux>0?reflection_lux:spec.ambient_lux);
        ambient_base_=ibl_intensity;
        if (ibl_intensity>0) {
            // Filament has one IBL intensity. Scale the explicit diffuse
            // coefficient to keep diffuse energy independent of the specular map.
            const float diffuse_scale=static_cast<float>(spec.ambient_lux)/ibl_intensity;
            IndirectLight::Builder builder;
            if (radiance && radiance->has_irradiance_sh) {
                // Baked 3-band irradiance SH carries the environment's directional
                // diffuse shape; its luminance mean is 1 so ambient_lux keeps owning
                // the overall diffuse energy budget.
                float3 spherical_harmonics[9];
                for (size_t i=0;i<9;++i) {
                    const auto& c=radiance->irradiance_sh[i];
                    spherical_harmonics[i]=float3{c[0],c[1],c[2]}*diffuse_scale;
                }
                builder.irradiance(3,spherical_harmonics).intensity(ibl_intensity);
            } else {
                const float3 spherical_harmonics[1]={color*diffuse_scale};
                builder.irradiance(1,spherical_harmonics).intensity(ibl_intensity);
            }
            if (reflection_) builder.reflections(reflection_);
            ambient_=builder.build(engine_);
            if (!ambient_) return false;
            scene_.setIndirectLight(ambient_);
        }
        if (spec.key_lux) {
            const auto sun=entities.create();
            const float yaw=environment->key_yaw_degrees*.01745329252f;
            const float elevation=environment->key_elevation_degrees*.01745329252f;
            const auto srgb=environment_detail::linear_rgb(environment->key_rgb);
            LightManager::ShadowOptions shadow{};
            shadows_=spec.shadow_map_size!=0;
            if (shadows_) shadow.mapSize=static_cast<uint32_t>(spec.shadow_map_size);
            shadow.shadowFar=42.f;
            const auto status=LightManager::Builder(LightManager::Type::DIRECTIONAL)
                .direction(float3{-std::sin(yaw)*std::cos(elevation),-std::sin(elevation),-std::cos(yaw)*std::cos(elevation)})
                .color(float3{srgb[0],srgb[1],srgb[2]}).intensity(static_cast<float>(spec.key_lux))
                .castShadows(shadows_).shadowOptions(shadow).build(engine_,sun);
            if (status!=LightManager::Builder::Success) { entities.destroy(sun); return false; }
            lights_.push_back(sun);
            scene_.addEntity(sun);
        }
        for (const auto& light:spec.point_lights) {
            const auto id=entities.create();
            const auto color=environment_detail::linear_rgb(light.color_rgb);
            const auto status=LightManager::Builder(LightManager::Type::POINT)
                .position(float3{light.x_cm*.01f,light.y_cm*.01f,light.z_cm*.01f})
                .falloff(light.radius_cm*.01f).intensity(static_cast<float>(light.lumens))
                .color(float3{color[0],color[1],color[2]}).castShadows(false).build(engine_,id);
            if (status!=LightManager::Builder::Success) { entities.destroy(id); return false; }
            lights_.push_back(id);
            scene_.addEntity(id);
            if(light.flicker_percent) flickers_.push_back({id,float(light.lumens),
                light.flicker_percent*.01f,float(light.x_cm+light.z_cm)*.00131f});
        }
        return true;
    }
    void animate(float seconds,float local_ambient=1.f) {
        if(ambient_ && local_ambient!=ambient_multiplier_){
            ambient_->setIntensity(ambient_base_*local_ambient);
            ambient_multiplier_=local_ambient;
        }
        if(flickers_.empty()) return;
        auto& manager=engine_.getLightManager();
        for(const auto& pulse:flickers_) {
            const auto instance=manager.getInstance(pulse.id);
            if(!instance) continue;
            const float mod=.65f*std::sin(seconds*13.7f+pulse.phase)+.35f*std::sin(seconds*21.3f+pulse.phase*.63f);
            manager.setIntensity(instance,pulse.base*(1.f+pulse.amplitude*mod));
        }
    }
    void shadow_flags(const filament::gltfio::FilamentAsset& asset,bool cast,bool receive) {
        if (!shadows_) return;
        auto& renderables=engine_.getRenderableManager();
        for (size_t i=0;i<asset.getRenderableEntityCount();++i) {
            const auto instance=renderables.getInstance(asset.getRenderableEntities()[i]);
            if (!instance) continue;
            renderables.setCastShadows(instance,cast);
            renderables.setReceiveShadows(instance,receive);
        }
    }
private:
    float ambient_base_{},ambient_multiplier_{1.f};
    void clear() {
        shadows_=false;
        ambient_base_=0.f;
        ambient_multiplier_=1.f;
        flickers_.clear();
        for (auto entity:lights_) {
            scene_.remove(entity);
            engine_.destroy(entity);
            utils::EntityManager::get().destroy(entity);
        }
        lights_.clear();
        if (ambient_) {
            if (scene_.getIndirectLight()==ambient_) scene_.setIndirectLight(nullptr);
            engine_.destroy(ambient_);
            ambient_=nullptr;
        }
        if (reflection_) {
            engine_.destroy(reflection_);
            reflection_=nullptr;
        }
    }
    filament::Engine& engine_;
    filament::Scene& scene_;
    filament::IndirectLight* ambient_{};
    filament::Texture* reflection_{};
    std::vector<utils::Entity> lights_;
    struct Flicker { utils::Entity id; float base,amplitude,phase; };
    std::vector<Flicker> flickers_;
    bool shadows_{};
};
} // namespace desktop
