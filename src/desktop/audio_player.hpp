#pragma once

#include "waterengine/audio_cue.hpp"
#include "waterengine/audio/music_director.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <cmath>
#include <map>
#include <span>
#include <string_view>
#include <string>
#include <vector>

namespace desktop {

// Minimal SDL3-native audio player supporting procedural fallback clips,
// WAV SFX/BGM loading (via SDL_LoadWAV + SDL_ConvertAudioSamples), looping BGM,
// independent Master/SFX/BGM volume controls, and rollback cue deduplication.
class AudioPlayer {
public:
    AudioPlayer() = default;
    ~AudioPlayer() { shutdown(); }

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // Initializes SDL3 audio subsystem and opens default playback stream.
    // Returns true even if no hardware audio device exists (graceful silent fallback).
    bool init(bool silentMode = false);
    void shutdown();

    bool device_ready() const { return stream_ != nullptr; }
    bool suspended() const { return scheduler_.suspended(); }

    void set_suspended(bool suspended);
    bool trigger(waterengine::audio::AudioEventKey key, float gain = 1.0f);
    void on_rollback(uint32_t rollback_to_tick) { scheduler_.on_rollback(rollback_to_tick); }
    void on_confirmed_tick(uint32_t confirmed_tick) { scheduler_.on_confirmed_tick(confirmed_tick); }

    // Loads a PCM WAV file and converts it to 48 kHz f32 mono for the given SFX slot.
    // Preserves the existing synthesized/loaded clip on failure.
    bool load_wav_cue(waterengine::audio::AudioCueId id, const std::string& wavPath);

    // Loads a PCM WAV file for the looping BGM track. Preserves previous BGM on failure.
    bool load_bgm_wav(const std::string& wavPath);

    // Project-scoped audio bank. Names are content, not fixed simulation cue IDs.
    bool load_named_wav(const std::string& id, const std::string& wavPath);
    bool play_named(std::string_view id, float gain = 1.0f);
    // Adaptive music layers: looping named WAVs mixed in sync with per-layer
    // linear crossfades. Replaces the requested layer set; omitted layers fade
    // to silence and are released. Returns false only when no requested layer
    // can be resolved (names are checked by the caller via has_named).
    bool has_named(std::string_view id) const { return named_.contains(id); }
    bool set_music_layers(const std::vector<std::pair<std::string, float>>& layers, int fade_ms);
    size_t active_layer_count() const { return layers_.size(); }
    float layer_gain(std::string_view id) const;

    // Beat-synced music direction (E7): horizontal resequencing via quantized
    // state switches on top of the vertical layer crossfades above, plus one-shot
    // stingers that briefly duck the music buses.
    waterengine::audio::MusicDirector& music_director() { return director_; }
    const waterengine::audio::MusicDirector& music_director() const { return director_; }
    bool define_music_state(std::string id,
                            const std::vector<std::pair<std::string, float>>& layers,
                            int fade_ms = 80);
    bool set_music_state(std::string_view id,
                         waterengine::audio::MusicQuantize quantize = waterengine::audio::MusicQuantize::Bar);
    bool trigger_music_stinger(std::string_view id, float duck_gain = 0.72f, int duck_ms = 260,
                               waterengine::audio::MusicQuantize quantize =
                                   waterengine::audio::MusicQuantize::Immediate);
    float music_duck_gain() const { return duckGain_; }

    // Loads an optional intro WAV played once, then loops loopWavPath.
    // Empty introWavPath behaves like load_bgm_wav(loopWavPath). Preserves previous BGM on failure.
    bool load_bgm_sequence(const std::string& introWavPath, const std::string& loopWavPath);
    // Select an already decoded program without copying large audio clips.
    bool use_named_bgm(std::string_view intro,std::string_view loop);
    // Discard previous scene/round voices and prebuffered playback. Keep BGM cursor.
    void clear_transients();
    void clear_queued_output();
    void set_bgm_playing(bool playing, bool restart = false);
    bool bgm_playing() const { return bgmPlaying_; }
    bool has_bgm() const { return !selected_loop().empty(); }
    bool bgm_intro_active() const { return bgmIntroActive_ && !selected_intro().empty(); }

    // Generic BGM-bus filter: one-pole low-pass cutoff (Hz) plus linear gain
    // envelope. Neutral = 24000 Hz / 1.0 (exact bypass). attack_ms is used when
    // cutoff/gain moves away from neutral, release_ms when returning toward it.
    void set_bgm_filter(float lowpass_hz = 24000.0f, float gain = 1.0f,
                        int attack_ms = 0, int release_ms = 0);
    bool bgm_filter_active() const {
        return targetCutoffHz_ < 23999.0f || std::abs(targetFilterGain_ - 1.0f) > 1e-4f;
    }
    float bgm_filter_cutoff_hz() const { return currentCutoffHz_; }
    float bgm_filter_gain() const { return currentFilterGain_; }

    // Sets Master, SFX, and BGM gains clamped to [0, 1] (ignores non-finite inputs).
    void set_volumes(float master, float sfx, float bgm);
    float master_volume() const { return masterVolume_; }
    float sfx_volume() const { return sfxVolume_; }
    float bgm_volume() const { return bgmVolume_; }

    // Drains scheduled cues, mixes active SFX voices + looping BGM with soft clipping,
    // and writes up to count mono f32 samples into out. Returns count if non-silent, else 0.
    size_t render_mix_samples(float* out, size_t count, std::span<const float> story={});
    bool pump_story(std::span<const float> samples);

    // Feeds rendered audio chunks into the SDL3 playback stream.
    void pump();

    // Pure SDL3 WAV decoder -> mono f32 at targetSampleRate (zero extra dependencies).
    static bool decode_wav_file(const std::string& wavPath, int targetSampleRate, std::vector<float>& outMonoPcm);

    const waterengine::audio::AudioScheduler& scheduler() const { return scheduler_; }

private:
    struct ActiveVoice {
        const std::vector<float>* pcm = nullptr;
        size_t cursor = 0;
        float gain = 1.0f;
    };
    struct LayerVoice {
        const std::vector<float>* pcm = nullptr;
        size_t cursor = 0;
        float gain = 0.0f, target = 0.0f;
        int fade_remaining = 0;
        bool keep = true;
    };
    std::vector<LayerVoice> layers_;

    void synthesizeBank();
    std::vector<float>& clipForMut(waterengine::audio::AudioCueId id);
    const std::vector<float>& clipFor(waterengine::audio::AudioCueId id) const;
    void apply_music_event(const waterengine::audio::MusicEvent& event);
    float next_duck_sample();
    // Renders active BGM + SFX voices + layers into already-zeroed `out`.
    bool render_mix_segment(float* out, size_t count, std::span<const float> story);

    static constexpr int kSampleRate = 48000;
    static constexpr size_t kChunkSamples = 960; // ~20 ms chunk at 48 kHz

    waterengine::audio::AudioScheduler scheduler_;
    SDL_AudioStream* stream_ = nullptr;
    bool sdlAudioInited_ = false;
    bool silentMode_ = false;

    std::vector<float> clipSlash_;
    std::vector<float> clipWheel_;
    std::vector<float> clipHit_;
    std::vector<float> clipLock_;
    std::vector<float> clipLowHp_;
    std::vector<float> bgmClip_;
    std::vector<float> bgmIntroClip_;
    const std::vector<float>* namedLoop_ = nullptr;
    const std::vector<float>* namedIntro_ = nullptr;
    const std::vector<float>& selected_loop() const { return namedLoop_ ? *namedLoop_ : bgmClip_; }
    const std::vector<float>& selected_intro() const { return namedLoop_ && !namedIntro_ ? no_intro_ :
        namedIntro_ ? *namedIntro_ : bgmIntroClip_; }
    const std::vector<float> no_intro_{};
    size_t bgmCursor_ = 0;
    bool bgmPlaying_ = false;
    bool bgmIntroActive_ = false;
    float masterVolume_ = 1.0f;
    float sfxVolume_ = 1.0f;
    float bgmVolume_ = 0.65f;
    std::vector<ActiveVoice> voices_;
    std::map<std::string, std::vector<float>, std::less<>> named_;
    float targetCutoffHz_ = 24000.0f, currentCutoffHz_ = 24000.0f;
    float targetFilterGain_ = 1.0f, currentFilterGain_ = 1.0f;
    float cutoffStep_ = 0.0f, filterGainStep_ = 0.0f;
    size_t filterRampRemaining_ = 0;
    float lowpassState_ = 0.0f;
    waterengine::audio::MusicDirector director_;
    float duckGain_ = 1.0f;
    float duckTriggerGain_ = 1.0f;
    size_t duckHoldRemaining_ = 0;
    std::vector<float> duckScratch_;
};

} // namespace desktop
