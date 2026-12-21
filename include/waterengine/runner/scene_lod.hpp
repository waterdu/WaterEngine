#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace waterengine::runner::scene_lod {

// Pure distance decision for already eligible opaque, static three-tier meshes.
// An initialized State is scoped to one visible instance within one pool. On
// first appearance use the ordinary distance-selected LOD, never a false
// two-draw transition. No timing, rendering, or dependency on an actor's type.
inline constexpr unsigned fade_steps = 32;
struct State { std::uint8_t settled{3}; float entry_dist{}, filtered_dist{}; }; // 3 = unseen / reset
struct Decision {
    std::uint8_t settled{}, near_level{}, far_level{};
    std::uint8_t far_steps{};
    [[nodiscard]] constexpr bool is_blend() const noexcept {
        return near_level != far_level && far_steps != 0 && far_steps != fade_steps;
    }
};
struct Capacity {
    // Charge only the extra level compared to the settled tier. Both limbs
    // still count in the submitted triangles, even where masked fragments
    // later discard. One request, including all its primitives, is atomic.
    std::uint32_t extra_instances{96};
    std::uint64_t extra_triangles{180000};
    std::uint32_t extra_primitives{384};
    [[nodiscard]] constexpr bool reserve(std::uint64_t extra,std::uint32_t primitives=1) noexcept {
        if(!extra_instances||extra>extra_triangles||!primitives||primitives>extra_primitives)return false;
        --extra_instances;
        extra_triangles-=extra;
        extra_primitives-=primitives;
        return true;
    }
};
[[nodiscard]] inline std::uint8_t ordinary(float dist,float first,float second) noexcept {
    return dist<=first?0:dist<=second?1:2;
}
[[nodiscard]] inline Decision pick(State& state, float dist, float first, float second) noexcept {
    if(!std::isfinite(dist)||!std::isfinite(first)||!std::isfinite(second)||
       dist<0||!(first>0)||!(second>first)) {
        state.settled=3;
        const auto stock=ordinary(dist,first,second);
        return {stock,stock,stock,0};
    }
    const float gap=second-first;
    const auto width=[gap](float limit) {
        return std::min(std::min(limit*.14f,2.f),gap*.20f);
    };
    const float h0=width(first),h1=width(second);
    if(state.settled>2) {
        state.settled=ordinary(dist,first,second);
        state.entry_dist=state.filtered_dist=dist;
        return {state.settled,state.settled,state.settled,0};
    }
    // A small symmetric distance band is a deterministic play operator:
    // threshold jitter stops toggling both the dominant tier and the pixel
    // coverage. Strictly monotonic travel only shifts the crossing by 0.18H;
    // it never lerps using a wall-clock or accumulates frame-rate-dependent lag.
    const float dead=.18f*(std::abs(dist-first)<=std::abs(dist-second)?h0:h1);
    state.filtered_dist=std::clamp(state.filtered_dist,dist-dead,dist+dead);
    dist=state.filtered_dist;
    // Hysteresis ends do not overlap. A jump over both bands goes directly to
    // the correct tier; an opposite-direction jitter within the current
    // band never flips which side owns the transition.
    const auto before=state.settled;
    if(dist>=second+h1)state.settled=2;
    else if(dist<=first-h0)state.settled=0;
    else if(state.settled==0 && dist>=first+h0)state.settled=1;
    else if(state.settled==2 && dist<=second-h1)state.settled=1;
    if(before!=state.settled)state.entry_dist=dist;
    auto fit=[&](std::uint8_t near_level,float lo,float hi) {
        if(!(hi-lo>1.0e-5f))return Decision{state.settled,state.settled,state.settled,0};
        const float t=std::clamp((dist-lo)/(hi-lo),0.0f,1.0f);
        const float s=t*t*(3.f-2.f*t);
        const auto d=static_cast<std::uint8_t>(s*float(fade_steps)+.5f);
        if(d==0)return Decision{state.settled,near_level,near_level,0};
        if(d==fade_steps)return Decision{state.settled,std::uint8_t(near_level+1),std::uint8_t(near_level+1),0};
        return Decision{state.settled,near_level,std::uint8_t(near_level+1),d};
    };
    // Keep a single fully opaque tier in the central jitter zone even
    // while its ordinary distance cutoff is crossed. Perform complementary
    // coverage on the outside leading into the actual Schmitt decision.
    if(state.settled==0 && h0>1.0e-5f) return fit(0,std::max(state.entry_dist,first+.2f*h0),first+h0);
    if(state.settled==2 && h1>1.0e-5f) return fit(1,second-h1,std::min(state.entry_dist,second-.2f*h1));
    if(state.settled==1) {
        if(dist<first-.2f*h0 && h0>1.0e-5f) return fit(0,first-h0,std::min(state.entry_dist,first-.2f*h0));
        if(dist>second+.2f*h1 && h1>1.0e-5f) return fit(1,std::max(state.entry_dist,second+.2f*h1),second+h1);
    }
    return {state.settled,state.settled,state.settled,0};
}
}
