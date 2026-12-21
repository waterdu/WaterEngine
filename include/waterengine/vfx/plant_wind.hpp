#pragma once
#include <algorithm>
#include <cmath>

namespace waterengine::vfx {

// Shared reference for the authored grass/crop vertex variants; no platform,
// script, physics, camera state or wall clock. Heights and displacement are m.
enum class PlantWindProfile { legacy, grass, crop };
struct PlantWindPoint {
    float x{},y{},z{};
    constexpr bool operator==(const PlantWindPoint&)const=default;
};
struct PlantWindInput {
    float dir_x=0.f,dir_z=1.f,amplitude_m=0.f,height_m=1.f,ground_y_m=0.f,gust=.35f,time_s=0.f;
};
inline float plant_smooth(float a,float b,float x) {
    const float u=std::clamp((x-a)/(b-a),0.f,1.f);
    return u*u*(3.f-2.f*u);
}
inline PlantWindPoint sample_plant_wind(PlantWindPoint p,PlantWindInput w,PlantWindProfile profile) {
    if(profile==PlantWindProfile::legacy||w.amplitude_m<=0.f||p.y<=w.ground_y_m)return p;
    const float h=std::max(.10f,w.height_m),len=std::hypot(w.dir_x,w.dir_z);
    const float dx=len>.0001f?w.dir_x/len:0.f,dz=len>.0001f?w.dir_z/len:1.f;
    const float local=p.y-w.ground_y_m;
    const float root=std::clamp(local/h,0.f,1.f), along=p.x*dx+p.z*dz, across=-p.x*dz+p.z*dx;
    const float k=w.time_s*.22f-along*.092f;
    const float f=k-std::floor(k);
    const float edge=plant_smooth(0.f,.12f,f)*(1.f-plant_smooth(.19f,.47f,f));
    const bool crop=profile==PlantWindProfile::crop;
    const float phase=w.time_s*(crop?2.10f:3.35f)-along*(crop?1.18f:1.85f)+
                      (crop?.27f:.62f)*std::sin(across*(crop?.46f:1.17f));
    const float strength=w.amplitude_m*root*root;
    const float forward=strength*(.36f+w.gust*edge*.74f+
                                 (crop?.54f:.44f)*std::sin(phase));
    const float lateral=strength*(crop?.14f:.31f)*std::sin(phase*1.74f+across*.61f);
    const float sag=std::min(local*.28f,(forward*forward+lateral*lateral)*(crop?.47f:.31f)/h);
    return {p.x+dx*forward-dz*lateral,p.y-sag,p.z+dz*forward+dx*lateral};
}
} // namespace waterengine::vfx
