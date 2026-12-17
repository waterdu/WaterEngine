#pragma once
#include "waterengine/runner/match_module.h"

namespace waterengine::runner {
static_assert(sizeof(we_actor_melee_v1)==68 && sizeof(we_match_melee_v1)==152);

constexpr bool valid_melee_frame(const we_match_melee_v1& melee,const we_match_frame_v1& frame) noexcept {
    if (melee.struct_size!=sizeof(melee) || melee.tick!=frame.tick || melee.round!=frame.round ||
            melee.reserved) return false;
    for (const auto& a:melee.actors) {
        if (!a.flags) continue;
        if (frame.phase!=WE_MATCH_FIGHTING || !(a.flags&WE_MELEE_HAS_PRISM) ||
                (a.flags&~(WE_MELEE_HAS_PRISM|WE_MELEE_ACTIVE)) || !a.action_slot ||
                a.action_slot>65535 || a.action_tick>frame.tick ||
                a.active_from>=a.active_until || a.active_until>3600 ||
                (a.sides!=4 && a.sides!=6 && a.sides!=8 && a.sides!=12)) return false;
        if ((a.flags&WE_MELEE_ACTIVE) &&
                (a.action_tick<a.active_from || a.action_tick>=a.active_until)) return false;
        if (a.radius_x<1 || a.radius_z<1 || a.half_height_y<1 ||
                a.radius_x>60000 || a.radius_z>60000 || a.half_height_y>60000) return false;
        const auto center=[](int32_t v){ return v>=-60000000 && v<=60000000; };
        const auto q14=[](int32_t v){ return v>=-16384 && v<=16384; };
        if (!center(a.x) || !center(a.y) || !center(a.z) ||
                !q14(a.qx) || !q14(a.qy) || !q14(a.qz) || !q14(a.qw) ||
                !(a.qx || a.qy || a.qz || a.qw)) return false;
    }
    return true;
}

// Join only snapshots from this actor's exact clock/source, never another action
// on the same seat or an old match after scene reset.
constexpr bool active_melee_surface(const we_actor_melee_v1& a,const we_match_visual_v1& pose,
                                     unsigned seat,uint32_t slot) noexcept {
    return seat<2 && (a.flags&WE_MELEE_ACTIVE) &&
        (pose.flags[seat]&WE_VISUAL_ACTION_TICK_AUTHORITATIVE) &&
        a.action_slot==slot && a.action_serial==pose.action_serial[seat] &&
        a.action_tick==pose.action_tick[seat];
}
} // namespace waterengine::runner
