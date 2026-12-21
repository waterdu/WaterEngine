#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace waterengine::runner::atmosphere {

// Pure 60 Hz presentation. Real time, Lua, the GPU, and asset objects are
// deliberately absent; playback and random-access export sample identically.
using LinearRgb=std::array<float,3>;
struct Frame {
    float sun_yaw_degrees=0.f,sun_elevation_degrees=30.f;
    float cct_kelvin=6500.f,key_percent=100.f,ambient_percent=100.f;
    LinearRgb zenith{},horizon{},nadir{},cloud{},fog{};
    float fog_density_per_m=.03f,exposure_ev=0.f;
    float lamps_percent=100.f,stars_percent=0.f,cloud_cover_percent=0.f;
    float rain_percent=0.f,wet_percent=0.f;
    bool operator==(const Frame&) const=default;
};
struct Key { uint32_t tick{}; Frame frame{}; };
struct State {
    Frame frame{};uint32_t tick{};
    std::size_t segment{};
    bool operator==(const State&)const=default;
};
inline float shortest_yaw(float a,float b,float t) {
    const float difference=std::remainder(b-a,360.f);
    return std::remainder(a+difference*t,360.f);
}
inline LinearRgb mix(LinearRgb a,const LinearRgb& b,float t) {
    for(unsigned i=0;i<3;++i)a[i]=std::lerp(a[i],b[i],t);
    return a;
}
inline Frame mix(const Frame& a,const Frame& b,float t) {
    Frame v;
    v.sun_yaw_degrees=shortest_yaw(a.sun_yaw_degrees,b.sun_yaw_degrees,t);
    v.sun_elevation_degrees=std::lerp(a.sun_elevation_degrees,b.sun_elevation_degrees,t);
    v.cct_kelvin=std::lerp(a.cct_kelvin,b.cct_kelvin,t);
    v.key_percent=std::lerp(a.key_percent,b.key_percent,t);
    v.ambient_percent=std::lerp(a.ambient_percent,b.ambient_percent,t);
    v.zenith=mix(a.zenith,b.zenith,t);v.horizon=mix(a.horizon,b.horizon,t);
    v.nadir=mix(a.nadir,b.nadir,t);v.cloud=mix(a.cloud,b.cloud,t);v.fog=mix(a.fog,b.fog,t);
    v.fog_density_per_m=std::lerp(a.fog_density_per_m,b.fog_density_per_m,t);
    v.exposure_ev=std::lerp(a.exposure_ev,b.exposure_ev,t);
    v.lamps_percent=std::lerp(a.lamps_percent,b.lamps_percent,t);
    v.stars_percent=std::lerp(a.stars_percent,b.stars_percent,t);
    v.cloud_cover_percent=std::lerp(a.cloud_cover_percent,b.cloud_cover_percent,t);
    v.rain_percent=std::lerp(a.rain_percent,b.rain_percent,t);
    v.wet_percent=std::lerp(a.wet_percent,b.wet_percent,t);
    return v;
}
inline State sample(std::span<const Key> keys,uint64_t tick,uint32_t duration,bool loop) {
    State ret;
    ret.tick=uint32_t(loop&&duration ? tick%duration : std::min(uint64_t(duration),tick));
    if(keys.empty())return ret;
    if(ret.tick<=keys.front().tick){ret.frame=keys.front().frame;return ret;}
    if(ret.tick>=keys.back().tick){ret.frame=keys.back().frame;ret.segment=keys.size()-1;return ret;}
    const auto it=std::upper_bound(keys.begin(),keys.end(),ret.tick,
        [](uint32_t t,const Key& k){return t<k.tick;});
    ret.segment=std::size_t(it-keys.begin()-1);
    const auto& a=keys[ret.segment];const auto& b=*it;
    const float t=float(ret.tick-a.tick)/float(b.tick-a.tick);
    ret.frame=mix(a.frame,b.frame,t*t*(3.f-2.f*t));
    return ret;
}
inline float unit_hash(uint32_t n) {
    n^=n>>16;n*=0x7feb352du;n^=n>>15;n*=0x846ca68bu;n^=n>>16;
    return float(n>>8)*(1.f/16777216.f);
}
struct Drop {
    float x{},y{},z{},age{};
    bool operator==(const Drop&)const=default;
};
inline Drop raindrop(uint32_t id,uint64_t tick,float center_x,float center_z,float radius,float floor,float height) {
    const uint32_t period=16u+(id%13u);
    const uint64_t timeline=tick+uint64_t(id)*11u;
    const float time=float(timeline%period)/period;
    const uint32_t seq=uint32_t(timeline/period)*0x9e3779b9u+id*4099u;
    return {center_x+(unit_hash(seq)-.5f)*2.f*radius+.7f*time,
        floor+height*(1.f-time),center_z+(unit_hash(seq+0x722fbf6du)-.5f)*2.f*radius,time};
}
} // namespace waterengine::runner::atmosphere
