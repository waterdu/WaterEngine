#pragma once
#include "waterengine/runner/match_module.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <optional>
#include <utility>

namespace waterengine::runner {

// Authoritative gameplay remains tick-gated even when an explicitly local
// presentation countdown admits its separate Lua audio cues.
constexpr bool presentation_lua_audio_allowed(bool tick_advanced,bool paused,bool offline_intro_locked) noexcept {
    return !paused && (tick_advanced || offline_intro_locked);
}

// For legacy/project-driven presentation only. A rollback rewinds poses, but a
// repeated authoritative step must not retrigger already submitted side effects.
class PresentationStepClock {
public:
    struct Observation { bool epoch_changed, advanced; };
    Observation observe(bool battle,uint32_t generation,uint32_t round,uint32_t tick) {
        const bool epoch = battle != battle_ ||
            (battle && (round_ != round || generation_ != generation));
        if (epoch) high_tick_.reset();
        battle_=battle;
        if (battle) { generation_=generation; round_=round; }
        const bool forward=!battle || !high_tick_ || tick>*high_tick_;
        if (battle && forward) high_tick_=tick;
        return {epoch,forward};
    }
private:
    std::optional<uint32_t> high_tick_;
    uint32_t generation_=0,round_=0;
    bool battle_=false;
};

// Bounded confirmation ledger. Neither an older re-read nor a speculative
// event starts a new side effect. Scope is one match generation and round.
class ConfirmedCueLedger {
public:
    static constexpr uint32_t history_ticks = 128;
    static constexpr std::size_t capacity = history_ticks * WE_PRESENT_MAX_EVENTS;

    void advance(uint32_t generation,uint32_t round,uint32_t confirmed_tick) {
        if (!initialized_ || generation != generation_ || round != round_) {
            initialized_=true; generation_=generation; round_=round;
            high_=confirmed_tick;
            played_.clear();
        } else high_=std::max(high_,confirmed_tick);
        floor_=high_ < history_ticks ? 0 : high_-history_ticks+1;
        std::erase_if(played_,[&](const auto& kv) { return kv.second < floor_; });
    }

    bool take(const we_present_event_v2& e,uint32_t reported_confirmation) {
        if (!initialized_ || !(e.id_hi || e.id_lo) || e.tick<floor_ ||
            e.tick>reported_confirmation || e.tick>high_ || played_.size()>=capacity) return false;
        return played_.try_emplace({e.id_hi,e.id_lo},e.tick).second;
    }

private:
    std::map<std::pair<uint64_t,uint64_t>,uint32_t> played_;
    uint32_t generation_=0,round_=0,high_=0,floor_=0;
    bool initialized_=false;
};
} // namespace waterengine::runner
