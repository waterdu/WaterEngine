#pragma once
#include "filament_kit.hpp"
#include "style_front_binding.hpp"
#include "waterengine/runner/atmosphere_timeline.hpp"
#include <filament/Color.h>
#include <filament/TextureSampler.h>
#include <utils/EntityManager.h>

namespace desktop {
class FilamentWeatherBackdrop {
public:
    FilamentWeatherBackdrop(filament::Engine& e,filament::Scene& s) : engine_(e),scene_(s) {}
    FilamentWeatherBackdrop(const FilamentWeatherBackdrop&)=delete;
    ~FilamentWeatherBackdrop() { clear(); }
    bool init(const std::string& path) {
        using namespace filament;
        if(material_)return true;
        material_=loadMaterialFile(engine_,path);
        if(!material_)return false;
        mi_=material_->createInstance();
        bind_world_style(mi_,nullptr,nullptr);
        vb_=VertexBuffer::Builder().vertexCount(4).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT4,0).build(engine_);
        ib_=IndexBuffer::Builder().indexCount(6).bufferType(IndexBuffer::IndexType::USHORT).build(engine_);
        if(!mi_ || !vb_ || !ib_){clear();return false;}
        // Four normalized corners at the far plane; opaque scene depth wins.
        static constexpr float points[]{-1,-1,1,1, -1,1,1,1, 1,1,1,1, 1,-1,1,1};
        static constexpr uint16_t triangles[]{0,3,1,1,3,2};
        vb_->setBufferAt(engine_,0,{points,sizeof(points)});
        ib_->setBuffer(engine_,{triangles,sizeof(triangles)});
        mesh_=utils::EntityManager::get().create();
        const auto code=RenderableManager::Builder(1).boundingBox({{0,0,0},{1,1,1}})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vb_,ib_)
            .material(0,mi_).priority(7).culling(false).castShadows(false).receiveShadows(false)
            .build(engine_,mesh_);
        if(code!=RenderableManager::Builder::Success){clear();return false;}
        return true;
    }
    void enable(bool want) {
        want=want&&bool(mesh_);
        if(want==enabled_)return;
        if(want)scene_.addEntity(mesh_);
        else scene_.remove(mesh_);
        enabled_=want;
    }
    [[nodiscard]] bool enabled()const { return enabled_; }
    bool style(filament::Texture* texture,filament::math::float3 observer,float reach){
        if(!mi_||!material_->hasParameter("styleEnabled"))return false;
        if(style_!=texture){bind_world_style(mi_,texture,nullptr);style_=texture;}
        if(texture){
            mi_->setParameter("styleObserver",observer);mi_->setParameter("styleReach",reach);
        }
        enable(texture!=nullptr);
        return texture!=nullptr;
    }
    void optics(filament::Texture* texture,filament::math::float3 moon,float yaw,float mix,
                filament::math::float4 discs,float solar_gain,float moon_gain) {
        if(!mi_ || !texture)return;
        using namespace filament;
        mi_->setParameter("panoramaCube",texture,TextureSampler(TextureSampler::MinFilter::LINEAR,
            TextureSampler::MagFilter::LINEAR));
        mi_->setParameter("moonDirection",moon);
        mi_->setParameter("dome",math::float4{std::cos(yaw),std::sin(yaw),mix,solar_gain});
        mi_->setParameter("discs",discs);
        mi_->setParameter("moonLuminance",moon_gain);
    }
    void update(const waterengine::runner::atmosphere::Frame& state,
                filament::math::float3 direction,filament::math::float3 sun,uint32_t tick,uint32_t duration) {
        if(!mi_)return;
        const auto p=[&](const char* n,const auto& c){mi_->setParameter(n,filament::math::float3{c[0],c[1],c[2]});};
        p("zenithColor",state.zenith);p("horizonColor",state.horizon);p("nadirColor",state.nadir);p("cloudColor",state.cloud);
        mi_->setParameter("solarDirection",direction);
        mi_->setParameter("solarColor",sun);
        mi_->setParameter("factors",filament::math::float4{state.cloud_cover_percent*.01f,state.stars_percent*.01f,
             std::clamp(state.key_percent*.01f,0.f,2.f),float(tick)*6.2831853f/float(duration)});
    }
private:
    void clear(){
        enable(false);
        if(mesh_){engine_.destroy(mesh_);utils::EntityManager::get().destroy(mesh_);mesh_={};}
        if(mi_){engine_.destroy(mi_);mi_=nullptr;}
        if(vb_){engine_.destroy(vb_);vb_=nullptr;}
        if(ib_){engine_.destroy(ib_);ib_=nullptr;}
        if(material_){engine_.destroy(material_);material_=nullptr;}
    }
    filament::Engine& engine_;
    filament::Scene& scene_;
    filament::Material* material_{};
    filament::MaterialInstance* mi_{};
    filament::Texture* style_{};
    filament::VertexBuffer* vb_{};
    filament::IndexBuffer* ib_{};
    utils::Entity mesh_{};
    bool enabled_{};
};
}
