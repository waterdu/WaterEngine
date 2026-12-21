#pragma once
#include "waterengine/rendering/authored_sky.hpp"
#include <cstddef>
#include <span>

namespace waterengine::rendering::plate_sky {
namespace s=waterengine::rendering::authored_sky;
constexpr uint32_t sky_width=4096,sky_height=1024,hills_width=8192,hills_height=1024;
constexpr uint32_t max_tick=216000;
constexpr size_t max_keys=8,magic_size=8,header_size=24;
enum class Encoding : uint8_t {equirect_rgba16f=1,mountain_rgba8_lut=2};
struct Extent {uint32_t w{},h{},stride{};Encoding encoding{};};
constexpr Extent texture(Encoding code)noexcept{
    return code==Encoding::equirect_rgba16f?Extent{sky_width,sky_height,8,code}:
      code==Encoding::mountain_rgba8_lut?Extent{hills_width,hills_height,4,code}:Extent{};
}
inline constexpr std::array<uint8_t,8> tag{'W','E','S','K','Y','2','6',0};
constexpr uint32_t le(std::span<const uint8_t> b,size_t at)noexcept {
    return uint32_t(b[at])|(uint32_t(b[at+1])<<8)|(uint32_t(b[at+2])<<16)|(uint32_t(b[at+3])<<24);
}
inline bool header(std::span<const uint8_t> bytes,Encoding want,uint64_t total)noexcept{
    if(bytes.size()!=header_size||!std::equal(tag.begin(),tag.end(),bytes.begin()))return false;
    const auto a=texture(want);
    return a.stride&&le(bytes,8)==uint32_t(want)&&le(bytes,12)==a.w&&le(bytes,16)==a.h&&le(bytes,20)==0
      &&total==uint64_t(header_size)+uint64_t(a.w)*a.h*a.stride;
}
constexpr bool half_linear_bounded(uint16_t bits,bool alpha)noexcept{
    // Linear unsigned radiance locked to a maximum of 32 for exposure safety.
    return alpha?bits==0x3c00u:bits<=0x5000u;
}
inline bool radiance_values(std::span<const uint8_t> body)noexcept{
    if(body.size()%8)return false;
    for(size_t i=0;i<body.size();i+=2){
        const auto word=uint16_t(uint16_t(body[i])|(uint16_t(body[i+1])<<8u));
        if(!half_linear_bounded(word,i%8==6))return false;
    }
    return true;
}
struct Key {
    uint32_t tick{};
    int16_t yaw_deg{},elevation_tenths{};
    uint16_t key_percent{},ambient_percent{},haze_per_mille{};
    uint32_t horizon_rgb{},ground_rgb{};
};
struct Look {
    s::Vec sun{},horizon{},ground{};
    double energy{},ambient{},haze{},azimuth{},star_weight{};
    bool operator==(const Look&)const=default;
};
constexpr bool valid(std::span<const Key> keys,uint32_t length)noexcept{
    if(length<12||length>max_tick||keys.size()<2||keys.size()>max_keys||
       keys.front().tick!=0||keys.back().tick!=length)return false;
    uint32_t last=0;
    for(const auto& k:keys){
        if(k.tick>length||(k.tick!=0&&k.tick<=last)||k.yaw_deg<-180||k.yaw_deg>180||k.elevation_tenths<-450||
           k.elevation_tenths>850||k.key_percent>250||k.ambient_percent>180||k.haze_per_mille>180||
           k.horizon_rgb>0xffffffu||k.ground_rgb>0xffffffu)return false;
        if(&k!=&keys.front()&&k.tick==0)return false;
        last=k.tick;
    }
    return true;
}
inline double linear(unsigned x)noexcept {
    const auto s=x/255.;
    return s<.04045?s/12.92:std::pow((s+.055)/1.055,2.4);
}
inline s::Vec rgb(uint32_t a)noexcept{
    return {linear((a>>16)&255),linear((a>>8)&255),linear(a&255)};
}
inline s::Vec mix(s::Vec a,s::Vec b,double t)noexcept{
    return {std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t),std::lerp(a.z,b.z,t)};
}
inline double yaw_mix(double a,double b,double t)noexcept{
    return a+std::remainder(b-a,360.)*t;
}
inline std::optional<Look> at(std::span<const Key> keys,uint32_t length,uint32_t tick,bool loop)noexcept {
    if(!valid(keys,length)||tick>max_tick)return {};
    if(loop)tick%=length;else tick=std::min(tick,length);
    for(size_t i=1;i<keys.size();++i){
        const auto a=keys[i-1],b=keys[i];
        if(tick>b.tick)continue;
        const auto t=s::smooth(0.,1.,double(tick-a.tick)/(b.tick-a.tick));
        const auto yaw=yaw_mix(a.yaw_deg,b.yaw_deg,t);
        const auto el=std::lerp(a.elevation_tenths*.1,b.elevation_tenths*.1,t);
        return Look{s::direction(yaw,el),mix(rgb(a.horizon_rgb),rgb(b.horizon_rgb),t),
            mix(rgb(a.ground_rgb),rgb(b.ground_rgb),t),std::lerp(a.key_percent*.01,b.key_percent*.01,t),
            std::lerp(a.ambient_percent*.01,b.ambient_percent*.01,t),
            std::lerp(a.haze_per_mille*.001,b.haze_per_mille*.001,t),yaw,1.-s::smooth(-8.,4.,el)};
    }
    return {};
}
inline std::optional<s::Vec> reflected(s::Vec view,s::Vec surface)noexcept{
    const auto v=s::unit(view),n=s::unit(surface);
    if(!v||!n)return {};
    const auto q=2.*s::dot(*v,*n);
    return s::Vec{q*n->x-v->x,q*n->y-v->y,q*n->z-v->z};
}
} // namespace waterengine::rendering::plate_sky
