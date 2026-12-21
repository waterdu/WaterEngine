#include "waterengine/vfx/ambient_petals.hpp"
#include <array>
#include <cstdio>

using namespace waterengine::vfx;
int main() {
    const auto require=[](bool value,const char* why) {
        if(!value)std::fprintf(stderr,"Ambient petal fixture: %s\n",why);
        return value;
    };
    static_assert(ambient_slots_per_region(AmbientQuality::high)*ambient_max_regions==ambient_max_samples);
    static_assert(ambient_slots_per_region(AmbientQuality::low)==8);
    static_assert(!petal_selected(27,1,0) && petal_selected(27,1,100));
    const PetalRegion r{555,0.f,0.f,3.f,2.f,4.f,0.f,100,500};
    const PetalWind breeze{1.f,0.f,.7f,.45f,1.f};
    const std::array wet{PetalWater{-.9f,0.f,1.3f,2.f,.85f},
                         PetalWater{-.9f,0.f,1.3f,2.f,.36f}};
    std::array<unsigned,5> seen{};
    bool different_wind{}, different_lanes{}, persists=false, saw_high_pool=false;
    for(uint64_t t=1;t<890;t+=7) for(unsigned i=0;i<24;++i) {
        const auto a=sample_canopy_petal(r,breeze,wet,i,t,1.f,0.f,0.f);
        const auto b=sample_canopy_petal(r,breeze,wet,i,t,1.f,0.f,0.f);
        if(!require(a==b,"fixed step is not stateless and exactly reproducible")||
           !require(std::abs(a.x)<=3.f && std::abs(a.z)<=2.f,"a petal escaped its author region"))return 1;
        ++seen[static_cast<unsigned>(a.stage)];
        if(a.stage==PetalStage::grounded){
            const auto later=sample_canopy_petal(r,breeze,wet,i,t+30,1.f,0.f,0.f);
            if(later.stage==PetalStage::grounded&&a.x==later.x&&a.z==later.z)persists=true;
        }
        if(a.stage==PetalStage::floating&&std::abs(a.y-.878f)<.001f)saw_high_pool=true;
        if(a.stage==PetalStage::suspended) {
            const auto moving=sample_canopy_petal(r,breeze,wet,i,t,1.f,1.f,0.f);
            different_lanes|=a.x!=moving.x;
        }
        if(i%4!=2u){
            const auto calm=sample_canopy_petal(r,PetalWind{1.f,0.f,.1f,.02f,1.f},wet,i,t,1.f,0.f,0.f);
            different_wind|=(a.stage==PetalStage::canopy&&calm.stage==PetalStage::dormant);
        }
    }
    if(!require(seen[1]&&seen[2]&&seen[3]&&seen[4],"spawn, haze, landed and flooded strata must all occur")||
       !require(saw_high_pool,"no catch on the higher matching water surface")||
       !require(different_wind,"different wind did not change first detachment")||
       !require(different_lanes,"camera haze stratum did not move")||
       !require(persists,"ground layer did not persist at a fixed point"))return 1;
    auto clean=r;clean.accumulation_ticks=0;
    for(uint64_t t=250;t<650;t+=11)for(unsigned i=0;i<24;++i)
        if(!require(sample_canopy_petal(clean,breeze,{},i,t,1.f,0.f,0.f).stage!=PetalStage::grounded,
                    "zero accumulation retained ground particles"))return 1;
    std::printf("AMBIENT_PETAL_STATE_OK canopy=%u suspended=%u ground=%u water=%u\n",seen[1],seen[2],seen[3],seen[4]);
}
