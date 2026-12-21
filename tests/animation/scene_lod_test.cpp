#include "waterengine/runner/scene_lod.hpp"
#include <array>
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace waterengine::runner::scene_lod;
#define CK(x) do {if(!(x)){std::cerr<<__LINE__<<" " #x "\n";std::exit(1);}}while(false)
int main(){
    State fresh;
    auto middle=pick(fresh,10.09f,10.f,20.f);
    CK(!middle.is_blend()&&middle.settled==1&&middle.near_level==1);
    auto held=pick(fresh,10.09f,10.f,20.f);
    CK(!held.is_blend()&&held.near_level==1);
    State born_on_edge;
    CK(!pick(born_on_edge,9.95f,10.f,20.f).is_blend());
    CK(!pick(born_on_edge,9.95f,10.f,20.f).is_blend());
    CK(pick(born_on_edge,10.75f,10.f,20.f).is_blend());
    State outward;
    CK(pick(outward,6,10,20).settled==0);
    int last=0,blend=0;
    for(int step=0;step<=36;++step){
        const float v=8.6f+.09f*float(step);
        auto d=pick(outward,v,10,20);
        const int w=d.is_blend()?d.far_steps:d.near_level?(int)fade_steps:0;
        CK(w>=last);
        blend+=d.is_blend();last=w;
    }
    CK(blend>=8&&outward.settled==1&&last==int(fade_steps));
    for(float v:std::array{10.01f,9.99f,10.08f,9.92f,10.12f,9.88f}){
        auto d=pick(outward,v,10,20);
        CK(d.settled==1&&!d.is_blend()&&d.near_level==1);
    }
    for(float v:std::array{10.07f,9.93f,10.07f,9.93f})
        CK(pick(outward,v,10,20).settled==1);
    const auto kept=pick(outward,10.07f,10,20).far_steps;
    for(int i=0;i<20;++i){
        const auto d=pick(outward,i%2?10.07f:9.93f,10,20);
        CK(d.settled==1&&!d.is_blend()&&d.near_level==1&&d.far_steps==kept);
    }
    State high;
    CK(pick(high,37,10,20).settled==2);
    const auto c=pick(high,19.1f,10,20);
    CK(c.is_blend()&&c.near_level==1&&c.far_level==2);
    CK(pick(high,17.51f,10,20).settled==1);
    CK(pick(high,8.25f,10,20).settled==0);
    CK(pick(high,60,10,20).settled==2);
    CK(pick(high,1,10,20).settled==0);
    float bad=std::numeric_limits<float>::infinity();
    CK(pick(high,bad,10,20).settled==2&&high.settled==3);
    CK(pick(high,19.98f,20.f,20.01f).settled==0);
    CK(!pick(high,19.98f,20.f,20.01f).is_blend());
    Capacity cap{2,1000};
    CK(cap.reserve(300)&&!cap.reserve(701)&&cap.extra_triangles==700&&cap.extra_instances==1);
    CK(cap.reserve(700)&&!cap.reserve(0)&&cap.extra_instances==0&&cap.extra_triangles==0);
    Capacity draws{96,180000,3};
    CK(!draws.reserve(500,4)&&draws.extra_instances==96);
    CK(draws.reserve(1000,3)&&!draws.reserve(1000,1)&&!draws.extra_primitives);
    std::cout<<"WE12_LOD_CORE_OK near-to-far steps, both bands, hysteresis, resets, adjacent edges and capacity\n";
}
