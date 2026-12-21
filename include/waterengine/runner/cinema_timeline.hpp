#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace waterengine::runner::cinema {

// Camera and transport math used by the authored director. Source clocks
// use 60Hz ticks. No renderer, Lua, project JSON or clock dependency.
enum class Curve { step, linear, hermite };
enum class InTransition { cut, match_move, fade_through_black };
using Vector3=std::array<float,3>;

struct CameraSample {
    Vector3 eye{0.f,2.f,6.f},target{0.f,1.f,0.f};
    float fov_deg=50.f, focal_mm=28.f, fstop=5.6f,focus_m=4.f,shutter_deg=180.f,exposure_ev=0.f;
    float roll_deg=0.f;
    bool operator==(const CameraSample&)const=default;
};
struct CameraKey { uint32_t tick=0; CameraSample pose{}; };
// XYZ (metres), unwrapped yaw/pitch/roll, uniform scale, and frame of a glTF
// clip. The latter also seeks glTF morph weights and joint channels.
struct ModelKey { uint32_t tick=0; std::array<float,8> values{}; };
struct ShotView {
    uint32_t start=0,end=0,in_ticks=0;
    InTransition transition=InTransition::cut;
    Curve curve=Curve::hermite;
    bool enabled_lens=true;
    std::span<const CameraKey> keys{};
};
struct MarkerRange { uint32_t start=0,end=0; };
struct TimelineSample {
    CameraSample camera{};
    uint32_t tick=0;
    int shot=-1,chapter=-1,phrase=-1;
    float opacity_black=0.f;
    bool enabled_lens=false;
    bool operator==(const TimelineSample&)const=default;
};
inline constexpr std::array<float,13> camera_array(const CameraSample& q) {
    return {q.eye[0],q.eye[1],q.eye[2],q.target[0],q.target[1],q.target[2],
            q.fov_deg,q.focal_mm,q.fstop,q.focus_m,q.shutter_deg,q.exposure_ev,q.roll_deg};
}
inline constexpr CameraSample array_camera(std::array<float,13> a) {
    return {{a[0],a[1],a[2]},{a[3],a[4],a[5]},a[6],a[7],a[8],a[9],a[10],a[11],a[12]};
}
inline float clamp01(float x){return std::clamp(x,0.f,1.f);}
inline float ease(float x){const float s=clamp01(x);return s*s*(3.f-2.f*s);}
inline float h00(float x){return (2*x-3)*x*x+1;}
inline float h10(float x){return ((x-2)*x+1)*x;}
inline float h01(float x){return (-2*x+3)*x*x;}
inline float h11(float x){return (x-1)*x*x;}
inline std::array<float,8> sample_model(std::span<const ModelKey> keys,uint32_t tick,Curve curve){
    if(keys.empty())return {0,0,0,0,0,0,1,0};
    if(tick<=keys.front().tick)return keys.front().values;
    if(tick>=keys.back().tick)return keys.back().values;
    const auto it=std::upper_bound(keys.begin(),keys.end(),tick,
        [](uint32_t t,const ModelKey& k){return t<k.tick;});
    const std::size_t j=it-keys.begin(),i=j-1;
    const auto& a=keys[i].values;
    const auto& b=keys[j].values;
    if(curve==Curve::step)return a;
    const float d=float(keys[j].tick-keys[i].tick),u=float(tick-keys[i].tick)/d;
    std::array<float,8> out{};
    if(curve==Curve::linear){
        for(std::size_t p=0;p<out.size();++p)out[p]=std::lerp(a[p],b[p],u);
    }else{
        const auto pre=i ? i-1u : i;
        const auto post=j+1u<keys.size() ? j+1u : j;
        const float left=d/float(keys[j].tick-keys[pre].tick);
        const float right=d/float(keys[post].tick-keys[i].tick);
        for(std::size_t p=0;p<out.size();++p)out[p]=std::clamp(
            h00(u)*a[p]+h10(u)*(b[p]-keys[pre].values[p])*left+
            h01(u)*b[p]+h11(u)*(keys[post].values[p]-a[p])*right,
            std::min(a[p],b[p]),std::max(a[p],b[p]));
    }
    return out;
}
inline CameraSample safe_camera(CameraSample q) {
    q.fov_deg=std::clamp(q.fov_deg,8.f,120.f);
    q.focal_mm=std::clamp(q.focal_mm,8.f,300.f);
    q.fstop=std::clamp(q.fstop,.8f,32.f);
    q.focus_m=std::clamp(q.focus_m,.05f,1000.f);
    q.shutter_deg=std::clamp(q.shutter_deg,1.f,360.f);
    q.exposure_ev=std::clamp(q.exposure_ev,-8.f,8.f);
    q.roll_deg=std::clamp(q.roll_deg,-18.f,18.f);
    const float dx=q.eye[0]-q.target[0],dy=q.eye[1]-q.target[1],dz=q.eye[2]-q.target[2];
    if(dx*dx+dy*dy+dz*dz<.001f)q.target[2]=q.eye[2]-1.f;
    return q;
}
inline CameraSample sample_track(const ShotView& s,uint32_t local_tick) {
    const auto ks=s.keys;
    if(ks.empty())return {};
    if(local_tick<=ks.front().tick)return safe_camera(ks.front().pose);
    if(local_tick>=ks.back().tick)return safe_camera(ks.back().pose);
    const auto it=std::upper_bound(ks.begin(),ks.end(),local_tick,
        [](uint32_t tick,const CameraKey& key){return tick<key.tick;});
    const size_t right=static_cast<size_t>(it-ks.begin()),left=right-1;
    if(s.curve==Curve::step)return safe_camera(ks[left].pose);
    const auto l=camera_array(ks[left].pose),r=camera_array(ks[right].pose);
    const float len=float(ks[right].tick-ks[left].tick);
    const float u=clamp01(float(local_tick-ks[left].tick)/std::max(1.f,len));
    std::array<float,13> out{};
    if(s.curve==Curve::linear){
        for(size_t i=0;i<out.size();++i)out[i]=std::lerp(l[i],r[i],u);
    }else{
        const size_t prev=left?left-1:left,next=right+1<ks.size()?right+1:right;
        const auto p=camera_array(ks[prev].pose),n=camera_array(ks[next].pose);
        const float slope0=len/float(std::max(1u,ks[right].tick-ks[prev].tick));
        const float slope1=len/float(std::max(1u,ks[next].tick-ks[left].tick));
        for(size_t i=0;i<out.size();++i){
            out[i]=h00(u)*l[i]+h10(u)*(r[i]-p[i])*slope0+
                   h01(u)*r[i]+h11(u)*(n[i]-l[i])*slope1;
            // Keep lens envelopes bounded between authored neighboring values.
            if(i>=6)out[i]=std::clamp(out[i],std::min(l[i],r[i]),std::max(l[i],r[i]));
        }
    }
    return safe_camera(array_camera(out));
}
inline float focus_from_point(const CameraSample& camera,const Vector3& world) {
    const Vector3 axis{camera.target[0]-camera.eye[0],camera.target[1]-camera.eye[1],camera.target[2]-camera.eye[2]};
    const float len=std::sqrt(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
    if(len<.001f)return camera.focus_m;
    const float depth=((world[0]-camera.eye[0])*axis[0]+(world[1]-camera.eye[1])*axis[1]+
                       (world[2]-camera.eye[2])*axis[2])/len;
    return depth>.05f?std::clamp(depth,.05f,1000.f):camera.focus_m;
}
inline int active_marker(std::span<const MarkerRange> marks,uint32_t tick){
    const auto it=std::upper_bound(marks.begin(),marks.end(),tick,
        [](uint32_t t,const MarkerRange& m){return t<m.start;});
    if(it==marks.begin())return -1;
    const auto& m=*(it-1);
    return tick<m.end?int(it-marks.begin()-1):-1;
}
inline TimelineSample sample(std::span<const ShotView> shots,std::span<const MarkerRange> chapters,
         std::span<const MarkerRange> phrases,uint32_t requested,uint32_t duration) {
    TimelineSample out;
    out.tick=std::min(requested,duration);
    if(shots.empty())return out;
    out.chapter=active_marker(chapters,out.tick);
    out.phrase=active_marker(phrases,out.tick);
    const auto it=std::upper_bound(shots.begin(),shots.end(),out.tick,
        [](uint32_t t,const ShotView& s){return t<s.start;});
    const auto index=it==shots.begin()?0u:static_cast<unsigned>(it-shots.begin()-1);
    const auto& cur=shots[index];
    const auto local=out.tick>=cur.start?std::min(out.tick,cur.end)-cur.start:0u;
    out.camera=sample_track(cur,local);
    out.shot=int(index);
    out.enabled_lens=cur.enabled_lens;
    if(index&&cur.in_ticks&&local<cur.in_ticks){
        const auto& old=shots[index-1];
        const float w=ease(float(local)/cur.in_ticks);
        if(cur.transition==InTransition::match_move){
            auto prev=camera_array(sample_track(old,old.end-old.start));
            const auto live=camera_array(out.camera);
            for(size_t i=0;i<prev.size();++i)prev[i]=std::lerp(prev[i],live[i],w);
            out.camera=safe_camera(array_camera(prev));
        }else if(cur.transition==InTransition::fade_through_black){
            out.opacity_black=1.f-w;
        }
    }
    if(index+1<shots.size()){
        const auto& next=shots[index+1];
        if(next.transition==InTransition::fade_through_black&&next.in_ticks&&next.start>out.tick){
            const auto remain=next.start-out.tick;
            if(remain<=next.in_ticks)out.opacity_black=std::max(out.opacity_black,1.f-ease(float(remain)/next.in_ticks));
        }
    }
    return out;
}
} // namespace waterengine::runner::cinema