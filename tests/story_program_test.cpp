#ifdef NDEBUG
#undef NDEBUG
#endif
#include "waterengine/audio/story_program.hpp"
#include <array>
#include <cassert>
#include <limits>
using namespace waterengine::audio::story_program;

int main(){
    const std::array<GainKey,4> wind{{{0,10},{30,30},{60,75},{120,20}}};
    assert(valid_gain_curve(wind,120));
    assert(std::abs(bed_gain(wind,15u*samples_per_tick)-.2f)<1.e-6);
    const auto cut=30u*samples_per_tick;
    assert(std::abs(bed_gain(wind,cut)-.3f)<1.e-6);
    assert(bed_gain(wind,cut+1)>bed_gain(wind,cut-1));
    assert(std::abs(bed_gain(wind,121u*samples_per_tick)-.2f)<1.e-6);
    assert(bed_gain({},0)==1.f);
    const std::array<GainKey,2> bad_gain{{{0,10},{90,201}}};
    assert(!valid_gain_curve(bad_gain,90));
    assert(!valid_gain_curve(wind,121));
    const std::array<uint32_t,3> sentences{30,60,120};
    const std::array<VoiceSwitch,2> cuts{{{30,1},{60,2}}};
    assert(valid_voice_program(sentences,cuts,120,3,0));
    assert(voice_at(cuts,29,120,0)==(VoiceState{0,0,30}));
    assert(voice_at(cuts,30,120,0)==(VoiceState{1,30,60}));
    assert(voice_at(cuts,83,120,0)==(VoiceState{2,60,120}));
    assert(voice_at(cuts,120,120,0)==std::nullopt);
    assert(voice_at(cuts,83,120,0)==voice_at(cuts,83,120,0));
    auto bad_cuts=cuts;bad_cuts[1].tick=59;
    assert(!valid_voice_program(sentences,bad_cuts,120,3,0));
    bad_cuts=cuts;bad_cuts[1].voice=1;
    assert(!valid_voice_program(sentences,bad_cuts,120,3,0));
    bad_cuts=cuts;bad_cuts[1].voice=3;
    assert(!valid_voice_program(sentences,bad_cuts,120,3,0));
    std::array<CueEvent,max_contact_cues+1> cues{};
    for(uint32_t i=0;i<cues.size();++i)cues[i]={i/2u,uint8_t(i%3),i+1};
    auto limit=std::span(cues).first(max_contact_cues);
    assert(valid_cue_events(limit,120,3));
    assert(!valid_cue_events(cues,120,3));
    cues[50].ordinal=cues[49].ordinal;
    assert(!valid_cue_events(limit,120,3));
    cues[50].ordinal=51;cues[50].sample_id=3;
    assert(!valid_cue_events(limit,120,3));
}

