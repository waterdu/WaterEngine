#pragma once
#include "waterengine/animation/anim_player.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <span>

namespace waterengine::animation::stage {
inline constexpr uint32_t maximum_tick=216000;
inline constexpr size_t maximum_nodes=256, maximum_clips=32, maximum_rein_points=24;
struct GaitClock {
    uint32_t tick=0;
    int32_t phase_ticks=0;
    uint32_t speed_percent=100;
    uint32_t blend_percent=0;
    uint32_t hold_stride=1;
    bool loop=true;
    bool phase_lock=true;
};
inline std::optional<AnimQuery> gait_query(
    const AnimPlayer& clips,std::size_t base,std::optional<std::size_t> layer,
    GaitClock time,std::span<const float> weights={}) noexcept {
    if(clips.bone_count()==0 || clips.bone_count()>maximum_nodes ||
       clips.clip_count()==0 || clips.clip_count()>maximum_clips ||
       time.tick>maximum_tick || time.phase_ticks<-36000 || time.phase_ticks>36000 ||
       time.speed_percent<25 || time.speed_percent>250 || time.blend_percent>100 ||
       (time.hold_stride!=1 && time.hold_stride!=2 && time.hold_stride!=4 && time.hold_stride!=8) ||
       (!weights.empty() && weights.size()!=clips.bone_count()))return {};
    const auto* a=clips.clip(base);
    if(!a)return {};
    const auto* b=layer?clips.clip(*layer):nullptr;
    if((layer&&!b)||(!b&&time.blend_percent))return {};
    if(std::any_of(weights.begin(),weights.end(),[](float q){return !(q>=0.f && q<=1.f);} ))return {};
    const int64_t stepped=int64_t(time.tick-time.tick%time.hold_stride)+time.phase_ticks;
    const double seconds=double(stepped)*double(time.speed_percent)/6000.;
    const auto playback=time.loop?Playback::Loop:Playback::Hold;
    AnimQuery q;
    q.current_clip=base;q.current_seconds=seconds;q.current_playback=playback;
    if(b && time.blend_percent){
        q.blending=true;
        q.previous_clip=base;q.previous_seconds=seconds;q.previous_playback=playback;
        q.current_clip=*layer;
        q.current_seconds=time.phase_lock && a->duration_seconds>0?seconds*b->duration_seconds/a->duration_seconds:seconds;
        q.blend_alpha=float(time.blend_percent)*.01f;q.bone_weights=weights;
    }
    return q;
}
inline bool make_rein(Vec3 a,Vec3 b,float drop,std::span<Vec3> points) noexcept {
    if(points.size()<2||points.size()>maximum_rein_points||!(drop>=0&&drop<=3.)||
       !std::isfinite(a.x)||!std::isfinite(a.y)||!std::isfinite(a.z)||
       !std::isfinite(b.x)||!std::isfinite(b.y)||!std::isfinite(b.z))return false;
    const double dx=double(b.x)-a.x,dy=double(b.y)-a.y,dz=double(b.z)-a.z;
    const double squared=dx*dx+dy*dy+dz*dz;
    if(squared<1e-5||squared>1600.)return false;
    points.front()=a;points.back()=b;
    for(std::size_t i=1;i+1<points.size();++i) {
        const auto t=float(i)/float(points.size()-1);
        points[i]={std::lerp(a.x,b.x,t),std::lerp(a.y,b.y,t)-4.f*t*(1.f-t)*drop,std::lerp(a.z,b.z,t)};
    }
    return true;
}
}
