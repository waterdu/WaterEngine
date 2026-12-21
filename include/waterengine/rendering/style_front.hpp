#pragma once
#include "waterengine/rendering/card_world.hpp"
#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace waterengine::rendering::style_front {
using card_world::Vec3;
constexpr unsigned max_fronts=3,max_keys=12,style_count=4,texture_width=16;
struct FrontKey{
    uint32_t tick{};
    Vec3 origin{};
    double radius{},soft_edge=370,noise=115;
};
enum class Curve : uint8_t { custom_keys,linear,burst };
struct Front {
    uint8_t source{},destination=1;
    std::array<FrontKey,max_keys> key;
    uint8_t count{};
    double edge_glow=.16;
    Curve curve=Curve::custom_keys;
};
struct Palette{uint32_t sky_rgb{},haze_rgb{},water_rgb{};};
struct Scene{
    bool enabled=true;
    int sky_reach_m=2800;
    uint8_t base_style=0,fronts{};
    std::array<Palette,style_count> colors;
    std::array<Front,max_fronts> f;
};
struct Sample{
    Vec3 origin{};
    float r{},edge{},noise{},glow{};
    uint8_t before{},after{};
};
struct Frame {
    std::array<Sample,max_fronts> fronts;
    uint8_t count{},base{};
    std::array<Palette,style_count> colors;
};
inline bool valid(const FrontKey& k)noexcept{
    return k.tick<=card_world::max_tick&&card_world::world_position(k.origin)&&k.radius>=0.0&&k.radius<=22000&&
        k.soft_edge>=24&&k.soft_edge<=4300&&k.noise>=0&&k.noise<=2100;
}
inline bool valid(const Front& f)noexcept{
    if(f.count<1||f.count>max_keys||f.source>=style_count||f.destination>=style_count||
       f.source==f.destination||!(f.edge_glow>=0.&&f.edge_glow<=.85))return false;
    for(unsigned i=0;i<f.count;++i)
        if(!valid(f.key[i])||(i&&f.key[i].tick<=f.key[i-1].tick))return false;
    return true;
}
inline std::optional<Sample> sample(const Front& f,uint32_t tick)noexcept{
    if(!valid(f)||tick>card_world::max_tick||tick<f.key[0].tick)return {};
    unsigned upper=1;
    while(upper<f.count&&tick>f.key[upper].tick)++upper;
    const auto a=f.key[upper-1],b=upper<f.count?f.key[upper]:a;
    const auto u=upper<f.count?(double(tick)-a.tick)/(b.tick-a.tick):0.0;
    const auto q=f.curve==Curve::linear?u:(f.curve==Curve::burst?1.-(1.-u)*(1.-u)*(1.-u):card_world::smooth(u));
    return Sample{
        a.origin+(b.origin-a.origin)*q,float(std::lerp(a.radius,b.radius,q)),float(std::lerp(a.soft_edge,b.soft_edge,q)),
        float(std::lerp(a.noise,b.noise,q)),float(f.edge_glow),f.source,f.destination};
}
inline std::optional<Frame> frame(const Scene& s,uint32_t tick)noexcept{
    if(!s.enabled||s.fronts>max_fronts||s.base_style>=style_count||tick>card_world::max_tick)return {};
    Frame out{};out.base=s.base_style;out.colors=s.colors;
    for(unsigned i=0;i<s.fronts;++i)
        if(const auto a=sample(s.f[i],tick))out.fronts[out.count++]=*a;
    return out;
}
struct StyleWeights{std::array<double,style_count> w{};double edge{};};
inline StyleWeights at(const Frame& f,Vec3 point,double noise_unit)noexcept{
    StyleWeights r{};r.w[f.base]=1.0;
    for(unsigned i=0;i<f.count;++i){
        const auto& z=f.fronts[i];const auto d=point-z.origin;
        const auto jitter=(noise_unit-.5)*z.noise;
        const auto x=std::sqrt(card_world::dot(d,d))+jitter;
        // Zero radius does not pre-tint a whole soft-edge neighborhood.
        const auto born=card_world::smooth(double(z.r)/std::max(1.,.65*double(z.edge)));
        const auto spread=born*card_world::smooth((z.r+z.edge-x)/(2.*z.edge));
        const auto energy=r.w[z.before]*spread;
        r.edge=std::max(r.edge,4.*spread*(1.-spread)*r.w[z.before]*z.glow);
        r.w[z.before]-=energy;
        r.w[z.after]+=energy;
    }
    return r;
}
inline std::array<float,4> encode_color(uint32_t rgb)noexcept{
    const auto one=[](uint32_t v){
        const auto q=float(v&255)*.003921568627f;
        return q<=.04045f?q*.07739938f:std::pow((q+.055f)*.947867298f,2.4f);
    };
    return {one(rgb>>16),one(rgb>>8),one(rgb),1.f};
}
using Texels=std::array<std::array<float,4>,texture_width>;
inline Texels texels(const std::optional<Frame>& f)noexcept{
    Texels out{};
    if(!f)return out;
    out[0]={float(f->count),float(f->base),1.f,0.f};
    for(unsigned i=0;i<f->count;++i){
        const auto& x=f->fronts[i];
        out[i*2+1]={float(x.origin.x),float(x.origin.y),float(x.origin.z),x.r};
        out[i*2+2]={x.edge,x.noise,x.glow,float(x.before*4+x.after)};
    }
    // Palette RGB triples are packed into float-exact 24-bit sRGB.
    for(unsigned i=0;i<style_count;++i)
        out[7+i]={float(f->colors[i].sky_rgb),float(f->colors[i].haze_rgb),float(f->colors[i].water_rgb),0.};
    return out;
}
} // namespace waterengine::rendering::style_front
