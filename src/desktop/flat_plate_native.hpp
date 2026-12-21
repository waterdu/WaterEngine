#pragma once
#include "plate_filament_stage.hpp"
#include "../script/runner_flat_plate.hpp"

namespace desktop::plate_render {
class FlatPlate {
public:
    explicit FlatPlate(Engine& x):e(x){}
    FlatPlate(const FlatPlate&)=delete;
    FlatPlate& operator=(const FlatPlate&)=delete;
    ~FlatPlate(){
        if(view)e.destroy(view);
        quad.reset();if(scene)e.destroy(scene);
        if(cam){e.destroyCameraComponent(cam);utils::EntityManager::get().destroy(cam);}
        if(mi)e.destroy(mi);
        clear_target();
        for(auto* t:{back,front,mask,zero})if(t)e.destroy(t);
    }
    void init(const waterengine::runner::FlatPlateAsset& data,p::Shot source,uint32_t rgba,Material& shader,bool use_proc=false){
        procedural=use_proc;
        // Shared PNG reader accepts a calibrated Shot; no optical Z is used here.
        const p::Shot png_extent{source.width,source.height,100,4000,54000,0};
        auto rear=plate_asset::color(data.back,png_extent),fore=plate_asset::color(data.front,png_extent);
        const auto transparency=plate_asset::vegetation(data.mask,png_extent);
        std::vector<std::array<uint8_t,4>> masks; masks.reserve(transparency.size());
        for(const auto value:transparency)masks.push_back({value,value,value,255});
        back=upload(e,source,std::move(rear),true);front=upload(e,source,std::move(fore),true);
        mask=upload(e,source,std::move(masks),false);zero=upload(e,{1,1},{{0,0,0,0}},false);
        neutral.depth=neutral.plants=zero;
        const auto srgb=[](uint32_t i){
            const auto rgb=float(i&255)*.0039215686f;
            return rgb<=.04045f?rgb*.07739938f:std::pow((rgb+.055f)*.9478673f,2.4f);
        };
        initial={srgb(rgba>>24),srgb(rgba>>16),srgb(rgba>>8)};
        aspect=float(source.width)/float(source.height);vignette=float(data.vignette)*.01f;
        scene=e.createScene();view=e.createView();cam=utils::EntityManager::get().create();
        auto* c=e.createCamera(cam);mi=shader.createInstance();
        if(!scene||!view||!c||!mi)throw std::runtime_error("flat plate view unavailable");
        c->setProjection(Camera::Projection::ORTHO,-1,1,-1,1,-1,1);
        view->setScene(scene);view->setCamera(c);view->setShadowingEnabled(false);
        view->setFrustumCullingEnabled(false);view->setPostProcessingEnabled(false);
        view->setDithering(View::Dithering::NONE);view->setAntiAliasing(AntiAliasing::NONE);
        mi->setParameter("farPlate",back,linear());mi->setParameter("nearPlate",front,linear());
        mi->setParameter("authoredMask",mask,linear());mi->setParameter("fallback",initial);
        quad=std::make_unique<Geometry>(e);quad->quad(*scene,*mi,0);
    }
    void prepare(unsigned w,unsigned h,const waterengine::runner::FlatPlateTake& s,uint32_t tick,uint32_t begin,uint32_t end){
        namespace f=waterengine::rendering::flat_plate;
        target(w,h);
        const auto a=f::sample(s.back,tick,begin,end),b=f::sample(s.front,tick,begin,end);
        if(!a||!b)throw std::runtime_error("invalid bounded flat plate camera sample");
        const auto ratio=float(w)/float(h),r=ratio/aspect;
        const auto move=[&](const f::Move& t){
            return float4{float(t.offset.x),float(t.offset.y),float(t.zoom),float(t.angle)};
        };
        mi->setParameter("farPose",move(*a));mi->setParameter("nearPose",move(*b));
        mi->setParameter("framing",float4{std::min(1.f,r),std::min(1.f,1.f/r),ratio,vignette});
        const auto local=double(tick)-begin;
        const auto kick=s.kick_ticks?float(1.-f::eased(local/s.kick_ticks)):0.f;
        mi->setParameter("clock",float4{float(tick)/60.f,kick*s.kick_percent*.01f,
                                       kick*s.flash_percent*.01f,float(s.effects.size())});
        std::array<float4,3> e{},positions{};float3 isolate{};
        for(size_t i=0;i<s.effects.size();++i){
            const auto& item=s.effects[i];const auto& p=item.value;
            e[i]=float4{float(item.shader_id()),p.intensity*.01f,p.scale*.01f,p.speed*.01f};
            positions[i]=float4{float(p.center.x),float(p.center.y),float(p.subsamples),float(p.seed)};
            isolate[i]=item.neutral?1.f:0.f;
        }
        mi->setParameter("effects",e.data(),e.size());mi->setParameter("positions",positions.data(),positions.size());
        if(procedural)mi->setParameter("neutralMode",isolate);
    }
    void draw(Renderer& r){r.render(view);}
    Texture* image()const noexcept{return result;}
    Texture* source_optical_depth()const noexcept{return zero;}
    const CompositeGrade& lighting()const noexcept{return neutral;}
private:
    Engine& e;Scene* scene{};View* view{};utils::Entity cam{};
    std::unique_ptr<Geometry> quad;MaterialInstance* mi{};
    Texture *back{},*front{},*mask{},*zero{},*result{};
    RenderTarget* rt{};unsigned width{},height{};float aspect=1.f,vignette=0.f;
    float3 initial{};
    CompositeGrade neutral{};bool procedural=false;
    void clear_target(){if(rt){e.destroy(rt);rt=nullptr;}if(result){e.destroy(result);result=nullptr;}}
    void target(unsigned w,unsigned h){
        if(w<16||h<16||w>3840||h>2160)throw std::runtime_error("flat plate output outside bounded extent");
        if(rt&&w==width&&h==height)return;
        view->setRenderTarget(nullptr);clear_target();
        result=Texture::Builder().width(w).height(h).levels(1).format(Texture::InternalFormat::RGBA16F)
            .usage(Texture::Usage::COLOR_ATTACHMENT|Texture::Usage::SAMPLEABLE).build(e);
        if(!result)throw std::runtime_error("flat plate target allocation failed");
        rt=RenderTarget::Builder().texture(RenderTarget::AttachmentPoint::COLOR,result).build(e);
        if(!rt)throw std::runtime_error("flat plate target unavailable");
        view->setRenderTarget(rt);view->setViewport({0,0,w,h});width=w;height=h;
    }
};
} // namespace desktop::plate_render
