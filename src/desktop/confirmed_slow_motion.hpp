#pragma once
#include <algorithm>
#include <cstdint>
#include <waterengine/runner/match_module.h>

namespace desktop {

struct SlowMotionSample { float lead_ticks{}; bool holding{},active{}; };

// A diagnosed hold supplies confirmed events and clocks. Only the actor sampler
// uses this temporary lead; no simulation transform, timer, packet or input does.
class ConfirmedSlowMotion {
public:
    bool start(const we_match_clock_v1& c,const we_present_event_v2& e) noexcept {
        if (e.kind!=WE_PRESENT_EVENT_PERFECT_DODGE || e.source<1 || e.source>2 ||
            !(e.id_hi||e.id_lo) || !c.freeze_remaining || c.freeze_remaining>600 ||
            e.tick>c.tick || c.tick-e.tick>4) return false;
        if(started_ && c.round==round_ &&
           (c.combat_tick<=combat_ || (e.id_hi==id_hi_ && e.id_lo==id_lo_))) return false;
        started_=true;round_=c.round;combat_=c.combat_tick;wire_=e.tick<c.tick?e.tick+1:c.tick;
        hold_=c.freeze_remaining+(c.tick-wire_);id_hi_=e.id_hi;id_lo_=e.id_lo;
        return true;
    }

    [[nodiscard]] float max_lead_ticks() const noexcept {return std::min(17.f,float(hold_)*.18f);}

    [[nodiscard]] SlowMotionSample sample(const we_match_clock_v1& c) const noexcept {
        if(!started_ || c.round!=round_ || c.combat_tick<combat_ || c.tick<wire_) return {};
        const float lead=max_lead_ticks();
        if(c.combat_tick==combat_) {
            const float t=std::min(1.f,float(c.tick-wire_)/float(hold_));
            return {lead*t,true,true};
        }
        const float t=std::min(1.f,float(c.combat_tick-combat_)/30.f);
        // Bounded derivative: 17*1.5/30<1. A still-running identical action
        // never samples backwards when its confirmed animation catches up.
        return t<1.f ? SlowMotionSample{lead*(1.f-t*t*(3.f-2.f*t)),false,true} : SlowMotionSample{};
    }

private:
    uint32_t round_{},combat_{},wire_{},hold_{};
    uint64_t id_hi_{},id_lo_{};
    bool started_{};
};

} // namespace desktop
