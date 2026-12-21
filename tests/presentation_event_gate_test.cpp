#include "waterengine/runner/event_gate.hpp"
#include <iostream>

int main() {
    waterengine::runner::ConfirmedCueLedger gate;
    const we_present_event_v2 hit{5,7,100,WE_PRESENT_EVENT_HIT,1,2};
    auto next=hit; next.id_lo=8; next.tick=102; next.kind=WE_PRESENT_EVENT_BLOCK;
    if (gate.take(hit,100)) return 1;
    gate.advance(0,1,100);
    if (!gate.take(hit,100) || gate.take(hit,100) || gate.take(next,100)) return 2;
    gate.advance(0,1,102);
    if (!gate.take(next,102) || gate.take(next,102)) return 3;
    gate.advance(0,1,96);
    if (gate.take(hit,96) || gate.take(hit,100) || gate.take(next,102)) return 4;
    gate.advance(0,1,240);
    auto unknown=hit; unknown.id_lo=9;
    if (gate.take(unknown,240)) return 5;
    gate.advance(0,2,100);
    if (!gate.take(hit,100) || gate.take(hit,100)) return 6;
    gate.advance(1,2,100);
    if (!gate.take(hit,100)) return 7;
    waterengine::runner::PresentationStepClock clock;
    if (!clock.observe(true,1,9,10).advanced || clock.observe(true,1,9,10).advanced ||
        clock.observe(true,1,9,8).advanced || !clock.observe(true,1,9,11).advanced) return 8;
    if (!clock.observe(true,1,10,0).advanced || !clock.observe(false,1,10,0).advanced ||
        !clock.observe(false,1,10,0).advanced || !clock.observe(true,1,10,0).advanced) return 9;
    using waterengine::runner::presentation_lua_audio_allowed;
    if (!presentation_lua_audio_allowed(false,false,true) ||
        !presentation_lua_audio_allowed(true,false,false) ||
        presentation_lua_audio_allowed(false,false,false) ||
        presentation_lua_audio_allowed(false,true,true) ||
        presentation_lua_audio_allowed(true,true,false)) return 10;
    std::cout << "CONFIRMED_PRESENTATION_OK duplicate speculative rewind stale round generation local-intro-audio-gate\n";
}
