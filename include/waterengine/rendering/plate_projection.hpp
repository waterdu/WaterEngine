
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace waterengine::rendering::plate {

// Right/down/forward camera axis convention. Source coordinates are pixel CENTRES,
// with y increasing down, e.g. first pixel has (0.5,0.5). All depths are optical Z.
struct Point2 { double x{}, y{}; };
struct Point3 { double x{}, y{}, z{}; };
struct Shot {
    uint32_t width{}, height{};
    uint32_t near_mm{}, far_mm{}, fov_horizontal_mdeg{}, overscan_per_mille{};
};
constexpr uint32_t max_width=3840, max_height=2160;
constexpr uint64_t max_pixels=uint64_t(max_width)*max_height;
constexpr bool valid(Shot s) noexcept {
    return s.width>=16 && s.width<=max_width && s.height>=16 && s.height<=max_height &&
           uint64_t(s.width)*s.height<=max_pixels &&
           s.near_mm>=40 && s.near_mm<=4000 && s.far_mm>s.near_mm+500 && s.far_mm<=500'000 &&
           s.fov_horizontal_mdeg>=15'000 && s.fov_horizontal_mdeg<=105'000 && s.overscan_per_mille<=180;
}
constexpr double decode_z_m(uint16_t d, Shot s) noexcept {
    if (!d || !valid(s)) return 0.0;
    return (s.near_mm+(s.far_mm-s.near_mm)*(double(d-1u)/65534.0))*0.001;
}
constexpr std::optional<uint16_t> encode_optical_depth(double z_m, Shot s) noexcept {
    if (!valid(s) || !(z_m>=double(s.near_mm)*.001 && z_m<=double(s.far_mm)*.001)) return {};
    const double scaled=(z_m*1000.0-s.near_mm)*65534.0/(s.far_mm-s.near_mm);
    return uint16_t(1.0+std::min(65534.0,std::max(0.0,scaled+.5)));
}
constexpr double rad_per_mdeg=3.14159265358979323846/180000.;
inline double lens_px(Shot s) noexcept {
    return (s.width*.5)/std::tan(rad_per_mdeg*.5*s.fov_horizontal_mdeg);
}
inline std::optional<Point3> back_project(Point2 point,uint16_t depth,Shot shot) noexcept {
    if (!valid(shot) || !std::isfinite(point.x) || !std::isfinite(point.y) ||
        point.x<0 || point.x>shot.width || point.y<0 || point.y>shot.height) return {};
    const double z=decode_z_m(depth,shot);
    if (z==0.0) return {};
    const double a=z/lens_px(shot);
    return Point3{(point.x-shot.width*.5)*a,(point.y-shot.height*.5)*a,z};
}

struct Camera {
    Point3 translation_mm{};
    double yaw_mdeg{}, pitch_mdeg{}, roll_mdeg{};
    double zoom_per_mille=1000., offset_px_x{}, offset_px_y{};
};
inline bool bounded(const Camera& c) noexcept {
    const auto in=[](double x,double lo,double hi) {return x>=lo&&x<=hi;};
    return in(c.translation_mm.x,-75,75)&&in(c.translation_mm.y,-65,65)&&
           in(c.translation_mm.z,-200,200)&&in(c.yaw_mdeg,-7000,7000)&&
           in(c.pitch_mdeg,-6000,6000)&&in(c.roll_mdeg,-5500,5500)&&
           in(c.zoom_per_mille,900,1150)&&in(c.offset_px_x,-65,65)&&in(c.offset_px_y,-45,45);
}
inline Point3 inverse_camera(Point3 p,const Camera& c) noexcept {
    Point3 q{p.x-c.translation_mm.x*.001,p.y-c.translation_mm.y*.001,p.z-c.translation_mm.z*.001};
    const auto yaw=-c.yaw_mdeg*rad_per_mdeg, pitch=-c.pitch_mdeg*rad_per_mdeg, roll=-c.roll_mdeg*rad_per_mdeg;
    auto f=Point3{q.x*std::cos(yaw)+q.z*std::sin(yaw),q.y,
                    q.z*std::cos(yaw)-q.x*std::sin(yaw)};
    q={f.x,f.y*std::cos(pitch)-f.z*std::sin(pitch),f.z*std::cos(pitch)+f.y*std::sin(pitch)};
    return {q.x*std::cos(roll)-q.y*std::sin(roll),q.y*std::cos(roll)+q.x*std::sin(roll),q.z};
}
inline std::optional<Point2> project(Point3 p,Shot shot,const Camera& c) noexcept {
    if (!valid(shot) || !bounded(c) || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
        return {};
    p=inverse_camera(p,c);
    if (!(p.z>shot.near_mm*.001)) return {};
    const auto fl=lens_px(shot)*(c.zoom_per_mille*.001)*(1.0+shot.overscan_per_mille*.001);
    return Point2{shot.width*.5+c.offset_px_x+fl*p.x/p.z,
                  shot.height*.5+c.offset_px_y+fl*p.y/p.z};
}

enum class Motion : uint8_t {dolly, truck, optical_zoom, pedestal, pan, tilt, roll, view_offset};
constexpr bool valid_motion(Motion m) noexcept {return uint8_t(m)<=uint8_t(Motion::view_offset);}
constexpr double span(uint32_t tick,uint32_t a,uint32_t b) noexcept {
    if (a>=b) return tick>=b?1.:0.;
    if (tick<=a) return 0.;
    if (tick>=b) return 1.;
    const double x=double(tick-a)/(b-a);
    return x*x*(3.-2.*x);
}
inline std::optional<Camera> sample(Motion motion,int amount,uint32_t tick,uint32_t begin,uint32_t end) noexcept {
    if (!valid_motion(motion) || amount < -100 || amount > 100 || begin>=end || end>216'000) return {};
    const double q=span(tick,begin,end)*amount*.01;
    Camera c;
    switch (motion) {
    case Motion::dolly: c.translation_mm.z=165.*q;break;
    case Motion::truck: c.translation_mm.x=64.*q;break;
    case Motion::optical_zoom: c.zoom_per_mille+=92.*q;break;
    case Motion::pedestal: c.translation_mm.y=48.*q;break;
    case Motion::pan: c.yaw_mdeg=5000.*q;break;
    case Motion::tilt: c.pitch_mdeg=4400.*q;break;
    case Motion::roll: c.roll_mdeg=3600.*q;break;
    case Motion::view_offset: c.offset_px_x=42.*q;c.offset_px_y=-18.*q;break;
    }
    return c;
}
constexpr bool can_connect(double a,double b) noexcept {
    return a>0 && b>0 && (std::max(a,b)-std::min(a,b))<=std::max(.115, .048*std::min(a,b));
}
inline bool surface_triangle(Shot shot,uint16_t a,uint16_t b,uint16_t c) noexcept {
    const double z0=decode_z_m(a,shot),z1=decode_z_m(b,shot),z2=decode_z_m(c,shot);
    return can_connect(z0,z1)&&can_connect(z1,z2)&&can_connect(z0,z2);
}
constexpr bool extent_matches(Shot shot,uint32_t w,uint32_t h,std::size_t samples) noexcept {
    return valid(shot)&&w==shot.width&&h==shot.height&&uint64_t(w)*h==samples;
}
inline double leaf_wind(uint32_t tick, uint8_t which, Point3 p, double strength) noexcept {
    if (which>=4||!(strength>=0&&strength<=1)||!std::isfinite(p.z)||!std::isfinite(p.x)) return 0;
    constexpr std::array<double,4> amplitudes{.031,.050,.070,.087};
    const double t=double(tick%216000u)/60.;
    const auto angle=t*(.98+.16*which) + p.x*.47 + p.z*.34+which*1.62;
    return strength*amplitudes[which]*(.66*std::sin(angle)+.22*std::sin(angle*2.21+.33)+.12*std::sin(t*1.76));
}
} // namespace waterengine::rendering::plate
