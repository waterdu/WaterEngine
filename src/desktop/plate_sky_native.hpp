#pragma once
#include <filament/Engine.h>
#include <filament/MaterialInstance.h>
#include <filament/Texture.h>
#include <filament/TextureSampler.h>
#include <stdexcept>
#include "../script/runner_plate_relight.hpp"
#include <fstream>
#include <memory>
#include <vector>
namespace desktop::plate_sky_render {
namespace m=waterengine::rendering::plate_sky;
using namespace filament;
using namespace filament::math;
class Textures {
public:
    explicit Textures(Engine& e):e(e){}
    ~Textures(){if(hdr)e.destroy(hdr);if(ridge)e.destroy(ridge);}
    Textures(const Textures&)=delete;Textures& operator=(const Textures&)=delete;
    void init(const waterengine::runner::PlateRelight& a){
        if(hdr||ridge)throw std::runtime_error("unsafe duplicate sky initialization");
        hdr=load(a.hdr,m::Encoding::equirect_rgba16f);
        ridge=load(a.lut,m::Encoding::mountain_rgba8_lut);
    }
    Texture* sky()const noexcept{return hdr;}
    Texture* mountain()const noexcept{return ridge;}
private:
    Engine& e;Texture *hdr{},*ridge{};
    Texture* load(const std::filesystem::path& f,m::Encoding code) {
        using namespace std;
        using T=filament::Texture;
        const auto x=m::texture(code);
        std::ifstream in(f,std::ios::binary|std::ios::ate);
        const auto bytes=in.tellg();
        if(!in||bytes<0)throw runtime_error("cannot read plate HDR or mountain lookup");
        array<uint8_t,m::header_size> head{};
        in.seekg(0);
        if(!in.read(reinterpret_cast<char*>(head.data()),std::streamsize(head.size()))||
           !m::header(head,code,uint64_t(bytes)))throw runtime_error("bad WESKY26 header or invalid expected texture size");
        const auto n=size_t(x.w)*x.h*x.stride;
        auto pixels=make_unique<uint8_t[]>(n);
        if(!in.read(reinterpret_cast<char*>(pixels.get()),streamsize(n))||
           in.peek()!=std::char_traits<char>::eof())throw runtime_error("partial WESKY26 image");
        const auto radiance=code==m::Encoding::equirect_rgba16f;
        if(radiance&&!m::radiance_values(std::span(pixels.get(),n)))throw runtime_error("WESKY26 HDR contains nonfinite or out-of-range values");
        auto* p=T::Builder().width(x.w).height(x.h).levels(1)
          .format(radiance?T::InternalFormat::RGBA16F:T::InternalFormat::RGBA8).build(e);
        if(!p)throw runtime_error("plate relight texture allocation failed");
        p->setImage(e,0,T::PixelBufferDescriptor(pixels.release(),n,T::Format::RGBA,
            radiance?T::Type::HALF:T::Type::UBYTE,[](void* p,size_t,void*){delete[] static_cast<uint8_t*>(p);}));
        return p;
    }
};
inline TextureSampler equirect(){
    TextureSampler s{TextureSampler::MinFilter::LINEAR,TextureSampler::MagFilter::LINEAR,TextureSampler::WrapMode::CLAMP_TO_EDGE};
    s.setWrapModeS(TextureSampler::WrapMode::REPEAT);
    return s;
}
struct Look {
    Texture *sky{},*ridge{};
    float4 sun{0,1,0,1};
    float4 optic{.72f,.15f,0,1}; // ambient, haze, yaw, sky energy
    float4 horizon{.5f,.5f,.5f,.7f};
    float4 shade{1.f,1.f,1.f,0};
    float3 basis_r{1,0,0},basis_u{0,1,0},basis_b{0,0,1};
    float reflection=.9f,horizon_shift=0.f;
};
inline Look sample(const Textures& textures,const waterengine::runner::PlateRelight& doc,uint32_t tick){
    const auto k=m::at(doc.keys,doc.duration,tick,doc.loop);
    if(!k)throw std::runtime_error("unseekable plate sky");
    const auto v=[](m::s::Vec b){return float3{float(b.x),float(b.y),float(b.z)};};
    Look a;
    a.sky=textures.sky();a.ridge=textures.mountain();
    a.sun={v(k->sun),float(k->energy)};
    a.optic={float(k->ambient),float(k->haze),float(doc.yaw_trim_degrees*m::s::rad),doc.sky_percent*.01f};
    a.horizon={v(k->horizon),doc.mountain_percent*.01f};
    a.shade={v(k->ground),float(k->star_weight)};
    a.reflection=doc.reflection_percent*.01f;
    a.horizon_shift=doc.horizon_milliradians*.001f;
    return a;
}
inline void bind(MaterialInstance& i,const Look& s) {
    i.setParameter("relightSky",s.sky,equirect());i.setParameter("relightRidge",s.ridge,equirect());
    i.setParameter("relightSun",s.sun);i.setParameter("relightOptic",s.optic);
    i.setParameter("relightHorizon",s.horizon);i.setParameter("relightShade",s.shade);
    i.setParameter("relightRight",s.basis_r);i.setParameter("relightUp",s.basis_u);i.setParameter("relightBack",s.basis_b);
    i.setParameter("relightReflection",s.reflection);
    i.setParameter("relightHorizonShift",s.horizon_shift);
}
} // namespace desktop::plate_sky_render
