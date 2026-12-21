#pragma once

#include "filament_vfx.hpp"
#include "../script/runner_environment.hpp"
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/RenderableManager.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <math/vec3.h>
#include <utils/EntityManager.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iostream>

namespace desktop {
namespace runner = waterengine::runner;
namespace vfx = waterengine::vfx;

// One Filament manual-instancing renderable and one immutable seed texture per
// entered stage. During playback the GPU evaluates all transforms analytically.
class FilamentGpuDebris {
public:
    FilamentGpuDebris(filament::Engine& engine, filament::Scene& scene) : engine_(engine), scene_(scene) {}
    ~FilamentGpuDebris() { reset(); }
    FilamentGpuDebris(const FilamentGpuDebris&) = delete;
    FilamentGpuDebris& operator=(const FilamentGpuDebris&) = delete;

    void reset() {
        if (entity_) {
            if (visible_) scene_.remove(entity_);
            engine_.destroy(entity_);
            utils::EntityManager::get().destroy(entity_);
            entity_ = {};
        }
        if (instance_) { engine_.destroy(instance_); instance_ = nullptr; }
        if (texture_) { engine_.destroy(texture_); texture_ = nullptr; }
        if (vertices_) { engine_.destroy(vertices_); vertices_ = nullptr; }
        if (indices_) { engine_.destroy(indices_); indices_ = nullptr; }
        if (material_) { engine_.destroy(material_); material_ = nullptr; }
        visible_=false; failed_=false; have_tick_=false; last_span_={};
    }

    void sync(const runner::SceneGpuDebris& options, uint64_t tick, bool diagnostics) {
        if (!options.emission.enabled || failed_ || (have_tick_ && last_tick_==tick)) return;
        have_tick_=true; last_tick_=tick;
        const auto span=vfx::debris_draw_span(options.emission,tick);
        if (span.count==0) {
            if (visible_) {
                scene_.remove(entity_);
                visible_=false;
                if(diagnostics) std::cout << "RUNNER_GPU_DEBRIS instances=0 draws=0\n";
            }
            last_span_={};
            return;
        }
        if (!entity_ && !create(options)) {
            reset(); failed_=true;
            std::cerr << "RUNNER_GPU_DEBRIS unavailable; effect skipped (requires manual instancing and RGBA32F)\n";
            return;
        }
        auto& rm=engine_.getRenderableManager();
        const auto drawable=rm.getInstance(entity_);
        if (last_span_!=span) {
            if (last_span_.count!=span.count) rm.setInstanceCount(drawable,span.count);
            if (!visible_ || last_span_.first!=span.first)
                instance_->setParameter("firstParticle",int32_t(span.first));
            if(diagnostics) std::cout << "RUNNER_GPU_DEBRIS instances=" << rm.getInstanceCount(drawable)
                << " first=" << span.first << " triangles=" << 8u*span.count << " draws=1\n";
            last_span_=span;
        }
        clock_={float(tick-options.emission.start_tick),
            options.gravity_cm_s2*.01f,options.floor_cm*.01f,0.f};
        full_birth_tick_=float(options.emission.spread_ticks);
        instance_->setParameter("clock",clock_);
        if (!visible_) {
            scene_.addEntity(entity_);
            visible_=true;
        }
    }
    // This does not change active entities, spawn data, or the deterministic clock.
    bool subframe_possible(float ticks) const noexcept {
        return visible_ && last_span_.first==0 && ticks>0 &&
            clock_.x-ticks>=full_birth_tick_ && clock_.x-ticks<last_motion_tick_;
    }
    bool use_earlier_subframe(float ticks) {
        if (!subframe_possible(ticks)) return false;
        auto older=clock_;
        older.x-=ticks;
        instance_->setParameter("clock",older);
        return true;
    }
    void restore_subframe() { instance_->setParameter("clock",clock_); }
private:
    using float3=filament::math::float3;
    using float4=filament::math::float4;
    struct Vertex { float3 position; float4 frame; };

    static float srgb(float c) { return c <= .04045f ? c/12.92f : std::pow((c+.055f)/1.055f,2.4f); }
    static float3 color(uint32_t rgb) {
        return {srgb(float((rgb>>16)&255)/255.f),srgb(float((rgb>>8)&255)/255.f),srgb(float(rgb&255)/255.f)};
    }

    bool create(const runner::SceneGpuDebris& cfg) {
        using namespace filament;
        if (!Texture::isTextureFormatSupported(engine_,Texture::InternalFormat::RGBA32F)) return false;
        static constexpr uint8_t compiledMaterial[]={
#include "gpu_debris.inc"
        };
        material_=Material::Builder().package(compiledMaterial,sizeof compiledMaterial).build(engine_);
        if (!material_) return false;
        instance_=material_->createInstance();
        if (!instance_) return false;
        constexpr size_t width=256;
        const size_t height=3*((cfg.emission.count+width-1)/width);
        texture_=Texture::Builder().width(width).height(height).levels(1)
            .sampler(Texture::Sampler::SAMPLER_2D).format(Texture::InternalFormat::RGBA32F).build(engine_);
        if (!texture_) return false;
        auto* pixels=new float[width*height*4]{};
        for (uint32_t i=0;i<cfg.emission.count;++i) {
            const auto p=vfx::debris_initial(cfg.emission,i);
            const size_t k=((i>>8)*3*width+(i&255))*4;
            std::copy(p.origin_birth.begin(),p.origin_birth.end(),pixels+k);
            std::copy(p.velocity_size.begin(),p.velocity_size.end(),pixels+k+width*4);
            std::copy(p.spin_hue.begin(),p.spin_hue.end(),pixels+k+2*width*4);
        }
        texture_->setImage(engine_,0,Texture::PixelBufferDescriptor(pixels,width*height*4*sizeof(float),
            Texture::Format::RGBA,Texture::Type::FLOAT,
            [](void* p,size_t,void*){delete[] static_cast<float*>(p);}));
        instance_->setParameter("spawnData",texture_,TextureSampler(TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST));
        const float3 origin={cfg.origin_x_cm*.01f,cfg.origin_y_cm*.01f,cfg.origin_z_cm*.01f};
        instance_->setParameter("origin",origin);
        instance_->setParameter("stoneLight",color(cfg.light_rgb));
        instance_->setParameter("stoneDark",color(cfg.dark_rgb));

        const float3 points[]={{.72f,.04f,.03f},{.06f,.00f,.60f},{-.52f,-.04f,-.02f},
            {-.12f,.06f,-.44f},{-.09f,.66f,.04f},{.14f,-.30f,.07f}};
        const uint8_t faces[8][3]={{4,1,0},{4,2,1},{4,3,2},{4,0,3},{5,0,1},{5,1,2},{5,2,3},{5,3,0}};
        vertices_=VertexBuffer::Builder().vertexCount(24).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,offsetof(Vertex,position),sizeof(Vertex))
            .attribute(VertexAttribute::TANGENTS,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,frame),sizeof(Vertex)).build(engine_);
        indices_=IndexBuffer::Builder().indexCount(24).bufferType(IndexBuffer::IndexType::USHORT).build(engine_);
        if (!vertices_ || !indices_) return false;
        auto* vertices=new Vertex[24];
        auto* indices=new uint16_t[24];
        for (size_t f=0;f<8;++f) {
            const auto a=points[faces[f][0]], b=points[faces[f][1]], c=points[faces[f][2]];
            const auto n=normalize(cross(b-a,c-a));
            const float4 t= n.z < -.99999f ? float4{1,0,0,.00001f}:normalize(float4{-n.y,n.x,0,1+n.z});
            vertices[3*f]={a,t}; vertices[3*f+1]={b,t}; vertices[3*f+2]={c,t};
            for(uint16_t v=0;v<3;++v) indices[3*f+v]=uint16_t(3*f+v);
        }
        vertices_->setBufferAt(engine_,0,{vertices,24*sizeof(Vertex),[](void* p,size_t,void*){delete[] static_cast<Vertex*>(p);}});
        indices_->setBuffer(engine_,{indices,24*sizeof(uint16_t),[](void* p,size_t,void*){delete[] static_cast<uint16_t*>(p);}});

        entity_=utils::EntityManager::get().create();
        const float speed=cfg.emission.speed_cm_s*.01f;
        const float lifetime=cfg.emission.lifetime_ticks/60.f;
        const float gravity=cfg.gravity_cm_s2*.01f;
        const float floorY=cfg.floor_cm*.01f;
        const float spread=cfg.emission.spread_cm*.01f;
        const float initialHigh=origin.y+.02f+.2f*spread;
        const float flight=(speed+std::sqrt(speed*speed+2*gravity*std::max(0.f,initialHigh-floorY)))/gravity;
        last_motion_tick_=(flight+.30f)*60.f+float(cfg.emission.spread_ticks);
        const float travel=spread+speed*(std::min(lifetime,flight)+.30f)+1.f;
        const float minY=std::min(origin.y,floorY)-1.f, maxY=std::max(initialHigh,floorY)+
            speed*std::min(lifetime,speed/gravity)+1.f;
        const auto result=RenderableManager::Builder(1)
            .boundingBox({{origin.x,(minY+maxY)*.5f,origin.z},{travel,(maxY-minY)*.5f,travel}})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vertices_,indices_)
            .material(0,instance_).instances(cfg.emission.count)
            .castShadows(false).receiveShadows(false).build(engine_,entity_);
        if (result!=RenderableManager::Builder::Success) return false;
        auto& rm=engine_.getRenderableManager();
        rm.setLayerMask(rm.getInstance(entity_),0xff,main_only_vfx_layer);
        return true;
    }

    filament::Engine& engine_;
    filament::Scene& scene_;
    utils::Entity entity_{};
    filament::Material* material_{};
    filament::MaterialInstance* instance_{};
    filament::Texture* texture_{};
    filament::VertexBuffer* vertices_{};
    filament::IndexBuffer* indices_{};
    bool visible_=false, failed_=false, have_tick_=false;
    uint64_t last_tick_=0;
    float4 clock_{};
    float full_birth_tick_=0, last_motion_tick_=0;
    vfx::DebrisDrawSpan last_span_{};
};
} // namespace desktop

