#include "waterengine/runner/camera_occlusion.hpp"
#include <cmath>
#include <iostream>
#include <limits>
using namespace waterengine::runner;

int main() {
    const CameraOcclusionBox column{{-1,-1,-1},{1,4,1}}, behind{{-1,-1,5},{1,4,8}};
    if (!valid_occlusion_box(column) || valid_occlusion_box({{1,1,1},{0,0,0}})) return 1;
    if (!sight_intersects_box({0,2,-8},{0,3,4},column) ||
        sight_intersects_box({0,2,-8},{0,3,4},behind)) return 2;
    if (sight_intersects_box({1.01,2,-8},{1.01,3,4},column) ||
        sight_intersects_box({0,5,-8},{0,5,4},column) ||
        sight_intersects_box({0,2,-8},{0,2,-1},column)) return 3;
    if (!sight_intersects_box({0,0,0},{0,3,4},column) ||
        sight_intersects_box({0,2,0},{0,2,0},column) ||
        sight_intersects_box({0,2,-8},{0,std::numeric_limits<double>::infinity(),4},column)) return 4;
    CameraOcclusionConfig config;
    CameraOcclusionFade a,b;
    constexpr double dt=1./60.;
    for(int step=0;step<12;++step) {
        a.update(config,true,false,dt);
        b.update(config,false,false,dt);
    }
    if (std::abs(a.value-.95)>1e-6 || b.value!=0 || !a.blocked || b.blocked) return 5;
    const auto persisted=a.update(config,false,false,dt);
    if (std::abs(persisted-.95)>1e-6 || a.blocked) return 6;
    a.update(config,true,false,dt);
    if (std::abs(a.value-.95)>1e-5) return 7;
    for (int step=0;step<14;++step) a.update(config,false,false,dt);
    if (a.value!=0 || a.blocked || b.value!=0) return 8;
    for (int step=0;step<3;++step) b.update(config,false,true,dt);
    if (b.value!=1.0 || !b.blocked || a.value!=0) return 9;
    std::cout<<"CAMERA_OCCLUSION_CPU_OK\n";
}
