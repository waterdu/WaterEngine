#pragma once
#include <cstdint>
#include <optional>
#include "waterengine/runner/match_module.h"

namespace waterengine::runner {
// Host-side presentation clock: never part of deterministic match or transport state.
class DuelIntro {
public:
    static constexpr uint32_t max_steps=360;
    void start(uint32_t steps) noexcept { *this=DuelIntro{}; total_=steps; }
    bool locked() const noexcept { return step_<total_; }
    std::optional<uint32_t> cue() const noexcept {
        if(total_ && step_<total_+120) return step_;
        return {};
    }
    we_match_input_v1 route(we_match_input_v1 raw) noexcept {
        if(!total_) return raw;
        if(locked()){
            blocked_held_=raw.held;
            block_x_=raw.x!=0;
            block_z_=raw.z!=0;
            advance();
            return {};
        }
        const uint32_t blocked=blocked_held_;
        blocked_held_ &= raw.held;
        raw.held &= ~blocked;
        raw.pressed &= ~blocked;
        raw.released &= ~blocked;
        if (block_x_) { if (!raw.x) block_x_=false; raw.x=0; }
        if (block_z_) { if (!raw.z) block_z_=false; raw.z=0; }
        advance();
        return raw;
    }
private:
    void advance() noexcept { if(step_<total_+120) ++step_; }
    uint32_t total_{},step_{},blocked_held_{};
    bool block_x_{},block_z_{};
};
} // namespace waterengine::runner
