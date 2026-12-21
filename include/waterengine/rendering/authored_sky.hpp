#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace waterengine::rendering::authored_sky {
inline constexpr double pi=3.1415926535897932384626;
inline constexpr double rad=pi/180.0;
struct Vec { double x{},y{},z{}; bool operator==(const Vec&)const=default; };
struct UV { double u{},v{}; bool operator==(const UV&)const=default; };
inline std::optional<Vec> unit(Vec a){
    const double len=std::hypot(a.x,a.y,a.z);
    if(!std::isfinite(len)||len<1e-10)return {};
    return Vec{a.x/len,a.y/len,a.z/len};
}
inline double dot(Vec a,Vec b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline double fract(double a){return a-std::floor(a);}
inline Vec direction(double yaw_deg,double altitude_deg){
    const auto az=yaw_deg*rad,el=altitude_deg*rad,y=std::sin(el),horizontal=std::cos(el);
    return {std::sin(az)*horizontal,y,std::cos(az)*horizontal};
}
// Cubemap face order +X, -X, +Y, -Y, +Z, -Z; uv v descends from the top of the uploaded face.
inline std::optional<Vec> cube_ray(unsigned face,double u,double v) {
    if(!(u>=0&&u<=1&&v>=0&&v<=1)||face>5)return {};
    const double s=2*u-1, t=2*v-1;
    const std::array<Vec,6> rays{{{1,-t,-s},{-1,-t,s},{s,1,t},{s,-1,-t},{s,-t,1},{-s,-t,-1}}};
    return unit(rays[face]);
}
struct FaceUV { unsigned face{}; double u{},v{}; };
inline std::optional<FaceUV> cube_face_uv(Vec ray){
    const auto d=unit(ray);
    if(!d)return {};
    const auto x=std::abs(d->x),y=std::abs(d->y),z=std::abs(d->z);
    if(x>=y&&x>=z)return d->x>=0 ? FaceUV{0,.5-.5*d->z/x,.5-.5*d->y/x}
                                : FaceUV{1,.5+.5*d->z/x,.5-.5*d->y/x};
    if(y>=z)return d->y>=0 ? FaceUV{2,.5+.5*d->x/y,.5+.5*d->z/y}
                          : FaceUV{3,.5+.5*d->x/y,.5-.5*d->z/y};
    return d->z>=0 ? FaceUV{4,.5+.5*d->x/z,.5-.5*d->y/z}
                   : FaceUV{5,.5-.5*d->x/z,.5-.5*d->y/z};
}
// KTX radiance uses the existing linear, finite R11F_G11F_B10F format.
inline std::optional<Vec> unpack_radiance(uint32_t payload) {
    const auto channel=[](uint32_t bits,unsigned mantissa)->std::optional<double>{
        const unsigned exponent=bits>>mantissa;
        if(exponent==31)return {};
        const unsigned fraction=bits&((1u<<mantissa)-1);
        if(!exponent)return std::ldexp(double(fraction),-14-int(mantissa));
        return std::ldexp(1.0+std::ldexp(double(fraction),-int(mantissa)),int(exponent)-15);
    };
    const auto r=channel(payload&2047u,6);
    const auto g=channel((payload>>11)&2047u,6);
    const auto b=channel(payload>>22,5);
    if(!r||!g||!b)return {};
    return Vec{*r,*g,*b};
}
inline std::optional<UV> panorama(Vec ray,double yaw_deg) {
    const auto d=unit(ray);
    if(!d || !(yaw_deg>=-3600 && yaw_deg<=3600))return {};
    const double az=std::atan2(d->x,d->z)-yaw_deg*rad;
    return UV{fract(.5+az/(2.0*pi)),std::acos(std::clamp(d->y,-1.0,1.0))/pi};
}
inline double smooth(double a,double b,double x){
    const double t=std::clamp((x-a)/(b-a),0.0,1.0);
    return t*t*(3.0-2.0*t);
}
inline double disc(Vec ray,Vec center,double outer_deg,double width_deg){
    if(!(outer_deg>0&&outer_deg<=12&&width_deg>0&&width_deg<outer_deg))return 0;
    const auto d=unit(ray), c=unit(center);
    if(!d||!c)return 0;
    return smooth(std::cos(outer_deg*rad),std::cos((outer_deg-width_deg)*rad),dot(*d,*c));
}
struct Snapshot {
    uint32_t a{},b{},span{};
    double blend{};
    bool operator==(const Snapshot&)const=default;
};
// World lighting samples at explicit 60Hz tick cells. Closing cell may be
// shorter; for a loop interpolate into tick zero rather than retaining cache state.
inline std::optional<Snapshot> cache_window(uint32_t tick,uint32_t duration,uint32_t cadence,bool loop){
    if(!duration||duration>216000||!cadence||cadence>3600||tick>216000)return {};
    const uint32_t t=loop?tick%duration:std::min(tick,duration);
    const uint32_t lo=(t/cadence)*cadence;
    const uint32_t end=std::min(lo+cadence,duration);
    const uint32_t dt=end-lo;
    return Snapshot{lo,(loop&&end==duration)?0u:end,dt,dt?double(t-lo)/dt:0.0};
}
inline std::optional<Vec> texel_anchor(Vec p,Vec right,Vec up,Vec forward,double width,unsigned texels){
    const auto x=unit(right),y=unit(up),z=unit(forward);
    if(!x||!y||!z||std::abs(dot(*x,*y))>1e-5||std::abs(dot(*x,*z))>1e-5||
       std::abs(dot(*y,*z))>1e-5||!std::isfinite(width)||width<=0||width>4000||
       texels<32||texels>4096||(texels&(texels-1))||!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z))
       return {};
    const double step=width/double(texels);
    const double u=std::round(dot(p,*x)/step)*step,v=std::round(dot(p,*y)/step)*step,f=dot(p,*z);
    return Vec{u*x->x+v*y->x+f*z->x,u*x->y+v*y->y+f*z->y,u*x->z+v*y->z+f*z->z};
}
} // namespace waterengine::rendering::authored_sky

