#include "waterengine/runner/effect_position.hpp"

#include <array>
#include <iostream>
#include <limits>
#include <string_view>

using namespace waterengine::runner;
using waterengine::vfx::Vec3;
using Source=EffectPositionSource;

bool equals(EffectPosition result,Source source,Vec3 p) {
    return result && result.source==source &&
        std::abs(result.position.x-p.x)<1e-5f &&
        std::abs(result.position.y-p.y)<1e-5f &&
        std::abs(result.position.z-p.z)<1e-5f;
}

int main() {
    const EffectActorAnchors a{{effect_frame_anchor(-9000,6000,.75f),effect_frame_anchor(21000,-12000,1.25f)}};
    we_present_event_v2 ev{};
    ev.kind=WE_PRESENT_EVENT_HIT;ev.source=1;ev.target=2;
    ev.x=-18000;ev.y=4500;ev.z=12000;ev.flags=WE_PRESENT_EVENT_HAS_POSITION;
    if(!equals(resolve_effect_position(ev,a,Vec3{11,22,33}),Source::world,{-3,.75f,2})) return 1;
    ev.x=ev.y=ev.z=0;
    if(!equals(resolve_effect_position(ev,a),Source::world,{0,0,0})) return 2;
    ev.flags=0;
    if(!equals(resolve_effect_position(ev,a),Source::target,{3.5f,1.25f,-2})) return 3;
    ev.x=999;ev.y=-777;ev.z=1000;ev.flags=1u<<12; // junk without the position bit
    if(!equals(resolve_effect_position(ev,a,Vec3{0,0,0}),Source::socket,{0,0,0}) ||
       !equals(resolve_effect_position(ev,a,Vec3{-5,2.5f,1}),Source::socket,{-5,2.5f,1})) return 4;
    const auto bad=std::numeric_limits<float>::infinity();
    if(!equals(resolve_effect_position(ev,a,Vec3{0,bad,0}),Source::target,{3.5f,1.25f,-2})) return 5;
    std::swap(ev.source,ev.target); // role changes don't flip or reinterpret world axes
    if(!equals(resolve_effect_position(ev,a),Source::target,{-1.5f,.75f,1})) return 6;
    const EffectActorAnchors changed_sides{{effect_frame_anchor(9000,-6000,.6f),effect_frame_anchor(-6000,3000,.9f)}};
    if(!equals(resolve_effect_position(ev,changed_sides),Source::target,{1.5f,.6f,-1})) return 7;
    ev.target=0;
    if(!equals(resolve_effect_position(ev,a),Source::source,{3.5f,1.25f,-2}) ||
       resolve_effect_position(ev,a,{},false)) return 8;
    ev.target=1;ev.source=2;
    const EffectActorAnchors invalidate{{Vec3{bad,0,0},Vec3{0,0,0}}};
    if(!equals(resolve_effect_position(ev,invalidate),Source::source,{0,0,0})) return 9;
    ev.target=3;ev.source=99;
    const auto missing=resolve_effect_position(ev,a);
    if(missing || missing.source!=Source::unavailable ||
       std::string_view(effect_position_source_name(missing.source))!="missing") return 10;
    const auto nan=std::numeric_limits<float>::quiet_NaN();
    const EffectActorAnchors no_anchors{};
    if(resolve_effect_position(ev,no_anchors,Vec3{nan,0,1}) ||
       !equals(resolve_effect_position(ev,no_anchors,Vec3{0,1,0}),Source::socket,{0,1,0})) return 11;
    const std::array names{Source::world,Source::socket,Source::target,Source::source};
    const std::array<std::string_view,4> labels{"world","socket","target","source"};
    for(std::size_t i=0;i<names.size();++i) if(effect_position_source_name(names[i])!=labels[i]) return 12;
    std::cout << "EFFECT_POSITION_OK world_m xyz origin_flag explicit_socket target_fallback source_optional missing cross_seat invalid_anchors\n";
}