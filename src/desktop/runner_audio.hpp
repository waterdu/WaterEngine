#pragma once

#include "audio_player.hpp"
#include "story_audio_stage.hpp"
#include "../script/runner_presentation.hpp"
#include "waterengine/lua_host.hpp"
#include "waterengine/runner/event_gate.hpp"

#include <algorithm>
#include <array>
#include <filesystem>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

namespace desktop {

// Desktop project audio is independent of the 3D scene. Pure Lua projects can
// use a registered audio bank, menus, and the same live/replay mix without a DLL.
class RunnerAudio {
    using Presentation = waterengine::runner::Presentation;
    using Selection = waterengine::runner::VisualSelection;

public:
    RunnerAudio(const Presentation* config, bool verify) : config_(config), story_(verify), verify_(verify) {
        if (!config_ || (config_->audio.empty() &&
            std::none_of(config_->levels.begin(),config_->levels.end(),[](const auto& pair){return bool(pair.second.show_audio);}))) return;
        live_ = mixer_.init(verify);
        for (const auto& [id,path] : config_->audio) {
            const auto utf8 = path.u8string();
            if (!mixer_.load_named_wav(id,{utf8.begin(),utf8.end()}))
                throw std::runtime_error("invalid project WAV cue '" + id + "'");
        }
    }

    void state(const Selection& selection,const we_match_frame_v1* frame,
               const waterengine::script::AudioMixState& mix) {
        const bool battle=frame && selection.active;
        const auto step=clock_.observe(battle,selection.generation,frame?frame->round:0,frame_tick(frame));
        forward_=step.advanced;
        const bool paused=battle && selection.paused;
        const bool pause_changed=paused != paused_;
        paused_=paused;
        // Keep timing for legacy VFX even in projects without an audio bank.
        if (!live_) return;
        if (step.epoch_changed) mixer_.clear_transients();

        if (!mix_ || !(mix == *mix_)) {
            mixer_.set_volumes(mix.muted ? 0.f : 1.f,mix.sfx,mix.bgm * .65f);
            mixer_.clear_queued_output();
            mix_ = mix;
            if (verify_) std::cout << "RUNNER_AUDIO_MIX bgm=" << mix.bgm << " sfx=" << mix.sfx
                                    << " muted=" << mix.muted << '\n';
        }
        if (pause_changed && verify_)
            std::cout << "RUNNER_AUDIO_TRANSPORT paused=" << paused << " tick=" << frame_tick(frame) << '\n';
        mixer_.set_suspended(paused_ || minimized_);

        std::string_view loop = config_->menu_bgm, intro = config_->menu_bgm_intro;
        if (battle) {
            loop = intro = {};
            if (const auto level = config_->levels.find(selection.level); level != config_->levels.end()) {
                loop = level->second.bgm; intro = level->second.bgm_intro;
            }
        }
        if (loop != loop_ || intro != intro_) {
            mixer_.clear_transients();
            if (!loop.empty()) {
                if (!mixer_.use_named_bgm(intro,loop))
                    throw std::runtime_error("project BGM is not registered");
            } else mixer_.set_bgm_playing(false);
            loop_ = loop;
            intro_ = intro;
            if (verify_) std::cout << "RUNNER_AUDIO_PROGRAM loop=" << (loop.empty()?"none":loop)
                                    << " intro=" << (intro.empty()?"none":intro) << '\n';
        }
    }

    // Consumes the latest requested adaptive music layer set (if changed) and
// crossfades looping named layers inside the BGM bus.
    void apply_layers(waterengine::script::LuaHost& lua) {
        const auto& state=lua.audio_layers();
        if(applied_layers_ && *applied_layers_ == state) return;
        applied_layers_=state;
        if(!live_) return;
        std::vector<std::pair<std::string,float>> valid;
        for(const auto& layer:state.layers) {
            if(mixer_.has_named(layer.id)) valid.emplace_back(layer.id,layer.volume);
            else if(invalid_.insert("layer:"+layer.id).second)
                std::cerr << "RUNNER_AUDIO_LAYER_MISSING id=" << layer.id << '\n';
        }
        mixer_.set_music_layers(valid,state.fade_ms);
        if(verify_) std::cout << "RUNNER_AUDIO_LAYERS active=" << int(state.active)
                              << " requested=" << state.layers.size() << " applied=" << valid.size()
                              << " fade_ms=" << state.fade_ms << '\n';
    }

    // Consumes the optional per-frame Lua filter command (BGM low-pass + ducking).
    void apply_filter(waterengine::script::LuaHost& lua) {
        const auto filter = lua.audio_filter();
        lua.clear_audio_filter();
        if (!live_) return;
        const float hz = filter.active ? filter.lowpass_hz : 24000.0f;
        const float gain = filter.active ? filter.gain : 1.0f;
        mixer_.set_bgm_filter(hz, gain, filter.active ? int(filter.attack_ms) : 0,
                              filter.active ? int(filter.release_ms) : 0);
        if (verify_ && (std::abs(hz - last_filter_hz_) > 0.5f || std::abs(gain - last_filter_gain_) > 1e-3f)) {
            std::cout << "RUNNER_AUDIO_FILTER active=" << int(filter.active)
                      << " lowpass_hz=" << hz << " gain=" << gain << '\n';
            last_filter_hz_ = hz;
            last_filter_gain_ = gain;
        }
    }

    // Consumes queued E7 beat-sync music direction commands (grid config,
    // state definitions, quantized state changes and stingers).
    void apply_music(waterengine::script::LuaHost& lua) {
        const auto& commands = lua.music_beat_commands();
        if (commands.empty()) return;
        for (const auto& cmd : commands) {
            using Kind = waterengine::script::MusicBeatCommand::Kind;
            const auto quantize = static_cast<waterengine::audio::MusicQuantize>(cmd.quantize);
            if (cmd.kind == Kind::Configure) {
                if (!live_) continue;
                mixer_.music_director().set_grid(cmd.bpm, cmd.beats_per_bar, 48000);
                if (verify_) std::cout << "RUNNER_AUDIO_MUSIC grid bpm=" << cmd.bpm
                                       << " beats_per_bar=" << cmd.beats_per_bar << '\n';
            } else if (cmd.kind == Kind::DefineState) {
                if (!live_) continue;
                std::vector<std::pair<std::string, float>> layers;
                for (const auto& layer : cmd.state.layers) layers.emplace_back(layer.id, layer.volume);
                (void)mixer_.define_music_state(cmd.state.id, layers, cmd.state.fade_ms);
            } else if (cmd.kind == Kind::SetState) {
                if (!live_) continue;
                (void)mixer_.set_music_state(cmd.state.id, quantize);
                if (verify_) std::cout << "RUNNER_AUDIO_MUSIC state=" << cmd.state.id
                                       << " quantize=" << cmd.quantize << '\n';
            } else if (cmd.kind == Kind::Stinger) {
                if (!live_) continue;
                (void)mixer_.trigger_music_stinger(cmd.state.id, cmd.duck_gain, cmd.duck_ms, quantize);
                if (verify_) std::cout << "RUNNER_AUDIO_MUSIC stinger=" << cmd.state.id
                                       << " duck_gain=" << cmd.duck_gain << " quantize=" << cmd.quantize << '\n';
            }
        }
        lua.clear_music_beat_commands();
    }

    void minimized(bool value) {
        if (minimized_ == value) return;
        minimized_ = value;
        if (live_) mixer_.set_suspended(paused_ || minimized_);
    }

    bool new_tick() const { return forward_ && !paused_; }

    void play(std::string_view id,float gain) {
        if (!live_ || mixer_.suspended()) return;
        const bool played=mixer_.play_named(id,gain);
        if (played && verify_) std::cout << "RUNNER_AUDIO_CUE id=" << id << " gain=" << gain << '\n';
        if (!played && invalid_.insert(std::string(id)).second)
            std::cerr << "RUNNER_AUDIO_MISSING id=" << id << '\n';
    }

    void drain(waterengine::script::LuaHost& lua,bool offline_intro_locked) {
        if (waterengine::runner::presentation_lua_audio_allowed(forward_,paused_,offline_intro_locked))
            for (const auto& cmd : lua.audio_cues()) play(cmd.cue_id,cmd.volume);
        lua.clear_audio_cues();
    }

    void stage_story(const waterengine::script::UiFrame& ui,bool battle) {
        if(!live_)return;
        const waterengine::runner::StoryAudio* program=nullptr;
        uint32_t tick=0;
        if(!battle && ui.cinema_audio && ui.cinema_tick && config_) {
            const auto it=config_->levels.find(ui.preview_arena);
            if(it!=config_->levels.end() && it->second.show_audio && it->second.show_timeline){
                program=&*it->second.show_audio;
                tick=std::min(*ui.cinema_tick,it->second.show_timeline->duration);
            }
        }
        if(!program && !story_block_.enabled)return;
        story_block_=story_.stage(program,tick);
        if(story_block_.flush)mixer_.clear_queued_output();
    }

    void sample(std::array<float,800>& values) {
        if (!live_) return;
        if(story_block_.fresh)mixer_.render_mix_samples(values.data(),values.size(),story_block_.pcm);
        else mixer_.render_mix_samples(values.data(),values.size());
        story_block_.fresh=false;
        if (!reported_mix_ && std::any_of(values.begin(),values.end(),[](float v) { return v != 0; })) {
            reported_mix_ = true;
            if (verify_) std::cout << "RUNNER_AUDIO_MIX_OK rate=48000\n";
        }
    }

    void pump() {
        if(!live_ || verify_ || mixer_.suspended())return;
        if(story_block_.fresh){
            const bool sent=mixer_.pump_story(story_block_.pcm);
            story_block_.fresh=false;
            if(!sent && !reported_story_device_){
                std::cout<<"RUNNER_STORY_AUDIO_DEVICE status=waiting_or_silent_fallback\n";
                reported_story_device_=true;
            }
        }else if(!story_block_.enabled) mixer_.pump();
        // An enabled timeline without a fresh tick has no new story samples.
    }

private:
    static uint32_t frame_tick(const we_match_frame_v1* f) { return f ? f->tick : 0; }
    const Presentation* config_ = nullptr;
    AudioPlayer mixer_;
    StoryAudioStage story_;
    StoryAudioStage::Block story_block_;
    bool reported_story_device_=false;
    std::optional<waterengine::script::AudioMixState> mix_;
    std::optional<waterengine::script::AudioLayerState> applied_layers_;
    waterengine::runner::PresentationStepClock clock_;
    std::string_view loop_{}, intro_{};
    std::set<std::string,std::less<>> invalid_;
    bool verify_=false,live_=false,paused_=false,minimized_=false;
    bool forward_=true,reported_mix_=false;
    float last_filter_hz_=24000.0f,last_filter_gain_=1.0f;
};
} // namespace desktop
