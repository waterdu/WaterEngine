#pragma once
#include "waterengine/vfx/ambient_petals.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace waterengine::rendering::plate_cinematic {
enum class Mode : uint8_t { soft_luma,focus_dissolve,diffusion_drag,light_leak,scan_wave,beam_flash,iris,split_shutter };
constexpr std::array<std::string_view,8> names{"soft_luma","focus_dissolve","diffusion_drag","light_leak",
                                              "scan_wave","beam_flash","iris","split_shutter"};
struct Record {Mode mode=Mode::soft_luma; uint8_t strength=65, angle=0;uint16_t bpm=0;uint32_t seed=81;};
struct Transition {double mix{},blur_px{},offset_u{},offset_v{},warm{},streak{},grain{};};
struct Grade {
    uint16_t contrast=100,saturation=100,shoulder=0,vignette=0,grain=0,halation=0,corner_softness=0;
};
constexpr bool valid(Record p)noexcept{
    return size_t(p.mode)<names.size()&&p.strength<=100&&p.angle<=180&&p.seed<=65535
         &&(!p.bpm||(p.bpm>=30&&p.bpm<=300));
}
constexpr bool valid(Grade g)noexcept{
    return g.contrast>=55&&g.contrast<=160&&g.saturation<=160&&g.shoulder<=100&&g.vignette<=100
        &&g.grain<=100&&g.halation<=100&&g.corner_softness<=100;
}
constexpr uint32_t film_frame(uint32_t tick)noexcept{return tick*2u/5u;}
inline double smooth(double from,double to,double x)noexcept{
    const auto y=std::clamp((x-from)/(to-from),0.,1.);return y*y*(3.-2.*y);
}
inline std::optional<uint32_t> beat_ticks(uint16_t bpm,unsigned beats)noexcept{
    if(bpm<30||bpm>300||!beats||beats>8)return {};
    const auto ticks=(3600u*beats+bpm/2u)/bpm;
    if(ticks>180||ticks<8)return {};
    return ticks;
}
inline std::optional<Transition> sample(Record h,double u,double v,double t,uint32_t k)noexcept {
    if(!valid(h)||!(u>=0&&u<=1&&v>=0&&v<=1&&t>=0&&t<=1)||k>216000)return {};
    Transition o{};
    if(t==0.||t==1.){o.mix=t;return o;}
    const auto id=(unsigned(u*255.)+1024*unsigned(v*255.))^(h.seed+film_frame(k)*2654435761u);
    const double noise=waterengine::vfx::petal_unit(id)-.5;
    const double a=h.strength*.01;
    const double angle=h.angle*3.14159265358979323846/180.;
    const double sx=std::cos(angle),sy=std::sin(angle);
    const double x=.5+((u-.5)*sx+(v-.5)*sy)/(std::abs(sx)+std::abs(sy));
    const double energy=4.*t*(1.-t)*a;
    const double soft=smooth(0.,1.,t);
    o.mix=soft;
    switch(h.mode){
       case Mode::soft_luma: o.mix=std::clamp(soft+noise*.32*energy,0.,1.);break;
       case Mode::focus_dissolve: o.blur_px=14.*energy;break;
       case Mode::diffusion_drag:
          o.blur_px=7.*energy;o.offset_u=.061*energy*sx;o.offset_v=.061*energy*sy;
          o.mix=std::lerp(soft,smooth(x-.23,x+.23,t),a);break;
       case Mode::light_leak:
          o.warm=std::exp(-23.*(t-x)*(t-x))*.55*energy;
          o.mix=std::lerp(soft,smooth(x-.18,x+.18,t),a);break;
       case Mode::scan_wave:{
          double wave=x+.07*std::sin((u*.4+v)*22.-6.*t);
          o.mix=std::lerp(soft,smooth(wave-.10,wave+.10,t),a);
          o.streak=std::exp(-148.*(t-wave)*(t-wave))*.34*energy;break;}
       case Mode::beam_flash:
          o.streak=std::exp(-110.*(.5-t)*(.5-t))*(.25+.52*(1.-std::abs(2.*x-1.)))*energy;
          o.mix=std::lerp(soft,smooth(.47,.53,t),a);o.blur_px=5.*energy;break;
       case Mode::iris:{
          auto r=std::hypot((u-.5)*1.5,(v-.5)*1.5);
          o.mix=std::lerp(soft,smooth(r-.10,r+.10,t*1.14),a);break;}
       case Mode::split_shutter:{
          const double split=v>.5?1.-x:x;
          o.mix=std::lerp(soft,smooth(split-.12,split+.12,t),a);o.offset_u=.018*energy;break;}
    }
    o.grain=noise*energy;return o;
}
} // namespace waterengine::rendering::plate_cinematic
