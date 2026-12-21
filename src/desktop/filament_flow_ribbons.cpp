#include "filament_flow_ribbons.hpp"
#include "filament_kit.hpp"
#include <filament/Color.h>
#include <filament/RenderableManager.h>
#include <filament/TransformManager.h>
#include <math/vec4.h>
#include <utils/EntityManager.h>
#include <cstddef>
#include <memory>

namespace desktop {
using namespace filament;
using namespace filament::math;
namespace vf=waterengine::vfx;
namespace {
float3 rgb(int value) {return {float((value>>16)&255)/255.f,float((value>>8)&255)/255.f,float(value&255)/255.f};}
template<class T> backend::BufferDescriptor upload_copy(const std::vector<T>& v) {
    auto data=std::make_unique<T[]>(v.size());
    std::copy(v.begin(),v.end(),data.get());
    return {data.release(),v.size()*sizeof(T),[](void* p,size_t,void*){delete[] static_cast<T*>(p);}};
}
VertexBuffer* vertex_buffer(Engine& e,uint32_t count) {
    return VertexBuffer::Builder().vertexCount(count).bufferCount(1)
        .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,
            offsetof(vf::FlowVertex,pos),sizeof(vf::FlowVertex))
        .attribute(VertexAttribute::UV0,0,VertexBuffer::AttributeType::FLOAT2,
            offsetof(vf::FlowVertex,uv),sizeof(vf::FlowVertex))
        .attribute(VertexAttribute::UV1,0,VertexBuffer::AttributeType::FLOAT2,
            offsetof(vf::FlowVertex,local),sizeof(vf::FlowVertex)).build(e);
}
IndexBuffer* index_buffer(Engine& e,uint32_t count) {
    return IndexBuffer::Builder().indexCount(count)
         .bufferType(IndexBuffer::IndexType::USHORT).build(e);
}
Box bounds_for(const vf::FlowMesh& m) {
    float3 lo{m.vertices.front().pos[0],m.vertices.front().pos[1],m.vertices.front().pos[2]},hi=lo;
    for(const auto& v:m.vertices)for(size_t i=0;i<3;++i){
        lo[i]=std::min(lo[i],v.pos[i]);hi[i]=std::max(hi[i],v.pos[i]);
    }
    return {(lo+hi)*.5f,(hi-lo)*.5f+float3{.002f}};
}
}
bool FilamentFlowRibbons::init(Engine& e,Scene& s,const std::string& path,const std::string& volume_path,const Definitions& defs) {
    if(defs.empty())return true;
    engine_=&e;scene_=&s;material_=loadMaterialFile(e,path);
    if(!material_)return false;
    const bool need_volume=std::any_of(defs.begin(),defs.end(),[](const auto& kv){return kv.second.volume.enabled;});
    if(need_volume){
        volume_material_=loadMaterialFile(e,volume_path);
        if(!volume_material_)return false;
    }
    for(const auto& [id,d]:defs){
        auto& r=ribbons_[id];
        auto mesh=vf::build_flow_mesh(d);
        if(mesh.indices.empty())return false;
        r.def=&d;r.length=r.draw_length=mesh.length_m;
        r.vb=vertex_buffer(e,uint32_t(mesh.vertices.size()));
        r.ib=index_buffer(e,uint32_t(mesh.indices.size()));
        r.mi=material_->createInstance();
        if(!r.vb || !r.ib || !r.mi)return false;
        r.vb->setBufferAt(e,0,upload_copy(mesh.vertices));
        r.ib->setBuffer(e,upload_copy(mesh.indices));
        r.mi->setParameter("bodyColor",RgbType::sRGB,rgb(d.rgb));
        r.mi->setParameter("pulseColor",RgbType::sRGB,rgb(d.pulse_rgb));
        r.mi->setParameter("style",float4{d.edge_percent*.01f,d.opacity_percent*.01f,
            d.glow_percent*.01f,d.pulse_glow_percent*.01f});
        r.mi->setParameter("motion",float4{std::max(.00025f,d.pulse_width_cm*.005f/r.length),d.loop?1.f:0.f,r.length,0});
        r.static_bounds=bounds_for(mesh);
        r.entity=utils::EntityManager::get().create();
        if(RenderableManager::Builder(1).boundingBox(r.static_bounds)
             .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,r.vb,r.ib)
             .material(0,r.mi).castShadows(false).receiveShadows(false).build(e,r.entity)!=
                  RenderableManager::Builder::Success)return false;
        if(d.volume.enabled){
            const int layers=std::clamp(d.volume.layers,1,3);
            for(int l=0;l<layers;++l){
                VolumeLayer v;
                v.layer_fraction=layers>1?float(l)/float(layers-1):.5f;
                v.width_scale=1.f+(d.volume.width_percent*.01f-1.f)*float(l+1)/float(layers);
                auto vm=vf::build_flow_volume_mesh(d,v.width_scale);
                if(vm.indices.empty())return false;
                v.vb=vertex_buffer(e,uint32_t(vm.vertices.size()));
                v.ib=index_buffer(e,uint32_t(vm.indices.size()));
                v.mi=volume_material_->createInstance();
                if(!v.vb||!v.ib||!v.mi)return false;
                v.vb->setBufferAt(e,0,upload_copy(vm.vertices));
                v.ib->setBuffer(e,upload_copy(vm.indices));
                v.mi->setParameter("bodyColor",RgbType::sRGB,rgb(d.rgb));
                v.mi->setParameter("pulseColor",RgbType::sRGB,rgb(d.pulse_rgb));
                v.mi->setParameter("style",float4{d.edge_percent*.01f,
                    d.volume.opacity_percent*.01f*(1.f-.55f*v.layer_fraction),
                    d.glow_percent*.01f,d.pulse_glow_percent*.01f});
                v.mi->setParameter("motion",float4{std::max(.00025f,d.pulse_width_cm*.005f/vm.length_m),
                    d.loop?1.f:0.f,vm.length_m,0});
                v.mi->setParameter("volumeParams",float4{d.volume.width_percent*.01f,
                    d.volume.noise_percent*.01f,v.layer_fraction,0});
                v.static_bounds=bounds_for(vm);
                v.entity=utils::EntityManager::get().create();
                if(RenderableManager::Builder(1).boundingBox(v.static_bounds)
                     .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,v.vb,v.ib)
                     .material(0,v.mi).castShadows(false).receiveShadows(false).build(e,v.entity)!=
                          RenderableManager::Builder::Success)return false;
                r.volume_layers.push_back(v);
            }
        }
    }
    return true;
}
bool FilamentFlowRibbons::update_geometry(Ribbon& r,const std::vector<vf::FlowPoint>& points) {
    auto& rm=engine_->getRenderableManager();
    const auto inst=rm.getInstance(r.entity);
    if(!inst)return false;
    if(points.empty()){
        if(r.dynamic){
            rm.setGeometryAt(inst,0,RenderableManager::PrimitiveType::TRIANGLES,r.vb,r.ib);
            rm.setAxisAlignedBoundingBox(inst,r.static_bounds);
            for(auto& v:r.volume_layers)if(v.dynamic){
                const auto vi=rm.getInstance(v.entity);
                if(vi){
                    rm.setGeometryAt(vi,0,RenderableManager::PrimitiveType::TRIANGLES,v.vb,v.ib);
                    rm.setAxisAlignedBoundingBox(vi,v.static_bounds);
                }
                v.dynamic=false;
            }
            r.dynamic=false;r.draw_length=r.length;
        }
        return true;
    }
    if(r.dynamic && r.last_points==points)return true;
    if(points.size()>vf::flow_max_dynamic_points)return false;
    vf::FlowRibbon geometry;geometry.points=points;
    auto mesh=vf::build_flow_mesh(geometry);
    if(mesh.indices.empty())return false;
    if(!r.dynamic_vb)r.dynamic_vb=vertex_buffer(*engine_,uint32_t(vf::flow_max_dynamic_points*4));
    if(!r.dynamic_ib)r.dynamic_ib=index_buffer(*engine_,uint32_t((vf::flow_max_dynamic_points-1)*12));
    if(!r.dynamic_vb||!r.dynamic_ib)return false;
    r.dynamic_vb->setBufferAt(*engine_,0,upload_copy(mesh.vertices));
    r.dynamic_ib->setBuffer(*engine_,upload_copy(mesh.indices));
    rm.setGeometryAt(inst,0,RenderableManager::PrimitiveType::TRIANGLES,r.dynamic_vb,r.dynamic_ib,0,mesh.indices.size());
    rm.setAxisAlignedBoundingBox(inst,bounds_for(mesh));
    for(auto& v:r.volume_layers){
        auto vm=vf::build_flow_volume_mesh(geometry,v.width_scale);
        if(vm.indices.empty())continue;
        if(!v.dynamic_vb)v.dynamic_vb=vertex_buffer(*engine_,uint32_t(vf::flow_max_dynamic_points*6));
        if(!v.dynamic_ib)v.dynamic_ib=index_buffer(*engine_,uint32_t((vf::flow_max_dynamic_points-1)*18));
        const auto vi=rm.getInstance(v.entity);
        if(!v.dynamic_vb||!v.dynamic_ib||!vi)continue;
        v.dynamic_vb->setBufferAt(*engine_,0,upload_copy(vm.vertices));
        v.dynamic_ib->setBuffer(*engine_,upload_copy(vm.indices));
        rm.setGeometryAt(vi,0,RenderableManager::PrimitiveType::TRIANGLES,v.dynamic_vb,v.dynamic_ib,0,vm.indices.size());
        rm.setAxisAlignedBoundingBox(vi,bounds_for(vm));
        if(v.mi)v.mi->setParameter("motion",float4{std::max(.00025f,r.def->pulse_width_cm*.005f/vm.length_m),
            r.def->loop?1.f:0.f,vm.length_m,0});
        v.dynamic=true;
    }
    r.last_points=points;r.dynamic=true;r.draw_length=mesh.length_m;
    return true;
}
void FilamentFlowRibbons::draw(const std::vector<vf::FlowRibbonCue>& cues,bool visible) {
    for(auto& [id,r]:ribbons_){
        const auto it=std::find_if(cues.begin(),cues.end(),[&](const auto& c){return c.preset==id;});
        bool show=visible && it!=cues.end() && it->head>it->tail+.00001f && it->gain>0;
        if(show){
            const auto& c=*it;
            show=update_geometry(r,c.points);
            if(show){
                const float L=r.draw_length;
                const float phase=c.phase.value_or(vf::flow_phase(*r.def,L,c.tick,c.speed_m_sec));
                r.mi->setParameter("window",float4{c.tail,c.head,phase,c.gain});
                r.mi->setParameter("motion",float4{std::max(.00025f,r.def->pulse_width_cm*.005f/L),
                    r.def->loop?1.f:0.f,L,0});
                for(auto& v:r.volume_layers)if(v.mi){
                    v.mi->setParameter("window",float4{c.tail,c.head,phase,c.gain});
                    v.mi->setParameter("motion",float4{std::max(.00025f,r.def->pulse_width_cm*.005f/L),
                        r.def->loop?1.f:0.f,L,0});
                }
            }
        }
        if(show!=r.shown){
            if(show)scene_->addEntity(r.entity);else scene_->remove(r.entity);
            for(auto& v:r.volume_layers){
                if(show)scene_->addEntity(v.entity);else scene_->remove(v.entity);
            }
            r.shown=show;
        }
    }
}
void FilamentFlowRibbons::reset() {
    if(!engine_)return;
    for(auto& [_,r]:ribbons_){
        if(r.shown)scene_->remove(r.entity);
        if(r.entity){engine_->destroy(r.entity);utils::EntityManager::get().destroy(r.entity);}
        if(r.vb)engine_->destroy(r.vb);
        if(r.ib)engine_->destroy(r.ib);
        if(r.mi)engine_->destroy(r.mi);
        if(r.dynamic_vb)engine_->destroy(r.dynamic_vb);
        if(r.dynamic_ib)engine_->destroy(r.dynamic_ib);
        for(auto& v:r.volume_layers){
            if(r.shown)scene_->remove(v.entity);
            if(v.entity){engine_->destroy(v.entity);utils::EntityManager::get().destroy(v.entity);}
            if(v.vb)engine_->destroy(v.vb);
            if(v.ib)engine_->destroy(v.ib);
            if(v.mi)engine_->destroy(v.mi);
            if(v.dynamic_vb)engine_->destroy(v.dynamic_vb);
            if(v.dynamic_ib)engine_->destroy(v.dynamic_ib);
        }
    }
    ribbons_.clear();
    if(material_)engine_->destroy(material_);
    if(volume_material_)engine_->destroy(volume_material_);
    engine_=nullptr;scene_=nullptr;material_=nullptr;volume_material_=nullptr;
}
}