#include "waterengine/runner/projectile_surface_cues.hpp"
#include <cmath>
#include <cstdlib>
using namespace waterengine::runner;
static void check(bool b){if(!b)std::abort();}
int main() {
    static_assert(projectile_visual_row_cm(0,3,55)==0);
    static_assert(projectile_visual_row_cm(3,3,55)==55);
    static_assert(projectile_visual_row_cm(5,3,55)==55);
    static_assert(projectile_visual_row_cm(255,3,55)==165);
    static_assert(projectile_visual_row_cm(7,0,55)==0);
    const ProjectileSurfaceFace floor{{-6000,0,-6000},{6000,0,6000},1,1};
    const ProjectileSurfaceFace wall{{6000,0,-3000},{6000,12000,3000},0,-1};
    auto h=sample_projectile_surface(wall,{0,2000,0},{12000,4000,0},0);
    check(h&&h->point[0]==6000.f&&h->point[1]==3000.f&&h->incidence>.9f);
    check(!sample_projectile_surface(wall,{12000,4000,0},{0,2000,0},0));
    check(!sample_projectile_surface(wall,{0,2000,5000},{12000,4000,5000},0));
    check(!sample_projectile_surface(wall,{0,2000,0},{100,2000,0},1500));
    check(!sample_projectile_surface(floor,{0,600,0},{0,600,0},1500));
    check(!sample_projectile_surface(floor,{0,1600,0},{500,1600,0},1500));
    check(!sample_projectile_surface(floor,{0,-100,0},{500,100,0},1500));
    h=sample_projectile_surface(floor,{0,600,0},{500,600,0},1500);
    check(h&&h->point[0]==500.f&&h->point[1]==0.f&&h->incidence==0.f);
    check(!sample_projectile_skim_pose(floor,{0,600,0},{0,0,0},1500));
    h=sample_projectile_skim_pose(floor,{500,600,0},{100,0,0},1500);
    check(h&&h->point[0]==500.f&&h->point[1]==0.f);
    check(!sample_projectile_skim_pose(floor,{500,1800,0},{100,0,0},1500));
    check(!sample_projectile_skim_pose(wall,{500,600,0},{100,0,0},1500));
    ProjectileSurfaceLedger l;
    ProjectileSurfaceIdentity a{1,10,1,0,1},b{1,10,1,1,1};
    check(l.begin(1,1,1));check(!l.sample(a,40,{0,600,0})->contiguous);
    check(!l.sample(b,40,{0,600,0})->contiguous);
    check(l.begin(1,1,2));auto x=l.sample(a,40,{100,600,0});check(x.has_value());
    check(l.take(x->track,0));check(!l.take(x->track,0));check(l.take(x->track,1));
    auto y=l.sample(b,40,{100,600,0});check(y.has_value());check(l.take(y->track,0));
    check(!l.begin(1,1,2));check(!l.begin(1,1,1));
    check(l.begin(1,1,4));check(!l.sample(a,40,{300,600,0})->contiguous); // forward gap
    check(l.begin(1,1,5));x=l.sample(a,40,{400,600,0});check(x.has_value());
    check((x->consumed&1)!=0);check(!l.take(x->track,0));
    check(l.begin(1,2,4));check(!l.sample(a,40,{100,600,0})->contiguous); // round reset
    check(l.begin(1,2,5));x=l.sample(a,40,{200,600,0});check(x.has_value());
    check(l.take(x->track,0));check(!l.sample(a,40,{400,600,0})); // same service sample
    check(l.begin(1,2,40));check(!l.sample(a,40,{400,600,0})); // expired, no terminal-contact invention
}
