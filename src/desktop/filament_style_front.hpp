#pragma once
#include "style_front_binding.hpp"
#include "waterengine/rendering/style_front.hpp"
#include <filament/Engine.h>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>

namespace desktop {
namespace world_style=waterengine::rendering::style_front;
class FilamentStyleFront {
public:
    explicit FilamentStyleFront(filament::Engine& e):e_(e){}
    FilamentStyleFront(const FilamentStyleFront&)=delete;
    ~FilamentStyleFront(){if(tex_)e_.destroy(tex_);}
    void update(const world_style::Scene* config,uint32_t tick){
        using T=filament::Texture;
        if(!config||!config->enabled){
            if(config_)std::cout<<"RUNNER_STYLE_FRONT_INACTIVE\n";
            config_=nullptr;frame_.reset();return;
        }
        if(failed_==config|| (config_==config&&last_tick_==tick))return;
        const auto start=std::chrono::steady_clock::now();
        const auto previous=last_tick_;
        const bool entering=config_!=config;
        last_tick_=tick;config_=config;
        frame_=world_style::frame(*config,tick);
        if(!frame_)return;
        if(!tex_){
            tex_=T::Builder().width(world_style::texture_width).height(1).levels(1)
                 .sampler(T::Sampler::SAMPLER_2D).format(T::InternalFormat::RGBA32F).build(e_);
            if(!tex_){failed_=config;config_=nullptr;frame_.reset();std::cerr<<"RUNNER_STYLE_FRONT_FALLBACK reason=float_field_texture_unavailable\n";return;}
        }
        auto bytes=std::make_unique<world_style::Texels>(world_style::texels(frame_));
        T::PixelBufferDescriptor desc(bytes.release(),sizeof(world_style::Texels),T::Format::RGBA,T::Type::FLOAT,
             [](void* user,size_t,void*){delete static_cast<world_style::Texels*>(user);});
        tex_->setImage(e_,0,std::move(desc));++uploads_;
        const auto elapsed=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-start).count();
        if(entering||tick%60u==0u||tick!=previous+1u){
            std::cout<<"RUNNER_STYLE_FRONT tick="<<tick<<" count="<<unsigned(frame_->count)
               <<" uploads="<<uploads_<<" payload="<<sizeof(world_style::Texels)<<" update_ns="<<elapsed
               <<" base="<<unsigned(frame_->base);
            for(unsigned i=0;i<frame_->count;++i)std::cout<<" r"<<i<<'='<<frame_->fronts[i].r;
            std::cout<<'\n';
        }
    }
    filament::Texture* texture()const noexcept{return frame_?tex_:nullptr;}
    const world_style::Frame* state()const noexcept{return frame_?&*frame_:nullptr;}
    float sky_reach()const noexcept{return config_?float(config_->sky_reach_m):2500.f;}
private:
    filament::Engine& e_;
    filament::Texture* tex_{};
    const world_style::Scene* config_{};
    const world_style::Scene* failed_{};
    std::optional<world_style::Frame> frame_;
    uint64_t uploads_{};
    uint32_t last_tick_{};
};
}
