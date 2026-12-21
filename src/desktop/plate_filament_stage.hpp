
#pragma once
#include "waterengine/rendering/plate_grid.hpp"
#include "waterengine/rendering/plate_cinematic_transition_math.hpp"

#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/IndexBuffer.h>
#include <filament/Material.h>
#include <filament/MaterialInstance.h>
#include <filament/Renderer.h>
#include <filament/RenderableManager.h>
#include <filament/RenderTarget.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <filament/VertexBuffer.h>
#include <filament/View.h>
#include <filament/Viewport.h>
#include <utils/EntityManager.h>
#include "plate_png_adapter.hpp"
#include "plate_sky_native.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <vector>

namespace desktop::plate_render {
namespace p=waterengine::rendering::plate;
using namespace filament;
using namespace filament::math;
struct Source {
    p::Shot projection;
    std::filesystem::path color,depth;
    std::array<std::filesystem::path,4> vegetation;
    bool outdoor=false;
    Texture* sky{};
    bool hdr=false;
};
struct CompositeGrade {
    Texture *depth{},*plants{};
    float4 reference{0,0,1,0};
    float3 optical{.15f,60.f,1.f};
    float4 weather{0,1,0,0},light{.5f,.6f,.7f,0};
};
struct Settings {
    float gust=.85f,shadow=.20f,flash=.18f,exposure=1.f,contrast=1.f,
          haze=.038f, haze_start=10.f, sky_energy=.98f;
    float3 fog_color{.54f,.65f,.74f},zenith{.19f,.31f,.50f},horizon{.81f,.67f,.45f};
    float4 amplitudes{.028f,.048f,.060f,.081f};
};
inline Material* load(Engine& e,const std::filesystem::path& f){
    std::error_code err;
    auto n=std::filesystem::file_size(f,err);
    if(err||n==0||n>1024*1024)throw std::runtime_error("plate material not found or invalid");
    std::ifstream in(f,std::ios::binary);
    auto bytes=std::vector<char>(size_t(n));
    if(!in.read(bytes.data(),std::streamsize(n)))throw std::runtime_error("plate material cannot be read");
    auto* m=Material::Builder().package(bytes.data(),bytes.size()).build(e);
    if(!m)throw std::runtime_error("plate material cannot be built");
    return m;
}
inline TextureSampler linear(){
    return {TextureSampler::MinFilter::LINEAR,TextureSampler::MagFilter::LINEAR,TextureSampler::WrapMode::CLAMP_TO_EDGE};
}
template<class T> auto descriptor(std::vector<T>&& v){
    auto data=std::make_unique<T[]>(v.size());
    std::move(v.begin(),v.end(),data.get());
    const auto bytes=v.size()*sizeof(T);
    return VertexBuffer::BufferDescriptor(data.release(),bytes,[](void* x,size_t,void*){delete[] static_cast<T*>(x);});
}
inline Texture* upload(Engine& e,p::Shot s,std::vector<std::array<uint8_t,4>>&& v,bool srgb){
    auto* tex=Texture::Builder().width(s.width).height(s.height).levels(1)
        .format(srgb?Texture::InternalFormat::SRGB8_A8:Texture::InternalFormat::RGBA8).build(e);
    if(!tex)throw std::runtime_error("plate texture exhausted");
    auto data=std::make_unique<std::array<uint8_t,4>[]>(v.size());
    std::move(v.begin(),v.end(),data.get());
    const auto size=v.size()*sizeof(v[0]);
    tex->setImage(e,0,Texture::PixelBufferDescriptor(data.release(),size,Texture::Format::RGBA,
             Texture::Type::UBYTE,[](void* d,size_t,void*){delete[] static_cast<std::array<uint8_t,4>*>(d);}));
    return tex;
}
struct Geometry {
    Engine& e;
    VertexBuffer* vb{};
    IndexBuffer* ib{};
    utils::Entity entity{};
    unsigned tris{};
    Geometry(Engine& engine):e(engine){}
    ~Geometry(){
        if(entity){e.destroy(entity);utils::EntityManager::get().destroy(entity);}
        if(vb)e.destroy(vb);
        if(ib)e.destroy(ib);
    }
    Geometry(const Geometry&)=delete;
    Geometry& operator=(const Geometry&)=delete;
    void build(Scene& s,MaterialInstance& mat,std::vector<p::PlateVertex>&& v,std::vector<uint32_t>&& i,
               uint8_t order){
        if(entity||v.empty()||i.empty())throw std::runtime_error("plate missing geometry");
        const auto n=unsigned(i.size());tris=n/3u;
        vb=VertexBuffer::Builder().vertexCount(unsigned(v.size())).bufferCount(1)
            .attribute(VertexAttribute::POSITION,0,VertexBuffer::AttributeType::FLOAT3,0,sizeof(p::PlateVertex))
            .attribute(VertexAttribute::UV0,0,VertexBuffer::AttributeType::FLOAT2,offsetof(p::PlateVertex,u),sizeof(p::PlateVertex))
            .build(e);
        ib=IndexBuffer::Builder().indexCount(n).bufferType(IndexBuffer::IndexType::UINT).build(e);
        if(!vb||!ib)throw std::runtime_error("plate geometry exhausted");
        vb->setBufferAt(e,0,descriptor(std::move(v)));
        ib->setBuffer(e,descriptor(std::move(i)));
        entity=utils::EntityManager::get().create();
        const auto r=RenderableManager::Builder(1).priority(order)
            .boundingBox({{0,0,0},{100,100,100}}).material(0,&mat)
            .geometry(0,RenderableManager::PrimitiveType::TRIANGLES,vb,ib,0,n)
            .culling(false).castShadows(false).receiveShadows(false).build(e,entity);
        if(r!=RenderableManager::Builder::Success)throw std::runtime_error("plate renderable unavailable");
        s.addEntity(entity);
    }
    void quad(Scene& s,MaterialInstance& mat,uint8_t order) {
        build(s,mat,{
          {-1,-1,0,0,1},{1,-1,0,1,1},{1,1,0,1,0},{-1,1,0,0,0}
        },{0,1,2,0,2,3},order);
    }
};
inline double3 camera_to_full(p::Point3 a,const p::Camera& c){
    const auto yaw=c.yaw_mdeg*p::rad_per_mdeg, pitch=c.pitch_mdeg*p::rad_per_mdeg, roll=c.roll_mdeg*p::rad_per_mdeg;
    auto b=p::Point3{a.x*std::cos(roll)-a.y*std::sin(roll),a.y*std::cos(roll)+a.x*std::sin(roll),a.z};
    a={b.x,b.y*std::cos(pitch)-b.z*std::sin(pitch),b.z*std::cos(pitch)+b.y*std::sin(pitch)};
    b={a.x*std::cos(yaw)+a.z*std::sin(yaw),a.y,a.z*std::cos(yaw)-a.x*std::sin(yaw)};
    return {b.x,-b.y,-b.z};
}
class Plate {
public:
    explicit Plate(Engine& engine):e(engine){}
    ~Plate(){
        if(view)e.destroy(view);
        surface.reset(); backdrop.reset();
        if(scene)e.destroy(scene);
        if(id){e.destroyCameraComponent(id);utils::EntityManager::get().destroy(id);}
        if(surface_i)e.destroy(surface_i);
        if(back_i)e.destroy(back_i);
        if(colors)e.destroy(colors);
        if(mask)e.destroy(mask);
        if(guard_depth)e.destroy(guard_depth);
        remove_rt();
    }
    Plate(const Plate&)=delete;
    Plate& operator=(const Plate&)=delete;
    void init(const Source& data,Material& shader,Material& back) {
        if(scene||!p::valid(data.projection))throw std::runtime_error("plate source already set or invalid");
        data_=data;
        auto values=plate_asset::depth(data.depth,data.projection);
        const auto holes=std::count(values.begin(),values.end(),uint16_t(0));
        if(!data.outdoor&&holes>0)throw std::runtime_error("indoor plate is missing depth pixels");
        auto g=p::bake(data.projection,values);
        if(!g)throw std::runtime_error("plate has no reconstructible optical surfaces");
        colors=upload(e,data.projection,plate_asset::color(data.color,data.projection),true);
        auto packed=std::vector<std::array<uint8_t,4>>(values.size());
        for(size_t i=0;i<packed.size();++i)packed[i]={uint8_t(values[i]>>8),uint8_t(values[i]&255),0,255};
        guard_depth=upload(e,data.projection,std::move(packed),false);
        auto cats=std::vector<std::array<uint8_t,4>>(values.size());
        for(uint32_t k=0;k<4;++k){
            auto rgba=plate_asset::vegetation(data.vegetation[k],data.projection);
            for(std::size_t i=0;i<cats.size();++i)cats[i][k]=rgba[i];
        }
        mask=upload(e,data.projection,std::move(cats),false);
        id=utils::EntityManager::get().create();cam=e.createCamera(id);
        scene=e.createScene();view=e.createView();
        if(!scene||!view||!cam)throw std::runtime_error("plate view unavailable");
        view->setScene(scene);view->setCamera(cam);view->setPostProcessingEnabled(false);
        view->setShadowingEnabled(false);view->setFrustumCullingEnabled(false);
        view->setDithering(View::Dithering::NONE);view->setAntiAliasing(View::AntiAliasing::NONE);
        surface_i=shader.createInstance();back_i=back.createInstance();
        if(!surface_i||!back_i)throw std::runtime_error("plate material parameters unavailable");
        surface_i->setParameter("colorMap",colors,linear());
        surface_i->setParameter("vegetationMap",mask,linear());
        back_i->setParameter("colorMap",colors,linear());
        if(!data.sky)throw std::runtime_error("plate sky sampler unbound");
        back_i->setParameter("panorama",data.sky,linear());
        back_i->setParameter("vegetationMap",mask,linear());
        const TextureSampler depth_sample(TextureSampler::MinFilter::NEAREST,
            TextureSampler::MagFilter::NEAREST,TextureSampler::WrapMode::CLAMP_TO_EDGE);
        back_i->setParameter("depthMap",guard_depth,depth_sample);
        backdrop=std::make_unique<Geometry>(e);backdrop->quad(*scene,*back_i,0);
        surface=std::make_unique<Geometry>(e);
        cols=g->cols;rows=g->rows;rejected=g->skipped;
        surface->build(*scene,*surface_i,std::move(g->vertex),std::move(g->interior),4);
    }
    void prepare(unsigned wid,unsigned hei,uint32_t tick,const p::Camera& c,Settings a,
                 const plate_sky_render::Look* relight=nullptr) {
        if(!p::bounded(c)||!view)throw std::runtime_error("plate motion outside guard");
        prepare_target(wid,hei);
        const auto f=data_.projection;
        const double gain=(c.zoom_per_mille*.001)*(1.0+f.overscan_per_mille*.001);
        const double fov=2.0*std::atan(std::tan(p::rad_per_mdeg*f.fov_horizontal_mdeg*.5)/gain)
                         /(p::rad_per_mdeg*1000.0);
        const double3 eye{c.translation_mm.x*.001,-c.translation_mm.y*.001,-c.translation_mm.z*.001};
        const auto dir=camera_to_full({0,0,1},c);
        const auto up=camera_to_full({0,-1,0},c);
        cam->setProjection(fov,double(wid)/hei,.04,f.far_mm*.001+3,Camera::Fov::HORIZONTAL);
        cam->setShift({2*c.offset_px_x/double(f.width),-2*c.offset_px_y/double(f.height)});
        cam->lookAt(eye,eye+dir,up);
        const auto time=float(tick%216000u)/60.f;
        surface_i->setParameter("categoryAmplitude",a.amplitudes);
        surface_i->setParameter("weather",float4{time,a.gust,0.f,0.f});
        surface_i->setParameter("exposure",float4{1,1,0,a.haze_start});
        surface_i->setParameter("fogColor",a.fog_color);
        const float sx=float(c.offset_px_x)/f.width-float(c.yaw_mdeg)*.000013f;
        const float sy=float(c.offset_px_y)/f.height+float(c.pitch_mdeg)*.000015f;
        back_i->setParameter("framing",float4{sx,sy,float(gain),data_.outdoor?1.f:0.f});
        back_i->setParameter("weather",float4{time,a.sky_energy,data_.outdoor?a.shadow:.0f,.0022f});
        const auto k=float(2.0*std::tan(p::rad_per_mdeg*f.fov_horizontal_mdeg*.5));
        back_i->setParameter("depthLens",float4{float(f.near_mm)*.001f,float(f.far_mm-f.near_mm)*.001f,k,k*f.height/f.width});
        back_i->setParameter("surfaceLight",float4{0,0,0,a.haze_start});
        back_i->setParameter("exposure",float2{1,1});
        grade={guard_depth,mask,{sx,sy,float(gain),0},
            {float(f.near_mm)*.001f,float(f.far_mm-f.near_mm)*.001f,k},
            {time,a.exposure,a.shadow,a.flash},
            {a.fog_color.x,a.fog_color.y,a.fog_color.z,a.haze}};
        back_i->setParameter("hasHdr",data_.hdr?1.f:0.f);
        back_i->setParameter("zenith",a.zenith);back_i->setParameter("horizon",a.horizon);
        back_i->setParameter("skyFill",a.fog_color);
        if(relight){
            plate_sky_render::bind(*back_i,*relight);
            const auto as_f=[](double3 q){return float3{float(q.x),float(q.y),float(q.z)};};
            back_i->setParameter("relightCameraFront",as_f(dir));
            back_i->setParameter("relightCameraRight",as_f(camera_to_full({1,0,0},c)));
            back_i->setParameter("relightCameraUp",as_f(up));
            back_i->setParameter("relightCameraLens",float4{float(k/gain),float(k/gain)*float(hei)/float(wid),
                float(c.offset_px_x)/f.width,float(c.offset_px_y)/f.height});
        }
    }
    void draw(Renderer& renderer) {renderer.render(view);}
    void debug_layers(bool draw_guard,bool draw_surface){
        auto& ents=e.getRenderableManager();
        ents.setLayerMask(ents.getInstance(backdrop->entity),0xff,draw_guard?0x01:0x00);
        ents.setLayerMask(ents.getInstance(surface->entity),0xff,draw_surface?0x01:0x00);
    }
    Texture* image() const noexcept {return intermediate;}
    Texture* geometry_depth() const noexcept {return readable_depth?depth_target:nullptr;}
    Scene& native_world() const noexcept {return *scene;}
    Texture* source_color() const noexcept {return colors;}
    Texture* source_optical_depth() const noexcept {return guard_depth;}
    void allow_sampled_depth() noexcept {readable_depth=true;}
    const CompositeGrade& lighting() const noexcept {return grade;}
    unsigned triangles() const noexcept {return surface?surface->tris:0;}
    uint32_t cols{},rows{}; unsigned rejected{};
private:
    Engine& e;Source data_{}; CompositeGrade grade{};
    Scene* scene{};View* view{};Camera* cam{};utils::Entity id{};
    MaterialInstance* surface_i{};MaterialInstance* back_i{};
    Texture *colors{},*mask{},*guard_depth{},*intermediate{},*depth_target{};
    RenderTarget* rt{};
    std::unique_ptr<Geometry> surface,backdrop;
    unsigned w{},h{};
    bool readable_depth=false;
    void remove_rt(){
        if(rt){e.destroy(rt);rt=nullptr;}
        if(depth_target){e.destroy(depth_target);depth_target=nullptr;}
        if(intermediate){e.destroy(intermediate);intermediate=nullptr;}
    }
    void prepare_target(unsigned x,unsigned y){
        if(!x||!y||x>3840||y>2160)throw std::runtime_error("plate output size outside crop support");
        if(w==x&&h==y&&rt)return;
        view->setRenderTarget(nullptr);remove_rt();
        intermediate=Texture::Builder().width(x).height(y).levels(1).format(Texture::InternalFormat::RGBA16F)
            .usage(Texture::Usage::COLOR_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        depth_target=Texture::Builder().width(x).height(y).levels(1).format(Texture::InternalFormat::DEPTH24)
            .usage(readable_depth?(Texture::Usage::DEPTH_ATTACHMENT|Texture::Usage::SAMPLEABLE):Texture::Usage::DEPTH_ATTACHMENT).build(e);
        if(!intermediate||!depth_target)throw std::runtime_error("plate intermediate target unavailable");
        rt=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,intermediate)
            .texture(RenderTarget::AttachmentPoint::DEPTH,depth_target).build(e);
        if(!rt)throw std::runtime_error("plate intermediate target not renderable");
        view->setRenderTarget(rt);view->setViewport({0,0,x,y});w=x;h=y;
    }
};
class Blend {
public:
    Blend(Engine& e,Material& shader,bool enhanced=false):e(e),enhanced(enhanced){
        sc=e.createScene();view=e.createView();id=utils::EntityManager::get().create();
        auto* camera=e.createCamera(id);
        if(!sc||!view||!camera)throw std::runtime_error("plate output view unavailable");
        camera->setProjection(Camera::Projection::ORTHO,-1,1,-1,1,-1,1);
        mi=shader.createInstance();if(!mi)throw std::runtime_error("plate blend material unavailable");
        quad=std::make_unique<Geometry>(e);quad->quad(*sc,*mi,0);
        view->setScene(sc);view->setCamera(camera);view->setFrustumCullingEnabled(false);
        view->setShadowingEnabled(false);view->setAntiAliasing(AntiAliasing::NONE);
        view->setDithering(Dithering::NONE);
        view->setPostProcessingEnabled(true);
    }
    Blend(const Blend&)=delete;
    Blend& operator=(const Blend&)=delete;
    ~Blend(){
        if(view)e.destroy(view);
        quad.reset();if(sc)e.destroy(sc);
        if(id){e.destroyCameraComponent(id);utils::EntityManager::get().destroy(id);}
        if(mi)e.destroy(mi);
    }
    void prepare(unsigned w,unsigned h,Texture* a,Texture* b,float weight,const CompositeGrade& first,const CompositeGrade& second){
        if(!a)throw std::runtime_error("plate output missing");
        mi->setParameter("outgoing",a,linear());
        mi->setParameter("incoming",b?b:a,linear());
        mi->setParameter("dissolve",b?std::clamp(weight,0.f,1.f):0.f);
        const auto bind=[&](const CompositeGrade& g,bool dst){
            const TextureSampler closest(TextureSampler::MinFilter::NEAREST,
                TextureSampler::MagFilter::NEAREST,TextureSampler::WrapMode::CLAMP_TO_EDGE);
            mi->setParameter(dst?"packedZ1":"packedZ0",g.depth,closest);
            mi->setParameter(dst?"canopy1":"canopy0",g.plants,linear());
            mi->setParameter(dst?"ref1":"ref0",g.reference);
            mi->setParameter(dst?"optical1":"optical0",g.optical);
            mi->setParameter(dst?"weather1":"weather0",g.weather);
            mi->setParameter(dst?"light1":"light0",g.light);
        };
        bind(first,false);bind(second,true);
        view->setViewport({0,0,w,h});
    }
    void prepare_near(Texture* a,Texture* b,Texture* za,Texture* zb,Texture* fallback,
                      float4 near_a,float4 near_b){
        if(!enhanced)return;
        const TextureSampler closest(TextureSampler::MinFilter::NEAREST,
          TextureSampler::MagFilter::NEAREST,TextureSampler::WrapMode::CLAMP_TO_EDGE);
        mi->setParameter("nearLayer0",a?a:fallback,linear());
        mi->setParameter("nearLayer1",b?b:fallback,linear());
        mi->setParameter("nearZ0",za?za:fallback,closest);
        mi->setParameter("nearZ1",zb?zb:fallback,closest);
        mi->setParameter("nearOptics0",near_a);
        mi->setParameter("nearOptics1",near_b);
    }
    void prepare_film(unsigned w,unsigned h,uint32_t tick,
                      const std::optional<waterengine::rendering::plate_cinematic::Record>& mode,
                      const std::optional<waterengine::rendering::plate_cinematic::Grade>& grade){
        if(!enhanced)return;
        using namespace waterengine::rendering::plate_cinematic;
        const auto g=grade.value_or(Grade{});
        mi->setParameter("filmMode",float4{mode?float(unsigned(mode->mode)+1):0.f,
            mode?mode->strength*.01f:0.f,mode?mode->angle*.01745329251994f:0.f,mode?float(mode->seed):81.f});
        mi->setParameter("filmImage",float4{1.f/w,1.f/h,float(film_frame(tick)),grade?1.f:0.f});
        mi->setParameter("filmColor",float4{g.contrast*.01f,g.saturation*.01f,g.shoulder*.01f,g.vignette*.01f});
        mi->setParameter("filmOptics",float3{g.grain*.01f,g.halation*.01f,g.corner_softness*.01f});
    }
    void set_neutral_diagnostic(bool active){
        if(active==neutral_diagnostic)return;
        neutral_diagnostic=active;view->setPostProcessingEnabled(!active);
    }
    void draw(Renderer& renderer){renderer.render(view);}
private:
    Engine& e; Scene* sc{};View* view{};utils::Entity id{};
    MaterialInstance* mi{};std::unique_ptr<Geometry> quad;
    bool enhanced=false,neutral_diagnostic=false;
};
} // namespace desktop::plate_render
