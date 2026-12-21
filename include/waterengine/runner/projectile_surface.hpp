#pragma once
#include "waterengine/runner/match_module.h"
#include <algorithm>
#include <cstdint>
#include <iterator>
#include <optional>

namespace waterengine::runner {
static_assert(sizeof(we_projectile_v1)==48 && sizeof(we_match_projectiles_v1)==784 &&
              sizeof(we_match_projectiles_v2)==3088);
template<class Packet>
constexpr bool valid_projectile_frame(const Packet& p,const we_match_frame_v1& f) noexcept {
    if (p.struct_size!=sizeof(p) || p.tick!=f.tick || p.round!=f.round ||
        p.count>std::size(p.live) || (f.phase!=WE_MATCH_FIGHTING && p.count)) return false;
    const auto bounded=[](int32_t a,int32_t max){return a>=-max && a<=max;};
    for (uint32_t i=0;i<p.count;++i) {
        const auto& q=p.live[i];
        if (!q.owner || q.owner>2 || !q.skill_slot || q.skill_slot>65535 || !q.sequence ||
            q.member>255 || q.born_tick>p.tick || p.tick>=q.expires_tick ||
            q.expires_tick-q.born_tick>3600 ||
            !bounded(q.x,30'000'000) || !bounded(q.y,30'000'000) || !bounded(q.z,30'000'000) ||
            !bounded(q.vx,600'000) || !bounded(q.vy,600'000) || !bounded(q.vz,600'000)) return false;
        for (uint32_t j=0;j<i;++j) {
            const auto& prev=p.live[j];
            if (prev.owner==q.owner && prev.sequence==q.sequence && prev.born_tick==q.born_tick &&
                prev.member==q.member) return false;
        }
    }
    return true;
}

inline std::optional<we_match_projectiles_v2> read_projectile_frame(
    void* state,const we_match_frame_v1& frame,we_match_read_projectiles_v2 read_v2,
    we_match_read_projectiles_v1 read_v1) noexcept {
    if (!state || (!read_v2 && !read_v1)) return {};
    we_match_projectiles_v2 out{};
    out.struct_size=sizeof(out);
    if (read_v2) {
        if (read_v2(state,&out) || !valid_projectile_frame(out,frame)) return {};
    } else {
        we_match_projectiles_v1 legacy{};
        legacy.struct_size=sizeof(legacy);
        if (read_v1(state,&legacy) || !valid_projectile_frame(legacy,frame)) return {};
        out.tick=legacy.tick;
        out.round=legacy.round;
        out.count=legacy.count;
        std::copy_n(legacy.live,legacy.count,out.live);
    }
    return out;
}
} // namespace waterengine::runner