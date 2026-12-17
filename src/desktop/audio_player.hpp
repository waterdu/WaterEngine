#pragma once

#include "waterengine/audio_cue.hpp"

#include <SDL3/SDL.h>

#include <cstdint>
#include <map>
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

    // Sets Master, SFX, and BGM gains clamped to [0, 1] (ignores non-finite inputs).
    void set_volumes(float master, float sfx, float bgm);
    float master_volume() const { return masterVolume_; }
    float sfx_volume() const { return sfxVolume_; }
    float bgm_volume() const { return bgmVolume_; }

    // Drains scheduled cues, mixes active SFX voices + looping BGM with soft clipping,
    // and writes up to count mono f32 samples into out. Returns count if non-silent, else 0.
    size_t render_mix_samples(float* out, size_t count);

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

    void synthesizeBank();
    std::vector<float>& clipForMut(waterengine::audio::AudioCueId id);
    const std::vector<float>& clipFor(waterengine::audio::AudioCueId id) const;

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
};

} // namespace desktop
