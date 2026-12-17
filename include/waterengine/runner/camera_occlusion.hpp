#pragma once

#include "waterengine/runner/seat_follow.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace waterengine::runner {

struct CameraOcclusionConfig {
    std::vector<std::string> nodes;
    std::array<int,3> heights_cm{25,120,270};
    int fade_percent=95, fade_ms=160, restore_ms=150, release_hold_ms=80;
    int clearance_cm=65;
    bool enabled=true;
};

struct CameraOcclusionBox { CameraPoint min,max; };

inline bool valid_occlusion_box(const CameraOcclusionBox& b) noexcept {
    return std::isfinite(b.min.x) && std::isfinite(b.min.y) && std::isfinite(b.min.z) &&
        std::isfinite(b.max.x) && std::isfinite(b.max.y) && std::isfinite(b.max.z) &&
        b.min.x < b.max.x && b.min.y < b.max.y && b.min.z < b.max.z;
}

// A finite open-ended sight segment against a tight local box. Endpoint-only
// touch at the character is not an obstruction; looking out from inside is.
inline bool sight_intersects_box(CameraPoint from,CameraPoint to,const CameraOcclusionBox& b) noexcept {
    const std::array x{from.x,from.y,from.z}, y{to.x,to.y,to.z};
    const std::array lo{b.min.x,b.min.y,b.min.z}, hi{b.max.x,b.max.y,b.max.z};
    double t0=0., t1=.9995;
    for (std::size_t i=0;i<x.size();++i) {
        if (!std::isfinite(x[i]) || !std::isfinite(y[i])) return false;
        const auto delta=y[i]-x[i];
        if (std::abs(delta)<1e-8) {
            if (x[i]<lo[i] || x[i]>hi[i]) return false;
        } else {
            const auto r=(lo[i]-x[i])/delta,s=(hi[i]-x[i])/delta;
            t0=std::max(t0,std::min(r,s)); t1=std::min(t1,std::max(r,s));
            if (t0>=t1) return false;
        }
    }
    return from.x!=to.x || from.y!=to.y || from.z!=to.z;
}

struct CameraOcclusionFade {
    double value{}, remaining_hold{};
    bool blocked=false;

    double update(const CameraOcclusionConfig& cfg,bool obstructed,bool eye_inside,double dt) noexcept {
        if (!std::isfinite(dt) || dt<=0.) return value;
        dt=std::min(dt,.1);
        blocked=obstructed || eye_inside;
        if (blocked) remaining_hold=cfg.release_hold_ms*.001;
        else remaining_hold=std::max(0.,remaining_hold-dt);
        // During the hysteresis window keep the current state, rather than
        // pushing a receding thin obstruction all the way to the fade target.
        if (!blocked && remaining_hold>0.) return value;
        const auto target=eye_inside ? 1. : obstructed ? cfg.fade_percent*.01 : 0.;
        const auto speed=1000./std::max(1,blocked?cfg.fade_ms:cfg.restore_ms);
        const auto step=dt*speed*(eye_inside?4.:1.);
        value+=std::clamp(target-value,-step,step);
        if (std::abs(value)<1e-6) value=0.;
        if (std::abs(value-target)<1e-6) value=target;
        return value;
    }
};
} // namespace waterengine::runner
