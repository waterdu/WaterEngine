#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>

namespace waterengine::vfx {

inline constexpr unsigned ambient_max_regions=4, ambient_max_samples=96;
enum class AmbientQuality { low, balanced, high };
enum class PetalStage { dormant, canopy, suspended, grounded, floating };

struct PetalRegion {
    uint32_t seed=1;
    float x{},z{},half_x=2.f,half_z=2.f,canopy_y=3.f,ground_y=0.f;
    unsigned density_percent=100, accumulation_ticks=480;
    bool operator==(const PetalRegion&)const=default;
};

struct PetalWind {
    float dx=0.70710678f,dz=0.70710678f,speed=.45f,gust=.2f,frequency=1.f;
};
struct PetalWater {
    float x{},z{},half_x=1.f,half_z=1.f,y{};
    bool operator==(const PetalWater&)const=default;
};
struct PetalSample {
    PetalStage stage=PetalStage::dormant;
    float x{},y{},z{},roll{},size=1.f,alpha{};
    bool operator==(const PetalSample&)const=default;
};

inline constexpr unsigned ambient_slots_per_region(AmbientQuality q) {
    switch (q) {
        case AmbientQuality::low:return 8;
        case AmbientQuality::high:return 24;
        default:return 16;
    }
}
inline constexpr uint32_t petal_hash(uint32_t x) {
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; return x^(x>>16);
}
inline constexpr float petal_unit(uint32_t v) {
    return float(petal_hash(v)&0x00ffffffu)/16777216.f;
}
inline constexpr bool petal_selected(uint32_t seed, unsigned slot,unsigned percent) {
    return petal_hash(seed^(slot*0x9e3779b9u))%100u<std::min(percent,100u);
}
inline float petal_gust_at(const PetalWind& wind,float x,float z,uint64_t tick) {
    const float t=float(tick%216000u)/60.f, directional=wind.dx*x+wind.dz*z;
    const float cycle=.64f*t*wind.frequency-.31f*directional;
    return wind.speed*(.8f+wind.gust*(.5f+.5f*std::sin(cycle)));
}

// Tick-to-state reconstruction, with no advancing state, renderer, clock or RNG.
// Near and middle flights originate at canopy points. Wind strength modulates
// detachment time, and the launch-time wind is evaluated at the world origin
// of this petal. Broad authored boxes are conservative region guards, not a
// collision or vegetation-mesh query.
inline PetalSample sample_canopy_petal(const PetalRegion& r,const PetalWind& wind,
        std::span<const PetalWater> waters,unsigned slot,uint64_t tick,
        float fall_percent,float camera_x,float camera_z) {
    if (slot>=24u || r.half_x<=0.f || r.half_z<=0.f || r.canopy_y<=r.ground_y) return {};
    const uint32_t key=petal_hash(r.seed^(slot*0x9e3779b9u));
    const float a=petal_unit(key+1),b=petal_unit(key+2),c=petal_unit(key+3);
    const auto clamp_x=[&](float x){return std::clamp(x,r.x-r.half_x*.98f,r.x+r.half_x*.98f);};
    const auto clamp_z=[&](float z){return std::clamp(z,r.z-r.half_z*.98f,r.z+r.half_z*.98f);};
    if (slot%4==2u) {
        const float t=float(tick%216000u)/60.f;
        // Fine distant coverage follows the camera only while within the
        // author-owned region; clamping cannot spread motes beyond it.
        const float x=clamp_x(std::lerp(r.x,camera_x,.24f)+(a-.5f)*r.half_x*1.6f+std::sin(t*.53f+b*6.f)*.43f);
        const float z=clamp_z(std::lerp(r.z,camera_z,.24f)+(b-.5f)*r.half_z*1.6f+std::cos(t*.63f+a*6.f)*.39f);
        const float v=std::fmod(t*.17f+c,1.f);
        return {PetalStage::suspended,x,std::lerp(r.canopy_y,r.ground_y+.23f,v),z,
                t*.47f+c*6.2831853f,.37f+.18f*a,.34f*std::min({1.f,v*8.f,(1.f-v)*8.f})};
    }
    const auto start0=uint64_t(petal_hash(key+4)%171u);
    if(tick<start0)return {};
    const float fall_scale=std::clamp(fall_percent,.25f,3.f);
    const auto period=uint64_t(1024u+r.accumulation_ticks);
    const auto cycle=(tick-start0)/period;
    // Changing seek order cannot change this clock or the initial canopy patch.
    const uint64_t start_base=start0+cycle*period;
    const uint32_t k=key+uint32_t(cycle)*8191u;
    const float ox=r.x+(petal_unit(k+5)-.5f)*r.half_x*1.58f;
    const float oz=r.z+(petal_unit(k+6)-.5f)*r.half_z*1.58f;
    const float h=std::max(.1f,(r.canopy_y-r.ground_y)*(.87f+.13f*petal_unit(k+7)));
    const float oy=r.ground_y+h;
    const auto wind_delay=uint64_t(std::clamp(28.f-25.f*petal_gust_at(wind,ox,oz,start_base),0.f,28.f));
    const auto start=start_base+wind_delay;
    if(tick<start)return {};
    const auto elapsed=tick-start;
    const float flight=std::clamp((1.34f+.6f*a)*std::sqrt(h)/fall_scale*60.f,25.f,910.f);
    const float carry=petal_gust_at(wind,ox,oz,start);
    const auto pos_x=[&](float f){return clamp_x(ox+wind.dx*carry*f/60.f+
                                       (std::sin(f*.047f+c*6.f)-std::sin(c*6.f))*.24f);};
    const auto pos_z=[&](float f){return clamp_z(oz+wind.dz*carry*f/60.f+
                                       (std::sin(f*.052f+b*6.f)-std::sin(b*6.f))*.19f);};
    const PetalWater* pool=nullptr;
    float collision=flight;
    for(const auto& w:waters){
        if(w.y<=r.ground_y || w.y>=oy)continue;
        const float at=flight*(oy-w.y)/h;
        if(at>=collision || std::abs(pos_x(at)-w.x)>w.half_x ||
                             std::abs(pos_z(at)-w.z)>w.half_z)continue;
        collision=at;pool=&w;
    }
    const float now=float(elapsed);
    const float size=.75f+.48f*b;
    if(now<collision){
        return {PetalStage::canopy,pos_x(now),oy-h*(now/flight),pos_z(now),
                c*6.2831853f+now*(.016f+.025f*a),size,
                std::clamp(now*.1f,0.f,1.f)*(.78f+.18f*b)};
    }
    const float age=now-collision;
    const float hold=(pool?std::max(75.f,float(r.accumulation_ticks)*.38f):float(r.accumulation_ticks));
    if(hold<=0.f||age>=hold)return {};
    const float alpha=.86f*std::clamp((hold-age)/std::min(36.f,hold*.3f),0.f,1.f);
    const float sx=pos_x(collision),sz=pos_z(collision);
    return pool?PetalSample{PetalStage::floating,clamp_x(std::clamp(sx+wind.dx*age*.0026f,pool->x-pool->half_x,pool->x+pool->half_x)),
                pool->y+.028f,clamp_z(std::clamp(sz+wind.dz*age*.0026f,pool->z-pool->half_z,pool->z+pool->half_z)),
                c*6.2831853f+age*.006f,size,alpha*.82f}
        :PetalSample{PetalStage::grounded,sx,r.ground_y+.018f,sz,c*6.2831853f,size,alpha};
}

} // namespace waterengine::vfx
