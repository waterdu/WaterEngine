#include "waterengine/rendering/card_world.hpp"
#include <array>
#include <cmath>
#include <iostream>
namespace c=waterengine::rendering::card_world;
int main(){
    unsigned failures=0;
    const auto need=[&](bool q,const char* m){if(!q){++failures;std::cerr<<m<<'\n';}};
    const auto camera=c::camera({0.,5.,10.},{0.,5.,-1000.},{0.,1.,0.},.70,1.5,15000.);
    need(bool(camera),"valid planar camera");
    if(!camera)return 1;
    std::array<c::Card,5> src{{
        {{0.,0.,-100.},20,20,0,4,0,true,0,0,1000},
        {{15.,0.,-750.},20,20,0,3,2,false,0,0,1000},
        {{0.,0.,-750.},37,31,0,2,0,true,0,0,1000},
        {{0.,0.,300.},20,20,0,1,0,true,0,0,1000},
        {{3.,0.,-156.},30,16,0,5,0,true,1800,60,900}
    }};
    const auto zero=c::build(src,*camera,{},0);
    need(zero.count==3&&zero.behind==1&&zero.unrevealed==1,"behind camera / unrevealed rejection");
    need(zero.drawn[0].id==2&&zero.drawn[1].id==3&&zero.drawn[2].id==4,"far to near and ID tie independent of row order");
    c::Optics limited{};limited.visible_cap=2;
    const auto cap=c::build(src,*camera,limited,0);
    need(cap.count==2&&cap.cut==1&&cap.drawn[1].id==4,"budget admits near cards first");
    const auto early=c::build(src,*camera,{},1820),later=c::build(src,*camera,{},1861);
    const auto release=[&](const auto& a){for(unsigned i=0;i<a.count;++i)if(a.drawn[i].id==5)return a.drawn[i].opacity;return -1.;};
    need(early.count==4&&later.count==4&&release(early)>0.&&release(early)<release(later),"bounded appearance path");
    need(release(later)==release(c::build(src,*camera,{},1861)),"scrub not integrated");
    auto a=c::cell({8,4,8,2048,1536},6,3);auto b=c::cell({8,4,8,2048,1536},6,0);
    need(a&&b&&a->u0==b->u0&&a->v0>b->v1,"four style atlas rows and edge padding");
    need(!c::cell({8,3,8,2048,1536},0,0)&&!c::cell({8,4,8,2048,1536},8,0),"strict atlas bounds");
    const auto quad=c::vertices(src[0],{0,0,1});
    need(std::abs(quad.p[1].x-quad.p[0].x-20.)<.001&&quad.p[2].y==20.,"camera-facing geometry");
    const auto fallback_cam=c::camera({0,1,8},{0,1,-90},{0,0,1},.61,1.3,11000);
    need(bool(fallback_cam)&&!c::camera({0,0,0},{0,0,0},{0,1,0},.7,1.5,15000),"bad camera stable rejection");
    std::array<c::Card,1000> world;
    for(unsigned i=0;i<world.size();++i){
        world[i]={{double(int(i%31)-15)*7.,0.,-200.-10.*i},50.,40.,0,uint16_t(i+1),uint16_t(i%7),true,0,0,1000};
    }
    const auto long_flight=c::camera({0.,5.,0.},{0.,5.,-10000.},{0.,1.,0.},.70,1.5,17000.);
    const auto stress=c::build(world,*long_flight,{},300);
    need(stress.tested==1000&&stress.count==1000&&stress.drawn.front().id==1000&&stress.drawn[999].id==1,
         "1000 transparent cards sorted at 10km");
    c::Optics density{};density.far_stride=3;
    const auto m=c::build(world,*long_flight,density,300);
    need(m.count<stress.count&&m.lod_counts[2]>0&&m.lod_counts[0]==stress.lod_counts[0],"far LOD thinning with near unchanged");
    if(failures)return 1;
    std::cout<<"W32_CORE_CARD_1000_SORT_TIME_AND_ATLAS_OK\n";
}
