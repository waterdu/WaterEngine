#pragma once

#include "waterengine/input_frame.hpp"
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace waterengine::move {
using Bytes = std::vector<uint8_t>;
inline constexpr uint16_t hz = 60;
inline constexpr uint32_t last_tick = 0xfffffffeu;

using Input = input::Frame;
inline constexpr uint16_t button_mask = 0x0fff;
using Inputs = std::array<Input, 2>;

struct Config {
    uint32_t stage = 1;
    int32_t min_x = -60000, max_x = 60000, min_z = -60000, max_z = 60000;
    uint32_t speed = 500, body_radius{}, melee_radius{}, shot_radius{};
};
struct Buffer {
    uint8_t bit{};
    int8_t x{}, z{};
    uint8_t age{};
};
struct Player {
    int32_t x{}, y{}, z{}, vx{}, vz{};
    int8_t facing = 1;
    uint32_t hp = 10000, max_hp = 10000, mana = 1000, max_mana = 1000;
    uint16_t rate = 10000;
    uint8_t limit{};
    Input previous;
    std::optional<Buffer> buffer;
};
struct State {
    uint64_t match = 1;
    uint32_t tick{}, rng = 1;
    std::array<Player, 2> players;
};
struct Frame {
    Inputs inputs;
    uint64_t state_digest{}, event_digest{};
};
struct Replay {
    Config config;
    State initial;
    std::vector<Frame> frames;
};

// Invalid data throws before the supplied state can change.
uint32_t draw(uint32_t& rng);
void validate_inputs(uint32_t tick, const Inputs& previous, const Inputs& current);
State step(const Config&, const State&, const Inputs&);
uint64_t digest(std::span<const uint8_t>);
Bytes snapshot(const Config&, const State&);
Bytes events(uint64_t match, uint32_t tick);
Replay record(const Config&, const State&, std::span<const Inputs>);
Bytes encode(const Replay&);
Replay decode(std::span<const uint8_t>);
// Optional original recording provides field values that hashes alone cannot recover.
struct Playback {
    State state;
    std::string difference;
};
Playback play(const Replay&, const Replay* original = nullptr);
} // namespace waterengine::move
