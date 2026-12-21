#include "waterengine/vfx/debris_emission.hpp"

namespace waterengine::vfx {
DebrisDrawSpan debris_draw_span(const DebrisEmission& e, uint64_t tick) noexcept {
    if (!e.enabled || !valid_debris_emission(e) || tick < e.start_tick) return {};
    const uint64_t t = tick - e.start_tick;
    if (t >= uint64_t(e.lifetime_ticks) + e.spread_ticks) return {};
    if (!e.spread_ticks) return {0, e.count};
    const auto bound = [&](uint64_t birth) -> uint32_t {
        return birth >= e.spread_ticks ? e.count :
            uint32_t((birth * e.count + e.spread_ticks - 1) / e.spread_ticks);
    };
    const auto first = t < e.lifetime_ticks ? 0 : bound(t - e.lifetime_ticks + 1);
    const auto end = bound(t + 1);
    return first == end ? DebrisDrawSpan{} : DebrisDrawSpan{first, end - first};
}

constexpr uint32_t debris_mix(uint32_t x) noexcept {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15;
    x *= 0x846ca68bU; return x ^ (x >> 16);
}
constexpr float debris_unit(uint32_t seed, uint32_t id, uint32_t channel) noexcept {
    return float(debris_mix(seed ^ (id * 0x9e3779b9U) ^ (channel * 0x85ebca6bU)) >> 8) / 16777216.f;
}
DebrisInitial debris_initial(const DebrisEmission& e, uint32_t id) noexcept {
    if (!e.enabled || !valid_debris_emission(e) || id >= e.count) return {};
    constexpr float deg = 6.28318530718f;
    const auto u = [&](uint32_t n) { return debris_unit(e.seed, id, n); };
    const float spread = float(e.spread_cm) * .01f;
    const float speed = float(e.speed_cm_s) * .01f;
    const float size = float(e.size_cm) * .01f;
    return {{spread * (u(1)*2.f-1.f), .02f + spread * .20f * u(2), spread * (u(3)*2.f-1.f),
                float(debris_birth(e,id))},
            {speed * (u(4)*2.f-1.f), speed * (.25f+.75f*u(5)), speed * (u(6)*2.f-1.f),
                size * (.45f+1.10f*u(7))},
            {deg*u(8), (u(9)*2.f-1.f)*10.f, deg*u(10), u(11)}};
}
size_t write_debris_initial(const DebrisEmission& e, std::span<DebrisInitial> dst) noexcept {
    // Strictly no per-particle writes on disable, invalid configuration, or a short caller buffer.
    if (!e.enabled || !valid_debris_emission(e) || dst.size() < e.count) return 0;
    for (uint32_t i=0; i<e.count; ++i) dst[i] = debris_initial(e,i);
    return e.count;
}
} // namespace waterengine::vfx
