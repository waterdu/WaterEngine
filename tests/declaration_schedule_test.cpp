#include "declaration_schedule.hpp"
#include <waterengine/runner/effect_position.hpp>
#include <cmath>
#include <iostream>

int main() {
    desktop::DeclarationSchedule q;
    q.round(1,1);
    if(q.observe(0,0,0,40,12) || q.observe(0,1,5,40,12)) return 1;
    if(!q.observe(0,1,0,40,12) || q.observe(0,1,1,41,12)) return 2;
    if(q.weight(39)!=0.f||q.weight(40)!=0.f||q.weight(43)<.99f||q.weight(52)!=0.f) return 3;
    if(q.observe(1,1,0,43,12) || q.observe(1,1,0,70,12)) return 4; // once, no overlapping pulses
    if(!q.observe(1,2,0,70,12)) return 5;
    q.round(1,2);
    if(q.weight(72)!=0.f || !q.observe(0,1,0,72,12)) return 6;
    using namespace waterengine::runner;
    EffectActorAnchors points{waterengine::vfx::Vec3{0,1,0},waterengine::vfx::Vec3{1,2,0}};
    we_present_event_v2 e{};
    e.source=1;e.target=2;
    const auto dir=fallback_effect_yaw(e,points);
    if(!dir || std::abs(*dir-1.570796327f)>.00001f) return 7;
    points[1]=points[0];
    if(fallback_effect_yaw(e,points)) return 8;
    std::cout<<"DECLARATION PASS: no repeat, no overlap, designed expiry, neutral reset, labelled actor-line geometry\n";
}

