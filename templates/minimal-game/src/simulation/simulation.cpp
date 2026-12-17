#include "minimal/simulation.hpp"

#include <algorithm>
#include <cstdint>

namespace minimal {

Result step(const Config& cfg, const State& state, const waterengine::input::Frame& input) {
    Result out{};
    State next = state;
    ++next.tick;
    if (next.cooldown > 0) --next.cooldown;

    const int64_t delta = int64_t(input.x) * int64_t(cfg.speed_per_tick) / 127;
    const int64_t wanted = int64_t(next.x) + delta;
    next.x = int32_t(std::clamp<int64_t>(wanted, cfg.min_x, cfg.max_x));
    next.vx = next.x - state.x;

    if ((input.pressed & kActionAttack) != 0 && next.cooldown == 0) {
        out.events.push_back(Event{EventKind::Attack});
        next.cooldown = cfg.attack_cooldown;
    }
    out.next = next;
    return out;
}

uint64_t digest(const State& state) {
    uint64_t hash = 1469598103934665603ull;
    auto mix = [&](uint8_t byte) {
        hash ^= byte;
        hash *= 1099511628211ull;
    };
    const uint64_t words[3] = {
        uint64_t(state.tick),
        uint64_t(uint32_t(state.x)) | (uint64_t(uint32_t(state.vx)) << 32),
        uint64_t(state.cooldown),
    };
    for (uint64_t w : words) {
        for (int i = 0; i < 8; ++i) mix(uint8_t((w >> (i * 8)) & 0xffu));
    }
    return hash;
}

} // namespace minimal
