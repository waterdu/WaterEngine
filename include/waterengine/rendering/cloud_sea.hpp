#pragma once
#include "waterengine/rendering/card_world.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace waterengine::rendering::cloud_sea {
using card_world::Vec3;
struct Layer{
    double base_m=105,near_radius_m=1150,outer_radius_m=11600,noise_m=540,
           sharpness=.48,coverage=.62,opacity=.85,speed_mps=12.;
    uint16_t near_grid=72,far_grid=42;
};
struct Bump {
    Vec3 center;
    double radius=570,amplitude=57,band_ratio=.64;
    uint32_t peak_tick=1027,width_ticks=92;
};
struct Bank{double radius_m=900,height_m=85,opacity=.22,forward_m=720;};
struct Phase {double x{},z{},time{},bump_weight{},day_to_night{};};
inline bool valid(const Layer& a) noexcept{
    return a.base_m>=-450&&a.base_m<=5500 && a.near_radius_m>=210&&a.near_radius_m<=5200&&
       a.outer_radius_m>=a.near_radius_m*1.9&&a.outer_radius_m<=18000&&
       a.noise_m>=40&&a.noise_m<=2200&&a.sharpness>=.1&&a.sharpness<=.8&&a.coverage>=.05&&a.coverage<=.97&&
       a.opacity>=0&&a.opacity<=1&&a.speed_mps>=0&&a.speed_mps<=100&& a.near_grid>=12&&a.near_grid<=128&&
       a.far_grid>=12&&a.far_grid<=80;
}
inline bool valid(const Bump& b) noexcept{
    return card_world::world_position(b.center)&&b.radius>=140&&b.radius<=3000&&
       std::abs(b.amplitude)<=320&&b.band_ratio>=.2&&b.band_ratio<=.9&&
       b.peak_tick<=card_world::max_tick&&b.width_ticks>=8&&b.width_ticks<=1200;
}
inline bool valid(const Bank& b) noexcept{
    return b.radius_m>=240&&b.radius_m<=6000&&b.height_m>=30&&b.height_m<=450&&b.opacity>=0&&
           b.opacity<=.8&&b.forward_m>=140&&b.forward_m<=7000;
}
inline double envelope(const Bump& b,uint32_t tick) noexcept{
    if(!valid(b)||tick>card_world::max_tick)return 0;
    const auto u=std::abs(double(tick)-double(b.peak_tick))/b.width_ticks;
    return 1.0-card_world::smooth(u);
}
inline std::optional<Phase> sample(const Layer& l,Vec3 eye,uint32_t tick,const std::optional<Bump>& b,
                    uint32_t night_begin=0,uint32_t night_end=0) noexcept{
    if(!valid(l)||!card_world::world_position(eye)||tick>card_world::max_tick||
       ((night_begin||night_end)&&(night_begin>=night_end||night_end>card_world::max_tick)))return{};
    // Camera-relative coverage, not camera-relative noise: no snapped seam pulses.
    const double time=double(tick)/60.0;
    return Phase{eye.x,eye.z,time,b?envelope(*b,tick):0.0,
                 night_end?card_world::smooth((double(tick)-night_begin)/(night_end-night_begin)):0.0};
}
inline double displacement(const Bump& b,Vec3 p,double strength) noexcept{
    if(!valid(b)||!std::isfinite(strength)||strength<=0||!card_world::world_position(p))return 0;
    const auto r=std::hypot(p.x-b.center.x,p.z-b.center.z)/b.radius;
    if(r>1.)return 0.;
    const auto crest=1.-card_world::smooth(std::abs(r-b.band_ratio)/.20);
    const auto depression=1.-card_world::smooth(r/std::max(.23,b.band_ratio*.74));
    return b.amplitude*std::clamp(strength,0.,1.)*(crest-.52*depression);
}
struct GeometryBudget { unsigned near_vertices{},far_vertices{},near_triangles{},far_triangles{},fog_triangles{}; };
struct Point { float x{},z{}; bool operator==(const Point&) const = default; };
struct Grid { std::vector<Point> vertices; std::vector<uint32_t> indices; };
inline GeometryBudget budget(const Layer& l,unsigned banks) noexcept {
    if(!valid(l)||banks>3)return {};
    const unsigned n=l.near_grid, depth=l.far_grid/3u, sides=4u*n;
    return {(n+1u)*(n+1u),(depth+1u)*sides,n*n*2u,depth*sides*2u,banks*2u};
}
inline float axis(double r,unsigned q,unsigned n) noexcept {
    return float(r*(2.0*double(q)/double(n)-1.0));
}
inline Point square_edge(double r,unsigned segment,unsigned n) noexcept {
    const auto s=segment/n, k=segment%n;
    const auto b=float(r);
    switch(s){
        case 0:return {axis(r,k,n),-b};
        case 1:return {b,axis(r,k,n)};
        case 2:return {axis(r,n-k,n),b};
        default:return {-b,axis(r,n-k,n)};
    }
}
inline Grid grid(const Layer& l,bool is_far) {
    Grid g;
    if(!valid(l))return g;
    const unsigned n=l.near_grid, rings=l.far_grid/3u, sides=4u*n;
    const auto b=budget(l,0u);
    g.vertices.reserve(is_far?b.far_vertices:b.near_vertices);
    g.indices.reserve((is_far?b.far_triangles:b.near_triangles)*3u);
    auto quad=[&](uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
        g.indices.insert(g.indices.end(),{a,b,c,a,c,d});
    };
    if(!is_far){
        for(unsigned j=0;j<=n;++j)for(unsigned i=0;i<=n;++i)
            g.vertices.push_back({axis(l.near_radius_m,i,n),axis(l.near_radius_m,j,n)});
        for(unsigned j=0;j<n;++j)for(unsigned i=0;i<n;++i){
            const auto at=j*(n+1)+i;
            quad(at,at+n+1,at+n+2,at+1);
        }
    }else{
        // The inner perimeter uses the same positions and density as the near grid.
        // Sparse radial rings keep the draw bounded; there are no overlap/T-junctions.
        for(unsigned j=0;j<=rings;++j){
            const auto t=double(j)/rings;
            const auto r=std::lerp(l.near_radius_m,l.outer_radius_m,t*t);
            for(unsigned i=0;i<sides;++i)g.vertices.push_back(square_edge(r,i,n));
        }
        for(unsigned j=0;j<rings;++j)for(unsigned i=0;i<sides;++i){
            const auto k=(i+1u)%sides;
            quad(j*sides+i,j*sides+k,(j+1u)*sides+k,(j+1u)*sides+i);
        }
    }
    return g;
}
} // namespace waterengine::rendering::cloud_sea
