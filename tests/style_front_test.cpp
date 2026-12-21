#include "waterengine/rendering/style_front.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <limits>

namespace s=waterengine::rendering::style_front;
int fail(const char* x){std::cerr<<x<<'\n';return 1;}
int main(){
    s::Scene scene{};
    scene.fronts=3;
    for(unsigned i=0;i<3;++i){
        auto& f=scene.f[i];f.count=2;f.source=uint8_t(i);f.destination=uint8_t(i+1);f.edge_glow=.5;
        f.key={s::FrontKey{uint32_t(i*100),{30.,60.,80.},0.,30.,0.},
              s::FrontKey{uint32_t(i*100+90),{30.,60.,80.},300.,30.,0.}};
    }
    const auto p=[](const auto& q,s::Vec3 x){return s::at(*q,x,.5);};
    auto f=s::frame(scene,0);
    if(!f||f->count!=1||p(f,{1000.,60.,80.}).w[0]!=1.)return fail("outside at first key");
    if(p(f,{30.,60.,80.}).w[0]!=1.||p(f,{30.,60.,80.}).edge!=0.)return fail("no pre-tint when authored radius is zero");
    auto a=s::frame(scene,90),mid=s::frame(scene,190),end=s::frame(scene,290);
    if(p(a,{30.,60.,80.}).w[1]!=1.||p(mid,{30.,60.,80.}).w[2]!=1.||p(end,{30.,60.,80.}).w[3]!=1.)return fail("three arrows, four styles");
    auto edge=p(a,{30.,360.,80.}); // actual y displacement uses sphere not planar circle
    if(edge.w[0]!=.5||edge.w[1]!=.5||edge.edge!=.5)return fail("energy at soft radius");
    if(p(a,{30.,390.,80.}).w[0]!=1.)return fail("outside real 3D radius");
    for(unsigned t=0;t<350;++t)for(int z=-320;z<=320;z+=20){
        auto v=p(s::frame(scene,t),{30.,60.,double(z)});
        double sum=0.;for(auto x:v.w){if(x<0.||x>1.)return fail("non-probability");sum+=x;}
        if(std::abs(sum-1.)>1e-12||v.edge>.5)return fail("nonconservative mixing");
    }
    const auto old=s::texels(s::frame(scene,121)); (void)s::frame(scene,313);
    const auto seek=s::texels(s::frame(scene,121));
    if(std::memcmp(&old,&seek,sizeof(old))!=0||sizeof(old)!=256)return fail("rewind or fixed 256 bytes");
    auto c=scene.f[0];c.curve=s::Curve::linear;
    if(s::sample(c,45)->r!=150.)return fail("linear path");
    c.curve=s::Curve::burst;if(s::sample(c,45)->r!=262.5f)return fail("burst path");
    c.key[1].tick=c.key[0].tick;if(s::sample(c,1))return fail("duplicate tick");
    c.key[1].tick=90;c.key[1].radius=std::numeric_limits<double>::quiet_NaN();
    if(s::sample(c,1))return fail("non-finite radius");
    scene.enabled=false;if(s::frame(scene,0))return fail("disabled identity");
    std::cout<<"W34_STYLE_FRONT_3D_FOUR_PALETTE_MIX_AND_SEEK_OK\n";
}