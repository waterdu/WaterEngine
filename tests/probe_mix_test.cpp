#include "runner_reflection_mix.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <numeric>

namespace we=waterengine::runner;
int main() {
    const we::SceneReflectionProbe west{"west",{-300,5,320},{0,500,950},{}};
    const we::SceneReflectionProbe east{"east",{0,5,320},{300,500,950},{}};
    const std::array zones{west,east};
    int faults=0;
    const auto check=[&](bool ok,const char* what){if(!ok){++faults;std::cerr<<what<<'\n';}};
    const auto weights=[&](double x,unsigned flags=3,int f=80){return we::probe_mix_weights(zones,flags,{x,160.,720.},f);};
    check(weights(-200.).only_source()==0 && weights(200.).only_source()==1,"fixed endpoints");
    const auto center=weights(0.);
    check(center.value[0]==512 && center.value[1]==512 &&
          !center.value[we::global_reflection_probe],"shared center blends with no global leak");
    unsigned largest=0,prev=0;
    for (int x=-121;x<=121;++x) {
        const auto a=weights(x).value;
        check(std::accumulate(a.begin(),a.end(),0u)==we::probe_mix_quanta,"weight conservation");
        check(a[1]>=prev,"continuous monotonic handover");
        largest=std::max(largest,a[1]-prev);
        prev=a[1];
    }
    check(largest<20,"handover step no greater than 2 percent");
    check(weights(0,2).value[0]==0 && weights(0,2).value[1]==512 &&
          weights(0,2).value[we::global_reflection_probe]==512,"missing neighbor fades to global");
    check(weights(120,0).only_source()==we::global_reflection_probe &&
          weights(120,3,0).only_source()==we::global_reflection_probe &&
          weights(std::nan("")).only_source()==we::global_reflection_probe,"missing, disabled, or invalid coordinate");
    const std::array duplicate{west,west};
    check(we::probe_mix_weights(duplicate,3,{-200.,160.,720.},80).only_source()==0,"interior earlier priority");
    const std::array<double,3> lo{-5.,-5.,-5.},hi{5.,5.,5.},zero{},axis{0.,0.,1.};
    check(we::box_projected_direction({1.,-1.,0.},axis,lo,hi,zero)==std::array<double,3>{1.,-1.,5.},"per surface wall hit");
    check(we::box_projected_direction({-1.,1.,2.},axis,lo,hi,{1.,1.,0.})==std::array<double,3>{-2.,0.,5.},"off-center capture");
    check(we::box_projected_direction({-7.,0.,0.},axis,lo,hi,zero)==axis,"outside ordinary sample");
    check(we::box_projected_direction({-1.,2.,0.},zero,lo,hi,zero)==zero,"degenerate ordinary sample");
    for (unsigned i=0;i<1984;++i)
        check(we::probe_encode<6>(we::probe_decode<6>(i))==i,"R11 identity for every finite code");
    for (unsigned i=0;i<992;++i)
        check(we::probe_encode<5>(we::probe_decode<5>(i))==i,"B10 identity for every finite code");
    check(we::probe_unpack(we::probe_pack({.35f,1.5f,12.f}))[1]==1.5f,"linear component encoding");
    if (!faults) std::cout<<"WE10_PROBE_MATH_CONTRACT_OK\n";
    return (faults!=0);
}

