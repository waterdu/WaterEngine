
#pragma once
#include "native_school.hpp"
#include "plate_foreground_native.hpp"
#include "plate_fountain_drops.hpp"
#include "filament_environment.hpp"
#include "flat_plate_native.hpp"
#include "../script/runner_plate.hpp"
#include <iostream>
#include <memory>
#include <stdexcept>

namespace desktop {
class PlatePipeline {
public:
    explicit PlatePipeline(filament::Engine& engine) : e(engine) {}
    ~PlatePipeline(){
        off();blend.reset();
        if(shaders[0])e.destroy(shaders[0]);
        if(shaders[1])e.destroy(shaders[1]);
        if(shaders[2])e.destroy(shaders[2]);
        if(shaders[3])e.destroy(shaders[3]);
        if(shaders[4])e.destroy(shaders[4]);
        if(shaders[5])e.destroy(shaders[5]);
        if(shaders[6])e.destroy(shaders[6]);
        if(shaders[7])e.destroy(shaders[7]);
        film.reset();if(shaders[8])e.destroy(shaders[8]);
        if(shaders[9])e.destroy(shaders[9]);
        if(shaders[10])e.destroy(shaders[10]);
        if(shaders[11])e.destroy(shaders[11]);
        if(shaders[12])e.destroy(shaders[12]);
        if(shaders[13])e.destroy(shaders[13]);
        if(neutral_sky)e.destroy(neutral_sky);
    }
    PlatePipeline(const PlatePipeline&)=delete;
    PlatePipeline& operator=(const PlatePipeline&)=delete;
    void off() {
        moving=nullptr;other=nullptr;prepared=false;
        current_idx=other_idx=-1;
        for(auto& a:fountain_mirror)a.reset();
        for(auto& a:fountain_spray)a.reset();
        for(auto& a:fountain_tubes)a.reset();
        mirror_active.fill(false);fountain_logged.fill(std::nullopt);
        for(auto& a:school)a.reset();
        for(auto& a:near_layers)a.reset();
        near_seen.fill(std::nullopt);
        for(auto& a:water)a.reset();
        for(auto& a:asset)a.reset();
        for(auto& a:flat)a.reset();
        for(auto& a:relit)a.reset();
        relight_seen.fill(std::nullopt);
        for(auto*& t:sky)if(t){e.destroy(t);t=nullptr;}
        current=nullptr;previous_tick.reset();
    }
    bool prepare(const waterengine::runner::PlateShow& program,uint32_t tick,unsigned w,unsigned h){
        if(current!=&program){
            off();
            const auto make=[&](const uint8_t* data,std::size_t bytes){
                auto* m=filament::Material::Builder().package(data,bytes).build(e);
                if(!m)throw std::runtime_error("embedded plate material is unsupported");
                return m;
            };
            alignas(8) static constexpr uint8_t surface_pkg[]={
#include "plate_surface.inc"
            };
            alignas(8) static constexpr uint8_t guard_pkg[]={
#include "plate_guard_background.inc"
            };
            alignas(8) static constexpr uint8_t blend_pkg[]={
#include "plate_cross_fade.inc"
            };
            alignas(8) static constexpr uint8_t water_pkg[]={
#include "plate_water_composite.inc"
            };
            alignas(8) static constexpr uint8_t school_pkg[]={
#include "plate_school_fish.inc"
            };
            alignas(8) static constexpr uint8_t clear_pkg[]={
#include "plate_school_clear.inc"
            };
            alignas(8) static constexpr uint8_t jet_pkg[]={
#include "plate_fountain_tube.inc"
            };
            alignas(8) static constexpr uint8_t spray_pkg[]={
#include "plate_fountain_droplet.inc"
            };
            alignas(8) static constexpr uint8_t film_pkg[]={
#include "plate_cinematic_finish.inc"
            };
            alignas(8) static constexpr uint8_t near_pkg[]={
#include "plate_foreground_geometry.inc"
            };
            const bool cinematic=program.film_grade||std::any_of(program.assets.begin(),program.assets.end(),
                [](const auto& pack){return pack.foreground.has_value();})||
                std::any_of(program.shots.begin(),program.shots.end(),
                [](const auto& shot){return shot.transition.has_value();});
            if(cinematic&&!shaders[8])shaders[8]=make(film_pkg,sizeof(film_pkg));
            if(cinematic&&!film)film=std::make_unique<plate_render::Blend>(e,*shaders[8],true);
            alignas(8) static constexpr uint8_t linked_sky[]={
#include "plate_sky_relight_background.inc"
            };
            alignas(8) static constexpr uint8_t linked_water[]={
#include "plate_sky_relight_water.inc"
            };
            alignas(8) static constexpr uint8_t flat_pkg[]={
#include "plate_flat_composite.inc"
            };
            alignas(8) static constexpr uint8_t procedural_pkg[]={
#include "flat_layer_procedural.inc"
            };
            if(!shaders[0])shaders[0]=make(surface_pkg,sizeof(surface_pkg));
            if(!shaders[1])shaders[1]=make(guard_pkg,sizeof(guard_pkg));
            if(!shaders[2])shaders[2]=make(blend_pkg,sizeof(blend_pkg));
            if(!blend)blend=std::make_unique<plate_render::Blend>(e,*shaders[2]);
            if(!neutral_sky) {
                using filament::Texture;
                neutral_sky=Texture::Builder().width(1).height(1).levels(1).sampler(Texture::Sampler::SAMPLER_CUBEMAP)
                    .format(Texture::InternalFormat::RGBA8).build(e);
                if(!neutral_sky)throw std::runtime_error("plate neutral sky cube allocation failed");
                auto* rgba=new uint8_t[24];
                std::fill(rgba,rgba+24,uint8_t(255));
                neutral_sky->setImage(e,0,0,0,0,1,1,6,Texture::PixelBufferDescriptor
                    (rgba,24,Texture::Format::RGBA,Texture::Type::UBYTE,[](void* p,size_t,void*){delete[] static_cast<uint8_t*>(p);}));
            }
            for(std::size_t i=0;i<program.assets.size();++i){
                const auto& p=program.assets[i];
                if(p.flat){
                    const auto procedural=std::any_of(program.shots.begin(),program.shots.end(),
                        [&](const auto& take){return take.asset==i&&take.flat&&
                          std::any_of(take.flat->effects.begin(),take.flat->effects.end(),[](const auto& fx){return fx.procedural_id;});});
                    if(procedural&&!shaders[13])shaders[13]=make(procedural_pkg,sizeof(procedural_pkg));
                    if(!procedural&&!shaders[12])shaders[12]=make(flat_pkg,sizeof(flat_pkg));
                    flat[i]=std::make_unique<plate_render::FlatPlate>(e);
                    flat[i]->init(*p.flat,p.camera,p.fallback_rgba,*shaders[procedural?13:12],procedural);
                    if(procedural)std::cout<<"RUNNER_PROCEDURAL_MATERIAL_PACK slot="<<i<<" kernels=15\n";
                    std::cout<<"RUNNER_PLATE_FLAT_LOAD slot="<<i<<" size="<<p.camera.width<<'x'<<p.camera.height
                             <<" sources=2 mask=1\n";
                    continue;
                }
                asset.at(i)=std::make_unique<plate_render::Plate>(e);
                if(!p.sky_cube.empty())sky[i]=environment_detail::load_radiance(e,p.sky_cube,false);
                if(!p.sky_cube.empty()&&!sky[i]){
                    std::cerr<<"RUNNER_PLATE_SKY_DEGRADED reason=invalid_ktx slot="<<i<<'\n';
                }
                if(p.relight){
                    try {
                        for(size_t k=0;k<i;++k)if(relit[k]){
                            const auto& q=*program.assets[k].relight;
                            if(q.hdr==p.relight->hdr&&q.lut==p.relight->lut){relit[i]=relit[k];break;}
                        }
                        if(!relit[i]){
                            relit[i]=std::make_shared<plate_sky_render::Textures>(e);
                            relit[i]->init(*p.relight);
                        }
                        if(!shaders[10])shaders[10]=make(linked_sky,sizeof(linked_sky));
                        if(p.water&&!shaders[11])shaders[11]=make(linked_water,sizeof(linked_water));
                        std::cout<<"RUNNER_PLATE_SKY_RELIGHT_LOAD slot="<<i<<" hdr=4096x1024 half=1 ridge=8192x1024 shared="
                                 <<(i>0&&relit[0]==relit[i])<<" linked_water="<<bool(p.water)<<'\n';
                    } catch(const std::exception& err){
                        relit[i].reset();
                        std::cerr<<"RUNNER_PLATE_SKY_RELIGHT_DEGRADED slot="<<i<<" reason="<<err.what()<<'\n';
                    }
                }
                asset[i]->init({p.camera,p.color,p.depth,p.vegetation,p.outdoor,sky[i]?sky[i]:neutral_sky,bool(sky[i])},
                                *shaders[0],*shaders[relit[i]?10:1]);
                if(p.foreground){
                    try {
                        if(!shaders[5])shaders[5]=make(clear_pkg,sizeof(clear_pkg));
                        if(!shaders[9])shaders[9]=make(near_pkg,sizeof(near_pkg));
                        near_layers[i]=std::make_unique<plate_near_render::Foreground>(e);
                        near_layers[i]->init(*p.foreground,p.camera,p.depth,asset[i]->source_optical_depth(),*shaders[9],*shaders[5]);
                        std::cout<<"RUNNER_PLATE_FOREGROUND_LOAD slot="<<i<<" grass="<<near_layers[i]->grass()
                                 <<" branches="<<near_layers[i]->branch()<<'\n';
                    } catch(const std::exception& err){
                        near_layers[i].reset();
                        std::cerr<<"RUNNER_PLATE_FOREGROUND_DEGRADED slot="<<i<<" reason="<<err.what()<<'\n';
                    }
                }
                if(const auto& a=p.water;a) {
                    try {
                        using namespace filament::math;
                        const auto column=[&](unsigned col){
                            return float3{a->camera_q20[col*3]/1048576.f,a->camera_q20[col*3+1]/1048576.f,
                                          a->camera_q20[col*3+2]/1048576.f};
                        };
                        plate_water_render::Pack pack{p.camera,a->surface_mask_z,a->bottom_color,a->bottom_z,
                             column(3),column(0),column(1),column(2),a->level_mm*.001f};
                        if(!shaders[3])shaders[3]=make(water_pkg,sizeof(water_pkg));
                        water[i]=std::make_unique<plate_water_render::WaterPass>(e);
                        water[i]->init(pack,*shaders[relit[i]?11:3]);
                        if(a->school){
                            if(!shaders[4])shaders[4]=make(school_pkg,sizeof(school_pkg));
                            if(!shaders[5])shaders[5]=make(clear_pkg,sizeof(clear_pkg));
                            school[i]=std::make_unique<plate_water_render::School>(e);
                            school[i]->init(*shaders[4],*shaders[5],pack,*a->school,a->fish_count,a->school_seed);
                        }
                        asset[i]->allow_sampled_depth();
                        if(const auto& fountain=a->fountain;fountain){
                            try {
                                if(!shaders[5])shaders[5]=make(clear_pkg,sizeof(clear_pkg));
                                if(!shaders[6])shaders[6]=make(jet_pkg,sizeof(jet_pkg));
                                if(!shaders[7])shaders[7]=make(spray_pkg,sizeof(spray_pkg));
                                fountain_tubes[i]=std::make_unique<plate_fountain_render::TubeSet>(e);
                                fountain_tubes[i]->init(asset[i]->native_world(),*shaders[6],pack,fountain->jets,false);
                                if(fountain->droplets_percent){
                                    fountain_spray[i]=std::make_unique<plate_fountain_render::DropSet>(e);
                                    fountain_spray[i]->init(asset[i]->native_world(),*shaders[7],pack,fountain->jets,asset[i]->source_optical_depth());
                                }
                                if(fountain->reflection_percent){
                                    fountain_mirror[i]=std::make_unique<plate_fountain_render::MirrorView>(e);
                                    fountain_mirror[i]->init(*shaders[6],*shaders[5],pack,fountain->jets);
                                }
                                std::cout<<"RUNNER_PLATE_FOUNTAIN_LOAD slot="<<i<<" jets="<<fountain->jets.size()
                                    <<" vertices_cap="<<fountain_tubes[i]->max_vertices()
                                    <<" sprites_cap="<<waterengine::rendering::plate_fountain::max_particles<<'\n';
                            } catch(const std::exception& err){
                                fountain_mirror[i].reset();fountain_spray[i].reset();fountain_tubes[i].reset();
                                std::cerr<<"RUNNER_PLATE_FOUNTAIN_DEGRADED slot="<<i<<" reason="<<err.what()<<'\n';
                            }
                        }
                        std::cout<<"RUNNER_PLATE_WATER_LOAD slot="<<i<<" hdr="<<bool(sky[i])<<" fish="
                                 <<(school[i]?school[i]->populated():0)<<" ripples="<<a->ripples.size()<<'\n';
                    } catch(const std::exception& err) {
                        school[i].reset();water[i].reset();
                        std::cerr<<"RUNNER_PLATE_WATER_DEGRADED slot="<<i<<" reason="<<err.what()<<'\n';
                    }
                }
                std::cout<<"RUNNER_PLATE_MESH slot="<<i<<" outdoor="<<p.outdoor<<" grid="
                         <<asset[i]->cols<<'x'<<asset[i]->rows<<" triangles="<<asset[i]->triangles()
                         <<" rejected_discontinuity="<<asset[i]->rejected<<" hdr="<<bool(sky[i])<<'\n';
            }
            current=&program;
        }
        const auto s=waterengine::runner::plate_sample(program,tick);
        if(!s.current)return false;
        const auto setup=[&](const auto& shot,uint32_t when)->plate_render::Plate*{
            if(shot.flat){
                flat.at(shot.asset)->prepare(w,h,*shot.flat,when,shot.begin,shot.end);
                if(!previous_tick||when%60u==0||when!=*previous_tick+1)
                    std::cout<<"RUNNER_PLATE_FLAT_TICK slot="<<unsigned(shot.asset)<<" tick="<<when
                             <<" active_fx="<<shot.flat->effects.size()<<"\n";
                return nullptr;
            }
            const auto motion=waterengine::rendering::plate::sample(shot.motion,shot.amount,when,shot.begin,shot.end);
            if(!motion)throw std::runtime_error("plate shot absent or motion outside author guard");
            plate_render::Settings grade;
            grade.gust=shot.gust_percent*.01f;
            grade.exposure=shot.exposure_percent*.01f;
            grade.haze=shot.distance_haze_per_mille*.001f;
            grade.shadow=shot.cloud_shadow_percent*.01f;
            grade.flash=shot.leaf_glint_percent*.01f;
            const auto& pack=program.assets.at(shot.asset);
            const auto convert=[](uint32_t b){
                const auto c=float(b&255)*.0039215686f;
                return c<=.04045f ? c*.07739938f : std::pow((c+.055f)*.9478673f,2.4f);
            };
            grade.fog_color={convert(pack.fallback_rgba>>24),convert(pack.fallback_rgba>>16),
                             convert(pack.fallback_rgba>>8)};
            if(!pack.outdoor)grade.shadow=0;
            auto& node=*asset.at(shot.asset);
            std::optional<plate_sky_render::Look> relight;
            if(relit[shot.asset]&&pack.relight){
                relight=plate_sky_render::sample(*relit[shot.asset],*pack.relight,when);
                if(pack.water){
                    const auto& basis=pack.water->camera_q20;
                    const auto vec=[&](size_t j){return filament::math::float3{basis[j]/1048576.f,
                                               basis[j+2]/1048576.f,-basis[j+1]/1048576.f};};
                    relight->basis_r=vec(0);relight->basis_u=vec(3);relight->basis_b=vec(6);
                }
                // One bounded, tick-derived exposure and horizon also grade the photographed depth.
                grade.exposure*=std::clamp(.21f+.59f*relight->optic.x+.26f*relight->sun.w,.18f,1.65f);
                grade.fog_color=grade.fog_color*.61f+filament::math::float3{relight->horizon.x,relight->horizon.y,relight->horizon.z}*.39f;
                grade.haze=std::max(grade.haze,relight->optic.y);
                if(!relight_seen[shot.asset]||when%60u==0||when!=*relight_seen[shot.asset]+1u){
                    std::cout<<"RUNNER_PLATE_SKY_RELIGHT_TICK slot="<<int(shot.asset)<<" tick="<<when
                             <<" sun_y="<<relight->sun.y<<" exposure="<<grade.exposure
                             <<" reflection="<<relight->reflection<<'\n';
                }
                relight_seen[shot.asset]=when;
            }
            node.prepare(w,h,when,*motion,grade,relight?&*relight:nullptr);
            const auto slot=shot.asset;
            if(near_layers[slot]){
                try {
                    auto& near=*near_layers[slot];
                    const auto n=near.prepare(w,h,when,*motion);
                    if(!near_seen[slot]||when%60u==0||when!=*near_seen[slot]+1u)
                        std::cout<<"RUNNER_PLATE_FOREGROUND_TICK slot="<<int(slot)<<" tick="<<when
                                 <<" weather="<<n<<" target="<<near.half_width()<<'x'<<near.half_height()<<'\n';
                    near_seen[slot]=when;
                } catch(const std::exception& err){
                    near_layers[slot].reset();
                    std::cerr<<"RUNNER_PLATE_FOREGROUND_DEGRADED slot="<<int(slot)<<" reason="<<err.what()<<'\n';
                }
            }
            if(water[shot.asset]){
                try {
                    using filament::math::float3;
                    const auto& a=*pack.water;
                    plate_water_render::Knobs opts;
                    opts.bend=a.bend_percent*.01f;opts.absorption=a.absorption_percent*.01f;
                    opts.reflected=a.reflection_percent*.01f;opts.glint=a.glint_percent*.01f;
                    opts.caustic=a.caustic_percent*.01f;opts.hdr=bool(sky[shot.asset]);
                    opts.shallow_tint=float3{a.tint_rgb[0]/255.f,a.tint_rgb[1]/255.f,a.tint_rgb[2]/255.f};
                    if(relight){
                        opts.lighting={relight->sun.x,-relight->sun.z,relight->sun.y};
                        opts.glint*=std::clamp(relight->sun.w*.8f,0.f,1.1f);
                        opts.caustic*=std::clamp(relight->sun.w*.75f,.08f,1.f);
                    }
                    if(school[shot.asset])school[shot.asset]->prepare(w,h,when,*motion,opts.absorption,opts.shallow_tint);
                    const auto wakes=a.school?waterengine::rendering::plate_water::fish_wakes(*a.school,a.fish_count,when,a.school_seed):
                        std::array<waterengine::rendering::plate_water::ActiveRipple,4>{};
                    const auto i=shot.asset;
                    std::array<waterengine::rendering::plate_water::ActiveRipple,5> impacts{};
                    size_t impact_count=0;float mirror_strength=0.f;
                    mirror_active[i]=false;
                    if(fountain_tubes[i]&&a.fountain){
                        try {
                            const auto& fs=*a.fountain;
                            plate_fountain_render::TubeLook look;
                            look.sky=sky[i]?sky[i]:neutral_sky;
                            look.hdr=bool(sky[i]);look.source_color=node.source_color();look.source_depth=node.source_optical_depth();
                            if(relight)look.sun=opts.lighting;
                            const auto tubes=fountain_tubes[i]->prepare(when,*motion,look);
                            const auto drops=fountain_spray[i]?fountain_spray[i]->prepare(when,*motion,fs.droplets_percent):0u;
                            mirror_active[i]=fountain_mirror[i]&&fountain_mirror[i]->prepare(w,h,when,*motion,look)>0;
                            mirror_strength=fs.reflection_percent*.01f;
                            if(fs.ripples_percent)for(const auto& j:fs.jets)
                                if(const auto wake=waterengine::rendering::plate_fountain::impact_ripple(j,when))
                                    impacts[impact_count++]={{wake->x,wake->y},wake->radius,wake->width,
                                                           wake->strength*fs.ripples_percent*.01};
                            if(!fountain_logged[i]||when%60u==0||when!=*fountain_logged[i]+1u){
                                std::cout<<"RUNNER_PLATE_FOUNTAIN_TICK slot="<<int(i)<<" tick="<<when<<" tubes="<<tubes
                                         <<" sprites="<<drops<<" reflected="<<(mirror_active[i]?tubes:0u)
                                         <<" waves="<<impact_count<<'\n';
                            }
                            fountain_logged[i]=when;
                        } catch(const std::exception& err){
                            fountain_mirror[i].reset();fountain_spray[i].reset();fountain_tubes[i].reset();
                            mirror_active[i]=false;impact_count=0;
                            std::cerr<<"RUNNER_PLATE_FOUNTAIN_DEGRADED slot="<<int(i)<<" reason="<<err.what()<<'\n';
                        }
                    }
                    water[i]->prepare(w,h,when,node.image(),sky[i]?sky[i]:neutral_sky,
                        school[i]?school[i]->image():nullptr,*motion,a.ripples,opts,node.geometry_depth(),wakes,
                        mirror_active[i]?fountain_mirror[i]->image():nullptr,mirror_strength,
                        std::span(impacts.data(),impact_count),relight?&*relight:nullptr);
                } catch(const std::exception& err) {
                    school[shot.asset].reset();water[shot.asset].reset();
                    std::cerr<<"RUNNER_PLATE_WATER_DEGRADED slot="<<int(shot.asset)<<" reason="<<err.what()<<'\n';
                }
            }
            return &node;
        };
        previous=nullptr;
        moving=setup(*s.current,s.local_underlying_tick);
        other=s.previous?setup(*s.previous,s.previous->end):nullptr;
        current_idx=int(s.current->asset);other_idx=s.previous?int(s.previous->asset):-1;
        if(other_idx==current_idx)throw std::runtime_error("two independent render targets require distinct adjacent packs");
        const bool mixing=other_idx>=0;
        const auto first=mixing?other_idx:current_idx;
        const auto image=[&](int i,plate_render::Plate* item){
            if(flat[size_t(i)])return flat[size_t(i)]->image();
            return water[size_t(i)]?water[size_t(i)]->image():item->image();
        };
        const auto light=[&](int i,plate_render::Plate* item)->const plate_render::CompositeGrade&{
            return flat[size_t(i)]?flat[size_t(i)]->lighting():item->lighting();
        };
        auto* near_a=near_layers[first].get();
        auto* near_b=mixing?near_layers[current_idx].get():nullptr;
        const bool cinematic=program.film_grade||bool(mixing&&s.current->transition)||near_a||near_b;
        output=cinematic?film.get():blend.get();
        const auto chosen_neutral=[](const auto& shot){
            return shot.flat&&shot.flat->effects.size()==1&&shot.flat->effects.front().neutral&&
                   shot.flat->effects.front().value.intensity!=0;
        };
        const bool neutral_readback=!cinematic&&chosen_neutral(*s.current)&&
                                    (!s.previous||chosen_neutral(*s.previous));
        output->set_neutral_diagnostic(neutral_readback);
        output->prepare_film(w,h,tick,mixing?s.current->transition:std::nullopt,program.film_grade);
        auto* reference=flat[size_t(first)]?flat[size_t(first)]->source_optical_depth():
                         (mixing?other:moving)->source_optical_depth();
        using filament::math::float4;
        output->prepare_near(near_a?near_a->layer():nullptr,near_b?near_b->layer():nullptr,
                            near_a?near_a->depth_layer():nullptr,near_b?near_b->depth_layer():nullptr,
                            reference,near_a?near_a->optics():float4{},near_b?near_b->optics():float4{});
        output->prepare(w,h,image(first,mixing?other:moving),mixing?image(current_idx,moving):nullptr,s.blend,
                        light(first,mixing?other:moving),light(current_idx,moving));
        prepared=true;
        previous=s.previous;
        if(!previous_tick||tick%60u==0||tick!=*previous_tick+1||was_mixing!=mixing){
            std::cout<<"RUNNER_PLATE_STAGE tick="<<tick<<" selected="<<int(s.current->asset)<<" mode="
                <<(s.current->flat?"flat":waterengine::runner::plate_motions[size_t(s.current->motion)])<<" mix="<<s.blend
                <<" geometry="<<((moving?moving->triangles():2)+(other?other->triangles():(mixing?2:0)))<<'\n';
        }
        was_mixing=mixing;previous_tick=tick;
        return true;
    }
    bool render(filament::Renderer& r){
        if(!prepared||current_idx<0||!output)return false;
        const auto draw=[&](int i,plate_render::Plate* node) {
            if(flat[size_t(i)]){flat[size_t(i)]->draw(r);return;}
            node->draw(r);
            if(school[size_t(i)])school[size_t(i)]->draw(r);
            if(mirror_active[size_t(i)])fountain_mirror[size_t(i)]->draw(r);
            if(water[size_t(i)])water[size_t(i)]->draw(r);
            if(near_layers[size_t(i)])near_layers[size_t(i)]->draw(r);
        };
        if(other_idx>=0)draw(other_idx,other);
        draw(current_idx,moving);
        output->draw(r);
        prepared=false;return true;
    }
private:
    filament::Engine& e;
    std::array<filament::Material*,14> shaders{};
    std::array<std::unique_ptr<plate_render::FlatPlate>,2> flat;
    std::array<std::shared_ptr<plate_sky_render::Textures>,2> relit;
    std::array<std::optional<uint32_t>,2> relight_seen{};

    std::array<std::unique_ptr<plate_near_render::Foreground>,2> near_layers;
    std::array<std::optional<uint32_t>,2> near_seen{};
    std::array<std::unique_ptr<plate_fountain_render::TubeSet>,2> fountain_tubes;
    std::array<std::unique_ptr<plate_fountain_render::DropSet>,2> fountain_spray;
    std::array<std::unique_ptr<plate_fountain_render::MirrorView>,2> fountain_mirror;
    std::array<bool,2> mirror_active{};
    std::array<std::optional<uint32_t>,2> fountain_logged{};
    std::array<std::unique_ptr<plate_water_render::WaterPass>,2> water;
    std::array<std::unique_ptr<plate_water_render::School>,2> school;
    int current_idx=-1,other_idx=-1;
    std::array<std::unique_ptr<plate_render::Plate>,2> asset;
    std::array<filament::Texture*,2> sky{};
    filament::Texture* neutral_sky{};
    std::unique_ptr<plate_render::Blend> blend,film;
    plate_render::Blend* output{};
    plate_render::Plate* moving{},*other{};
    const waterengine::runner::PlateShow* current{};
    const waterengine::runner::PlateShot* previous{};
    std::optional<uint32_t> previous_tick;
    bool prepared=false,was_mixing=false;
};
} // namespace desktop
