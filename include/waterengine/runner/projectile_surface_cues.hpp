#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace waterengine::runner {
using SurfacePoint=std::array<int32_t,3>;
[[nodiscard]] constexpr int projectile_visual_row_cm(unsigned member,int columns,int rise) noexcept {
    return columns>0 ? int(std::min(3u,member/unsigned(columns)))*rise : 0;
}
inline constexpr unsigned projectile_surface_limit=8, projectile_surface_tracks=128;
struct ProjectileSurfaceFace {
    SurfacePoint lo{},hi{}; // native position units (6000/m), one zero extent
    uint8_t axis{};
    int8_t normal=1;
};
struct ProjectileSurfaceContact {
    std::array<float,3> point{}; // measured projection on the authored rectangle, native units
    float incidence{};         // perpendicular speed / full speed, squared: 0 glancing, 1 perpendicular
};
[[nodiscard]] inline std::optional<ProjectileSurfaceContact> sample_projectile_surface(
    const ProjectileSurfaceFace& face,const SurfacePoint& before,const SurfacePoint& after,
    int32_t skim) noexcept {
    if(face.axis>=3 || (face.normal!=1&&face.normal!=-1) || skim<0) return {};
    const auto axis=face.axis;
    const auto plane=face.lo[axis];
    const auto a=double(face.normal)*(double(before[axis])-plane);
    const auto b=double(face.normal)*(double(after[axis])-plane);
    double t=0.;
    if(!skim) {
        if(!(a>0. && b<=0.)) return {};
        t=a/(a-b);
    } else {
        // A floor skim is not a crossing and cannot attach from under the mesh.
        if(axis!=1 || face.normal!=1 || b<0. || b>skim || a<0.) return {};
        const double x=double(after[0])-before[0],z=double(after[2])-before[2];
        if(x*x+z*z<3600.) return {}; // require >=1 cm lateral motion
        t=a>skim ? (a-skim)/(a-b) : 1.;
    }
    ProjectileSurfaceContact hit{};
    double square_speed=0.;
    for(unsigned i=0;i<3;++i) {
        const auto d=double(after[i])-before[i];
        square_speed+=d*d;
        const auto at=i==axis ? double(plane) : double(before[i])+t*d;
        if(at<face.lo[i] || at>face.hi[i]) return {};
        hit.point[i]=float(at);
    }
    hit.incidence=square_speed>0. ? float((a-b)*(a-b)/square_speed) : 0.f;
    return hit;
}
// A near-floor visual cue may use the current validated position and native
// velocity without reconstructing a path across missing displayed ticks.
[[nodiscard]] inline std::optional<ProjectileSurfaceContact> sample_projectile_skim_pose(
    const ProjectileSurfaceFace& face,const SurfacePoint& position,const SurfacePoint& velocity,
    int32_t skim) noexcept {
    if(face.axis!=1 || face.normal!=1 || skim<=0) return {};
    const auto d=int64_t(position[1])-face.lo[1];
    if(d<0 || d>skim || position[0]<face.lo[0] || position[0]>face.hi[0] ||
       position[2]<face.lo[2] || position[2]>face.hi[2] ||
       double(velocity[0])*velocity[0]+double(velocity[2])*velocity[2]<3600.) return {};
    return ProjectileSurfaceContact{{float(position[0]),float(face.lo[1]),float(position[2])},0.f};
}
struct ProjectileSurfaceIdentity {
    uint32_t owner{},slot{},sequence{},member{},born{};
    bool operator==(const ProjectileSurfaceIdentity&) const noexcept = default;
};
class ProjectileSurfaceLedger {
    struct Track {
        ProjectileSurfaceIdentity id{};
        SurfacePoint center{};
        uint32_t tick{},expires{};
        uint8_t consumed{};
    };
public:
    struct Step {
        unsigned track{};
        SurfacePoint before{};
        uint8_t consumed{};
        bool contiguous{};
    };
    [[nodiscard]] bool begin(uint32_t generation,uint32_t round,uint32_t tick) noexcept {
        if(!initialized_ || generation_!=generation || round_!=round) {
            *this={}; generation_=generation;round_=round;initialized_=true;tick_=tick;return true;
        }
        if(tick<=tick_) return false;
        tick_=tick; return true;
    }
    [[nodiscard]] std::optional<Step> sample(ProjectileSurfaceIdentity id,uint32_t expires,
                  SurfacePoint center) noexcept {
        if(!initialized_ || !id.owner || !id.slot || !id.sequence ||
           id.born>tick_ || expires<=tick_) return {};
        auto free=tracks_.end();
        for(auto it=tracks_.begin();it!=tracks_.end();++it) {
            if(it->expires<=tick_) {if(free==tracks_.end()) free=it;continue;}
            if(it->id!=id) continue;
            if(it->tick==tick_) return {}; // invalid duplicate in same provider frame
            const auto before=it->center;
            const auto consecutive=tick_-it->tick==1;
            it->center=center; it->tick=tick_;
            return Step{unsigned(it-tracks_.begin()),before,it->consumed,consecutive};
        }
        if(free==tracks_.end()) return {};
        *free={id,center,tick_,expires,0};
        return Step{unsigned(free-tracks_.begin()),center,0,false};
    }
    [[nodiscard]] bool take(unsigned track,unsigned face) noexcept {
        if(track>=tracks_.size()||face>=projectile_surface_limit) return false;
        auto& s=tracks_[track]; const uint8_t bit=uint8_t(1u<<face);
        if(!initialized_ || !s.id.owner || s.tick!=tick_ || s.consumed&bit) return false;
        s.consumed|=bit;return true;
    }
private:
    std::array<Track,projectile_surface_tracks> tracks_{};
    uint32_t generation_{},round_{},tick_{};
    bool initialized_{};
};
} // namespace waterengine::runner
