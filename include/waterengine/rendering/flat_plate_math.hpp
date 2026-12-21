#pragma once
#include "waterengine/vfx/ambient_petals.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>

namespace waterengine::rendering::flat_plate {
constexpr double pi=3.14159265358979323846,rad=pi/180.;
constexpr uint32_t limit_tick=216000;
struct XY {double x{},y{};bool operator==(const XY&)const=default;};
struct Mark {int x_milli{},y_milli{},zoom_milli=1000,angle_milli{};};
struct Lane {Mark from{},to{};unsigned factor=100;};
struct Move {XY offset;double zoom=1.,angle=0.;};
enum class Fx : uint8_t {rain,ripples,glow,dust,soft_flow,emblem,radial_smear};
constexpr std::array<std::string_view,7> names{"rain","ripples","glow","dust","soft_flow","emblem","radial_smear"};
constexpr std::array<std::string_view,15> procedural_names{"capillary-packet","rain-ring-field","shore-foam","shallow-caustics","splash-crown","draining-vortex","stone-strata","valley-inversion","cloud-sea","eroded-ridges","warp-weft","radial-metal","lacquer-sheen","lens-halo","film-patina"};
constexpr unsigned procedural_first=8; // native shader algorithm id offset
constexpr uint32_t procedural_loop_ticks=360;
constexpr bool valid_procedural(unsigned id)noexcept{return id>=procedural_first&&id-procedural_first<procedural_names.size();}
constexpr uint32_t procedural_phase_cell(uint32_t clock_cell)noexcept{return clock_cell%(procedural_loop_ticks*4u);}
struct Effect {
    Fx kind=Fx::rain;uint16_t intensity=60,scale=95,speed=100,seed=27;
    uint8_t subsamples=1;
    XY center{.5,.5};
};
constexpr bool valid(Mark k)noexcept {
    return k.x_milli>=-260&&k.x_milli<=260&&k.y_milli>=-260&&k.y_milli<=260&&
           k.zoom_milli>=850&&k.zoom_milli<=1900&&k.angle_milli>=-19000&&k.angle_milli<=19000;
}
constexpr bool valid(Lane v)noexcept{return valid(v.from)&&valid(v.to)&&v.factor<=200;}
constexpr bool valid(const Effect& e)noexcept{
    return size_t(e.kind)<names.size()&&e.intensity<=100&&e.scale>=25&&e.scale<=250&&e.speed<=250&&
        (e.subsamples==1||e.subsamples==2||e.subsamples==4)&&e.center.x>=0&&e.center.x<=1&&e.center.y>=0&&e.center.y<=1;
}
inline double eased(double x)noexcept{
    x=std::clamp(x,0.,1.);return x*x*(3.-2.*x);
}
inline std::optional<Move> sample(Lane s,uint32_t tick,uint32_t begin,uint32_t end)noexcept {
    if(!valid(s)||begin>=end||end>limit_tick||tick>limit_tick)return {};
    const auto w=eased((double(tick)-begin)/(end-begin));const auto gain=s.factor*.01;
    const auto iv=[&](int a,int b){return std::lerp(a*.001,b*.001,w);};
    return Move{{iv(s.from.x_milli,s.to.x_milli)*gain,iv(s.from.y_milli,s.to.y_milli)*gain},
        std::lerp(1.,iv(s.from.zoom_milli,s.to.zoom_milli),gain),iv(s.from.angle_milli,s.to.angle_milli)*rad*gain};
}
inline std::optional<XY> uv(const Move& m,XY view,double aspect)noexcept{
    if(!(m.zoom>=.69&&m.zoom<=2.80&&aspect>=.2&&aspect<=5.)||
       !std::isfinite(m.angle)||!std::isfinite(view.x)||!std::isfinite(view.y))return {};
    const auto x=(view.x-.5-m.offset.x)*aspect/m.zoom,y=(view.y-.5-m.offset.y)/m.zoom;
    return XY{.5+(std::cos(m.angle)*x+std::sin(m.angle)*y)/aspect,
              .5-std::sin(m.angle)*x+std::cos(m.angle)*y};
}
constexpr std::optional<uint32_t> sub_tick(uint32_t frame,unsigned subsamples,unsigned sample)noexcept{
    if(frame>limit_tick||(subsamples!=1&&subsamples!=2&&subsamples!=4)||sample>=subsamples)return {};
    // Keyed by canonical 1/240 s cells, independent of monitor frame cadence.
    return frame*4u+sample*(4u/subsamples);
}
struct PixelCue {double add{},coverage{},drift{};};
inline std::optional<PixelCue> sample(const Effect& e,XY uv,uint32_t tick,unsigned slice)noexcept{
    if(!valid(e)||!(uv.x>=0&&uv.x<=1&&uv.y>=0&&uv.y<=1))return {};
    const auto t0=sub_tick(tick,e.subsamples,slice);if(!t0)return {};
    const auto t=*t0*e.speed/24000.;
    const auto a=e.intensity*.01,b=e.scale*.01;
    const auto dx=uv.x-e.center.x,dy=uv.y-e.center.y,r=std::hypot(dx,dy);
    uint32_t row0=uint32_t(uv.y*64),col0=uint32_t(uv.x*64);
    const auto rand=double(vfx::petal_unit(e.seed^(col0+967u*row0))); const auto x=std::sin(t*8+r*(14.+22.*b));
    if(e.intensity==0)return PixelCue{};
    switch(e.kind){
     case Fx::rain:return PixelCue{std::max(0.,x)*a*rand*.65,.07*a,dx*.008*a};
     case Fx::ripples:return PixelCue{eased(x)*a*std::exp(-5.*r)*.4,.06*a,x*.006*a};
     case Fx::glow:return PixelCue{std::exp(-r*r*(12.+18.*b))*a*(.50+.23*x),.08*a,0};
     case Fx::dust:return PixelCue{std::pow(rand,11.)*a*(.53+.47*x)*.36,.05*a,0};
     case Fx::soft_flow:return PixelCue{std::exp(-std::abs(dx)*86.)*a*.17,.23*a,std::sin(t*6.+dy*22)*.013*a};
     case Fx::emblem:return PixelCue{std::max(0.,.59-r)*.38*a,.42*a*eased(1.-r*4.),0};
     case Fx::radial_smear:return PixelCue{std::max(0.,x)*a*.15,.09*a,r*.14*a};
    }
    return {};
}
} // namespace waterengine::rendering::flat_plate
