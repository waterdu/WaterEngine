
#include "waterengine/rendering/plate_water_math.hpp"
#include <iostream>
#include <limits>
using namespace waterengine::rendering::plate_water;
#define C(v) do {if(!(v)){std::cerr<<"W21 pure core failed "<<__LINE__<<": " #v "\n";return 1;}}while(0)
int main(){
    const Ripple r{{1,-2},30,120,1.50,.25,.8};
    C(valid(r)&&!ripple_at(r,29)&&!ripple_at(r,150));
    const auto a=ripple_at(r,90);C(a && a->radius==1.5 && a->remaining==.4);
    C(!span(3.0,3.03,true)&&!span(3.0,4.0,false)&&span(3.0,4.0,true)==1.);
    C(!span(std::numeric_limits<double>::quiet_NaN(),4.,true));
    auto light=w3_transmission(2.0,.4);C(light.r<light.g&&light.g<light.b&&light.b<1.0);
    C(fresnel_w3(1.)==.035&&fresnel_w3(0.)==1.);
    C(waves_at({.5,1.3},90,{&r,1})!=waves_at({.5,1.3},120,{&r,1}));
    C(waves_at({.5,1.3},90,{&r,1})==waves_at({.5,1.3},90,{&r,1}));
    const Pond p{-3.23,1.21,-2.12,1.42,.014,-.49};
    C(valid(p)&&!fish_pose(p,0,0,12,1)&&!fish_pose(p,0,11,12,1));
    for(uint32_t t=0;t<=216000;t+=2167)for(unsigned i=0;i<10;++i){
        auto f=fish_pose(p,i,10,t,923),same=fish_pose(p,i,10,t,923);
        C(f&&same&&f->x==same->x&&f->tail_angle==same->tail_angle);
        C(f->x>p.min_x+f->length&&f->x<p.max_x-f->length);
        C(f->y>p.min_y+f->length&&f->y<p.max_y-f->length);
        C(f->h>p.bottom_h&&f->h<p.surface_h&&std::abs(f->tail_angle)<=.4);
    }
    const auto w=fish_wakes(p,10,151,93),same=fish_wakes(p,10,151,93),later=fish_wakes(p,10,173,93);
    C(w[0].center.x==same[0].center.x&&w[0].center.x!=later[0].center.x);
    C(w[0].remaining>.0&&fish_wakes(p,0,151,93)[0].remaining==0);
    std::cout<<"W21_CORE_W3_OPTICS_AND_TICK_FISH_OK\n";
}
