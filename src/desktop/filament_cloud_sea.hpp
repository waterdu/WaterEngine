#pragma once
#include "plate_filament_stage.hpp"
#include "style_front_binding.hpp"
#include "filament_vfx.hpp"
#include "../script/runner_cloud_sea.hpp"
#include <filament/TransformManager.h>
#include <algorithm>
#include <iostream>
#include <memory>

namespace desktop {
class CloudSeaRenderer {
    using Data=waterengine::runner::CloudSea;
    using Mesh=plate_render::Geometry;
    using Mat=filament::MaterialInstance;
    filament::Engine& e;
    filament::Scene& scene;
    filament::Material* shader{};
    filament::Texture* night{};
    filament::Texture* style_link{};
    const Data* config{};
    const Data* failed{};
    std::array<std::unique_ptr<Mesh>,5> meshes;
    std::array<Mat*,5> material{};
    std::optional<uint32_t> previous;
    bool visible=false;
    bool has_paint=false;
public:
    CloudSeaRenderer(filament::Engine& a,filament::Scene& b):e(a),scene(b){}
    ~CloudSeaRenderer(){reset();if(shader)e.destroy(shader);}
    CloudSeaRenderer(const CloudSeaRenderer&)=delete;
    CloudSeaRenderer& operator=(const CloudSeaRenderer&)=delete;
    void reset(){
        for(size_t i=0;i<meshes.size();++i){
            if(meshes[i])scene.remove(meshes[i]->entity);
            meshes[i].reset();if(material[i])e.destroy(material[i]);material[i]=nullptr;
        }
        if(night){e.destroy(night);night=nullptr;}
        config=nullptr;style_link=nullptr;previous.reset();has_paint=false;visible=false;
    }
    void update(const Data* requested,const filament::Camera& cam,uint32_t tick,filament::Texture* field=nullptr){
        namespace sea=waterengine::rendering::cloud_sea;
        using namespace filament::math;
        if(!requested||!requested->enabled){
            if(config)reset();
            failed=nullptr;return;
        }
        if(requested==failed)return;
        if(requested!=config){
            reset();failed=nullptr;
            try{init(*requested);}catch(const std::exception& err){
                reset();failed=requested;std::cerr<<"RUNNER_CLOUD_SEA_DEGRADED reason="<<err.what()<<'\n';return;
            }
        }
        if(style_link!=field){
            for(auto* m:material)if(m)bind_world_style(m,field,night);
            style_link=field;
        }
        const auto p=cam.getPosition();
        const auto v=sea::sample(config->layer,{p.x,p.y,p.z},tick,config->bump,config->night_begin,config->night_end);
        show(bool(v));
        if(!v)return;
        auto& xf=e.getTransformManager();
        const auto& l=config->layer;
        const auto F=cam.getForwardVector();
        double fx=F.x,fz=F.z,dist=std::hypot(fx,fz);
        if(dist<.001){fx=0;fz=-1;dist=1;}
        fx/=dist;fz/=dist;
        for(size_t i=0;i<meshes.size();++i){
            if(!meshes[i])continue;
            const auto n=xf.getInstance(meshes[i]->entity);
            if(!n)continue;
            const auto o=mat4f::translation(float3{float(v->x),float(l.base_m),float(v->z)});
            if(i<2)xf.setTransform(n,o);
            else {
                const auto& g=config->fog[i-2];
                const auto z=float(fz),x=float(fx);
                const auto basis=mat4f(float4{-z*float(g.radius_m),0.f,x*float(g.radius_m),0.f},
                     float4{0.f,float(g.height_m),0.f,0.f},float4{x,0.f,z,0.f},
                     float4{float(p.x+g.forward_m*fx),float(l.base_m+(0.15-0.16*double(i-2))*g.height_m),float(p.z+g.forward_m*fz),1.f});
                xf.setTransform(n,basis);
            }
            auto& m=*material[i];
            m.setParameter("observer",float3{float(p.x),float(p.y),float(p.z)});
            m.setParameter("flow",float4{float(v->time),float(l.noise_m),float(l.speed_mps),float(v->day_to_night)});
            m.setParameter("layer",float4{float(l.coverage),float(l.sharpness),float(i<2?l.opacity:config->fog[i-2].opacity),float(i)});
            m.setParameter("extent",float4{i<2?0.f:1.f,float(l.outer_radius_m),float(std::max(50.,l.outer_radius_m*.22)),has_paint?1.f:0.f});
            const auto& g=config->bump;
            m.setParameter("rings",g?float4{float(g->center.x),float(g->center.z),float(g->radius),float(g->amplitude*v->bump_weight)}:float4{0,0,1,0});
            m.setParameter("band",g?float(g->band_ratio):.64f);
        }
        if(!previous||(tick!=*previous&&(tick%60u==0||tick!=*previous+1u))){
            std::cout<<"RUNNER_CLOUD_SEA tick="<<tick<<" rings="<<v->bump_weight<<" night="<<v->day_to_night
              <<" origin_x="<<v->x<<" origin_z="<<v->z<<" fog="<<config->fog.size()<<" painted="<<has_paint
              <<" tri="<<meshes[0]->tris+meshes[1]->tris+2u*config->fog.size()<<'\n';
        }
        previous=tick;
    }
private:
    void show(bool on){
        if(visible==on)return;
        auto& rm=e.getRenderableManager();
        for(const auto& mesh:meshes)if(mesh)
            rm.setLayerMask(rm.getInstance(mesh->entity),0xff,on?main_only_vfx_layer:0u);
        visible=on;
    }
    static filament::math::float3 rgb(uint32_t p){
        const auto linear=[](uint32_t x){
            const auto f=float(x&255)*.0039215686f;
            return f<=.04045f?f*.07739938f:std::pow((f+.055f)*.9478673f,2.4f);
        };
        return {linear(p>>16),linear(p>>8),linear(p)};
    }
    void init(const Data& setup){
        using namespace filament;
        using V=waterengine::rendering::plate::PlateVertex;
        alignas(8) static constexpr uint8_t pkg[]={
#include "cloud_sea_native.inc"
        };
        if(!shader)shader=Material::Builder().package(pkg,sizeof(pkg)).build(e);
        if(!shader)throw std::runtime_error("cloud material unavailable");
        if(setup.authored_night){
            try{
                std::error_code err;
                const auto bytes=std::filesystem::file_size(setup.painted_night,err);
                if(err||bytes>4u*1024u*1024u)throw std::runtime_error("missing or oversized PNG");
                const waterengine::rendering::plate::Shot p{512,512,100,4000,54000,0};
                night=plate_render::upload(e,p,plate_asset::color(setup.painted_night,p),true);
                has_paint=true;
            }catch(const std::exception&){
                std::cerr<<"RUNNER_CLOUD_SEA_PAINT_FALLBACK reason=invalid_or_missing_512_rgba_png\n";
            }
        }
        if(!night)night=plate_render::upload(e,{1,1},{{156,176,207,255}},true);
        const auto repeat=TextureSampler(TextureSampler::MinFilter::LINEAR,TextureSampler::MagFilter::LINEAR,TextureSampler::WrapMode::REPEAT);
        for(size_t i=0;i<2+setup.fog.size();++i){
            material[i]=shader->createInstance(); if(!material[i])throw std::runtime_error("cloud parameters unavailable");
            auto& m=*material[i];
            m.setParameter("nightPaint",night,repeat);
            bind_world_style(&m,nullptr,night);
            m.setParameter("silver",rgb(setup.day));m.setParameter("shadow",rgb(setup.shadow));m.setParameter("moon",rgb(setup.night));
            std::vector<V> verts;std::vector<uint32_t> inds;
            if(i>=2) {
                verts={{-1,0,0,0,0},{1,0,0,1,0},{1,1,0,1,1},{-1,1,0,0,1}};
                inds={0,1,2,0,2,3};
            } else {
                auto surface=waterengine::rendering::cloud_sea::grid(setup.layer,i==1);
                verts.reserve(surface.vertices.size());
                for(const auto& v:surface.vertices)verts.push_back({v.x,0.f,v.z,0.f,0.f});
                inds=std::move(surface.indices);
            }
            meshes[i]=std::make_unique<Mesh>(e);
            // Cloud sheet sits behind W32 cards; independent banks are farther-to-nearer.
            const uint8_t priority=i==1?3u:(i==0?4u:7u);
            meshes[i]->build(scene,m,std::move(verts),std::move(inds),priority);
            auto& rm=e.getRenderableManager();
            const auto instance=rm.getInstance(meshes[i]->entity);
            rm.setLayerMask(instance,0xff,0u);
            if(i>=2){
                const auto rank=uint16_t(7001.0-setup.fog[i-2].forward_m);
                rm.setGlobalBlendOrderEnabledAt(instance,0,true);
                rm.setBlendOrderAt(instance,0,rank);
            }
        }
        config=&setup;
        const auto budget=waterengine::rendering::cloud_sea::budget(setup.layer,unsigned(setup.fog.size()));
        const auto bytes=(budget.near_vertices+budget.far_vertices+4u*setup.fog.size())*sizeof(V)
                       +(budget.near_triangles+budget.far_triangles+budget.fog_triangles)*3u*sizeof(uint32_t);
        std::cout<<"RUNNER_CLOUD_SEA_LOAD near_grid="<<setup.layer.near_grid<<" far_grid="<<setup.layer.far_grid
           <<" far_m="<<setup.layer.outer_radius_m<<" near_tri="<<meshes[0]->tris<<" far_tri="<<meshes[1]->tris
           <<" near_v="<<budget.near_vertices<<" far_v="<<budget.far_vertices<<" fog_tri="<<budget.fog_triangles
              <<" mesh_bytes="<<bytes<<" texture_bytes="<<(has_paint?1048576:4)
              <<" ring="<<bool(setup.bump)<<" fog="<<setup.fog.size()<<'\n';
    }
};
} // namespace desktop
