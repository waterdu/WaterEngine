#include "waterengine/vfx/effect_track.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
using namespace waterengine::vfx;
void need(bool ok,const char* why){ if(!ok){std::cerr<<why<<'\n'; std::exit(1);} }
int main(){
    need(!effect_age_ticks(16,17,12),"before start");
    need(effect_age_ticks(17,17,12)==0,"start inclusive");
    need(effect_age_ticks(24,17,12)==7,"seek");
    need(effect_age_ticks(24,17,12)==effect_age_ticks(24,17,12),"paused equality");
    need(effect_age_ticks(18,17,12)==1,"seek backwards");
    need(effect_age_ticks(28,17,12)==11 && !effect_age_ticks(29,17,12),"end exclusive");
    need(!effect_age_ticks(UINT64_MAX,0,12),"bounded age");
    need(fx_gain(0,1,.3f,true)<fx_gain(0,1,.3f,false),"reduced intensity");
    need(fx_gain(1,1,.3f,true)==0,"no light at exclusive end");
    EffectTrack t;
    t.cues[0]={7,17,"spark",{1,2,3},0,1};
    t.cues[1]={8,19,"wake",{2,3,4},0,1};
    t.count=2;need(t.valid(),"author clip");
    t.cues[1].id=7;need(!t.valid(),"duplicate clips rejected");
    LocalLightSlots l;
    for(unsigned s=1;s<=5;++s)l.submit({{float(s),0,0},{1,1,1},2.f,float(s)});
    need(l.count==4 && l.dropped==1 && l.active()[0].pos.x==5 && l.active()[3].pos.x==2,"stable bounded strongest");
    l.submit({{20,0,0},{1,1,1},2.f,5.f});
    need(l.active()[0].pos.x==5 && l.active()[1].pos.x==20,"ties do not reorder accepted light");
    std::cout<<"EFFECT_TRACK_OK\n";
}
