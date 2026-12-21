#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace waterengine::audio::story_program {
inline constexpr unsigned max_voices=4, max_gain_keys=24, max_sentence_edges=128;
inline constexpr unsigned max_scheduled_switches=32, max_contact_cues=128;
inline constexpr uint32_t max_director_tick=216000, samples_per_tick=800;
struct GainKey { uint32_t tick{}; uint16_t percent{}; };
struct VoiceSwitch { uint32_t tick{}; uint8_t voice{}; };
struct VoiceState {
    uint8_t voice{};
    uint32_t start{}, end{};
    bool operator==(const VoiceState&)const=default;
};
inline bool valid_gain_curve(std::span<const GainKey> keys,uint32_t duration) {
    if(!duration || duration>max_director_tick || keys.empty() || keys.size()>max_gain_keys ||
       keys.front().tick!=0 || keys.back().tick!=duration)return false;
    for(size_t i=0;i<keys.size();++i)
        if(keys[i].percent>200 || keys[i].tick>duration || (i && keys[i-1].tick>=keys[i].tick))return false;
    return true;
}
// Per-sample interpolation fixes a gain value independently of seeks or batches.
inline float bed_gain(std::span<const GainKey> keys,uint64_t sample) {
    if(keys.empty())return 1.f;
    const auto key_at=[&](const GainKey& k){return uint64_t(k.tick)*samples_per_tick;};
    const auto next=std::upper_bound(keys.begin(),keys.end(),sample,
        [&](uint64_t at,const GainKey& k){return at<key_at(k);});
    if(next==keys.begin())return keys.front().percent*.01f;
    if(next==keys.end())return keys.back().percent*.01f;
    const auto& a=*(next-1);
    const auto& b=*next;
    const double t=double(sample-key_at(a))/double(key_at(b)-key_at(a));
    return float(std::lerp(double(a.percent),double(b.percent),t)*.01);
}
inline bool valid_voice_program(std::span<const uint32_t> sentence_ends,
        std::span<const VoiceSwitch> switches,uint32_t duration,unsigned voices,unsigned default_voice) {
    if(!duration || duration>max_director_tick || !voices || voices>max_voices || default_voice>=voices ||
       sentence_ends.empty() || sentence_ends.size()>max_sentence_edges || sentence_ends.back()!=duration ||
       switches.size()>max_scheduled_switches)return false;
    uint32_t last=0;
    for(auto tick:sentence_ends){if(tick<=last || tick>duration)return false;last=tick;}
    last=0;
    unsigned current=default_voice;
    for(const auto& s:switches){
        if(s.voice>=voices || s.voice==current || s.tick<=last || s.tick>=duration ||
           !std::binary_search(sentence_ends.begin(),sentence_ends.end(),s.tick))return false;
        last=s.tick;current=s.voice;
    }
    return true;
}
// Valid, fully authored schedules have one half-open [start,end) source voice
// interval. The outgoing sentence is complete at the explicit edge, and a seek
// after the edge picks the same variant as uninterrupted playback.
inline std::optional<VoiceState> voice_at(std::span<const VoiceSwitch> switches,uint32_t tick,
        uint32_t duration,uint8_t default_voice) {
    if(tick>=duration || !duration)return {};
    const auto next=std::upper_bound(switches.begin(),switches.end(),tick,
        [](uint32_t t,const VoiceSwitch& k){return t<k.tick;});
    const bool has_previous=next!=switches.begin();
    return VoiceState{has_previous?(next-1)->voice:default_voice,
                      has_previous?(next-1)->tick:0,next==switches.end()?duration:next->tick};
}
struct CueEvent { uint32_t tick{}; uint8_t sample_id{}; uint32_t ordinal{}; };
inline bool valid_cue_events(std::span<const CueEvent> cues,uint32_t duration,unsigned kit_samples) {
    if(!duration || duration>max_director_tick || !kit_samples || kit_samples>32 ||
       cues.size()>max_contact_cues)return false;
    for(size_t i=0;i<cues.size();++i){
        const auto& e=cues[i];
        if(e.tick>=duration || e.sample_id>=kit_samples ||
           (i&&(e.tick<cues[i-1].tick || e.ordinal<=cues[i-1].ordinal)))return false;
    }
    return true;
}
} // namespace waterengine::audio::story_program

