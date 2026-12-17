#pragma once
#include "waterengine/runner/match_module.h"
#include <array>
#include <optional>
#include <string_view>

namespace waterengine::runner {
static_assert(sizeof(we_actor_motion_v1)==24 && sizeof(we_match_motion_v1)==64);
inline constexpr std::array<std::string_view,WE_MOTION_COUNT> locomotion_keys{
    "unknown","idle","walk","run","jump_start","air","land","back_walk","back_run","flight"
};
inline bool valid_motion_frame(const we_match_motion_v1& motion,const we_match_frame_v1& frame) noexcept {
    if (motion.struct_size!=sizeof(motion) || motion.tick!=frame.tick || motion.round!=frame.round ||
        motion.reserved) return false;
    for (const auto& a : motion.actors) {
        if (a.flags & ~(WE_MOTION_HAS_HEIGHT|WE_MOTION_HAS_LOCOMOTION|WE_MOTION_GROUNDED|WE_MOTION_HAS_FACING))
            return false;
        if ((a.flags&WE_MOTION_HAS_HEIGHT) && (a.y < -60000000 || a.y > 60000000)) return false;
        if ((a.flags&WE_MOTION_HAS_FACING) && (a.yaw_centidegrees < -18000 || a.yaw_centidegrees > 18000)) return false;
        if ((a.flags&WE_MOTION_HAS_LOCOMOTION) ?
            (a.locomotion==WE_MOTION_UNKNOWN || a.locomotion>=WE_MOTION_COUNT || a.motion_tick>frame.tick) :
            (a.locomotion!=WE_MOTION_UNKNOWN || (a.flags&WE_MOTION_GROUNDED))) return false;
    }
    return true;
}
inline constexpr uint32_t render_locomotion(uint32_t pose,const we_actor_motion_v1* actor) noexcept {
    if (!actor || (pose!=WE_POSE_IDLE && pose!=WE_POSE_WALK) ||
        !(actor->flags&WE_MOTION_HAS_LOCOMOTION) ||
        actor->locomotion==WE_MOTION_UNKNOWN || actor->locomotion>=WE_MOTION_COUNT) return WE_MOTION_UNKNOWN;
    return actor->locomotion;
}
inline constexpr std::optional<uint32_t> read_action_age(const we_match_visual_v1* visual,
        size_t seat,uint32_t render_pose,const we_match_frame_v1& frame) noexcept {
    if (!visual || seat>=2 || frame.phase!=WE_MATCH_FIGHTING || render_pose==WE_POSE_IDLE ||
        render_pose==WE_POSE_WALK || render_pose==WE_POSE_KO ||
        !((visual->flags[seat])&WE_VISUAL_ACTION_TICK_AUTHORITATIVE) || visual->action_tick[seat]>frame.tick) return {};
    return visual->action_tick[seat];
}
} // namespace waterengine::runner
