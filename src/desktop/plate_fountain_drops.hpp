#pragma once
#include "plate_fountain_native.hpp"
#include <cstddef>
namespace desktop::plate_fountain_render {
class DropSet {
public:
    explicit DropSet(Engine& e):e(e){}
    ~DropSet(){
        if(entity){e.destroy(entity);utils::EntityManager::get().destroy(entity);}
        if(vb)e.destroy(vb);if(ib)e.destroy(ib);if(m)e.destroy(m);
    }
    DropSet(const DropSet&)=delete;DropSet& operator=(const DropSet&)=delete;
    void init(Scene& world,Material& shader,const water::Pack& p,std::span<const maths::Jet> list,Texture* source_depth){
        if(entity||!source_depth||list.empty()||list.size()>maths::max_jets)throw std::runtime_error("invalid fountain sprite scene");
        pack=p;count=unsigned(list.size());
        for(size_t i=0;i<list.size();++i){jet[i]=list[i];if(!maths::valid(jet[i]))throw std::runtime_error("bad fountain sprite source");}
        constexpr unsigned N=unsigned(maths::max_particles);
        vb=VertexBuffer::Builder().vertexCount(N*4).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,offsetof(Vertex,position),sizeof(Vertex))
            .attribute(VertexAttribute::UV0,0,VertexBuffer::AttributeType::FLOAT2,offsetof(Vertex,uv),sizeof(Vertex))
            .attribute(VertexAttribute::UV1,0,VertexBuffer::AttributeType::FLOAT2,offsetof(Vertex,reference_uv),sizeof(Vertex))
            .attribute(VertexAttribute::COLOR,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,color),sizeof(Vertex)).build(e);
        ib=IndexBuffer::Builder().indexCount(N*6).bufferType(IndexBuffer::IndexType::USHORT).build(e);
        m=shader.createInstance();
        if(!vb||!ib||!m)throw std::runtime_error("water sprite buffers unavailable");
        const TextureSampler nearest(TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST,
                                     TextureSampler::WrapMode::CLAMP_TO_EDGE);
        m->setParameter("sourceDepth",source_depth,nearest);
        m->setParameter("sourceDepthLens",float2{p.projection.near_mm*.001f,
                           (p.projection.far_mm-p.projection.near_mm)*.001f});
        auto* indices=new uint16_t[N*6];
        for(unsigned i=0;i<N;i++){
            const auto a=uint16_t(i*4);const auto j=i*6;
            indices[j]=a;indices[j+1]=a+1;indices[j+2]=a+2;indices[j+3]=a;indices[j+4]=a+2;indices[j+5]=a+3;
        }
        ib->setBuffer(e,IndexBuffer::BufferDescriptor(indices,N*6*sizeof(*indices),[](void* p,size_t,void*){delete[] static_cast<uint16_t*>(p);}));
        entity=utils::EntityManager::get().create();
        RenderableManager::Builder(1).material(0,m).boundingBox({{0,0,0},{2000,2000,2000}})
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,6)
            .priority(6).culling(false).castShadows(false).receiveShadows(false).build(e,entity);
        world.addEntity(entity);show(false);
    }
    unsigned prepare(uint32_t k,const common::p::Camera& camera,int percent){
        if(!entity||k>maths::last_tick||!common::p::bounded(camera)||percent<0||percent>100)
            throw std::runtime_error("cannot prepare bounded water sprites");
        if(!percent){show(false);return 0;}
        const auto X=common::camera_to_full({1,0,0},camera);
        const auto Y=common::camera_to_full({0,-1,0},camera);
        const float3 bx{float(X.x),float(X.y),float(X.z)},by{float(Y.x),float(Y.y),float(Y.z)};
        const auto local=[&](float3 v){return float3{dot(v,pack.ux),dot(v,pack.uy),dot(v,pack.back)};};
        const float3 eye{camera.translation_mm.x*.001f,-camera.translation_mm.y*.001f,-camera.translation_mm.z*.001f};
        const auto reflect_view=[&](float3 q){return q-by*(2.f*dot(q-eye,by));};
        const auto scale_lens=float(2.*std::tan(common::p::rad_per_mdeg*pack.projection.fov_horizontal_mdeg*.5));
        const float2 lens{scale_lens,scale_lens*pack.projection.height/pack.projection.width};
        constexpr unsigned N=unsigned(maths::max_particles);
        auto cloud=std::make_unique<Vertex[]>(4*N);
        unsigned n=0;
        // Interleave all jets for fairness if artists request more than the W5 shared budget.
        for(unsigned j=0;j<maths::max_drops_per_jet&&n<N;++j)
            for(unsigned i=0;i<count&&n<N;++i){
                if(waterengine::vfx::petal_hash(jet[i].seed+37*j)%100u>=unsigned(percent))continue;
                const auto a=maths::sample_drop(jet[i],j,k);
                if(!a||a->alpha<.06)continue;
                const bool foam=a->kind==2;
                const auto raw=local(f3(a->center)-pack.eye+float3{0,0,foam?.024f:0.f});
                const float z=std::max(.04f,-raw.z);
                const float2 reference_uv{.5f+raw.x/(z*lens.x),.5f-raw.y/(z*lens.y)};
                const auto center=reflect_view(raw);
                const float scale=float(a->radius)*(foam?1.30f:1.46f);
                const auto tx=(foam?local({1,0,0}):bx)*(scale*(foam?1.6f:1.f));
                const auto ty=(foam?local({0,1,0}):by)*(scale*(foam?1.25f:(a->kind==1?1.42f:1.09f)));
                const float4 color{a->kind*.5f,float(waterengine::vfx::petal_unit(j+19*i)),z,float(a->alpha)};
                const auto t=n*4;
                const auto bad=[&](float3 p){return p-by*(2.f*dot(p,by));};
                cloud[t]={center-bad(tx)-bad(ty),{0,1},reference_uv,color};
                cloud[t+1]={center+bad(tx)-bad(ty),{1,1},reference_uv,color};
                cloud[t+2]={center+bad(tx)+bad(ty),{1,0},reference_uv,color};
                cloud[t+3]={center-bad(tx)+bad(ty),{0,0},reference_uv,color};
                ++n;
            }
        auto& rm=e.getRenderableManager();
        if(n){
            vb->setBufferAt(e,0,VertexBuffer::BufferDescriptor(cloud.release(),size_t(n)*4*sizeof(Vertex),
                [](void* p,size_t,void*){delete[] static_cast<Vertex*>(p);}));
            rm.setGeometryAt(rm.getInstance(entity),0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,n*6);
        }
        show(n!=0);
        return n;
    }
private:
    struct Vertex {float3 position;float2 uv,reference_uv;float4 color;};
    Engine& e;water::Pack pack{};unsigned count{};utils::Entity entity{};
    std::array<maths::Jet,maths::max_jets> jet{};
    VertexBuffer* vb{};IndexBuffer* ib{};MaterialInstance* m{};
    void show(bool vis) {auto& a=e.getRenderableManager();a.setLayerMask(a.getInstance(entity),255,vis?1:0);}
};
} // namespace desktop::plate_fountain_render
