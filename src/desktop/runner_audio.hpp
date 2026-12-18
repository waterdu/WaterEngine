#pragma once

#include "audio_player.hpp"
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
    RunnerAudio(const Presentation* config, bool verify) : config_(config), verify_(verify) {
        if (!config_ || config_->audio.empty()) return;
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

    void drain(waterengine::script::LuaHost& lua) {
        if (new_tick()) for (const auto& cmd : lua.audio_cues()) play(cmd.cue_id,cmd.volume);
        lua.clear_audio_cues();
    }

    void sample(std::array<float,800>& values) {
        if (!live_) return;
        mixer_.render_mix_samples(values.data(),values.size());
        if (!reported_mix_ && std::any_of(values.begin(),values.end(),[](float v) { return v != 0; })) {
            reported_mix_ = true;
            if (verify_) std::cout << "RUNNER_AUDIO_MIX_OK rate=48000\n";
        }
    }

    void pump() { if (live_ && !verify_ && !mixer_.suspended()) mixer_.pump(); }

private:
    static uint32_t frame_tick(const we_match_frame_v1* f) { return f ? f->tick : 0; }
    const Presentation* config_ = nullptr;
    AudioPlayer mixer_;
    std::optional<waterengine::script::AudioMixState> mix_;
    waterengine::runner::PresentationStepClock clock_;
    std::string_view loop_{}, intro_{};
    std::set<std::string,std::less<>> invalid_;
    bool verify_=false,live_=false,paused_=false,minimized_=false;
    bool forward_=true,reported_mix_=false;
    float last_filter_hz_=24000.0f,last_filter_gain_=1.0f;
};
} // namespace desktop
