#pragma once
#include "story_pcm_reader.hpp"
#include "../script/runner_presentation.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <string>
#include <vector>

namespace desktop {

class StoryAudioStage {
public:
    struct Block {
        bool enabled=false, fresh=false, flush=false;
        std::array<float,waterengine::audio::story::frames_per_tick> pcm{};
    };
    explicit StoryAudioStage(bool deterministic_capture) : capture_(deterministic_capture) {}

    Block stage(const waterengine::runner::StoryAudio* next,uint32_t tick) {
        using namespace waterengine::audio::story;
        using namespace waterengine::audio::story_program;
        Block block{};
        if(next!=current_){
            tracks_.clear();cursor_.reset();last_voice_.reset();current_=next;
            hold_=false;resume_jump_=false;
            block.flush=true;
            if(current_){
                for(const auto& track:current_->tracks){
                    RuntimeTrack item;
                    item.def=&track;
                    if(!track.file.empty())item.read=std::make_unique<StoryPcmReader>(track.file,capture_);
                    if(!item.read || !item.read->available()){
                        std::cerr<<"RUNNER_STORY_AUDIO_MISSING id="<<track.id<<" fallback=silence\n";
                        item.read.reset();
                    }
                    tracks_.push_back(std::move(item));
                }
            }
        }
        block.enabled=bool(current_);
        if(!current_)return block;
        if(cursor_ && tick==*cursor_){
            // A stopped playhead must not play the same tick repeatedly.
            if(!hold_){
                hold_=true;block.flush=true;resume_jump_=true;
                if(capture_)std::cout<<"RUNNER_STORY_AUDIO_HOLD tick="<<tick<<'\n';
            }
            return block;
        }
        const bool continued=cursor_ && tick==*cursor_+1u;
        const bool seek=!continued||resume_jump_;
        if(seek)block.flush=true;
        cursor_=tick;
        hold_=false;
        resume_jump_=false;
        block.fresh=true;
        const auto position=uint64_t(tick)*frames_per_tick;
        std::optional<VoiceState> active_voice;
        if(current_->voice_program){
            const auto& p=*current_->voice_program;
            active_voice=voice_at(p.switches,tick,p.duration,p.default_voice);
            if(capture_ && (seek || active_voice!=last_voice_))
                std::cout<<"RUNNER_STORY_AUDIO_V2 tick="<<tick<<" voice="
                         <<(active_voice?p.names.at(active_voice->voice):"none")
                         <<" from="<<(active_voice?active_voice->start:0)
                         <<" until="<<(active_voice?active_voice->end:0)
                         <<" expected_sample="<<position<<'\n';
        }
        last_voice_=active_voice;
        uint32_t ready=0,waiting=0,unavailable=0;
        for(auto& q:tracks_){
            const auto& c=q.def->clip;
            if(seek)q.previous_ready=false;
            if(q.def->voice && (!active_voice || active_voice->voice!=*q.def->voice)){
                q.previous_ready=false;
                continue;
            }
            if(!q.read){++unavailable;continue;}
            const auto at=source_frame(c,position,q.read->frames());
            if(!at){q.previous_ready=false;continue;}
            std::array<float,frames_per_tick> scratch{};
            const auto got=q.read->read(*at,scratch);
            if(got.count==0){
                q.previous_ready=false;
                if(got.status==StoryPcmReader::Availability::waiting)++waiting;
                else ++unavailable;
                continue;
            }
            ++ready;
            if(got.count<frames_per_tick)++waiting;
            const auto remaining_file=q.read->frames()-*at;
            const auto remaining_track=(c.start_tick+c.length_tick)*frames_per_tick-uint32_t(position);
            auto end=std::min(remaining_file,remaining_track);
            if(q.def->voice && active_voice)
                end=std::min(end,active_voice->end*frames_per_tick-uint32_t(position));
            for(uint32_t i=0;i<std::min(got.count,end);++i){
                const float attack=q.previous_ready?1.f:pre_roll(i);
                const float release=pre_roll(end-i-1);
                const float gain=q.def->gain_keys.empty()?c.gain:
                    c.gain*bed_gain(q.def->gain_keys,position+i);
                block.pcm[i]+=scratch[i]*gain*std::min(attack,release);
            }
            q.previous_ready=got.count==frames_per_tick;
        }

        if((capture_&&seek) || waiting!=last_waiting_ || (capture_&&tick%60u==0)){
            std::cout<<"RUNNER_STORY_AUDIO tick="<<tick<<" expected_sample="<<position
              <<" seek="<<seek<<" ready="<<ready<<" waiting="<<waiting
              <<" missing="<<unavailable<<" capture="<<capture_<<'\n';
        }
        last_waiting_=waiting;
        return block;
    }
private:
    struct RuntimeTrack {
        const waterengine::runner::StoryAudioTrack* def{};
        std::unique_ptr<StoryPcmReader> read;
        bool previous_ready=false;
    };
    const waterengine::runner::StoryAudio* current_{};
    std::vector<RuntimeTrack> tracks_;
    std::optional<uint32_t> cursor_;
    std::optional<waterengine::audio::story_program::VoiceState> last_voice_;
    uint32_t last_waiting_=0;
    bool capture_=false,hold_=false,resume_jump_=false;
};
} // namespace desktop
