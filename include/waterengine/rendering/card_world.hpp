#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace waterengine::rendering::card_world {
inline constexpr std::size_t max_cards=1000,max_buckets=32;
inline constexpr uint32_t max_tick=216000;
inline constexpr double coord_limit=18000.;
struct Vec3 {
    double x{},y{},z{};
    constexpr Vec3 operator+(Vec3 v)const noexcept{return {x+v.x,y+v.y,z+v.z};}
    constexpr Vec3 operator-(Vec3 v)const noexcept{return {x-v.x,y-v.y,z-v.z};}
    constexpr Vec3 operator*(double v)const noexcept{return {x*v,y*v,z*v};}
};
constexpr double dot(Vec3 a,Vec3 b)noexcept{return a.x*b.x+a.y*b.y+a.z*b.z;}
constexpr Vec3 cross(Vec3 a,Vec3 b)noexcept{return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline std::optional<Vec3> norm(Vec3 v)noexcept{
    const auto l2=dot(v,v);
    if(!std::isfinite(l2)||l2<1e-12)return {};
    return v*(1./std::sqrt(l2));
}
inline bool world_position(Vec3 p)noexcept{
    return std::abs(p.x)<=coord_limit&&std::abs(p.y)<=coord_limit&&std::abs(p.z)<=coord_limit;
}
struct Camera {
    Vec3 eye{},front{0,0,-1},right{1,0,0},up{0,1,0};
    double tan_y=.485,tan_x=.84,near_m=.05,far_m=12000.;
};
inline std::optional<Camera> camera(Vec3 e,Vec3 toward,Vec3 preferred_up,double vertical_tan,double aspect,
                                  double far_m)noexcept {
    if(!world_position(e)||!(vertical_tan>=.06&&vertical_tan<=2.30&&aspect>=.3&&aspect<=4.0&&
                            far_m>=200&&far_m<=18000))return {};
    auto f=norm(toward-e);
    if(!f)return {};
    auto r=norm(cross(*f,preferred_up));
    if(!r)r=norm(cross(*f,std::abs(f->z)>.98?Vec3{0.,1.,0.}:Vec3{0.,0.,1.}));
    if(!r)return {};
    const auto u=cross(*r,*f);
    return Camera{e,*f,*r,u,vertical_tan,aspect*vertical_tan,.05,far_m};
}
struct Card {
    Vec3 base{};
    double width{},height{};
    int yaw_mdeg=0;
    uint16_t id{},art{};
    bool face_yaw=true;
    uint32_t release_tick=0; uint16_t reveal_ticks=0;
    uint16_t base_opacity_permille=1000;
};
inline bool valid(const Card& x,std::size_t count)noexcept{
    return world_position(x.base)&&x.id>0&&x.art<count&&x.width>=.2&&x.width<=4800&&
        x.height>=.2&&x.height<=6000&&x.yaw_mdeg>=-180000&&x.yaw_mdeg<=180000&&
        x.release_tick<=max_tick&&x.reveal_ticks<=720&&x.base_opacity_permille<=1000;
}
struct Optics {
    double fade_start_m=7000.,fade_end_m=12000.;
    double wash_distance_m=4200.,foot_softness_m=55.;
    uint16_t visible_cap=1000, bucket_count=32;
    uint8_t lod_near_percent=30,lod_far_percent=62,far_stride=1;
};
inline bool valid(const Optics& a)noexcept{
    return a.fade_start_m>=180&&a.fade_end_m>=a.fade_start_m+50&&a.fade_end_m<=18000&&
           a.wash_distance_m>=50&&a.wash_distance_m<=18000&&a.foot_softness_m>=0&&a.foot_softness_m<=450&&
           a.visible_cap>=1&&a.visible_cap<=max_cards&&a.bucket_count>=1&&a.bucket_count<=max_buckets&&
           a.lod_near_percent>=10&&a.lod_far_percent>a.lod_near_percent&&a.lod_far_percent<=90&&
           a.far_stride>=1&&a.far_stride<=4;
}
inline double smooth(double u)noexcept{u=std::clamp(u,0.,1.);return u*u*(3.-2.*u);}
struct Visible {
    uint16_t card_index{},id{},bucket{},lod{};
    double depth{},opacity{},distance_m{},wash{};
};
struct DrawList {
    std::array<Visible,max_cards> drawn;
    uint16_t count{},tested{},behind{},outside{},unrevealed{},cut{};
    std::array<uint16_t,max_buckets> groups{};
    std::array<uint16_t,3> lod_counts{};
};
inline DrawList build(std::span<const Card> cards,const Camera& c,const Optics& a,uint32_t tick)noexcept{
    DrawList out{};
    if(cards.size()>max_cards||!valid(a)||tick>max_tick)return out;
    for(std::size_t i=0;i<cards.size();++i){
        const auto& x=cards[i];++out.tested;
        if(!valid(x,65536)||!x.base_opacity_permille)continue;
        const Vec3 center=x.base+Vec3{0,x.height*.5,0};
        const Vec3 delta=center-c.eye;
        const auto z=dot(delta,c.front),side=dot(delta,c.right),height=dot(delta,c.up);
        const auto bound=.5*std::hypot(x.height,x.width);
        const auto dist=std::sqrt(dot(delta,delta));
        if(z+bound<c.near_m){++out.behind;continue;}
        if(z-bound>c.far_m||std::abs(side)-bound>std::max(.01,z)*c.tan_x||
           std::abs(height)-bound>std::max(.01,z)*c.tan_y){++out.outside;continue;}
        const auto fade=1.-smooth((dist-a.fade_start_m)/(a.fade_end_m-a.fade_start_m));
        const auto reveal=tick<x.release_tick?0.: x.reveal_ticks?smooth(double(tick-x.release_tick)/x.reveal_ticks):1.;
        auto opacity=fade*reveal*x.base_opacity_permille*.001;
        const auto near=a.fade_end_m*a.lod_near_percent*.01,far=a.fade_end_m*a.lod_far_percent*.01;
        const uint16_t lod=dist<near?0u:dist<far?1u:2u;
        if(lod==2u && a.far_stride>1u && x.id%a.far_stride)
            opacity*=1.-smooth((dist-far)/std::max(20.,a.fade_end_m*.065));
        if(opacity<=0.){++out.unrevealed;continue;}
        const auto b=uint16_t(std::clamp(int(z/(c.far_m/a.bucket_count)),0,int(a.bucket_count-1)));
        const auto wash=1.-std::exp(-dist/a.wash_distance_m);
        out.drawn[out.count++]={uint16_t(i),x.id,b,lod,z,opacity,dist,wash};
    }
    // Admission uses foreground priority. Rendering traverses far-to-near,
    // including cards that share a bucket, then stable author id at equal depth.
    const auto cmp=[](const Visible& a,const Visible& b){
        if(a.depth!=b.depth)return a.depth<b.depth;
        return a.id>b.id;
    };
    std::sort(out.drawn.begin(),out.drawn.begin()+out.count,cmp);
    if(out.count>a.visible_cap){out.cut=uint16_t(out.count-a.visible_cap);out.count=a.visible_cap;}
    std::reverse(out.drawn.begin(),out.drawn.begin()+out.count);
    for(size_t i=0;i<out.count;++i){++out.groups[out.drawn[i].bucket];++out.lod_counts[out.drawn[i].lod];}
    return out;
}
struct Quad {std::array<Vec3,4> p;};
inline Quad vertices(const Card& card,Vec3 eye)noexcept{
    constexpr double rad=3.14159265358979323846/180000.;
    auto yaw=double(card.yaw_mdeg)*rad;
    if(card.face_yaw){
        const auto v=eye-card.base;
        if(v.x*v.x+v.z*v.z>1.e-8)
            yaw+=std::atan2(v.x,v.z);
    }
    const auto right=Vec3{std::cos(yaw),0.,-std::sin(yaw)}*(card.width*.5);
    const Vec3 up{0.,card.height,0.};
    return {{{card.base-right,card.base+right,card.base+right+up,card.base-right+up}}};
}
struct Atlas{uint8_t cols=1,rows=1;uint16_t stride=1;uint16_t width{},height{};};
struct Rect{double u0{},v0{},u1{},v1{};};
inline std::optional<Rect> cell(const Atlas& a,unsigned art,unsigned style)noexcept{
    if(!a.cols||!a.rows||a.cols>16||a.rows>16||a.width<64||a.height<64||a.width>4096||a.height>4096||
       a.width%a.cols||a.height%a.rows||art>=a.stride||style>=4||!a.stride||
       a.stride*4u>unsigned(a.cols)*a.rows)return {};
    const auto id=art+style*a.stride;const auto col=id%a.cols,row=id/a.cols;
    const auto dx=.85/a.width,dy=.85/a.height;
    return Rect{double(col)/a.cols+dx,double(row)/a.rows+dy,double(col+1)/a.cols-dx,double(row+1)/a.rows-dy};
}
} // namespace waterengine::rendering::card_world
