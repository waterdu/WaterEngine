#pragma once

#include "minimal/simulation.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace minimal {

struct ReplayReport {
    bool ok = false;
    uint32_t ticks = 0;
    uint32_t first_divergence = UINT32_MAX;
    uint64_t digest = 0;
};

class Session {
public:
    explicit Session(const Config& cfg = {}) : cfg_(cfg) {}

    // Stores the normalized input for one fixed tick and advances the simulation.
    // Rejects samples outside the project action mask or invalid axis sentinel.
    bool submit(waterengine::input::Frame raw);

    const Config& config() const { return cfg_; }
    const State& state() const { return state_; }
    const State& initial_state() const { return initial_; }
    const std::vector<waterengine::input::Frame>& history() const { return history_; }

    ReplayReport verify_replay() const;
    static ReplayReport replay(const Config& cfg, const State& initial,
                               std::span<const waterengine::input::Frame> inputs);

private:
    Config cfg_{};
    State initial_{};
    State state_{};
    uint16_t previous_held_ = 0;
    std::vector<waterengine::input::Frame> history_;
};

} // namespace minimal
