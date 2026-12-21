#pragma once
#include <filament/Camera.h>
#include <filament/Engine.h>
#include <filament/Renderer.h>
#include <filament/RenderTarget.h>
#include <filament/Scene.h>
#include <filament/Texture.h>
#include <filament/View.h>
#include <algorithm>
#include <cstdint>

namespace desktop {
// Optional shared HDR source for all affected surfaces in a viewport. It has
// no effect on games without refraction; colour and raw depth are sampled by
// the water shader while it is drawn to a separate destination.
class WaterColorCapture {
public:
    explicit WaterColorCapture(filament::Engine& engine):engine_(engine){}
    ~WaterColorCapture(){reset();}
    bool prepare(filament::Scene& scene,filament::Camera& camera,uint32_t w,uint32_t h){
        using namespace filament;
        // Fixed half resolution, at most 2048 in either dimension.
        const uint32_t dw=std::clamp(w/2u,1u,2048u),dh=std::clamp(h/2u,1u,2048u);
        if(!view_){
            view_=engine_.createView();
            if(!view_)return false;
            view_->setPostProcessingEnabled(false);
            view_->setAntiAliasing(View::AntiAliasing::NONE);
            view_->setDithering(View::Dithering::NONE);
        }
        view_->setScene(&scene);view_->setCamera(&camera);
        if(target_&&dw==w_&&dh==h_)return true;
        drop();
        using F=Texture::InternalFormat;
        using U=Texture::Usage;
        const auto make=[&](F f,U usage){
            return Texture::Builder().width(dw).height(dh).levels(1)
                .format(f).usage(usage|U::SAMPLEABLE).build(engine_);
        };
        const F cf=Texture::isTextureFormatSupported(engine_,F::RGBA16F)?F::RGBA16F:F::RGBA8;
        const F df=Texture::isTextureFormatSupported(engine_,F::DEPTH32F)?F::DEPTH32F:F::DEPTH24;
        color_=make(cf,U::COLOR_ATTACHMENT);depth_=make(df,U::DEPTH_ATTACHMENT);
        if(!color_||!depth_){drop();return false;}
        target_=RenderTarget::Builder()
            .texture(RenderTarget::AttachmentPoint::COLOR0,color_)
            .texture(RenderTarget::AttachmentPoint::DEPTH,depth_).build(engine_);
        if(!target_){drop();return false;}
        view_->setRenderTarget(target_);
        view_->setViewport({0,0,dw,dh});w_=dw;h_=dh;
        return true;
    }
    void render(filament::Renderer& renderer) const {if(target_)renderer.render(view_);}
    filament::Texture* color()const{return color_;}
    filament::Texture* depth()const{return depth_;}
    uint32_t width()const{return w_;}
    uint32_t height()const{return h_;}
    void reset(){drop();if(view_)engine_.destroy(view_);view_=nullptr;}
private:
    void drop(){
        if(view_)view_->setRenderTarget(nullptr);
        if(target_)engine_.destroy(target_);
        if(color_)engine_.destroy(color_);
        if(depth_)engine_.destroy(depth_);
        target_=nullptr;color_=nullptr;depth_=nullptr;w_=h_=0;
    }
    filament::Engine& engine_;
    filament::View* view_=nullptr;
    filament::RenderTarget* target_=nullptr;
    filament::Texture *color_=nullptr,*depth_=nullptr;
    uint32_t w_{},h_{};
};
}
