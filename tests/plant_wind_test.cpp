#include "waterengine/vfx/plant_wind.hpp"
#include <cstdio>
using namespace waterengine::vfx;
int main() {
    const PlantWindInput w{1.f,0.f,.48f,1.6f,0.f,.62f,2.4f};
    const PlantWindPoint root{1.25f,0.f,-3.75f},tip{1.25f,1.6f,-3.75f};
    auto same=[](PlantWindPoint a,PlantWindPoint b){return a==b;};
    const auto a=sample_plant_wind(tip,w,PlantWindProfile::grass);
    const auto b=sample_plant_wind(tip,w,PlantWindProfile::crop);
    if(!same(root,sample_plant_wind(root,w,PlantWindProfile::grass)) ||
       !same(root,sample_plant_wind(root,w,PlantWindProfile::crop)) ||
       same(a,tip)||same(b,tip)||same(a,b)||
       !same(a,sample_plant_wind(tip,w,PlantWindProfile::grass))||
       !same(b,sample_plant_wind(tip,w,PlantWindProfile::crop))||
       !same(tip,sample_plant_wind(tip,w,PlantWindProfile::legacy)))return 1;
    auto off=w;off.amplitude_m=0.f;
    if(!same(tip,sample_plant_wind(tip,off,PlantWindProfile::grass)))return 2;
    for(int i=0;i<124;++i){
     auto at=w;at.time_s=float(i)*.23f;
     for(int x=-7;x<=7;++x)for(int z=-4;z<=4;++z)for(auto p:{PlantWindProfile::grass,PlantWindProfile::crop}){
       const PlantWindPoint q{float(x),1.6f,float(z)}; const auto v=sample_plant_wind(q,at,p);
       if(std::abs(v.x-q.x)>2*w.amplitude_m||std::abs(v.z-q.z)>2*w.amplitude_m||
          v.y>q.y||v.y<q.y*.72f)return 3;
     }
    }
    std::printf("PLANT_WIND_CORE_OK grass_delta=%.4f crop_delta=%.4f\n",a.x-tip.x,b.x-tip.x);
}
