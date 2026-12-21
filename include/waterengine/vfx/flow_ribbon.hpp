#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <optional>
#include <string_view>
#include <vector>

namespace waterengine::vfx {
inline constexpr size_t flow_max_presets=16, flow_max_points=128, flow_max_active=8, flow_max_dynamic_points=24;
inline constexpr float flow_max_length_m=500.f;

struct FlowPoint {
    std::array<int,3> cm{};
    int width_cm=32, opacity_percent=100;
    bool operator==(const FlowPoint&) const=default;
};
struct FlowVolume {
    bool enabled=false;
    int layers=2, width_percent=190, opacity_percent=22, noise_percent=55;
    bool operator==(const FlowVolume&) const=default;
};
// Optional bounded participating medium driven by an active cue of this flow
// preset. The engine raymarches a procedural density inside the AABB with
// Beer-Lambert absorption and scene-depth occlusion (volume-fx-v1). Disabled by
// default; omitting the block preserves the additive-shell behaviour.
inline constexpr size_t volume_max_active = 4;
struct FlowLocalVolume {
    bool enabled=false;
    std::array<int,3> min_cm{-400,0,-400}, max_cm{400,200,400};
    int color_rgb=0xff8a3c;
    int emission_percent=300, absorption_percent=60;
    int noise_scale_percent=100, noise_speed_percent=100;
    int steps=24, seed=1;
    int falloff_percent=65, hole_percent=0;
    // volume-fx-v2: optional offline-baked multi-channel field atlas
    // (density/temperature/smoke/velocity) and smoke/self-shadow controls.
    // Empty `field` keeps the legacy procedural volume path.
    std::filesystem::path field;
    int smoke_absorption_percent=0, self_shadow_percent=0;
    // volume-fx-v3: runtime detail erosion / flow deformation on top of the
    // baked field. Zero/100 defaults reproduce the v2 image path.
    int detail_erosion_percent=0, detail_scale_percent=180, detail_speed_percent=100;
    int warp_percent=0, swirl_percent=0, core_power_percent=100;
    bool operator==(const FlowLocalVolume&) const=default;
    bool valid() const {
        for(int i=0;i<3;++i) {
            if(min_cm[i] < -100000 || max_cm[i] > 100000 || max_cm[i] <= min_cm[i]) return false;
        }
        return color_rgb>=0 && color_rgb<=0xffffff && emission_percent>=0 && emission_percent<=4000 &&
            absorption_percent>=0 && absorption_percent<=400 && noise_scale_percent>=10 && noise_scale_percent<=1000 &&
            noise_speed_percent>=0 && noise_speed_percent<=1000 && steps>=8 && steps<=64 &&
            seed>=0 && seed<=999 && falloff_percent>=5 && falloff_percent<=95 &&
            hole_percent>=0 && hole_percent<=80 && smoke_absorption_percent>=0 &&
            smoke_absorption_percent<=400 && self_shadow_percent>=0 && self_shadow_percent<=100 &&
            detail_erosion_percent>=0 && detail_erosion_percent<=100 &&
            detail_scale_percent>=25 && detail_scale_percent<=800 &&
            detail_speed_percent>=0 && detail_speed_percent<=400 &&
            warp_percent>=0 && warp_percent<=200 && swirl_percent>=0 && swirl_percent<=300 &&
            core_power_percent>=25 && core_power_percent<=300;
    }
};
struct FlowRibbon {
    std::vector<FlowPoint> points;
    int rgb=0xff8429, pulse_rgb=0xffd6a2;
    int opacity_percent=70, edge_percent=55;
    int glow_percent=160, pulse_glow_percent=700;
    int speed_cm_sec=180, pulse_width_cm=52;
    bool loop=false;
    FlowVolume volume{};
    FlowLocalVolume local_volume{};
};
struct FlowRibbonCue {
    std::string preset;
    uint32_t tick{};
    float tail{}, head{1.f}, gain{1.f};
    std::optional<float> speed_m_sec, phase;
    std::vector<FlowPoint> points;
    bool operator==(const FlowRibbonCue&) const = default;
};
inline bool valid_flow_id(std::string_view s) {
    return !s.empty() && s.size()<=48 && std::all_of(s.begin(),s.end(),[](unsigned char c){
        return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='-';
    });
}
using FlowVec=std::array<float,3>;
struct FlowVertex { FlowVec pos; std::array<float,2> uv; std::array<float,2> local; };
struct FlowMesh {
    std::vector<FlowVertex> vertices;
    std::vector<uint16_t> indices;
    float length_m{};
};
namespace flow_detail {
inline FlowVec plus(FlowVec a,FlowVec b){for(int i=0;i<3;++i)a[i]+=b[i];return a;}
inline FlowVec minus(FlowVec a,FlowVec b){for(int i=0;i<3;++i)a[i]-=b[i];return a;}
inline FlowVec mul(FlowVec a,float m){for(auto& q:a)q*=m;return a;}
inline float dot(FlowVec a,FlowVec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline FlowVec cross(FlowVec a,FlowVec b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline float length(FlowVec a){return std::sqrt(dot(a,a));}
inline FlowVec norm(FlowVec a){return mul(a,1.f/std::max(0.000001f,length(a)));}
inline FlowVec metres(const FlowPoint& p){return mul({float(p.cm[0]),float(p.cm[1]),float(p.cm[2])},.01f);}
}
inline std::string_view validate_flow_path(const std::vector<FlowPoint>& ps) {
    if(ps.size()<2||ps.size()>flow_max_points)return "requires 2..128 points";
    double total=0;
    for(size_t i=0;i<ps.size();++i){
        const auto& a=ps[i];
        if(std::any_of(a.cm.begin(),a.cm.end(),[](int x){return x < -100000 || x > 100000;}) ||
            a.width_cm<1 || a.width_cm>1000 || a.opacity_percent<0 || a.opacity_percent>100)
            return "point outside coordinate, width or opacity range";
        if(i){
            const auto& prev=ps[i-1].cm;
            const double x=a.cm[0]-prev[0],y=a.cm[1]-prev[1],z=a.cm[2]-prev[2];
            const double dist=std::sqrt(x*x+y*y+z*z)*.01;
            if(dist<.01)return "consecutive points must differ";
            total+=dist;
        }
    }
    if(total>flow_max_length_m)return "path length exceeds 500 metres";
    return {};
}
inline FlowMesh build_flow_mesh(const FlowRibbon& d) {
    using namespace flow_detail;
    FlowMesh m;
    if(!validate_flow_path(d.points).empty())return m;
    const auto n=d.points.size();
    std::vector<FlowVec> pts,dirs;
    std::vector<float> dist;
    pts.reserve(n);dirs.reserve(n-1);dist.reserve(n);
    for(const auto& p:d.points)pts.push_back(metres(p));
    dist.push_back(0);
    for(size_t i=1;i<n;++i){
        const auto v=minus(pts[i],pts[i-1]);
        dirs.push_back(norm(v));dist.push_back(dist.back()+length(v));
    }
    m.length_m=dist.back();
    m.vertices.reserve(n*4);m.indices.reserve((n-1)*12);
    FlowVec axis{};
    for(size_t i=0;i<n;++i){
        const auto f=dirs[std::min(i,n-2)];
        auto tangent=i==0?f:norm(plus(dirs[i-1],f));
        if(length(tangent)<.5f)tangent=f;
        if(i)axis=minus(axis,mul(tangent,dot(axis,tangent)));
        if(length(axis)<.001f){
            const FlowVec ref=std::abs(tangent[1])<.88f?FlowVec{0,1,0}:FlowVec{0,0,1};
            axis=cross(tangent,ref);
        }
        axis=norm(axis);
        const auto other=norm(cross(tangent,axis));
        for(auto rail:{axis,other})for(int side=0;side<2;++side){
            const auto& style=d.points[i];
            m.vertices.push_back({plus(pts[i],mul(rail,(side?1.f:-1.f)*.005f*float(style.width_cm))),
                {dist[i]/m.length_m,float(side)},{style.opacity_percent*.01f,0.f}});
        }
        if(i)for(uint16_t j:{uint16_t(0),uint16_t(2)}){
            const auto k=uint16_t(4u*(i-1)+j);
            for(uint16_t q:{k,uint16_t(k+4),uint16_t(k+1),uint16_t(k+1),uint16_t(k+4),uint16_t(k+5)})
                m.indices.push_back(q);
        }
    }
    return m;
}
// Optional volumetric shell mesh: three crossed soft strips around the same
// path. Additive shells widen per layer (caller passes the layer's scale).
// Disabled by default; only rendered when presentation.json opts into `volume`.
inline FlowMesh build_flow_volume_mesh(const FlowRibbon& d, float width_scale) {
    using namespace flow_detail;
    FlowMesh m;
    if(!validate_flow_path(d.points).empty())return m;
    const auto n=d.points.size();
    std::vector<FlowVec> pts,dirs;
    std::vector<float> dist;
    pts.reserve(n);dirs.reserve(n-1);dist.push_back(0);
    for(const auto& p:d.points)pts.push_back(metres(p));
    for(size_t i=1;i<n;++i){
        const auto v=minus(pts[i],pts[i-1]);
        dirs.push_back(norm(v));dist.push_back(dist.back()+length(v));
    }
    m.length_m=dist.back();
    m.vertices.reserve(n*6);m.indices.reserve((n-1)*18);
    FlowVec axis{};
    for(size_t i=0;i<n;++i){
        const auto f=dirs[std::min(i,n-2)];
        auto tangent=i==0?f:norm(plus(dirs[i-1],f));
        if(length(tangent)<.5f)tangent=f;
        if(i)axis=minus(axis,mul(tangent,dot(axis,tangent)));
        if(length(axis)<.001f){
            const FlowVec ref=std::abs(tangent[1])<.88f?FlowVec{0,1,0}:FlowVec{0,0,1};
            axis=cross(tangent,ref);
        }
        axis=norm(axis);
        const auto other=norm(cross(tangent,axis));
        for(int k=0;k<3;++k){
            const float a=float(k)*1.0471975512f;
            const auto rail=norm(plus(mul(axis,std::cos(a)),mul(other,std::sin(a))));
            for(int side=0;side<2;++side){
                const auto& style=d.points[i];
                m.vertices.push_back({plus(pts[i],mul(rail,(side?1.f:-1.f)*.005f*float(style.width_cm)*width_scale)),
                    {dist[i]/m.length_m,float(side)},{style.opacity_percent*.01f,float(k)}});
            }
        }
        if(i)for(int k=0;k<3;++k){
            const uint16_t a=uint16_t(6u*(i-1)+2u*k),b=uint16_t(a+1),c=uint16_t(a+6),d2=uint16_t(a+7);
            for(uint16_t q:{a,c,b,b,c,d2})m.indices.push_back(q);
        }
    }
    return m;
}
// One absolute 60 Hz sample, no accumulated renderer state. No dependence on cadence.
inline float flow_phase(const FlowRibbon& d,float length_m,uint32_t tick,std::optional<float> speed_m_sec={}) {
    if(length_m<.0001f)return 0.f;
    const double v=speed_m_sec ? double(*speed_m_sec) : double(d.speed_cm_sec)*.01;
    double u=(v<0.0?1.0:0.0)+v*(double(tick)/60.0)/length_m;
    if(d.loop){u-=std::floor(u);return float(u);}
    return float(std::clamp(u,0.0,1.0));
}
}
