#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include "waterengine/vfx/ambient_petals.hpp"

namespace waterengine::rendering::plate_fountain {
constexpr std::size_t max_jets=5,max_windows=4,max_drops_per_jet=32,max_slices=48,max_sides=12;
constexpr std::size_t max_particles=waterengine::vfx::ambient_max_samples;
constexpr uint32_t last_tick=216000;
struct Vec {double x{},y{},z{};};
inline Vec operator+(Vec p,Vec q)noexcept{return {p.x+q.x,p.y+q.y,p.z+q.z};}
inline Vec operator-(Vec p,Vec q)noexcept{return {p.x-q.x,p.y-q.y,p.z-q.z};}
inline Vec operator*(Vec p,double a)noexcept{return {p.x*a,p.y*a,p.z*a};}
inline double dot(Vec p,Vec q)noexcept{return p.x*q.x+p.y*q.y+p.z*q.z;}
inline Vec cross(Vec p,Vec q)noexcept{return {p.y*q.z-p.z*q.y,p.z*q.x-p.x*q.z,p.x*q.y-p.y*q.x};}
inline double length(Vec p)noexcept{return std::sqrt(dot(p,p));}
inline Vec unit(Vec p)noexcept{const auto n=length(p);return n>.000001?p*(1./n):Vec{1,0,0};}
inline bool bounded(Vec p)noexcept{return std::abs(p.x)<=1000&&std::abs(p.y)<=1000&&std::abs(p.z)<=1000;}
struct Window {uint32_t begin{},end{};};
struct Jet {
    Vec origin,impact;double crown{},radius{};
    uint32_t flight{},seed{};
    uint8_t sides{},slices{},droplets{},foam_percent{},window_count{};
    std::array<Window,max_windows> windows{};
};
struct Flight {double tail{},head{};uint32_t shut{};};
struct TubeSample {Vec position,tangent;double radius{};};
struct Drop {Vec center;double radius{},alpha{};uint8_t kind{};};
struct Wake {double x{},y{},radius{},width{},strength{};};
inline bool valid(const Jet& j)noexcept{
    const auto span=length(j.impact-j.origin);
    if(!bounded(j.origin)||!bounded(j.impact)||span<.12||span>35.
       ||!(j.crown>=0&&j.crown<=13.&&j.radius>=.012&&j.radius<=.70)
       ||j.flight<6||j.flight>420||j.seed>65535||j.sides<5||j.sides>max_sides
       ||j.slices<8||j.slices>max_slices||j.droplets>max_drops_per_jet
       ||j.foam_percent>100||!j.window_count||j.window_count>max_windows)return false;
    const auto d=j.impact-j.origin;
    if(std::hypot(d.x,d.y)<.01 && std::abs(d.z)<=4.*j.crown+.01)return false;
    uint32_t end=0;
    for(unsigned i=0;i<j.window_count;++i){
        const auto q=j.windows[i];
        if(q.begin<end||q.end>last_tick-j.flight||q.end<=q.begin)return false;
        end=q.end;
    }
    return true;
}
// Head and tail are independent, so a quick restart while the prior column drains leaves a gap.
inline unsigned visible_spans(const Jet& j,uint32_t k,std::array<Flight,max_windows>& out)noexcept{
    if(!valid(j)||k>last_tick)return 0;
    unsigned n=0;
    for(unsigned i=0;i<j.window_count;++i){
        const auto q=j.windows[i];
        if(k<=q.begin||k>=q.end+j.flight)continue;
        const double head=std::clamp((double(k)-q.begin)/j.flight,0.,1.);
        const double tail=std::clamp((double(k)-q.end)/j.flight,0.,1.);
        if(head-tail>.000001)out[n++]={tail,head,q.end};
    }
    return n;
}
inline Vec arc(const Jet& j,double t)noexcept{
    t=std::clamp(t,0.,1.);return j.origin+(j.impact-j.origin)*t+Vec{0,0,4.*j.crown*t*(1.-t)};
}
inline Vec side(Vec t)noexcept{return unit(cross(t,std::abs(t.z)>.94?Vec{1,0,0}:Vec{0,0,1}));}
inline TubeSample surface(const Jet& j,double u,uint32_t k)noexcept{
    u=std::clamp(u,0.,1.);
    const auto v=unit(j.impact-j.origin+Vec{0,0,4.*j.crown*(1.-2.*u)});
    const auto s=side(v),n=unit(cross(v,s));
    const double p=18.*u-9.*k/60.+.0017*j.seed;
    const double b=j.radius*std::max(0.,std::sin(3.14159265358979323846*u));
    return {arc(j,u)+s*(.12*b*std::sin(p))+n*(.09*b*std::cos(.73*p)),v,
        j.radius*(1.-.55*std::pow(u,4.))*(1.+.123*std::sin(p)+.065*std::sin(1.83*p+2.))};
}
inline Vec ring_vertex(TubeSample f,unsigned i,unsigned n)noexcept{
    if(!n||i>n)return f.position;
    const auto b=side(f.tangent),c=unit(cross(f.tangent,b));
    const double phi=6.28318530717958647692*(i%n)/n;
    return f.position+(b*std::cos(phi)+c*std::sin(phi))*f.radius;
}
inline double roll(uint32_t k)noexcept{return waterengine::vfx::petal_unit(k);}
inline bool launching(const Jet& j,uint32_t k)noexcept{
    for(unsigned i=0;i<j.window_count;++i)if(k>=j.windows[i].begin&&k<j.windows[i].end)return true;
    return false;
}
inline std::optional<Drop> sample_drop(const Jet& j,unsigned i,uint32_t k)noexcept{
    if(!valid(j)||k>last_tick||i>=j.droplets)return {};
    const unsigned s=j.seed+(i+1)*1187u,period=22+s%37u,shift=(s>>3)%period;
    if(k<shift)return {};
    const auto birth=k-(k-shift)%period,age=k-birth,kind=i%3;
    const auto delay=kind==0?unsigned(j.flight*.73):j.flight;
    if(birth<delay||!launching(j,birth-delay))return {};
    const double p=roll(s+birth*959u),r=roll(s+birth*7u+299u),w=roll(s+birth*337u+131u);
    const auto life=uint32_t((kind==2?29:13)+17.*w);
    if(age>=life)return {};
    const double t=age*.016666666666666666,u=double(age)/life,angle=6.28318530717958647692*p;
    const Vec horizontal{std::cos(angle),std::sin(angle),0};
    if(kind==2)return Drop{j.impact+horizontal*((.05+.37*r)*t)+Vec{0,0,.009},
                         j.radius*(.18+.25*r)*(1.+u*.8),(1.-u)*j.foam_percent*.008,uint8_t(kind)};
    const double q=kind==0?.31:1.;
    const auto base=kind==0?arc(j,.73):j.impact+Vec{0,0,.03};
    const auto vel=horizontal*((.45+r*1.4)*q)+Vec{0,0,(.95+1.4*w)*q};
    const auto pos=base+vel*t+Vec{0,0,-4.9*t*t};
    if(pos.z<j.impact.z-.014)return {};
    return Drop{pos,j.radius*(.077+.18*r),1.-u,uint8_t(kind)};
}
inline std::optional<Wake> impact_ripple(const Jet& j,uint32_t k)noexcept{
    if(!valid(j)||k>last_tick||k<j.flight||!j.foam_percent)return {};
    constexpr uint32_t period=22,life=46;
    uint32_t age=life;
    for(unsigned i=0;i<j.window_count;++i){
        const auto w=j.windows[i];
        const auto first=w.begin+j.flight;
        if(k<first)continue;
        const auto last=w.end-1+j.flight;
        const auto most_recent=first+((std::min(k,last)-first)/period)*period;
        age=std::min(age,k-most_recent);
    }
    if(age>=life)return {};
    return Wake{j.impact.x,j.impact.y,.03+age*.017,.10+j.radius*.67,
                j.foam_percent*.009*(1.-double(age)/life)};
}
} // namespace waterengine::rendering::plate_fountain
