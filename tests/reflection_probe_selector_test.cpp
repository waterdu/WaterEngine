#include "runner_reflection_probes.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>
using namespace waterengine::runner;
static void check(bool x,const char* what) {
    if (!x) { std::cerr << what << '\n';std::exit(1); }
}
int main() {
    SceneReflectionProbe west;
    west.min_cm={0,0,0};west.max_cm={100,200,200};west.exit_margin_cm=35;
    SceneReflectionProbe east;
    east.min_cm={100,0,0};east.max_cm={200,200,200};
    const std::array<SceneReflectionProbe,2> p{west,east};
    const auto none=global_reflection_probe;
    auto at=[&](double x,double y,unsigned loaded,std::size_t current) {
        return select_reflection_probe(p,loaded,{x,y,100},current);
    };
    check(at(-1,25,3,none)==none && at(20,25,3,none)==0,"must enter core");
    check(at(100,25,3,none)==0 && at(110,25,3,0)==0,"priority and retained exit margin");
    check(at(135,25,3,0)==0 && at(135.001,25,3,0)==1,"bounded hysteresis");
    check(at(90,25,3,1)==0 && at(102,25,3,0)==0,"higher-priority nested entry");
    check(at(110,25,2,0)==1 && at(20,25,2,none)==none,"unavailable skipped");
    check(at(101,-1,3,none)==none && at(101,-1,3,1)==1,"all three dimensions and margin");
    check(at(241,25,3,1)==none && at(110,25,0,0)==none,"fallback");
    check(at(std::numeric_limits<double>::infinity(),0,3,1)==none,"nonfinite camera");
}
