#pragma once

#include "waterengine/runner/match_module.h"
#include "waterengine/vfx/vfx_runtime.hpp"

#include <array>
#include <cmath>
#include <optional>

namespace waterengine::runner {

// Shared v2 ABI units. The resolver only chooses a rendering point; it never
// derives hit events, modifies game state, or applies seat-dependent signs.
inline constexpr float effect_units_per_meter = 6000.f;
using EffectActorAnchors = std::array<std::optional<vfx::Vec3>,2>;
enum class EffectPositionSource { unavailable, world, socket, target, source };

struct EffectPosition {
    vfx::Vec3 position{};
    EffectPositionSource source = EffectPositionSource::unavailable;
    explicit operator bool() const noexcept { return source!=EffectPositionSource::unavailable; }
};

inline constexpr const char* effect_position_source_name(EffectPositionSource source) noexcept {
    switch (source) {
    case EffectPositionSource::world: return "world";
    case EffectPositionSource::socket: return "socket";
    case EffectPositionSource::target: return "target";
    case EffectPositionSource::source: return "source";
    default: return "missing";
    }
}
inline constexpr vfx::Vec3 effect_frame_anchor(int32_t x,int32_t z,float anchor_height_m) noexcept {
    return {float(x)/effect_units_per_meter,anchor_height_m,float(z)/effect_units_per_meter};
}

// explicit_world_socket must already be a point in meters in the renderer's
// current world transform. A caller is responsible for validating the socket
// and its sampling epoch; a live projectile center is not a confirmed hit point.
// Seat anchors are explicitly estimates; array indices are seat 1/2, not left/right.
inline EffectPosition resolve_effect_position(const we_present_event_v2& event,
        const EffectActorAnchors& seats,std::optional<vfx::Vec3> explicit_world_socket={},
        bool allow_source_fallback=true) noexcept {
    const auto finite=[](const vfx::Vec3& p) noexcept {
        return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
    };
    const auto get_seat=[&](uint32_t seat) -> const vfx::Vec3* {
        if (!seat || seat>seats.size() || !seats[seat-1] || !finite(*seats[seat-1])) return nullptr;
        return &*seats[seat-1];
    };
    if ((event.flags & WE_PRESENT_EVENT_HAS_POSITION)!=0) {
        return {{float(event.x)/effect_units_per_meter,float(event.y)/effect_units_per_meter,
                 float(event.z)/effect_units_per_meter},EffectPositionSource::world};
    }
    if (explicit_world_socket && finite(*explicit_world_socket))
        return {*explicit_world_socket,EffectPositionSource::socket};
    if (const auto p=get_seat(event.target)) return {*p,EffectPositionSource::target};
    if (allow_source_fallback) {
        if (const auto p=get_seat(event.source)) return {*p,EffectPositionSource::source};
    }
    return {};
}

// The live actor line is a visual estimate, not historical blade/bullet velocity.
inline std::optional<float> fallback_effect_yaw(const we_present_event_v2& event,
        const EffectActorAnchors& seats) noexcept {
    if (!event.source || event.source>seats.size() || !event.target ||
        event.target>seats.size() || event.target==event.source ||
        !seats[event.source-1] || !seats[event.target-1]) return {};
    const auto& a=*seats[event.source-1];
    const auto& b=*seats[event.target-1];
    const float x=b.x-a.x,z=b.z-a.z;
    if (!std::isfinite(x)||!std::isfinite(z)||x*x+z*z<.0001f) return {};
    return std::atan2(x,z);
}

} // namespace waterengine::runner