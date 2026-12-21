
#pragma once

#include "filament_environment.hpp"
#include "celestial_radiance.hpp"
#include "filament_reflection_mixer.hpp"
#include "probe_box_material_state.hpp"

#include <filament/IndirectLight.h>
#include <filament/Color.h>
#include <chrono>
#include <iostream>
#include <filament/LightManager.h>
#include <filament/RenderableManager.h>
#include <gltfio/FilamentAsset.h>
#include <utils/EntityManager.h>

namespace desktop {

// The built-in glTF PBR provider is used only by opted-in level models.
// This helper owns that stage's fixed light budget, without touching the camera or simulation.
class FilamentSceneLights {
public:
    FilamentSceneLights(filament::Engine& engine, filament::Scene& scene) : engine_(engine),scene_(scene),mixer_(engine),celestial_(engine) {}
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
        const auto* radiance=environment->radiance ? &*environment->radiance : nullptr;
        const auto reflection_lux=radiance && !radiance->reflections.empty() ? radiance->reflection_intensity_lux : 0;
        if (reflection_lux) {
            reflection_=environment_detail::load_radiance(engine_,radiance->reflections,true);
            if (!reflection_) return false;
        }
        const float ibl_intensity=static_cast<float>(reflection_lux>0?reflection_lux:spec.ambient_lux);
        ambient_base_=ibl_intensity;
        if (ibl_intensity>0) {
            ambient_=build_ambient(*environment,reflection_,ibl_intensity);
            if (!ambient_) return false;
            scene_.setIndirectLight(ambient_);
        }
        probes_=environment->reflection_probes;
        std::size_t resident_texel_bytes=0;
        unsigned loaded=0;
        for (std::size_t i=0;i<probes_.size();++i) {
            const auto& spec=probes_[i];
            if (spec.texture.empty()) continue; // earlier diagnosed, keep global
            auto& item=local_[i];
            item.texture=environment_detail::load_radiance(engine_,spec.texture,true);
            if (item.texture) item.light=build_ambient(*environment,item.texture,float(spec.intensity_lux));
            if (!item.light) {
                if (item.texture) { engine_.destroy(item.texture);item.texture=nullptr; }
                std::cerr << "RUNNER_REFLECTION_PROBE_FALLBACK id=" << spec.id
                          << " reason=invalid_or_unavailable_cube\n";
                continue;
            }
            ++loaded;
            available_|=1u<<i;
            for (size_t l=0;l<item.texture->getLevels();++l)
                resident_texel_bytes+=24u*item.texture->getWidth(l)*item.texture->getHeight(l);
        }
        if (available_ && environment->reflection_probe_blend_cm) {
            std::array<std::filesystem::path,waterengine::runner::probe_mix_sources> paths{};
            std::array<float,waterengine::runner::probe_mix_sources> intensities{};
            if (reflection_ && radiance) paths[waterengine::runner::global_reflection_probe]=radiance->reflections;
            intensities[waterengine::runner::global_reflection_probe]=ambient_base_;
            for (size_t i=0;i<probes_.size();++i) {
                if (!(available_&(1u<<i))) continue;
                paths[i]=probes_[i].texture;
                intensities[i]=float(probes_[i].intensity_lux);
            }
            if (mixer_.configure(paths,intensities)) {
                mixed_light_=build_ambient(*environment,mixer_.texture(),mixer_.base_lux());
                if (mixed_light_) {
                    mix_cm_=environment->reflection_probe_blend_cm;
                    std::cout << "RUNNER_REFLECTION_MIX_READY blend_cm=" << mix_cm_
                              << " cube_bytes=" << mixer_.nominal_cube_bytes() << '\n';
                } else mixer_.clear();
            }
            if (!mix_cm_) std::cerr << "RUNNER_REFLECTION_MIX_FALLBACK reason=incompatible_or_unavailable_cubemaps\n";
        }
        if (!probes_.empty())
            std::cout << "RUNNER_REFLECTION_PROBES enabled=" << loaded << " authored=" << probes_.size()
                      << " local_texel_bytes=" << resident_texel_bytes << " mode=single_scene_ibl\n";
        if(environment->panorama_cycle && environment->panorama_cycle->ambient_interval_ticks &&
           !celestial_.configure(environment->panorama_cycle->sky))
            std::cerr<<"RUNNER_PANORAMA_AMBIENT_FALLBACK reason=runtime_cube_source_unavailable\n";
        if (spec.key_lux) {
            const auto sun=entities.create();
            const float yaw=environment->key_yaw_degrees*.01745329252f;
            const float elevation=environment->key_elevation_degrees*.01745329252f;
            const auto srgb=environment_detail::linear_rgb(environment->key_rgb);
            LightManager::ShadowOptions shadow{};
            shadows_=spec.shadow_map_size!=0;
            if (shadows_) shadow.mapSize=static_cast<uint32_t>(spec.shadow_map_size);
            shadow.shadowFar=spec.key_shadow_far_cm*.01f;
            if(const auto& authored=environment->directional_shadows){
                shadow.stable=authored->stable;
                shadow.shadowCascades=uint8_t(authored->cascades);
                for(size_t i=0;i<3;++i)shadow.cascadeSplitPositions[i]=authored->split[i];
                shadow.shadowNearHint=authored->near_hint_cm*.01f;
                shadow.normalBias=authored->normal_bias_percent*.01f;
                shadow.constantBias=authored->constant_bias_mm*.001f;
                std::cout<<"RUNNER_DIRECTIONAL_SHADOWS stable="<<shadow.stable
                         <<" csm="<<unsigned(shadow.shadowCascades)<<" map="<<shadow.mapSize
                         <<" pcf=native clip_m="<<shadow.shadowFar<<" normal_bias="<<shadow.normalBias<<'\n';
            }
            const auto status=LightManager::Builder(LightManager::Type::DIRECTIONAL)
                .direction(float3{-std::sin(yaw)*std::cos(elevation),-std::sin(elevation),-std::cos(yaw)*std::cos(elevation)})
                .color(float3{srgb[0],srgb[1],srgb[2]}).intensity(static_cast<float>(spec.key_lux))
                .castShadows(shadows_).shadowOptions(shadow).build(engine_,sun);
            if (status!=LightManager::Builder::Success) { entities.destroy(sun); return false; }
            lights_.push_back(sun);
            primary_=sun;
            solar_base_=float(spec.key_lux);
            scene_.addEntity(sun);
        }
        using waterengine::runner::LocalLightKind;
        waterengine::runner::LocalLightBudget budget(unsigned(spec.max_local_lights),unsigned(spec.max_local_shadow_faces));
        unsigned spawned_lamps=0,culled_lamps=0,point_shadows=0,spot_shadows=0,shadow_faces=0,shadow_downgraded=0;
        for (const auto& light:spec.point_lights) {
            if (!budget.claim(LocalLightKind::point,false).illuminated) { ++culled_lamps; continue; }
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
            else steady_lamps_.push_back({id,float(light.lumens)});
            ++spawned_lamps;
        }
        for (const auto& typed:spec.local_lights) {
            const auto allocation=budget.claim(typed.kind,typed.shadow_map_size!=0);
            if (!allocation.illuminated) { ++culled_lamps; continue; }
            const auto& light=typed.source;
            const bool spot=typed.kind==waterengine::runner::LocalLightKind::spot;
            const auto id=entities.create();
            const auto color=environment_detail::linear_rgb(light.color_rgb);
            LightManager::Builder lamp(spot?LightManager::Type::FOCUSED_SPOT:LightManager::Type::POINT);
            lamp.position(float3{light.x_cm*.01f,light.y_cm*.01f,light.z_cm*.01f})
                .falloff(light.radius_cm*.01f).intensity(float(light.lumens))
                .color(float3{color[0],color[1],color[2]}).castShadows(allocation.shadowed);
            if (spot) {
                constexpr float radians=.01745329252f;
                const float yaw=typed.yaw_degrees*radians,pitch=typed.pitch_degrees*radians;
                lamp.direction(float3{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)})
                    .spotLightCone(typed.inner_degrees*radians,typed.outer_degrees*radians);
            }
            if (allocation.shadowed) {
                LightManager::ShadowOptions s{};
                s.mapSize=unsigned(typed.shadow_map_size);
                lamp.shadowOptions(s);
                shadows_=true;
                shadow_faces+=allocation.shadow_faces;
                if(spot)++spot_shadows; else ++point_shadows;
            } else if (typed.shadow_map_size) ++shadow_downgraded;
            if (lamp.build(engine_,id)!=LightManager::Builder::Success) { entities.destroy(id); return false; }
            lights_.push_back(id);
            scene_.addEntity(id);
            ++spawned_lamps;
            if(light.flicker_percent) flickers_.push_back({id,float(light.lumens),
                light.flicker_percent*.01f,float(light.x_cm+light.z_cm)*.00131f});
            else steady_lamps_.push_back({id,float(light.lumens)});
        }
        if(spec.authored_local_budget) {
            std::cout<<"RUNNER_LOCAL_LIGHT_BUDGET authored="<<(spec.point_lights.size()+spec.local_lights.size())
                <<" lit="<<spawned_lamps<<" culled="<<culled_lamps
                <<" point_shadowed="<<point_shadows<<" spot_shadowed="<<spot_shadows
                <<" assigned_faces="<<shadow_faces<<" shadow_downgraded="<<shadow_downgraded
                <<" maximum_lights="<<spec.max_local_lights<<" max_shadow_faces="<<spec.max_local_shadow_faces<<'\n';
        }
        return true;
    }
    [[nodiscard]] bool has_reflection_probes() const noexcept { return available_!=0; }
    [[nodiscard]] bool choose_reflection_probe(const filament::math::double3& eye,bool trace=false) {
        using namespace waterengine::runner;
        if (!available_) return false;
        if (mixed_light_) {
            const auto weights=probe_mix_weights(probes_,available_,{eye.x*100.,eye.y*100.,eye.z*100.},mix_cm_);
            const auto only=weights.only_source();
            const bool was_mixed=mixed_active_;
            const auto previous=active_probe_;
            mixed_active_=only==probe_mix_many;
            if (mixed_active_) mixer_.upload(weights);
            else active_probe_=only;
            if (mixed_active_!=was_mixed || (!mixed_active_ && active_probe_!=previous)) {
                auto* light=active_light();
                if (light) light->setIntensity(active_intensity()*ambient_multiplier_);
                scene_.setIndirectLight(light);
            }
            if (trace && (!last_weights_ || weights!=*last_weights_))
                std::cout<< "RUNNER_REFLECTION_MIX weights=" << weights.value[0] << ',' << weights.value[1]
                         << ',' << weights.value[2] << ',' << weights.value[3] << ',' << weights.value[global_reflection_probe]
                         << " updates=" << mixer_.updates() << " uploaded_bytes=" << mixer_.uploaded_bytes() << '\n';
            last_weights_=weights;
            return false; // spatial interpolation; do not clear frame history at each intermediate weight
        }
        const auto next=select_reflection_probe(probes_,available_,
            {eye.x*100.,eye.y*100.,eye.z*100.},active_probe_);
        if (next==active_probe_) return false;
        active_probe_=next;
        auto* light=active_light();
        if (light) light->setIntensity(active_intensity()*ambient_multiplier_);
        scene_.setIndirectLight(light);
        std::cout << "RUNNER_REFLECTION_PROBE_ACTIVE id="
                  << (active_probe_==global_reflection_probe?"global":probes_[active_probe_].id)
                  << " camera_cm=" << eye.x*100. << ',' << eye.y*100. << ',' << eye.z*100. << '\n';
        return true;
    }
    [[nodiscard]] BoxProbeMaterialState box_state() const noexcept {
        using namespace waterengine::runner;
        BoxProbeMaterialState s;
        ProbeMixWeights weights;
        if (mixed_light_ && last_weights_) weights=*last_weights_;
        else weights.value[active_probe_]=probe_mix_quanta;
        bool supported=false;
        for (std::size_t i=0;i<probes_.size();++i) {
            const auto& p=probes_[i];
            if (!(available_&(1u<<i)) || !local_[i].texture) continue;
            if (p.capture_box) {
                supported=true;
                const auto& b=*p.capture_box;
                s.lo[i]={b.lo_cm[0]*.01f,b.lo_cm[1]*.01f,b.lo_cm[2]*.01f};
                s.hi[i]={b.hi_cm[0]*.01f,b.hi_cm[1]*.01f,b.hi_cm[2]*.01f};
                s.center[i]={b.center_cm[0]*.01f,b.center_cm[1]*.01f,b.center_cm[2]*.01f,1.f};
            }
            s.textures[i]=local_[i].texture;
            s.mip_max[i]=float(local_[i].texture->getLevels()-1u);
            s.intensity[i]=float(weights.value[i])*float(p.intensity_lux)*ambient_multiplier_/float(probe_mix_quanta);
        }
        if (reflection_) {
            s.textures[global_reflection_probe]=reflection_;
            s.global_mip=float(reflection_->getLevels()-1u);
            s.global_lux=ambient_base_*ambient_multiplier_*float(weights.value[global_reflection_probe])/float(probe_mix_quanta);
        }
        s.enabled=supported && (s.intensity.x+s.intensity.y+s.intensity.z+s.intensity.w+s.global_lux>0.f);
        return s;
    }
    void solar(filament::math::float3 direction,filament::math::float3 color,float intensity) {
        auto& manager=engine_.getLightManager();
        const auto forced=manager.getInstance(primary_);
        if(forced){
            manager.setDirection(forced,-direction);
            manager.setColor(forced,color);
            manager.setIntensity(forced,solar_base_*intensity);
        }
    }
    void disable_celestial(){
        if(scene_.getIndirectLight()==celestial_light_ && celestial_light_)scene_.setIndirectLight(ambient_);
        if(celestial_light_)engine_.destroy(celestial_light_);
        celestial_light_=nullptr;celestial_light_tick_.reset();
    }
    void update_celestial(const waterengine::runner::SceneEnvironment& env,uint32_t tick,bool trace){
        if(!env.panorama_cycle || !env.panorama_cycle->ambient_interval_ticks || !env.day_cycle || !celestial_.ready())return;
        const auto& profile=*env.panorama_cycle;
        const auto& day=*env.day_cycle;
        using waterengine::rendering::authored_sky::cache_window;
        const auto cell=cache_window(tick,day.duration,unsigned(profile.ambient_interval_ticks),day.loop);
        if(!cell || (celestial_light_tick_ && *celestial_light_tick_==cell->a))return;
        const auto frame=day.at(cell->a).frame;
        const auto start=std::chrono::steady_clock::now(); // diagnostic only, never drives state
        if(!celestial_.update(cell->a,frame,profile,filament::Color::cct(frame.cct_kelvin)))return;
        auto* next=filament::IndirectLight::Builder().radiance(3,celestial_.harmonics().data())
            .reflections(celestial_.texture()).intensity(float(profile.ambient_lux)*ambient_multiplier_).build(engine_);
        if(!next)return;
        // Schema excludes dynamic ambient with explicit probe/irradiance ownership.
        scene_.setIndirectLight(next);
        if(celestial_light_)engine_.destroy(celestial_light_);
        celestial_light_=next;celestial_light_tick_=cell->a;celestial_lux_=float(profile.ambient_lux);
        if(trace)std::cout<<"RUNNER_PANORAMA_AMBIENT tick="<<tick<<" cell="<<cell->a
            <<" side="<<CelestialRadiance::side<<" mip_levels="<<CelestialRadiance::levels
            <<" uploads="<<celestial_.uploads()<<" rebuild_cpu_us="
            <<std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count()<<'\n';
    }
    void animate(float seconds,float local_ambient=1.f,float lamp_multiplier=1.f) {
        if (auto* light=active_light();light && local_ambient!=ambient_multiplier_) {
            light->setIntensity(active_intensity()*local_ambient);
        }
        ambient_multiplier_=local_ambient;
        auto& manager=engine_.getLightManager();
        if(last_lamp_!=lamp_multiplier){
            last_lamp_=lamp_multiplier;
            for(const auto& lamp:steady_lamps_){
                const auto id=manager.getInstance(lamp.first);
                if(id)manager.setIntensity(id,lamp.second*lamp_multiplier);
            }
        }

        for(const auto& pulse:flickers_) {
            const auto instance=manager.getInstance(pulse.id);
            if(!instance) continue;
            const float mod=.65f*std::sin(seconds*13.7f+pulse.phase)+.35f*std::sin(seconds*21.3f+pulse.phase*.63f);
            manager.setIntensity(instance,pulse.base*lamp_multiplier*(1.f+pulse.amplitude*mod));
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
    filament::IndirectLight* build_ambient(const waterengine::runner::SceneEnvironment& env,
            filament::Texture* texture,float intensity) {
        using namespace filament;
        using math::float3;
        IndirectLight::Builder builder;
        // Same diffuse source as the default scene. Compensate the single
        // IBL intensity for the author's per-probe specular energy scale.
        const float diffuse_scale=float(env.pbr->ambient_lux)/intensity;
        if (env.radiance && env.radiance->has_irradiance_sh) {
            float3 spherical_harmonics[9];
            for (size_t i=0;i<9;++i) {
                const auto& c=env.radiance->irradiance_sh[i];
                spherical_harmonics[i]=float3{c[0],c[1],c[2]}*diffuse_scale;
            }
            builder.irradiance(3,spherical_harmonics).intensity(intensity);
        } else {
            const auto rgb=environment_detail::linear_rgb(env.fill_rgb);
            const float3 spherical_harmonics[1]={float3{rgb[0],rgb[1],rgb[2]}*diffuse_scale};
            builder.irradiance(1,spherical_harmonics).intensity(intensity);
        }
        if (texture) builder.reflections(texture);
        return builder.build(engine_);
    }
    filament::IndirectLight* active_light() const noexcept {
        if (mixed_active_) return mixed_light_;
        if(celestial_light_)return celestial_light_;
        return active_probe_==waterengine::runner::global_reflection_probe?ambient_:local_[active_probe_].light;
    }
    float active_intensity() const noexcept {
        if (mixed_active_) return mixer_.base_lux();
        if(celestial_light_)return celestial_lux_;
        return active_probe_==waterengine::runner::global_reflection_probe?ambient_base_:float(probes_[active_probe_].intensity_lux);
    }
    float ambient_base_{},ambient_multiplier_{1.f};
    std::vector<waterengine::runner::SceneReflectionProbe> probes_;
    struct LocalProbe { filament::Texture* texture{}; filament::IndirectLight* light{}; };
    std::array<LocalProbe,waterengine::runner::max_reflection_probes> local_{};
    std::size_t active_probe_=waterengine::runner::global_reflection_probe;
    unsigned available_=0;
    FilamentReflectionMixer mixer_;
    CelestialRadiance celestial_;
    filament::IndirectLight* celestial_light_{};
    std::optional<uint32_t> celestial_light_tick_;
    float celestial_lux_{};
    filament::IndirectLight* mixed_light_=nullptr;
    int mix_cm_=0;
    bool mixed_active_=false;
    std::optional<waterengine::runner::ProbeMixWeights> last_weights_;
    void clear() {
        disable_celestial();celestial_.clear();
        shadows_=false;
        ambient_base_=0.f;
        ambient_multiplier_=1.f;
        flickers_.clear();
        steady_lamps_.clear();
        primary_={};solar_base_=0.f;last_lamp_=1.f;
        for (auto entity:lights_) {
            scene_.remove(entity);
            engine_.destroy(entity);
            utils::EntityManager::get().destroy(entity);
        }
        lights_.clear();
        if (available_ && scene_.getIndirectLight()==active_light()) scene_.setIndirectLight(nullptr);
        if (mixed_light_) engine_.destroy(mixed_light_);
        mixed_light_=nullptr;
        mix_cm_=0;
        mixed_active_=false;
        last_weights_.reset();
        mixer_.clear();
        for (auto& item:local_) {
            if (item.light) engine_.destroy(item.light);
            if (item.texture) engine_.destroy(item.texture);
            item={};
        }
        available_=0;
        probes_.clear();
        active_probe_=waterengine::runner::global_reflection_probe;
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
    std::vector<std::pair<utils::Entity,float>> steady_lamps_;
    utils::Entity primary_{};
    float solar_base_{},last_lamp_=1.f;
    bool shadows_{};
};
} // namespace desktop

