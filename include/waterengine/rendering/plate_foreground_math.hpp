#pragma once
#include "waterengine/rendering/plate_projection.hpp"
#include "waterengine/vfx/ambient_petals.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <optional>

namespace waterengine::rendering::plate_foreground {
namespace p=waterengine::rendering::plate;
constexpr unsigned max_root_points=768,max_particles=waterengine::vfx::ambient_max_samples;
enum class Tier : uint8_t { low, balanced, high };
enum class Weather : uint8_t { snow, petals, leaves, dust };
struct Patch {
    uint16_t min_x{},min_y{},max_x{},max_y{};
    double near_z{},far_z{},depth_guard{};
    uint32_t seed{};
    uint16_t limit{};
};
struct Root {p::Point3 source;uint16_t pixel_x{},pixel_y{};float scale{},yaw{};};
struct Particle {p::Point3 source;float spin{},size{},opacity{};bool on_ground{},in_water{};};
inline bool valid(p::Shot lens,Patch c)noexcept{
    return p::valid(lens)&&c.min_x>=1&&c.min_y>=1&&c.max_x+1u<lens.width&&c.max_y+1u<lens.height&&
      c.max_x>c.min_x+2&&c.max_y>c.min_y+2&&c.near_z>=.10&&c.far_z<=90.&&c.far_z>c.near_z
      &&c.depth_guard>=.02&&c.depth_guard<=1.2&&c.seed<=65535&&c.limit>0&&c.limit<=max_root_points;
}
// No jitter into a void or a discontinuity. The accepted root remains fixed when the live camera moves.
inline size_t plant_roots(p::Shot lens,Patch box,std::span<const uint8_t> mask,std::span<const uint16_t> z,
                         std::span<Root> out)noexcept{
    if(!valid(lens,box)||!p::extent_matches(lens,lens.width,lens.height,mask.size())||mask.size()!=z.size()) return 0;
    const auto at=[&](unsigned x,unsigned y){return size_t(y)*lens.width+x;};
    unsigned lx=box.max_x,ly=box.max_y,hx0=box.min_x,hy0=box.min_y;
    for(unsigned y=box.min_y;y<box.max_y;++y)for(unsigned x=box.min_x;x<box.max_x;++x){
        const auto i=at(x,y);if(mask[i]<24||!z[i])continue;
        const auto depth=p::decode_z_m(z[i],lens);
        if(depth<box.near_z||depth>box.far_z)continue;
        lx=std::min(lx,x);ly=std::min(ly,y);hx0=std::max(hx0,x+1);hy0=std::max(hy0,y+1);
    }
    if(hx0<=lx||hy0<=ly)return 0;
    const unsigned dx=hx0-lx,dy=hy0-ly;
    const auto cap=std::min(out.size(),size_t(box.limit));
    const unsigned across=std::max(2u,static_cast<unsigned>(std::ceil(std::sqrt(cap*double(dx)/dy)*2.76)));
    const unsigned down=std::max(2u,static_cast<unsigned>(std::ceil(cap*6./across)));
    const auto hx=double(dx)/across,hy=double(dy)/down;
    size_t count=0;
    for(unsigned yi=0;yi<down&&count<cap;++yi)for(unsigned xi=0;xi<across&&count<cap;++xi){
        const auto key=waterengine::vfx::petal_hash(box.seed^(0x9e3779b9u*(yi*across+xi+1)));
        const unsigned x=std::min<unsigned>(hx0-1,lx+unsigned(hx*(xi+.15+.70*waterengine::vfx::petal_unit(key+2))));
        const unsigned y=std::min<unsigned>(hy0-1,ly+unsigned(hy*(yi+.15+.70*waterengine::vfx::petal_unit(key+3))));
        const auto i=at(x,y);if(mask[i]<24||!z[i]||key%255u>=mask[i])continue;
        const auto v=p::decode_z_m(z[i],lens);
        if(v<box.near_z||v>box.far_z)continue;
        bool continuous=true;
        for(auto n:std::array<size_t,4>{at(x-1,y),at(x+1,y),at(x,y-1),at(x,y+1)})
            if(!z[n]||std::abs(p::decode_z_m(z[n],lens)-v)>box.depth_guard)continuous=false;
        if(!continuous)continue;
        bool repeated=false;
        for(size_t k=0;k<count;++k)if(out[k].pixel_x==x&&out[k].pixel_y==y){repeated=true;break;}
        if(repeated)continue;
        const auto pos=p::back_project({x+.5,y+.5},z[i],lens);if(!pos)continue;
        out[count++]={*pos,uint16_t(x),uint16_t(y),.63f+.64f*waterengine::vfx::petal_unit(key+1),
                    6.283185307f*waterengine::vfx::petal_unit(key+6)};
    }
    return count;
}
constexpr unsigned sprites_per_tier(Tier t)noexcept{
    return t==Tier::low?32:(t==Tier::balanced?64:max_particles);
}
inline double focus_blur(double depth,double focused,double radius_px)noexcept{
    if(!std::isfinite(depth)||!std::isfinite(focused)||!std::isfinite(radius_px)||depth<=.08||focused<=.08)return 0.;
    return std::clamp(std::abs(1./depth-1./focused)*std::clamp(focused*1.25,.8,12.),0.,1.)*std::clamp(radius_px,0.,14.);
}
// y grows down in original optical camera coordinates; bodies use mild bounded depth drift.
inline std::optional<Particle> particle(Weather w,Tier tier,unsigned slot,uint32_t seed,uint32_t tick,
            double half_w,double half_h,double near_z,double far_z,double ground_y,double wet_start_x)noexcept{
    if(slot>=sprites_per_tier(tier)||seed>65535||tick>216000||int(w)<0||int(w)>3||
       !(half_w>.12&&half_w<=12&&half_h>.12&&half_h<=8&&near_z>=.18&&far_z>near_z&&far_z<=40)
       ||!std::isfinite(ground_y)||!std::isfinite(wet_start_x))return {};
    const auto h=waterengine::vfx::petal_hash(seed^((slot+3)*0x9e3779b9u));
    const unsigned period=104u+h%215u;
    const uint32_t origin=h%period;
    if(tick<origin)return {};
    const auto t=tick-origin;
    const auto life=t%period;
    const auto cycle=t/period;
    const auto key=waterengine::vfx::petal_hash(h+cycle*171u);
    const auto rand=[&](unsigned k){return double(waterengine::vfx::petal_unit(key+k*133u));};
    const double u=life/double(period);
    const double start_x=(rand(1)*2.-1.)*half_w*.83;
    const double swirl=.18*std::sin(u*8.+rand(4)*6.2831853);
    const double weight=(w==Weather::leaves?.98:w==Weather::petals?.77:w==Weather::snow?.45:.24);
    const double x=std::clamp(start_x+(u-.5)*weight*.71+swirl,-half_w,half_w);
    const auto falling_y=-half_h+2.*half_h*u;
    const bool landed=w!=Weather::dust&&falling_y>=ground_y;
    const bool wet=landed&&x>wet_start_x;
    const double y=w==Weather::dust?(rand(6)-.5)*half_h*1.6-.19*u:
                    std::min(ground_y,falling_y);
    const double z=std::clamp(near_z+(far_z-near_z)*rand(5)+.09*std::sin(u*11.),near_z,far_z);
    const auto surface_fade=wet?std::max(.0,.53-(falling_y-ground_y)*.9):1.;
    const double visible=std::clamp(std::min(u*17.,(1.-u)*6.),0.,1.)*surface_fade;
    const double spin=(rand(2)+u*(w==Weather::leaves?1.5:.58))*6.2831853;
    const double size=(w==Weather::leaves?.057:w==Weather::petals?.036:w==Weather::snow?.024:.013)*(.75+.65*rand(3));
    return Particle{{x,y,z},float(spin),float(size),float(visible),landed,wet};
}
} // namespace waterengine::rendering::plate_foreground
