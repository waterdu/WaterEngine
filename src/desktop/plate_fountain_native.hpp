#pragma once
#include "waterengine/rendering/plate_fountain_math.hpp"
#include "plate_water_native_stage.hpp"
#include <array>
#include <cmath>
#include <memory>
#include <span>
namespace desktop::plate_fountain_render {
namespace water=desktop::plate_water_render;
namespace common=desktop::plate_render;
namespace maths=waterengine::rendering::plate_fountain;
using namespace filament;
using namespace filament::math;
inline float3 f3(maths::Vec x){return {float(x.x),float(x.y),float(x.z)};}
inline float3 camera_eye(const water::Pack& p,const common::p::Camera& c){
    return p.eye+p.ux*(c.translation_mm.x*.001f)-p.uy*(c.translation_mm.y*.001f)-p.back*(c.translation_mm.z*.001f);
}
struct TubeLook {
    float3 tint{.11f,.34f,.40f},sun{.46f,-.50f,.72f};
    Texture* sky{};Texture* source_color{};Texture* source_depth{};
    bool hdr=false;
};
class TubeSet {
public:
    explicit TubeSet(Engine& e):e(e){}
    TubeSet(const TubeSet&)=delete;TubeSet& operator=(const TubeSet&)=delete;
    ~TubeSet(){
        for(auto& group:rigs)for(auto& r:group.part){
            r.mesh.reset();
            if(r.m)e.destroy(r.m);
        }
    }
    void init(Scene& scene,Material& shader,const water::Pack& p,std::span<const maths::Jet> jets,bool mirrored){
        if(count||jets.empty()||jets.size()>maths::max_jets)throw std::runtime_error("invalid fountain layout");
        pack=p;count=unsigned(jets.size());
        for(size_t j=0;j<jets.size();++j){
            auto& r=rigs[j];r.spec=jets[j];
            if(!maths::valid(r.spec))throw std::runtime_error("out-of-contract tube geometry parameters");
            for(unsigned i=0;i<r.spec.window_count;++i){
                auto& x=r.part[i];
                x.m=shader.createInstance();
                if(!x.m)throw std::runtime_error("fountain tube material allocation failed");
                x.m->setParameter("basinEye",p.eye);x.m->setParameter("basinU",p.ux);
                x.m->setParameter("basinV",p.uy);x.m->setParameter("basinBack",p.back);
                x.m->setParameter("spout",f3(r.spec.origin));x.m->setParameter("landing",f3(r.spec.impact));
                x.m->setParameter("shape",float4{float(r.spec.crown),float(r.spec.radius),p.level_height,mirrored?1.f:0.f});
                x.mesh=std::make_unique<common::Geometry>(e);
                auto [vertices,index]=tube(r.spec.slices,r.spec.sides);
                x.mesh->build(scene,*x.m,std::move(vertices),std::move(index),5);
                visibility(*x.mesh,false);
            }
        }
    }
    unsigned prepare(uint32_t tick,const common::p::Camera& c,const TubeLook& look){
        if(!count||!look.sky||!look.source_color||!look.source_depth||!common::p::bounded(c)||tick>maths::last_tick)throw std::runtime_error("invalid prepared fountain frame");
        unsigned drawn=0;
        const auto eye=camera_eye(pack,c);
        const float3 draw_eye{c.translation_mm.x*.001f,-c.translation_mm.y*.001f,-c.translation_mm.z*.001f};
        const auto up=common::camera_to_full({0,-1,0},c);
        const float3 draw_up{float(up.x),float(up.y),float(up.z)};
        for(unsigned j=0;j<count;++j){
            auto& r=rigs[j];
            std::array<maths::Flight,maths::max_windows> spans{};
            const auto n=maths::visible_spans(r.spec,tick,spans);drawn+=n;
            for(unsigned i=0;i<r.spec.window_count;++i){
                auto& x=r.part[i];const bool on=i<n;
                visibility(*x.mesh,on);
                auto* m=x.m;
                m->setParameter("panorama",look.sky,common::linear());
                m->setParameter("sourceColor",look.source_color,common::linear());
                const TextureSampler nearest(TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST,
                                             TextureSampler::WrapMode::CLAMP_TO_EDGE);
                m->setParameter("sourceDepth",look.source_depth,nearest);
                m->setParameter("sourceDepthLens",float2{pack.projection.near_mm*.001f,
                                           (pack.projection.far_mm-pack.projection.near_mm)*.001f});
                m->setParameter("drawEye",draw_eye);m->setParameter("drawUp",draw_up);
                const float lens=float(2.0*std::tan(common::p::rad_per_mdeg*pack.projection.fov_horizontal_mdeg*.5));
                m->setParameter("sourceLens",float2{lens,lens*pack.projection.height/pack.projection.width});
                m->setParameter("currentEye",eye);
                m->setParameter("phase",float4{on?float(spans[i].tail):0.f,on?float(spans[i].head):0.f,float(tick)/60.f,float(r.spec.seed)});
                m->setParameter("waterTint",look.tint);m->setParameter("sunDir",look.sun);
                m->setParameter("hasHdr",look.hdr?1.f:0.f);
            }
        }
        return drawn;
    }
    unsigned max_vertices()const noexcept{
        unsigned n=0;for(unsigned i=0;i<count;++i)n+=(rigs[i].spec.slices+1)*(rigs[i].spec.sides+1)*rigs[i].spec.window_count;return n;
    }
private:
    struct Part {MaterialInstance* m{};std::unique_ptr<common::Geometry> mesh;};
    struct Rig {maths::Jet spec{};std::array<Part,maths::max_windows> part;};
    Engine& e;
    water::Pack pack{};
    unsigned count{};
    std::array<Rig,maths::max_jets> rigs{};
    void visibility(const common::Geometry& mesh,bool on) {
        auto& rm=e.getRenderableManager();rm.setLayerMask(rm.getInstance(mesh.entity),0xff,on?0x01:0x00);
    }
    static std::pair<std::vector<common::p::PlateVertex>,std::vector<uint32_t>> tube(unsigned axial,unsigned radial){
        std::vector<common::p::PlateVertex> v;std::vector<uint32_t> ind;
        const auto row=radial+1;
        for(unsigned a=0;a<=axial;++a)for(unsigned b=0;b<=radial;++b){
            const auto u=float(a)/float(axial),s=float(b)/float(radial);
            v.push_back({u,s,0,u,s});
            if(a<axial&&b<radial){
                const uint32_t p=a*row+b;
                ind.insert(ind.end(),{p,p+row,p+row+1,p,p+row+1,p+1});
            }
        }
        return {std::move(v),std::move(ind)};
    }
};
class MirrorView {
public:
    explicit MirrorView(Engine& p):e(p){}
    ~MirrorView(){
        if(view)e.destroy(view);
        tubes.reset();clear.reset();
        if(clear_m)e.destroy(clear_m);
        if(scene)e.destroy(scene);
        if(id){e.destroyCameraComponent(id);utils::EntityManager::get().destroy(id);}
        release();
    }
    MirrorView(const MirrorView&)=delete;MirrorView& operator=(const MirrorView&)=delete;
    void init(Material& tube,Material& clear_shader,const water::Pack& packref,std::span<const maths::Jet> jets){
        if(scene)throw std::runtime_error("fountain mirror already initialized");
        pack=packref;scene=e.createScene();view=e.createView();
        id=utils::EntityManager::get().create();cam=e.createCamera(id);
        if(!cam||!view||!scene)throw std::runtime_error("fountain projected mirror creation failed");
        view->setScene(scene);view->setCamera(cam);view->setPostProcessingEnabled(false);
        view->setShadowingEnabled(false);view->setFrustumCullingEnabled(false);
        view->setDithering(View::Dithering::NONE);view->setAntiAliasing(View::AntiAliasing::NONE);
        view->setBlendMode(View::BlendMode::OPAQUE);view->setChannelDepthClearEnabled(0,true);
        clear_m=clear_shader.createInstance();
        if(!clear_m)throw std::runtime_error("fountain mirror background creation failed");
        clear=std::make_unique<common::Geometry>(e);clear->quad(*scene,*clear_m,0);
        tubes=std::make_unique<TubeSet>(e);tubes->init(*scene,tube,pack,jets,true);
    }
    unsigned prepare(unsigned w,unsigned h,uint32_t k,const common::p::Camera& c,const TubeLook& look){
        const auto active=tubes->prepare(k,c,look);
        if(!active)return 0;
        resize(w,h);
        const auto p=pack.projection;
        const auto zoom=(c.zoom_per_mille*.001)*(1.+p.overscan_per_mille*.001);
        const auto fov=2.*std::atan(std::tan(common::p::rad_per_mdeg*p.fov_horizontal_mdeg*.5)/zoom)/(common::p::rad_per_mdeg*1000.);
        const double3 eye{c.translation_mm.x*.001,-c.translation_mm.y*.001,-c.translation_mm.z*.001};
        cam->setProjection(fov,double(w)/h,.04,p.far_mm*.001+3,Camera::Fov::HORIZONTAL);
        cam->setShift({2*c.offset_px_x/double(p.width),-2*c.offset_px_y/double(p.height)});
        cam->lookAt(eye,eye+common::camera_to_full({0,0,1},c),common::camera_to_full({0,-1,0},c));
        return active;
    }
    Texture* image()const noexcept{return color;}
    void draw(Renderer& r){if(target)r.render(view);}
private:
    Engine& e;
    water::Pack pack{};
    Scene* scene{};View* view{};Camera* cam{};utils::Entity id{};
    Texture *color{},*depth{};RenderTarget* target{};
    unsigned w0{},h0{};
    MaterialInstance* clear_m{};
    std::unique_ptr<common::Geometry> clear;
    std::unique_ptr<TubeSet> tubes;
    void release(){
        if(target){e.destroy(target);target=nullptr;}
        if(color){e.destroy(color);color=nullptr;}
        if(depth){e.destroy(depth);depth=nullptr;}
    }
    void resize(unsigned w,unsigned h){
        if(target&&w==w0&&h==h0)return;
        if(!w||!h||w>3840||h>2160)throw std::runtime_error("fountain mirror viewport exceeds supported extent");
        view->setRenderTarget(nullptr);release();
        color=Texture::Builder().width(w).height(h).levels(1).format(Texture::InternalFormat::RGBA16F)
            .usage(Texture::Usage::SAMPLEABLE|Texture::Usage::COLOR_ATTACHMENT).build(e);
        depth=Texture::Builder().width(w).height(h).levels(1).format(Texture::InternalFormat::DEPTH24)
            .usage(Texture::Usage::DEPTH_ATTACHMENT).build(e);
        if(!color||!depth)throw std::runtime_error("fountain mirror allocation failed");
        target=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,color)
            .texture(RenderTarget::AttachmentPoint::DEPTH,depth).build(e);
        if(!target)throw std::runtime_error("fountain mirror target allocation failed");
        view->setRenderTarget(target);view->setViewport({0,0,w,h});w0=w;h0=h;
    }
};
} // namespace desktop::plate_fountain_render
