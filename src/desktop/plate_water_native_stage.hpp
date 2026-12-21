
#pragma once
#include "plate_filament_stage.hpp"
#include "waterengine/rendering/plate_water_math.hpp"
#include <array>
#include <cmath>
#include <memory>
#include <span>

namespace desktop::plate_water_render {
namespace common=desktop::plate_render;
namespace math=waterengine::rendering::plate_water;
using namespace filament;
using namespace filament::math;
struct Pack {
    common::p::Shot projection;
    std::filesystem::path mask_and_surface_z,bottom_color,bottom_z;
    float3 eye,ux,uy,back;
    float level_height=.014f;
};
struct Knobs {
    float bend=.78f,absorption=.58f,reflected=.92f,glint=.32f,caustic=.22f;
    float3 shallow_tint{.060f,.17f,.13f},lighting{.46f,-.5f,.72f};
    bool hdr=true;
};
class WaterPass {
public:
    explicit WaterPass(Engine& engine):e(engine){}
    WaterPass(const WaterPass&)=delete;
    WaterPass& operator=(const WaterPass&)=delete;
    ~WaterPass(){
        if(view)e.destroy(view);
        quad.reset();if(sc)e.destroy(sc);
        if(cam_id){e.destroyCameraComponent(cam_id);utils::EntityManager::get().destroy(cam_id);}
        if(mat)e.destroy(mat);
        if(wet)e.destroy(wet);
        if(floor_color)e.destroy(floor_color);
        if(floor_z)e.destroy(floor_z);
        if(target)e.destroy(target);
        if(out)e.destroy(out);
    }
    void init(const Pack& p,Material& shader){
        if(sc||!common::p::valid(p.projection))throw std::runtime_error("invalid water plate data");
        pack=p;
        auto stencil=plate_asset::color(p.mask_and_surface_z,p.projection);
        auto bottom=plate_asset::color(p.bottom_z,p.projection);
        auto floor=plate_asset::color(p.bottom_color,p.projection);
        unsigned marked=0,passed=0;
        const auto threshold=.052*65534./((p.projection.far_mm-p.projection.near_mm)*.001);
        for(size_t i=0;i<stencil.size();++i) if(stencil[i][0]>5) {
            ++marked;
            const int surface=(int(stencil[i][1])<<8)+stencil[i][2];
            const int bed=(int(bottom[i][0])<<8)+bottom[i][1];
            if(surface&&bed&&bed-surface>threshold)++passed;
        }
        if(!marked||!passed)throw std::runtime_error("water assets have no valid paired wet depths");
        wet=common::upload(e,p.projection,std::move(stencil),false);
        floor_z=common::upload(e,p.projection,std::move(bottom),false);
        floor_color=common::upload(e,p.projection,std::move(floor),true);
        mat=shader.createInstance();sc=e.createScene();view=e.createView();
        cam_id=utils::EntityManager::get().create();
        auto* cam=e.createCamera(cam_id);
        if(!mat||!sc||!view||!cam)throw std::runtime_error("could not create water optical view");
        cam->setProjection(Camera::Projection::ORTHO,-1,1,-1,1,-1,1);
        view->setScene(sc);view->setCamera(cam);view->setPostProcessingEnabled(false);
        view->setShadowingEnabled(false);view->setFrustumCullingEnabled(false);
        view->setDithering(Dithering::NONE);view->setAntiAliasing(AntiAliasing::NONE);
        quad=std::make_unique<common::Geometry>(e);quad->quad(*sc,*mat,0);
        mat->setParameter("surfaceMaskZ",wet,closest());
        mat->setParameter("bottomColor",floor_color,common::linear());
        mat->setParameter("bottomZ",floor_z,closest());
        mat->setParameter("eyeWorld",p.eye);mat->setParameter("cameraU",p.ux);
        mat->setParameter("cameraV",p.uy);mat->setParameter("cameraBack",p.back);
        const auto fx=float(2.0*std::tan(common::p::rad_per_mdeg*p.projection.fov_horizontal_mdeg*.5));
        mat->setParameter("lens",float4{p.projection.near_mm*.001f,(p.projection.far_mm-p.projection.near_mm)*.001f,
                                    fx,fx*p.projection.height/p.projection.width});
    }
    void prepare(unsigned w,unsigned h,uint32_t tick,Texture* color,Texture* sky,Texture* school,
                 const common::p::Camera& camera,std::span<const math::Ripple> stamps,Knobs knobs,Texture* depth=nullptr,std::span<const math::ActiveRipple> wakes={},Texture* mirrored=nullptr,float mirror_strength=0.f,
                 std::span<const math::ActiveRipple> fountain_waves={},const plate_sky_render::Look* relight=nullptr){
        if(!view||!color||!sky||stamps.size()>math::max_ripples||tick>math::max_tick||
            !(knobs.bend>=0&&knobs.bend<=1))throw std::runtime_error("invalid water optical frame inputs");
        resize(w,h);
        mat->setParameter("stageColor",color,common::linear());
        mat->setParameter("skyReflection",sky,common::linear());
        mat->setParameter("school",school?school:color,common::linear());
        mat->setParameter("currentDepth",depth?depth:color,closest());
        mat->setParameter("mirroredJets",mirrored?mirrored:color,common::linear());
        std::array<float4,5> impact{};
        const size_t n=std::min(impact.size(),fountain_waves.size());
        for(size_t i=0;i<n;++i){
            const auto& q=fountain_waves[i];
            impact[i]={float(q.center.x),float(q.center.y),float(q.radius),float(q.remaining)};
        }
        mat->setParameter("jetRipples",impact.data(),impact.size());
        mat->setParameter("jetOptics",float3{std::clamp(mirror_strength,0.f,1.f),mirrored?1.f:0.f,float(n)});
        const auto p=pack.projection;
        const float gain=(camera.zoom_per_mille*.001f)*(1.0f+p.overscan_per_mille*.001f);
        const float scale=float(2.0*std::tan(common::p::rad_per_mdeg*p.fov_horizontal_mdeg*.5))/gain;
        mat->setParameter("dynamicLens",float4{scale,scale*float(h)/float(w),
                            float(camera.offset_px_x)/p.width,float(camera.offset_px_y)/p.height});
        mat->setParameter("basin",float4{pack.level_height,depth?1.0f:0.0f,.052f,.04f});
        const auto to_world=[&](double3 a){return pack.ux*float(a.x)+pack.uy*float(a.y)+pack.back*float(a.z);};
        mat->setParameter("currentEye",pack.eye+to_world({camera.translation_mm.x*.001,-camera.translation_mm.y*.001,-camera.translation_mm.z*.001}));
        mat->setParameter("currentU",to_world(common::camera_to_full({1,0,0},camera)));
        mat->setParameter("currentV",to_world(common::camera_to_full({0,-1,0},camera)));
        mat->setParameter("currentFront",to_world(common::camera_to_full({0,0,1},camera)));
        mat->setParameter("author",float4{float(tick)/60.f,knobs.bend,knobs.absorption,knobs.hdr?1.0f:0.0f});
        mat->setParameter("surface",float4{school?1.f:0.f,knobs.reflected,knobs.glint,knobs.caustic});
        mat->setParameter("bodyLight",knobs.shallow_tint);
        mat->setParameter("sunDir",knobs.lighting);
        if(relight)plate_sky_render::bind(*mat,*relight);
        std::array<float4,math::max_ripples> geom{};
        std::array<float4,2> strength{};
        size_t i=0;
        for(const auto& s:stamps)if(auto a=math::ripple_at(s,tick)){
            geom[i]={float(a->center.x),float(a->center.y),float(a->radius),float(a->width)};
            strength[i/4][i%4]=float(a->remaining); ++i;
        }
        std::array<float4,4> wake{};
        for(size_t j=0;j<std::min(wake.size(),wakes.size());++j){
            const auto& x=wakes[j];
            wake[j]={float(x.center.x),float(x.center.y),float(x.radius),float(x.remaining)};
        }
        mat->setParameter("fishWake",wake.data(),wake.size());
        mat->setParameter("ripplesGeometry",geom.data(),geom.size());
        mat->setParameter("rippleStrengths",strength.data(),strength.size());
    }
    void draw(Renderer& r){r.render(view);}
    Texture* image() const noexcept{return out;}
private:
    Engine& e;Pack pack{};
    MaterialInstance* mat{};Scene* sc{};View* view{};utils::Entity cam_id{};
    std::unique_ptr<common::Geometry> quad;
    Texture *wet{},*floor_color{},*floor_z{},*out{};
    RenderTarget* target{};
    unsigned width{},height{};
    static TextureSampler closest() {
        return {TextureSampler::MinFilter::NEAREST,TextureSampler::MagFilter::NEAREST,TextureSampler::WrapMode::CLAMP_TO_EDGE};
    }
    void resize(unsigned w,unsigned h) {
        if(!w||!h||w>3840||h>2160)throw std::runtime_error("unsupported water optical target size");
        if(target&&w==width&&h==height)return;
        view->setRenderTarget(nullptr);
        if(target){e.destroy(target);target=nullptr;}
        if(out){e.destroy(out);out=nullptr;}
        out=Texture::Builder().width(w).height(h).levels(1)
            .format(Texture::InternalFormat::RGBA16F).usage(Texture::Usage::COLOR_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        if(!out)throw std::runtime_error("water optical target failed");
        target=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,out).build(e);
        if(!target)throw std::runtime_error("water optical render target unavailable");
        view->setRenderTarget(target);
        view->setViewport({0,0,w,h});width=w;height=h;
    }
};
} // namespace desktop::plate_water_render
