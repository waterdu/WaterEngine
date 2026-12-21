#pragma once
#include "waterengine/runner/cinema_timeline.hpp"

namespace waterengine::runner::cinema {
struct LookOffset {
    float yaw_deg{}, pitch_deg{}, pan_m{}, zoom=1.f;
    bool operator==(const LookOffset&)const=default;
};
inline Vector3 add(Vector3 a,Vector3 b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
inline Vector3 diff(Vector3 a,Vector3 b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline Vector3 times(Vector3 a,float k){return {a[0]*k,a[1]*k,a[2]*k};}
inline Vector3 cross(Vector3 a,Vector3 b){
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline float length(Vector3 a){return std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);}
inline Vector3 normalized(Vector3 a){
    const float n=length(a);
    return n>.0001f?times(a,1.f/n):Vector3{0.f,0.f,-1.f};
}
inline LookOffset look_bounds(LookOffset k){
    return {std::clamp(k.yaw_deg,-50.f,50.f),std::clamp(k.pitch_deg,-30.f,30.f),
            std::clamp(k.pan_m,-2.f,2.f),std::clamp(k.zoom,1.f,2.5f)};
}
// Pointer gestures are presentation-only. No input or time source is pulled
// here; the author/replay clock supplies the query and exact offset.
inline CameraSample apply_look(CameraSample c,LookOffset raw){
    const auto q=look_bounds(raw);
    if(q==LookOffset{})return c;
    constexpr float radians=.01745329252f;
    const auto look=diff(c.target,c.eye);
    const float distance=std::max(.05f,length(look));
    const auto front=normalized(look);
    const auto axis=std::abs(front[1])>.995f?Vector3{0.f,0.f,1.f}:Vector3{0.f,1.f,0.f};
    const auto right=normalized(cross(front,axis));
    const auto up=normalized(cross(right,front));
    const auto y=q.yaw_deg*radians,p=q.pitch_deg*radians;
    const auto yaw=add(times(front,std::cos(y)),times(right,std::sin(y)));
    const auto aim=normalized(add(times(yaw,std::cos(p)),times(up,std::sin(p))));
    c.eye=add(c.eye,times(right,q.pan_m));
    c.target=add(c.eye,times(aim,distance));
    c.fov_deg=std::clamp(c.fov_deg/q.zoom,18.f,90.f);
    return c;
}
}
