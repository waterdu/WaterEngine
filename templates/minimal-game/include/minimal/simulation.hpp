#pragma once

#include "minimal/input.hpp"

#include <cstdint>
#include <vector>

namespace minimal {

struct Config {
    int32_t min_x = -60000;
    int32_t max_x = 60000;
    int32_t speed_per_tick = 1500;
    uint8_t attack_cooldown = 6;
};

enum class EventKind : uint8_t { Attack };

struct Event {
    EventKind kind = EventKind::Attack;
    bool operator==(const Event&) const = default;
};

struct State {
    uint32_t tick = 0;
    int32_t x = 0;
    int32_t vx = 0;
    uint8_t cooldown = 0;
    bool operator==(const State&) const = default;
};

struct Result {
    State next{};
    std::vector<Event> events;
};

Result step(const Config& cfg, const State& state, const waterengine::input::Frame& input);
uint64_t digest(const State& state);

} // namespace minimal
