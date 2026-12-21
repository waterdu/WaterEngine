#pragma once
#include "plate_filament_stage.hpp"
#include "style_front_binding.hpp"
#include "../script/runner_card_world.hpp"
#include <filament/TransformManager.h>
#include <cmath>
#include <iostream>
#include <optional>
#include <tuple>
namespace desktop {
class WorldCardRenderer {

    using Data=waterengine::runner::WorldCards;
    using V=waterengine::rendering::card_world::Vec3;
    struct Vertex{filament::math::float3 p;filament::math::float2 uv;filament::math::float4 data;};
    filament::Engine& engine;
    filament::Scene& scene;
    filament::Material* shader{};
    filament::MaterialInstance* look{};
    filament::Texture* source{};
    filament::Texture* style_link{};
    filament::VertexBuffer* vb{};
    filament::IndexBuffer* ib{};
    utils::Entity entity{};
    const Data* data_{};
    const Data* failed_{};
    unsigned capacity_{};
    std::optional<uint32_t> last_log_;
    std::optional<std::tuple<double,double,double,float,float,float,unsigned,unsigned,uint32_t>> prior_;
public:
    WorldCardRenderer(filament::Engine& e,filament::Scene& s):engine(e),scene(s){}
    WorldCardRenderer(const WorldCardRenderer&)=delete;
    WorldCardRenderer& operator=(const WorldCardRenderer&)=delete;
    ~WorldCardRenderer(){reset();if(shader)engine.destroy(shader);}
    void reset(){
        if(entity){scene.remove(entity);engine.destroy(entity);utils::EntityManager::get().destroy(entity);entity={};}
        if(vb){engine.destroy(vb);vb=nullptr;}if(ib){engine.destroy(ib);ib=nullptr;}
        if(look){engine.destroy(look);look=nullptr;}if(source){engine.destroy(source);source=nullptr;}
        data_=nullptr;style_link=nullptr;capacity_=0;last_log_.reset();prior_.reset();
    }
    void update(const Data* opt,const filament::Camera& cam,unsigned width,unsigned height,uint32_t tick,filament::Texture* field=nullptr){
        namespace world=waterengine::rendering::card_world;
        if(!opt){if(data_)reset();failed_=nullptr;return;}
        if(opt==failed_)return;
        if(data_!=opt){
            reset();failed_=nullptr;
            try{init(*opt);}catch(const std::exception& e){reset();failed_=opt;std::cerr<<"RUNNER_CARDS_DEGRADED reason="<<e.what()<<'\n';return;}
        }
        if(style_link!=field){bind_world_style(look,field,source);style_link=field;}
        if(!width||!height)return;
        const auto p=cam.getPosition();const auto f=cam.getForwardVector();
        const auto u=cam.getUpVector();const auto fov=cam.getFieldOfViewInDegrees(filament::Camera::Fov::VERTICAL);
        const auto key=std::tuple{p.x,p.y,p.z,f.x,f.y,f.z,width,height,tick};
        if(prior_&&*prior_==key)return;
        prior_=key;
        const auto axis=[](auto q){return V{double(q.x),double(q.y),double(q.z)};};
        const auto eye=axis(p);
        const auto author_camera=world::camera(eye,eye+axis(f),axis(u),
            std::tan(double(fov)*.0087266462599716),double(width)/height,std::clamp(cam.getCullingFar(),200.,18000.));
        if(!author_camera){visibility(0);return;}
        const auto draw=world::build(opt->cards,*author_camera,opt->optics,tick);
        std::vector<Vertex> v;v.reserve(size_t(draw.count)*4u);
        for(size_t i=0;i<draw.count;++i){
            const auto& item=draw.drawn[i];const auto& card=opt->cards[item.card_index];
            const auto shape=world::vertices(card,eye);
            const auto a=world::cell(opt->atlas,card.art,opt->style);
            if(!a)continue;
            const std::array<filament::math::float2,4> uv{{
                {float(a->u0),float(a->v0)},{float(a->u1),float(a->v0)},
                {float(a->u1),float(a->v1)},{float(a->u0),float(a->v1)}}};
            for(size_t j=0;j<4;++j){
                const V p=shape.p[j];
                // Interpolated linear height for a bounded soft foot, strength
                // a fraction of each card's physical height.
                const float fade=opt->optics.foot_softness_m>0?
                    (j<2?0.f:float(std::min(120.,card.height/opt->optics.foot_softness_m))):-1.f;
                v.push_back({{float(p.x),float(p.y),float(p.z)},uv[j],
                    {float(item.opacity),float(item.wash),fade,float(item.distance_m)}});
            }
        }
        const auto count=unsigned(v.size()/4u);const auto upload_bytes=v.size()*sizeof(Vertex);
        if(count)vb->setBufferAt(engine,0,plate_render::descriptor(std::move(v)));
        visibility(count);
        if(!last_log_||tick%60u==0||tick!=*last_log_+1u){
            std::cout<<"RUNNER_WORLD_CARDS tick="<<tick<<" tested="<<draw.tested<<" visible="<<count
                     <<" triangles="<<(count*2u)<<" upload_bytes="<<upload_bytes<<" capacity="<<capacity_
                     <<" outside="<<draw.outside<<" behind="<<draw.behind<<" cut="<<draw.cut
                     <<" buckets="<<data_->optics.bucket_count<<" range_m="<<cam.getCullingFar()
                     <<" lod_near="<<draw.lod_counts[0]<<" lod_mid="<<draw.lod_counts[1]<<" lod_far="<<draw.lod_counts[2]<<'\n';
        }
        last_log_=tick;
    }
private:
    void init(const Data& opt){
        using namespace filament;
        alignas(8) static constexpr uint8_t bytes[]={
#include "painted_world_cards.inc"
        };
        if(!shader)shader=Material::Builder().package(bytes,sizeof(bytes)).build(engine);
        if(!shader)throw std::runtime_error("world card material not supported");
        const waterengine::rendering::plate::Shot sized{opt.atlas.width,opt.atlas.height,100,4000,54000,0};
        source=plate_render::upload(engine,sized,plate_asset::color(opt.texture,sized),true);
        look=shader->createInstance();if(!look)throw std::runtime_error("world card material instance unavailable");
        look->setParameter("artwork",source,plate_render::linear());
        bind_world_style(look,nullptr,source);
        look->setParameter("styleAtlas",math::float4{float(opt.atlas.cols),float(opt.atlas.rows),
                                               float(opt.atlas.stride),float(opt.style)});
        const auto lin=[](uint32_t b){
            const auto f=float(b&255)*.0039215686f;
            return f<=.04045f ? f*.07739938f : std::pow((f+.055f)*.9478673f,2.4f);
        };
        const auto rgb=[&](uint32_t b){return math::float3{lin(b>>16),lin(b>>8),lin(b)};};
        look->setParameter("airColor",rgb(opt.air_rgb));
        look->setParameter("horizonColor",rgb(opt.horizon_rgb));
        look->setParameter("horizonDistanceM",float(opt.horizon_distance_m));
        look->setParameter("horizonMix",float(opt.horizon_mix_percent)*.01f);
        look->setParameter("nightColor",rgb(opt.night_rgb));
        look->setParameter("nightMix",float(opt.night_mix_percent)*.01f);
        capacity_=unsigned(std::min<size_t>(opt.cards.size(),opt.optics.visible_cap));
        using Attr=VertexBuffer::AttributeType;
        vb=VertexBuffer::Builder().vertexCount(capacity_*4).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,Attr::FLOAT3,offsetof(Vertex,p),sizeof(Vertex))
            .attribute(VertexAttribute::UV0,0,Attr::FLOAT2,offsetof(Vertex,uv),sizeof(Vertex))
            .attribute(VertexAttribute::COLOR,0,Attr::FLOAT4,offsetof(Vertex,data),sizeof(Vertex)).build(engine);
        ib=IndexBuffer::Builder().indexCount(capacity_*6).bufferType(IndexBuffer::IndexType::USHORT).build(engine);
        if(!vb||!ib)throw std::runtime_error("world card GPU capacity exhausted");
        // Initialize the buffer with zeros before the drawable can be visible.
        vb->setBufferAt(engine,0,plate_render::descriptor(std::vector<Vertex>(size_t(capacity_)*4u)));
        std::vector<uint16_t> i;i.reserve(size_t(capacity_)*6);
        for(unsigned j=0;j<capacity_;++j){
            const auto base=uint16_t(j*4);
            i.insert(i.end(),{base,uint16_t(base+1),uint16_t(base+2),base,uint16_t(base+2),uint16_t(base+3)});
        }
        ib->setBuffer(engine,plate_render::descriptor(std::move(i)));
        entity=utils::EntityManager::get().create();
        const auto r=RenderableManager::Builder(1)
            .boundingBox({{0.f,0.f,0.f},{18000.f,18000.f,18000.f}}).culling(false)
            .castShadows(false).receiveShadows(false).priority(6)
            .material(0,look).geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,capacity_*6).build(engine,entity);
        if(r!=RenderableManager::Builder::Success)throw std::runtime_error("world card draw unavailable");
        scene.addEntity(entity);visibility(0);data_=&opt;
        std::cout<<"RUNNER_WORLD_CARDS_LOAD atlas="<<opt.atlas.width<<'x'<<opt.atlas.height<<" cards="<<opt.cards.size()
                 <<" styles=4 visible_cap="<<capacity_<<" indexed=1 alpha_depth_write=0"
                 <<" wash_m="<<opt.optics.wash_distance_m<<" horizon_mix="<<opt.horizon_mix_percent
                 <<" night_mix="<<opt.night_mix_percent<<'\n';
    }
    void visibility(unsigned count){
        auto& rm=engine.getRenderableManager();if(!entity)return;
        const auto instance=rm.getInstance(entity);if(!instance)return;
        rm.setLayerMask(instance,0xff,count?0x01:0x00);
        if(count)rm.setGeometryAt(instance,0,filament::RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,count*6);
    }
};
} // namespace desktop
