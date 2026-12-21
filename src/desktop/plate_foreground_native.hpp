#pragma once
#include "plate_filament_stage.hpp"
#include "../script/runner_plate_foreground.hpp"

namespace desktop::plate_near_render {
namespace common=desktop::plate_render;
namespace n=waterengine::rendering::plate_foreground;
namespace p=waterengine::rendering::plate;
using namespace filament;
using namespace filament::math;

class Foreground {
    struct Vertex {float3 pos;float2 uv,root;float4 style;};
    struct Mesh {
        Engine& e;utils::Entity id{};VertexBuffer* vb{};IndexBuffer* ib{};
        explicit Mesh(Engine& e):e(e){}
        ~Mesh(){release();}
        void release()noexcept{
            if(id){e.destroy(id);utils::EntityManager::get().destroy(id);id={};}
            if(vb){e.destroy(vb);vb=nullptr;}
            if(ib){e.destroy(ib);ib=nullptr;}
        }
        Mesh(const Mesh&)=delete;Mesh& operator=(const Mesh&)=delete;
        void init(Scene& scene,MaterialInstance& m,unsigned vertices,std::vector<uint32_t> ind,unsigned count,bool layered){
            if(!vertices||ind.empty())return;
            const auto j=unsigned(ind.size());
            vb=VertexBuffer::Builder().vertexCount(vertices).bufferCount(1)
              .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,offsetof(Vertex,pos),sizeof(Vertex))
              .attribute(VertexAttribute::UV0,0,VertexBuffer::AttributeType::FLOAT2,offsetof(Vertex,uv),sizeof(Vertex))
              .attribute(VertexAttribute::UV1,0,VertexBuffer::AttributeType::FLOAT2,offsetof(Vertex,root),sizeof(Vertex))
              .attribute(VertexAttribute::COLOR,0,VertexBuffer::AttributeType::FLOAT4,offsetof(Vertex,style),sizeof(Vertex)).build(e);
            ib=IndexBuffer::Builder().indexCount(j).bufferType(IndexBuffer::IndexType::UINT).build(e);
            if(!vb||!ib)throw std::runtime_error("plate foliage buffers unavailable");
            ib->setBuffer(e,common::descriptor(std::move(ind)));
            id=utils::EntityManager::get().create();
            if(RenderableManager::Builder(1).material(0,&m).priority(layered?5:4)
                 .boundingBox({{0,0,0},{150,150,150}})
                 .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,count)
                 .culling(false).castShadows(false).receiveShadows(false).build(e,id)!=RenderableManager::Builder::Success)
                throw std::runtime_error("native foliage renderable unavailable");
            scene.addEntity(id);
            if(!count)show(false);
        }
        void update(std::vector<Vertex>&& v,unsigned count){
            if(count){
                vb->setBufferAt(e,0,common::descriptor(std::move(v)));
                auto& rm=e.getRenderableManager();
                rm.setGeometryAt(rm.getInstance(id),0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,count);
            }
            show(count!=0);
        }
        void show(bool yes){
            auto& rm=e.getRenderableManager();if(id)rm.setLayerMask(rm.getInstance(id),0xff,yes?1:0);
        }
    };
public:
    explicit Foreground(Engine& e):e(e),solid(e),weather_mesh(e){}
    ~Foreground(){
        if(world){
            if(solid.id)world->remove(solid.id);
            if(weather_mesh.id)world->remove(weather_mesh.id);
        }
        solid.release();weather_mesh.release();
        if(view)e.destroy(view);
        clear_quad.reset();
        if(world)e.destroy(world);
        if(camera_entity){e.destroyCameraComponent(camera_entity);utils::EntityManager::get().destroy(camera_entity);}
        if(shape)e.destroy(shape);
        if(clear)e.destroy(clear);
        release_target();
    }
    Foreground(const Foreground&)=delete;Foreground& operator=(const Foreground&)=delete;
    void init(const waterengine::runner::PlateForeground& authored,p::Shot lens,
              const std::filesystem::path& depth_path,Texture* source_depth,Material& shader,Material& bg){
        if(view||!source_depth)throw std::runtime_error("bad foreground ownership");
        data=authored;projection=lens;
        world=e.createScene();view=e.createView();camera_entity=utils::EntityManager::get().create();
        camera=e.createCamera(camera_entity);shape=shader.createInstance();clear=bg.createInstance();
        if(!view||!world||!camera||!shape||!clear)throw std::runtime_error("foreground layer unavailable");
        view->setScene(world);view->setCamera(camera);view->setShadowingEnabled(false);view->setFrustumCullingEnabled(false);
        view->setPostProcessingEnabled(false);view->setDithering(View::Dithering::NONE);
        view->setAntiAliasing(View::AntiAliasing::NONE);view->setChannelDepthClearEnabled(0,true);
        view->setBlendMode(View::BlendMode::OPAQUE);
        clear_quad=std::make_unique<common::Geometry>(e);
        clear_quad->quad(*world,*clear,0);
        const auto hf=float(2.*std::tan(p::rad_per_mdeg*lens.fov_horizontal_mdeg*.5));
        shape->setParameter("optical",float4{lens.near_mm*.001f,(lens.far_mm-lens.near_mm)*.001f,hf,hf*lens.height/lens.width});
        shape->setParameter("sourceDepth",source_depth,TextureSampler{TextureSampler::MinFilter::NEAREST,
                                TextureSampler::MagFilter::NEAREST,TextureSampler::WrapMode::CLAMP_TO_EDGE});
        if(data.grass_count||data.branch_count){
            const auto depth=desktop::plate_asset::depth(depth_path,lens);
            std::array<n::Root,n::max_root_points> roots{};
            std::vector<Vertex> vertices;std::vector<uint32_t> indices;
            vertices.reserve(32u*data.grass_count+83u*data.branch_count);
            indices.reserve(54u*data.grass_count+156u*data.branch_count);
            if(data.grass_count){
                auto crop=data.patch;crop.limit=data.grass_count;
                const auto mask=desktop::plate_asset::vegetation(*data.ground_mask,lens);
                grasses=n::plant_roots(lens,crop,mask,depth,roots);
                for(size_t k=0;k<grasses;++k)add_grass(vertices,indices,roots[k],k);
            }
            if(data.branch_count){
                auto crop=data.patch;crop.limit=data.branch_count;crop.seed=(crop.seed+2903u)%65536u;
                const auto mask=desktop::plate_asset::vegetation(*data.branch_mask,lens);
                branches=n::plant_roots(lens,crop,mask,depth,roots);
                for(size_t k=0;k<branches;++k)add_branch(vertices,indices,roots[k],k);
            }
            if(!vertices.empty()){
                const auto count=unsigned(indices.size());
                solid.init(*world,*shape,unsigned(vertices.size()),std::move(indices),count,false);
                solid.update(std::move(vertices),count);
            }
        }
        if(data.weather&&data.weather_percent){
            const auto cap=n::sprites_per_tier(data.tier);
            std::vector<uint32_t> ind;ind.reserve(cap*6);
            for(uint32_t k=0;k<cap;++k)quad(ind,k*4);
            weather_mesh.init(*world,*shape,cap*4,std::move(ind),0,true);
        }
    }
    unsigned prepare(unsigned w,unsigned h,uint32_t tick,const p::Camera& c){
        allocate(w,h);
        const auto gain=c.zoom_per_mille*.001*(1.+projection.overscan_per_mille*.001);
        const auto fov=2.*std::atan(std::tan(p::rad_per_mdeg*projection.fov_horizontal_mdeg*.5)/gain)/(p::rad_per_mdeg*1000.);
        const double3 eye{c.translation_mm.x*.001,-c.translation_mm.y*.001,-c.translation_mm.z*.001};
        const auto right=common::camera_to_full({1,0,0},c);
        const auto up=common::camera_to_full({0,-1,0},c);
        camera->setProjection(fov,double(w)/h,.04,projection.far_mm*.001+3,Camera::Fov::HORIZONTAL);
        camera->setShift({2*c.offset_px_x/double(projection.width),-2*c.offset_px_y/double(projection.height)});
        camera->lookAt(eye,eye+common::camera_to_full({0,0,1},c),up);
        shape->setParameter("weather",float4{tick/60.f,data.wind*(.0023f),.78f,1.f});
        unsigned count=0;
        if(data.weather&&data.weather_percent){
            const auto kind=*data.weather;
            const auto pivot=static_cast<unsigned>(kind);
            std::vector<Vertex> cloud;cloud.reserve(n::sprites_per_tier(data.tier)*4);
            const float3 bx{float(right.x),float(right.y),float(right.z)},by{float(up.x),float(up.y),float(up.z)};
            for(unsigned k=0;k<n::sprites_per_tier(data.tier);++k){
                if(waterengine::vfx::petal_hash(data.patch.seed+k*177u)%100u>=data.weather_percent)continue;
                const auto s=n::particle(kind,data.tier,k,data.patch.seed,tick,data.weather_halfwidth_mm*.001,
                    data.weather_halfheight_mm*.001,data.weather_near_mm*.001,data.weather_far_mm*.001,
                    data.ground_y_mm*.001,data.wet_above_x_mm*.001);
                if(!s||s->opacity<.035f)continue;
                const auto q=point(s->source);
                const float xx=std::cos(s->spin),yy=std::sin(s->spin);
                const auto rx=(bx*xx+by*yy)*s->size*(s->on_ground?1.16f:1.f);
                const auto ry=(by*xx-bx*yy)*s->size*(s->on_ground?.41f:(pivot==2?.68f:1.f));
                const std::array<float,4> hues{{.82f,.66f,.47f,1.f}};
                const std::array<float,4> strengths{{.87f,.69f,.63f,.44f}};
                const float4 rgba{.64f+.109f*pivot,strengths[pivot],hues[pivot],s->opacity};
                cloud.insert(cloud.end(),{{q-rx-ry,{0,1},{0,0},rgba},{q+rx-ry,{1,1},{0,0},rgba},
                                      {q+rx+ry,{1,0},{0,0},rgba},{q-rx+ry,{0,0},{0,0},rgba}});
                ++count;
            }
            weather_mesh.update(std::move(cloud),count*6);
        }
        return count;
    }
    Texture* layer()const noexcept{return color;}
    Texture* depth_layer()const noexcept{return z;}
    float4 optics()const noexcept{return {1.f,data.focus_mm*.001f,float(data.blur_px),.04f};}
    void draw(Renderer& r){r.render(view);}
    size_t grass()const noexcept{return grasses;}
    size_t branch()const noexcept{return branches;}
    unsigned half_width()const noexcept{return width;}
    unsigned half_height()const noexcept{return height;}
private:
    Engine& e;
    waterengine::runner::PlateForeground data{};
    p::Shot projection{};utils::Entity camera_entity{};
    View* view{};Camera* camera{};Scene* world{};
    MaterialInstance *shape{},*clear{};
    std::unique_ptr<common::Geometry> clear_quad;
    Texture *color{},*z{};RenderTarget* target{};
    Mesh solid,weather_mesh;
    unsigned width{},height{};
    size_t grasses{},branches{};
    static float3 point(p::Point3 q){return {float(q.x),float(-q.y),float(-q.z)};}
    static void quad(std::vector<uint32_t>& out,uint32_t first){
        out.insert(out.end(),{first,first+1,first+2,first,first+2,first+3});
    }
    static void ribbon(std::vector<uint32_t>& out,uint32_t prev,uint32_t next){
        out.insert(out.end(),{prev,prev+1,next,prev+1,next+1,next});
    }
    void add_grass(std::vector<Vertex>& v,std::vector<uint32_t>& q,const n::Root& a,size_t i)const{
        const auto center=point(a.source)+float3{0,0,.011f};
        using waterengine::vfx::petal_unit;
        for(unsigned strand=0;strand<3;++strand){
            const auto angle=a.yaw+float(strand)*2.0944f;
            const float3 axis{std::sin(angle),0,std::cos(angle)},across{axis.z,0,-axis.x};
            const float tall=data.grass_height_mm*.001f*a.scale*(.72f+.27f*float(strand));
            const float wide=tall*(.088f+.029f*petal_unit(unsigned(i)*17u+strand));
            const float s=.34f+petal_unit(unsigned(i)+strand*91u)*.34f;
            const float4 pal{.06f,s,.10f+.16f*petal_unit(unsigned(i)+45u),1.f};
            const auto first=uint32_t(v.size());
            for(unsigned j=0;j<=4;++j){
                const auto t=j*.25f;
                const auto pos=center+axis*tall*(.061f+t*t*.55f)+float3{0,tall*(t-.04f*t*t),0};
                const auto half=across*wide*std::lerp(1.f,.012f,t*t);
                v.push_back({pos-half,{0,t},{t*t,center.y},pal});
                v.push_back({pos+half,{1,t},{t*t,center.y},pal});
                if(j)ribbon(q,first+(j-1)*2,first+j*2);
            }
        }
    }
    void add_branch(std::vector<Vertex>& v,std::vector<uint32_t>& q,const n::Root& a,size_t i)const{
        const auto center=point(a.source)+float3{0,0,.035f};
        const auto dir=center.x>=0?-1.f:1.f;
        const auto len=data.branch_span_mm*.001f*a.scale;
        const auto lift=.34f*std::sin(a.yaw);
        const float3 forward{dir,lift,.19f};
        const float3 side{-.4f*lift,.85f,.17f};
        const auto first=uint32_t(v.size());
        for(unsigned j=0;j<=5;++j){
            const auto t=j*.2f;
            const auto c=center+forward*len*t+float3{0,-len*.14f*t*t,.04f*t*t};
            const auto d=side*len*.031f*std::lerp(1.f,.09f,t);
            const float4 color{.17f,.29f,.38f,1.f};
            v.push_back({c-d,{0,t},{t*.57f,center.y},color});
            v.push_back({c+d,{1,t},{t*.57f,center.y},color});
            if(j)ribbon(q,first+(j-1)*2,first+j*2);
        }
        using waterengine::vfx::petal_unit;
        for(unsigned k=0;k<5;++k){
            const auto t=.25f+.17f*k;
            const auto b=center+forward*len*t+float3{0,-len*.14f*t*t,.050f*t};
            const auto sign=k%2==0?1.f:-1.f;
            const auto extension=(side*sign+forward*.39f)*len*(.23f+.12f*petal_unit(unsigned(i)*19u+k));
            const float3 rolled=forward*len*.09f+float3{0,0,.058f*sign};
            const float hue=.14f+.14f*petal_unit(unsigned(i)*9u+k);
            const float4 color{.30f,.46f+.26f*petal_unit(unsigned(i)+k*29u),hue,1.f};
            const auto stem=uint32_t(v.size());
            v.insert(v.end(),{{b,{.5,0},{t*.5f,center.y},color},
                {b+extension*.55f-rolled,{0,.51f},{t*.68f,center.y},color},
                {b+extension*.56f+float3{0,.035f,.045f},{.5,.55f},{t*.73f,center.y},color},
                {b+extension*.55f+rolled,{1,.51f},{t*.68f,center.y},color},
                {b+extension,{.5,1},{t*.92f,center.y},color}});
            q.insert(q.end(),{stem,stem+1,stem+2,stem,stem+2,stem+3,stem+1,stem+4,stem+2,stem+2,stem+4,stem+3});
        }
    }
    void release_target(){
        if(target){e.destroy(target);target=nullptr;}
        if(color){e.destroy(color);color=nullptr;}
        if(z){e.destroy(z);z=nullptr;}
    }
    void allocate(unsigned w,unsigned h){
        const auto x=(w+1)/2,y=(h+1)/2;
        if(target&&x==width&&y==height)return;
        view->setRenderTarget(nullptr);release_target();
        color=Texture::Builder().width(x).height(y).levels(1).format(Texture::InternalFormat::RGBA16F)
                .usage(Texture::Usage::COLOR_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        z=Texture::Builder().width(x).height(y).levels(1).format(Texture::InternalFormat::DEPTH24)
                .usage(Texture::Usage::DEPTH_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        if(!color||!z)throw std::runtime_error("foreground target allocation failed");
        target=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,color)
            .texture(RenderTarget::AttachmentPoint::DEPTH,z).build(e);
        if(!target)throw std::runtime_error("could not build foreground render target");
        view->setRenderTarget(target);view->setViewport({0,0,x,y});width=x;height=y;
    }
};
} // namespace desktop::plate_near_render
