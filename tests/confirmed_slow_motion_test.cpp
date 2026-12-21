#include "confirmed_slow_motion.hpp"
#include <cmath>
#include <iostream>

int main() {
    desktop::ConfirmedSlowMotion h;
    we_match_clock_v1 c{sizeof(we_match_clock_v1),186,1,180,120,0};
    we_present_event_v2 e{};
    e.source=2;e.kind=WE_PRESENT_EVENT_DODGE;e.tick=185;e.id_hi=99;e.id_lo=3;
    if (h.start(c,e) || h.sample(c).active) return 1;
    e.kind=WE_PRESENT_EVENT_PERFECT_DODGE;
    if (!h.start(c,e) || h.start(c,e)) return 2;
    float prev=-1.f;
    for (unsigned f=0;f<=120;++f) {
        c.tick=186+f;c.freeze_remaining=120-f;
        const auto p=h.sample(c);
        if (!p.holding||!p.active||p.lead_ticks<=prev||p.lead_ticks>17.001f) return 3;
        prev=p.lead_ticks;
    }
    if (std::abs(prev-17.f)>.001f) return 4;
    for (unsigned f=1;f<=30;++f) {
        ++c.tick;++c.combat_tick;
        const auto p=h.sample(c);
        if (p.holding || p.lead_ticks+float(f)<=prev || h.start(c,e)) return 5;
        prev=p.lead_ticks+float(f);
    }
    c.round=2;
    if(h.sample(c).active) return 6;
    e.tick=c.tick-1; e.id_lo++;
    if(h.start(c,e)) return 7;
    c.freeze_remaining=120;
    if(!h.start(c,e)||!h.sample(c).holding) return 8;
    std::cout<<"SLOW MOTION CLOCK PASS: regular dodge rejected; exactly 120 hold, once per event, monotonically resumes, reset round\n";
}

