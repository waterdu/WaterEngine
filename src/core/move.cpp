#include "waterengine/move.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace waterengine::move {
uint32_t draw(uint32_t& rng) {
    if (!rng) throw std::invalid_argument("rng=0");
    rng ^= rng << 13;
    rng ^= rng >> 17;
    rng ^= rng << 5;
    return rng;
}

namespace {
int32_t displacement(int8_t axis, uint32_t speed) {
    // Nearest integer. With denominator 127 a tie is impossible.
    const int64_t n = int64_t(axis) * speed;
    return int32_t((n + (n < 0 ? -63 : 63)) / 127);
}

void advance(int32_t& pos, int32_t& velocity, int8_t axis, uint32_t speed,
             int32_t low, int32_t high) {
    const auto next = std::clamp<int64_t>(int64_t(pos) + displacement(axis, speed), low, high);
    velocity = int32_t(next - pos);
    pos = int32_t(next);
}

void consume(Player& p, Input in) {
    p.previous = in;
    for (int bit : {2,1,0,3,4,5,6,7,8}) {
        if (in.pressed & (1 << bit)) {
            p.buffer = Buffer{uint8_t(bit), in.x, in.z, 0};
            break;
        }
    }
    if (p.buffer && ++p.buffer->age > 8) p.buffer.reset();
}
} // namespace

void validate_inputs(uint32_t tick, const Inputs& previous, const Inputs& current) {
    for (unsigned i = 0; i < 2; ++i) {
        const auto& in = current[i];
        const auto fail = [&](const char* reason) {
            throw std::invalid_argument("t=" + std::to_string(tick) + " P" +
                                        std::to_string(i) + reason);
        };
        if (in.x == -128 || in.z == -128) fail(" axis=-128");
        if (!input::valid_transition(previous[i].held, in, button_mask))
            fail(" invalid button edges");
    }
}

State step(const Config& c, const State& s, const Inputs& inputs) {
    if (s.tick >= last_tick) throw std::overflow_error("tick exhausted");
    constexpr int bound = 24576000;
    if (!s.rng || !c.stage || c.speed > 600000 || c.min_x > c.max_x ||
        c.min_z > c.max_z || c.min_x < -bound || c.max_x > bound ||
        c.min_z < -bound || c.max_z > bound ||
        std::max({c.body_radius,c.melee_radius,c.shot_radius}) > 6000000)
        throw std::invalid_argument("Move config or seed");
    validate_inputs(s.tick, {s.players[0].previous,s.players[1].previous}, inputs);
    State next = s;
    for (unsigned i = 0; i < 2; ++i) {
        auto& p = next.players[i];
        if (p.x < c.min_x || p.x > c.max_x || p.z < c.min_z || p.z > c.max_z ||
            p.y < -bound || p.y > bound || (p.facing != 1 && p.facing != -1) ||
            !p.hp || p.hp > p.max_hp || p.max_hp > 1000000 ||
            p.mana > p.max_mana || p.max_mana > 1000000 ||
            p.rate < 1000 || p.rate > 10000 || p.limit > 100 ||
            (p.buffer && (p.buffer->age > 8 || p.buffer->bit > 8 ||
                          p.buffer->x == -128 || p.buffer->z == -128)))
            throw std::invalid_argument("t=" + std::to_string(s.tick) + " P" +
                                        std::to_string(i) + " invalid player");
        consume(p, inputs[i]);
        advance(p.x, p.vx, inputs[i].x, c.speed, c.min_x, c.max_x);
        advance(p.z, p.vz, inputs[i].z, c.speed, c.min_z, c.max_z);
    }
    ++next.tick;
    return next;
}
} // namespace waterengine::move
