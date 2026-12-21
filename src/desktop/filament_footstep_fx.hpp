#pragma once
#include "filament_kit.hpp"
#include "filament_vfx.hpp"
#include "waterengine/vfx/footstep_track.hpp"

#include <filament/Color.h>
#include <filament/RenderableManager.h>
#include <utils/EntityManager.h>
#include <array>
#include <algorithm>
#include <iterator>
#include <vector>
#include <span>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace desktop {
namespace footsteps=waterengine::vfx::footsteps;

// Two bounded batched renderables rather than thousands of native scene entities.
class FilamentFootstepDraw {
    using Engine=filament::Engine;
    using Scene=filament::Scene;
    using Renderable=filament::RenderableManager;
    using Vb=filament::VertexBuffer;
    using Ib=filament::IndexBuffer;
    using Material=filament::Material;
    using Mi=filament::MaterialInstance;
    using Float3=filament::math::float3;
    using Float4=filament::math::float4;
    using Float2=filament::math::float2;
    using Quaternion=filament::math::quatf;
    struct Vertex {
        Float3 pos;
        Float4 tangent;
        Float2 uv;
        Float4 shade;
    };
    struct Batch {
        Material* material=nullptr;
        Mi* instance=nullptr;
        Vb* vb=nullptr;
        Ib* ib=nullptr;
        utils::Entity entity{};
        size_t capacity{},count{};
        bool shown=false,ready=false,attempted=false;
        uint32_t rgb=0xffffffffu;
        std::vector<Vertex> vertices;
    };
public:
    FilamentFootstepDraw(Engine& e, Scene& s):engine_(e),scene_(s){}
    FilamentFootstepDraw(const FilamentFootstepDraw&)=delete;
    FilamentFootstepDraw& operator=(const FilamentFootstepDraw&)=delete;
    ~FilamentFootstepDraw(){reset();}
    void set_path(std::string folder) {folder_=std::move(folder);}
    void hide(){
        dust_.count=stamps_.count=0;
        set_shown(dust_,false);set_shown(stamps_,false);
    }
    void reset(){
        destroy(dust_);
        destroy(stamps_);
    }
    size_t dust_count()const{return dust_.count;}
    size_t stamp_count()const{return stamps_.count;}
    void sync_dust(std::span<const footsteps::Dust> particles, Float3 eye,uint32_t tint){
        using namespace filament::math;
        if(particles.empty()){
            dust_.count=0;set_shown(dust_,false);return;
        }
        if(!prepare(dust_,"footstep_dust.filamat",footsteps::max_dust,false))return;
        auto count=std::min(particles.size(),dust_.capacity);
        for(size_t i=0;i<count;++i)order_[i]=uint16_t(i);
        const auto distance=[&](const footsteps::Dust& p){
            const float3 d{p.x-eye.x,p.y-eye.y,p.z-eye.z};
            return dot(d,d);
        };
        std::sort(order_.begin(),order_.begin()+count,[&](uint16_t a,uint16_t b){
            const auto dx=distance(particles[a]),dy=distance(particles[b]);
            return dx!=dy ? dx>dy : a<b;
        });
        for(size_t i=0;i<count;++i){
            const auto& p=particles[order_[i]];
            const Float3 center{p.x,p.y,p.z};
            auto facing=eye-center;
            if(length2(facing)<1e-8f)facing=Float3{0,0,1};
            const auto z=normalize(facing);
            const auto up=std::abs(z.y)>.97f?Float3{1,0,0}:Float3{0,1,0};
            const auto x=normalize(cross(up,z));
            const auto y=cross(z,x);
            fill(dust_,i,center,x*p.radius_m,y*p.radius_m,Float4{0,0,0,1},
                 Float4{0,.03f*float(order_[i]%101),0,p.alpha});
        }
        submit(dust_,count,tint);
    }
    void sync_stamps(std::span<const footsteps::Mark> marks,uint32_t tint) {
        using namespace filament::math;
        if(marks.empty()){
            stamps_.count=0;set_shown(stamps_,false);return;
        }
        if(!prepare(stamps_,"footstep_stamp.filamat",footsteps::max_stamps,true))return;
        const size_t count=std::min(marks.size(),stamps_.capacity);
        constexpr float rad=.01745329251994329577f;
        for(size_t i=0;i<count;++i){
            // Older marks first. Position and orientation are authored, not collision queries.
            const auto& k=marks[count-1-i];
            const auto& e=k.event;
            const auto rot=Quaternion::fromAxisAngle(Float3{0,1,0},rad*float(e.yaw_deg))*
                Quaternion::fromAxisAngle(Float3{1,0,0},rad*float(e.pitch_deg))*
                Quaternion::fromAxisAngle(Float3{0,0,1},rad*float(e.roll_deg));
            const mat3f xf(rot);
            const Float3 x=xf[0], y=-xf[2], up=xf[1];
            const auto basis=mat3f{x,y,up}.toQuaternion();
            const auto sign=basis.w<0.f?-1.f:1.f;
            // Positive tangent quaternion handedness; avoid ambiguous sign at 180 degrees.
            const Float4 tangent{sign*basis.x,sign*basis.y,sign*basis.z,std::max(.00003052f,sign*basis.w)};
            const Float3 center=Float3{float(e.cm[0]),float(e.cm[1]),float(e.cm[2])}*.01f+
                up*(.016f+float(i)*.00012f);
            const bool hoof=e.shape==footsteps::Shape::hoof;
            fill(stamps_,i,center,x*(hoof?.17f:.126f),y*(hoof?.198f:.244f),tangent,
                 Float4{hoof?1.f:0.f,0.f,0.f,k.amount});
        }
        submit(stamps_,count,tint);
    }

private:
    template<class T>
    static filament::backend::BufferDescriptor upload(std::span<const T> items) {
        auto buf=std::make_unique<T[]>(items.size());
        std::copy(items.begin(),items.end(),buf.get());
        return {buf.release(),items.size()*sizeof(T),[](void* v,size_t,void*){delete[] static_cast<T*>(v);}};
    }
    bool prepare(Batch& b,const char* file,size_t limit,bool lit) {
        if(b.attempted)return b.ready;
        b.attempted=true;
        if(folder_.empty())return false;
        b.material=loadMaterialFile(engine_,folder_+file);
        if(!b.material)return false;
        b.instance=b.material->createInstance();
        b.capacity=limit;
        b.vertices.resize(limit*4);
        b.vb=Vb::Builder().vertexCount(uint32_t(limit*4)).bufferCount(1)
            .attribute(filament::VertexAttribute::POSITION,0,Vb::AttributeType::FLOAT3,offsetof(Vertex,pos),sizeof(Vertex))
            .attribute(filament::VertexAttribute::TANGENTS,0,Vb::AttributeType::FLOAT4,offsetof(Vertex,tangent),sizeof(Vertex))
            .attribute(filament::VertexAttribute::UV0,0,Vb::AttributeType::FLOAT2,offsetof(Vertex,uv),sizeof(Vertex))
            .attribute(filament::VertexAttribute::COLOR,0,Vb::AttributeType::FLOAT4,offsetof(Vertex,shade),sizeof(Vertex))
            .build(engine_);
        b.ib=Ib::Builder().indexCount(uint32_t(limit*6)).bufferType(Ib::IndexType::USHORT).build(engine_);
        if(!b.vb || !b.ib || !b.instance)return false;
        std::vector<uint16_t> indices;
        indices.reserve(limit*6);
        for(size_t i=0;i<limit;++i){
            const auto u=uint16_t(i*4);
            for(unsigned j: {0u,1u,2u,0u,2u,3u})indices.push_back(uint16_t(u+j));
        }
        b.ib->setBuffer(engine_,upload<uint16_t>(indices));
        b.entity=utils::EntityManager::get().create();
        const auto status=Renderable::Builder(1).boundingBox({Float3{0},Float3{1003}})
            .geometry(0,Renderable::PrimitiveType::TRIANGLES,b.vb,b.ib)
            .material(0,b.instance).castShadows(false).receiveShadows(lit)
            .culling(false).priority(lit?5:6).layerMask(0xff,main_only_vfx_layer).build(engine_,b.entity);
        b.ready=status==Renderable::Builder::Success;
        return b.ready;
    }
    static void fill(Batch& b,size_t i,Float3 center,Float3 x,Float3 y,Float4 tangent,Float4 shade) {
        const auto v=i*4;
        b.vertices[v+0]={center-x-y,tangent,{0,0},shade};
        b.vertices[v+1]={center+x-y,tangent,{1,0},shade};
        b.vertices[v+2]={center+x+y,tangent,{1,1},shade};
        b.vertices[v+3]={center-x+y,tangent,{0,1},shade};
    }
    void submit(Batch& b,size_t count,uint32_t tint) {
        if(!b.ready)return;
        if(b.rgb!=tint){
            b.instance->setParameter("tint",filament::RgbType::sRGB,
                Float3{float((tint>>16)&255)/255.f,float((tint>>8)&255)/255.f,float(tint&255)/255.f});
            b.rgb=tint;
        }
        b.vb->setBufferAt(engine_,0,upload<Vertex>(std::span<const Vertex>(b.vertices).first(count*4)));
        auto& rm=engine_.getRenderableManager();
        const auto instance=rm.getInstance(b.entity);
        auto lo=b.vertices.front().pos, hi=lo;
        for(const auto& v:std::span(b.vertices).first(count*4))
            for(size_t i=0;i<3;++i){lo[i]=std::min(lo[i],v.pos[i]);hi[i]=std::max(hi[i],v.pos[i]);}
        // A world-sized shadow receiver can move the projected shadow map when
        // a tiny imprint appears. Keep the physically occupied bounds instead.
        rm.setAxisAlignedBoundingBox(instance,{(lo+hi)*.5f,(hi-lo)*.5f+Float3{.015f}});
        rm.setGeometryAt(instance,0,Renderable::PrimitiveType::TRIANGLES,b.vb,b.ib,0,count*6);
        b.count=count;
        set_shown(b,true);
    }
    void set_shown(Batch& b,bool show){
        if(!b.ready || b.shown==show)return;
        if(show)scene_.addEntity(b.entity);else scene_.remove(b.entity);
        b.shown=show;
    }
    void destroy(Batch& b){
        set_shown(b,false);
        if(b.entity){engine_.destroy(b.entity);utils::EntityManager::get().destroy(b.entity);}
        if(b.vb)engine_.destroy(b.vb);if(b.ib)engine_.destroy(b.ib);
        if(b.instance)engine_.destroy(b.instance);if(b.material)engine_.destroy(b.material);
        b={};
    }
    Engine& engine_;
    Scene& scene_;
    std::string folder_;
    Batch dust_,stamps_;
    std::array<uint16_t,footsteps::max_dust> order_{};
};
} // namespace desktop

