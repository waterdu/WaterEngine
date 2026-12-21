
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>
namespace waterengine::rendering::plate_water {
constexpr uint32_t max_tick=216000, max_school=10, max_ripples=8;
inline constexpr double pi=3.14159265358979323846;
struct Planar {double x{}, y{};};
struct Color {double r{},g{},b{};};
struct Ripple {
    Planar center;
    uint32_t start{},life{};
    double speed{}, width{}, strength{};
};
struct ActiveRipple {
    Planar center;
    double radius{},width{},remaining{};
};
inline bool valid(const Ripple& r) noexcept{
    return std::isfinite(r.center.x)&&std::isfinite(r.center.y) &&
           r.start<=max_tick && r.life>=2 && r.life<=3600 && r.start+r.life<=max_tick &&
           r.speed>=.01&&r.speed<=40&&r.width>=.02&&r.width<=5&&r.strength>=0&&r.strength<=1;
}
// Identical authored 60 Hz convention to W3. History does not determine state.
inline std::optional<ActiveRipple> ripple_at(const Ripple& r,uint32_t tick) noexcept{
    if(!valid(r)||tick<r.start||tick>=r.start+r.life)return {};
    const auto age=tick-r.start;
    return ActiveRipple{r.center,r.speed*age/60.,r.width,r.strength*(1.-double(age)/r.life)};
}
inline double w3_ring(const ActiveRipple& s,Planar p)noexcept{
    const auto x=(std::hypot(p.x-s.center.x,p.y-s.center.y)-s.radius)/std::max(.02,s.width);
    return std::exp(-.9*x*x)*std::sin(x*3.15)*s.remaining*(.68+.32/(1.+s.radius));
}
inline double ring_field(Planar p,std::span<const Ripple> ripples,uint32_t tick) noexcept{
    if(ripples.size()>max_ripples)return 0;
    double out=0;
    for(const auto& r:ripples)if(auto wave=ripple_at(r,tick))out+=w3_ring(*wave,p);
    return std::clamp(out,-1.6,1.6);
}
// Seven spatial frequencies sampled from optical wave normals, not a noise image.
struct Wave {double x,y,w,time,phase;};
inline constexpr std::array<Wave,7> waves{{
 {.87,.49,.38,1.60,0.00},{-.43,.90,.19,-2.10,1.30},{.23,.97,.13,2.81,.70},
 {.98,-.20,.11,1.89,.94},{-.75,.66,.085,-2.73,1.64},{.54,.84,.065,3.03,.66},{-.57,-.82,.04,-1.62,2.17}
}};
inline double waves_at(Planar p,uint32_t tick,std::span<const Ripple> ripples) noexcept{
    if(tick>max_tick||!std::isfinite(p.x)||!std::isfinite(p.y))return 0;
    double sum=0,frequency=1.9;const double secs=tick/60.;
    for(const auto& wave:waves){
        sum+=wave.w*std::sin(frequency*(p.x*wave.x+p.y*wave.y)+wave.time*secs+wave.phase);
        frequency*=1.39;
    }
    return sum+ring_field(p,ripples,tick);
}
inline double fresnel_w3(double ndv)noexcept {
    return .035+.965*std::pow(1.-std::clamp(ndv,0.,1.),5.);
}
inline std::optional<double> span(double surface_z,double bottom_z,bool inside_stamp) noexcept{
    if(!inside_stamp||!std::isfinite(surface_z)||!std::isfinite(bottom_z)||surface_z<=0.0||bottom_z<=surface_z+.052)
        return {};
    return std::min(18.,bottom_z-surface_z);
}
inline Color w3_transmission(double thickness,double absorb)noexcept{
    if(!std::isfinite(thickness)||!std::isfinite(absorb))return {};
    const auto v=std::clamp(thickness,0.,18.)*std::max(absorb,.02);
    return {std::exp(-1.05*v),std::exp(-.54*v),std::exp(-.32*v)};
}
struct Pond {double min_x, max_x, min_y, max_y, surface_h, bottom_h;};
constexpr bool valid(Pond b)noexcept{
    return b.min_x>=-4000&&b.max_x<=4000&&b.min_y>=-4000&&b.max_y<=4000&&
           b.max_x-b.min_x>=.8&&b.max_x-b.min_x<=140&&b.max_y-b.min_y>=.8&&b.max_y-b.min_y<=140&&
           b.surface_h>=-1000&&b.surface_h<=1000&&b.bottom_h>=-1000&&
           b.surface_h-b.bottom_h>=.20&&b.surface_h-b.bottom_h<=50;
}
struct FishPose {
    double x{},y{},h{},yaw{},tail_angle{},length{};
};
// Fixed seed phasing with bounded ellipse lanes; emits no allocation and consumes no global RNG.
inline std::optional<FishPose> fish_pose(Pond b,unsigned index,unsigned count,uint32_t tick,uint32_t seed) noexcept{
    if(!valid(b)||!count||count>max_school||index>=count||tick>max_tick)return {};
    const double sec=tick/60.;
    const double phase=(index+.5)*2*pi/double(count)+(seed%719u)*.003103;
    const double heading=phase+.45*sec+.053*std::sin(sec*.63+phase*1.2);
    const double rx=(b.max_x-b.min_x)*(.26+.027*(index%4));
    const double ry=(b.max_y-b.min_y)*(.28+.023*(index%3));
    const double x=(b.min_x+b.max_x)*.5+rx*std::cos(heading);
    const double y=(b.min_y+b.max_y)*.5+ry*std::sin(heading);
    const double depth=(b.surface_h-b.bottom_h)*(.35+.06*(index%4)+.037*std::sin(sec*.82+phase));
    const double lh=std::min(b.max_x-b.min_x,b.max_y-b.min_y);
    const double size=std::clamp(lh*(.103+.009*(index%4)),.085,.38);
    return FishPose{x,y,b.surface_h-depth,std::atan2(ry*std::cos(heading),-rx*std::sin(heading)),
                    .39*std::sin(sec*(5.2+.16*(index%3))+phase*1.33),size};
}

inline std::array<ActiveRipple,4> fish_wakes(Pond p,unsigned count,uint32_t tick,uint32_t seed)noexcept{
    std::array<ActiveRipple,4> out{};
    for(unsigned i=0;i<out.size()&&i<count;++i){
        const auto a=fish_pose(p,i*count/unsigned(out.size()),count,tick>=5?tick-5:0,seed);
        if(!a)continue;
        const auto drift=(tick+i*7u)%23u;
        out[i]={{a->x,a->y},.032+.01*drift,.095,.115*(1.-double(drift)/23.)};
    }
    return out;
}
} // namespace waterengine::rendering::plate_water
