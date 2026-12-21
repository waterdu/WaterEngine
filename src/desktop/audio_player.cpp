#include "audio_player.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>

namespace desktop {
namespace {

constexpr float kPi = 3.14159265358979323846f;

// Smooth attack/release envelope to guarantee zero click/pop on start and stop.
float envelope(size_t i, size_t total, size_t attack, size_t release) {
    if (total == 0) return 0.0f;
    float env = 1.0f;
    if (attack > 0 && i < attack) {
        env *= 0.5f * (1.0f - std::cos(kPi * float(i) / float(attack)));
    }
    if (release > 0 && i + release > total) {
        const size_t rem = total - i;
        env *= 0.5f * (1.0f - std::cos(kPi * float(rem) / float(release)));
    }
    return env;
}

std::vector<float> synthSweep(int sampleRate, float durationSec, float fStart, float fEnd, float amp) {
    const size_t n = size_t(std::max(1.0f, durationSec * float(sampleRate)));
    std::vector<float> pcm(n, 0.0f);
    double phase = 0.0;
    const size_t atk = std::min(n / 8, size_t(sampleRate / 200));
    const size_t rel = std::min(n / 3, size_t(sampleRate / 40));
    for (size_t i = 0; i < n; ++i) {
        const float t = float(i) / float(n);
        const float freq = fStart + (fEnd - fStart) * t;
        phase += 2.0 * double(kPi) * double(freq) / double(sampleRate);
        pcm[i] = float(std::sin(phase)) * amp * envelope(i, n, atk, rel);
    }
    return pcm;
}

std::vector<float> synthDualTone(int sampleRate, float durationSec, float f1, float f2, float amp) {
    const size_t n = size_t(std::max(1.0f, durationSec * float(sampleRate)));
    std::vector<float> pcm(n, 0.0f);
    const size_t atk = std::min(n / 8, size_t(sampleRate / 200));
    const size_t rel = std::min(n / 3, size_t(sampleRate / 30));
    for (size_t i = 0; i < n; ++i) {
        const float t = float(i) / float(sampleRate);
        const float s = 0.6f * std::sin(2.0f * kPi * f1 * t) + 0.4f * std::sin(2.0f * kPi * f2 * t);
        pcm[i] = s * amp * envelope(i, n, atk, rel);
    }
    return pcm;
}

std::vector<float> synthDoublePulse(int sampleRate, float f1, float f2, float amp) {
    auto p1 = synthDualTone(sampleRate, 0.085f, f1, f1 * 1.5f, amp);
    auto p2 = synthDualTone(sampleRate, 0.110f, f2, f2 * 1.5f, amp);
    const size_t gap = size_t(0.045f * float(sampleRate));
    std::vector<float> out;
    out.reserve(p1.size() + gap + p2.size());
    out.insert(out.end(), p1.begin(), p1.end());
    out.insert(out.end(), gap, 0.0f);
    out.insert(out.end(), p2.begin(), p2.end());
    return out;
}

} // namespace

void AudioPlayer::synthesizeBank() {
    clipSlash_ = synthSweep(kSampleRate, 0.11f, 880.0f, 260.0f, 0.70f);
    clipWheel_ = synthDualTone(kSampleRate, 0.18f, 440.0f, 659.25f, 0.60f);
    clipHit_   = synthSweep(kSampleRate, 0.08f, 520.0f, 140.0f, 0.75f);
    clipLock_  = synthDoublePulse(kSampleRate, 587.33f, 880.0f, 0.55f);
    clipLowHp_ = synthDoublePulse(kSampleRate, 440.0f, 349.23f, 0.55f);
}

std::vector<float>& AudioPlayer::clipForMut(waterengine::audio::AudioCueId id) {
    using waterengine::audio::AudioCueId;
    switch (id) {
    case AudioCueId::CastSlash:  return clipSlash_;
    case AudioCueId::CastWheel:  return clipWheel_;
    case AudioCueId::HitConfirm: return clipHit_;
    case AudioCueId::LockToggle: return clipLock_;
    case AudioCueId::LowHpAlert: return clipLowHp_;
    default:                     return clipSlash_;
    }
}

const std::vector<float>& AudioPlayer::clipFor(waterengine::audio::AudioCueId id) const {
    using waterengine::audio::AudioCueId;
    switch (id) {
    case AudioCueId::CastSlash:  return clipSlash_;
    case AudioCueId::CastWheel:  return clipWheel_;
    case AudioCueId::HitConfirm: return clipHit_;
    case AudioCueId::LockToggle: return clipLock_;
    case AudioCueId::LowHpAlert: return clipLowHp_;
    default:                     return clipSlash_;
    }
}

bool AudioPlayer::decode_wav_file(const std::string& wavPath, int targetSampleRate, std::vector<float>& outMonoPcm) {
    if (wavPath.empty() || targetSampleRate <= 0) return false;
    SDL_AudioSpec srcSpec{};
    Uint8* srcBuf = nullptr;
    Uint32 srcLen = 0;
    if (!SDL_LoadWAV(wavPath.c_str(), &srcSpec, &srcBuf, &srcLen)) {
        return false;
    }
    if (!srcBuf || srcLen == 0) {
        if (srcBuf) SDL_free(srcBuf);
        return false;
    }

    SDL_AudioSpec dstSpec{};
    dstSpec.format = SDL_AUDIO_F32;
    dstSpec.channels = 1;
    dstSpec.freq = targetSampleRate;

    Uint8* dstBuf = nullptr;
    int dstLen = 0;
    const bool converted = SDL_ConvertAudioSamples(&srcSpec, srcBuf, int(srcLen), &dstSpec, &dstBuf, &dstLen);
    SDL_free(srcBuf);
    if (!converted || !dstBuf || dstLen <= 0 || (dstLen % int(sizeof(float))) != 0) {
        if (dstBuf) SDL_free(dstBuf);
        return false;
    }

    const size_t sampleCount = size_t(dstLen) / sizeof(float);
    std::vector<float> decoded(sampleCount);
    std::memcpy(decoded.data(), dstBuf, size_t(dstLen));
    SDL_free(dstBuf);
    for (float& s : decoded) {
        if (!std::isfinite(s)) s = 0.0f;
    }
    outMonoPcm = std::move(decoded);
    return true;
}

bool AudioPlayer::load_wav_cue(waterengine::audio::AudioCueId id, const std::string& wavPath) {
    std::vector<float> decoded;
    if (!decode_wav_file(wavPath, kSampleRate, decoded)) return false;
    auto& slot = clipForMut(id);
    // Drop any active voices referencing the slot being replaced to avoid dangling pointers.
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(),
                                 [&](const ActiveVoice& v) { return v.pcm == &slot; }),
                  voices_.end());
    slot = std::move(decoded);
    return true;
}

bool AudioPlayer::load_named_wav(const std::string& id, const std::string& wavPath) {
    std::vector<float> decoded;
    if (!decode_wav_file(wavPath, kSampleRate, decoded)) return false;
    auto& slot = named_[id];
    std::erase_if(voices_, [&](const ActiveVoice& voice) { return voice.pcm == &slot; });
    slot = std::move(decoded);
    if (&slot==namedLoop_ || &slot==namedIntro_) set_bgm_playing(bgmPlaying_,true);
    return true;
}

bool AudioPlayer::set_music_layers(const std::vector<std::pair<std::string, float>>& layers, int fade_ms) {
    const int fadeSamples = std::max(0, fade_ms) * kSampleRate / 1000;
    std::vector<LayerVoice> next = std::move(layers_);
    for (auto& layer : next) layer.keep = false;
    bool any = false;
    for (const auto& [id, volume] : layers) {
        const auto it = named_.find(id);
        if (it == named_.end() || it->second.empty()) continue;
        any = true;
        const float target = std::clamp(volume, 0.0f, 1.0f);
        auto found = std::find_if(next.begin(), next.end(), [&](const LayerVoice& l) { return l.pcm == &it->second; });
        if (found == next.end()) {
            if (target <= 0.0f) continue;
            next.insert(next.end(), LayerVoice{&it->second, 0, fadeSamples > 0 ? 0.0f : target,
                                               target, fadeSamples, true});
            continue;
        }
        found->keep = true;
        found->target = target;
        found->fade_remaining = fadeSamples;
        if (fadeSamples == 0) found->gain = target;
    }
    for (auto& layer : next) {
        if (!layer.keep) {
            layer.target = 0.0f;
            layer.fade_remaining = fadeSamples;
            if (fadeSamples == 0) layer.gain = 0.0f;
        }
    }
    if (fadeSamples == 0)
        std::erase_if(next, [](const LayerVoice& l) { return !l.keep && l.gain <= 1e-5f; });
    layers_ = std::move(next);
    return any || layers.empty();
}

float AudioPlayer::layer_gain(std::string_view id) const {
    const auto it = named_.find(id);
    if (it == named_.end()) return 0.0f;
    for (const auto& layer : layers_)
        if (layer.pcm == &it->second) return layer.gain;
    return 0.0f;
}

bool AudioPlayer::play_named(std::string_view id, float gain) {
    const auto it = named_.find(id);
    if (it == named_.end() || !std::isfinite(gain)) return false;
    if (!scheduler_.suspended()) {
        if (voices_.size() >= scheduler_.config().max_concurrent * 2u) voices_.erase(voices_.begin());
        voices_.push_back({&it->second, 0, std::clamp(gain, 0.0f, 1.0f)});
    }
    return true;
}

bool AudioPlayer::load_bgm_wav(const std::string& wavPath) {
    std::vector<float> decoded;
    if (!decode_wav_file(wavPath, kSampleRate, decoded)) return false;
    namedLoop_=namedIntro_=nullptr;
    bgmIntroClip_.clear();
    bgmIntroActive_ = false;
    bgmClip_ = std::move(decoded);
    bgmCursor_ = 0;
    return true;
}

bool AudioPlayer::load_bgm_sequence(const std::string& introWavPath, const std::string& loopWavPath) {
    if (loopWavPath.empty()) return false;
    std::vector<float> loop;
    if (!decode_wav_file(loopWavPath, kSampleRate, loop)) return false;
    std::vector<float> intro;
    if (!introWavPath.empty() && !decode_wav_file(introWavPath, kSampleRate, intro)) return false;
    namedLoop_=namedIntro_=nullptr;
    bgmClip_ = std::move(loop);
    bgmIntroClip_ = std::move(intro);
    bgmCursor_ = 0;
    bgmIntroActive_ = !bgmIntroClip_.empty();
    return true;
}

bool AudioPlayer::use_named_bgm(std::string_view intro,std::string_view loop) {
    const auto tail=named_.find(loop);
    const auto opening=named_.find(intro);
    if (tail==named_.end() || (!intro.empty() && opening==named_.end())) return false;
    namedLoop_=&tail->second;
    namedIntro_=intro.empty() ? nullptr : &opening->second;
    set_bgm_playing(true,true);
    return true;
}

void AudioPlayer::clear_queued_output() {
    if (stream_) SDL_ClearAudioStream(stream_);
}

void AudioPlayer::clear_transients() {
    voices_.clear();
    scheduler_.drain_pending();
    clear_queued_output();
}

void AudioPlayer::set_bgm_playing(bool playing, bool restart) {
    bgmPlaying_ = playing;
    if (restart) {
        bgmCursor_ = 0;
        bgmIntroActive_ = !selected_intro().empty();
    }
}

void AudioPlayer::set_bgm_filter(float lowpass_hz, float gain, int attack_ms, int release_ms) {
    if (!std::isfinite(lowpass_hz) || !std::isfinite(gain)) return;
    const float cutoff = std::clamp(lowpass_hz, 20.0f, 24000.0f);
    const float g = std::clamp(gain, 0.0f, 1.0f);
    if (std::abs(cutoff - targetCutoffHz_) < 0.5f && std::abs(g - targetFilterGain_) < 1e-4f) return;
    const bool movingAway = cutoff < targetCutoffHz_ || g < targetFilterGain_;
    const int ms = std::clamp(movingAway ? attack_ms : release_ms, 0, 5000);
    targetCutoffHz_ = cutoff;
    targetFilterGain_ = g;
    const size_t n = size_t(ms) * size_t(kSampleRate) / 1000u;
    if (n == 0) {
        currentCutoffHz_ = targetCutoffHz_;
        currentFilterGain_ = targetFilterGain_;
        cutoffStep_ = filterGainStep_ = 0.0f;
        filterRampRemaining_ = 0;
        return;
    }
    cutoffStep_ = (targetCutoffHz_ - currentCutoffHz_) / float(n);
    filterGainStep_ = (targetFilterGain_ - currentFilterGain_) / float(n);
    filterRampRemaining_ = n;
    if (targetCutoffHz_ >= 23999.0f && std::abs(targetFilterGain_ - 1.0f) < 1e-4f) lowpassState_ = 0.0f;
}

void AudioPlayer::set_volumes(float master, float sfx, float bgm) {
    if (std::isfinite(master)) masterVolume_ = std::clamp(master, 0.0f, 1.0f);
    if (std::isfinite(sfx))    sfxVolume_    = std::clamp(sfx, 0.0f, 1.0f);
    if (std::isfinite(bgm))    bgmVolume_    = std::clamp(bgm, 0.0f, 1.0f);
}

bool AudioPlayer::init(bool silentMode) {
    silentMode_ = silentMode;
    synthesizeBank();
    voices_.clear();
    scheduler_.reset();

    if (silentMode_) {
        std::cout << "C03C_AUDIO backend=sdl3 mode=silent_verify device=bypassed" << std::endl;
        return true;
    }

    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::cout << "C03C_AUDIO backend=sdl3 mode=fallback_no_audio reason=" << SDL_GetError() << std::endl;
        return true;
    }
    sdlAudioInited_ = true;

    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_F32;
    spec.channels = 1;
    spec.freq = kSampleRate;

    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream_) {
        std::cout << "C03C_AUDIO backend=sdl3 mode=fallback_no_device reason=" << SDL_GetError() << std::endl;
        return true;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    std::cout << "C03C_AUDIO backend=sdl3 mode=live rate=" << kSampleRate << " ch=1 fmt=f32" << std::endl;
    return true;
}

void AudioPlayer::shutdown() {
    voices_.clear();
    if (stream_) {
        SDL_PauseAudioStreamDevice(stream_);
        SDL_ClearAudioStream(stream_);
        SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    if (sdlAudioInited_) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        sdlAudioInited_ = false;
    }
}

void AudioPlayer::set_suspended(bool suspended) {
    if (scheduler_.suspended() == suspended) return;
    scheduler_.set_suspended(suspended);
    if (suspended) {
        voices_.clear();
        if (stream_) {
            SDL_PauseAudioStreamDevice(stream_);
            SDL_ClearAudioStream(stream_);
        }
    } else {
        if (stream_) {
            SDL_ClearAudioStream(stream_);
            SDL_ResumeAudioStreamDevice(stream_);
        }
    }
}

bool AudioPlayer::trigger(waterengine::audio::AudioEventKey key, float gain) {
    return scheduler_.submit(key, gain);
}

bool AudioPlayer::define_music_state(std::string id,
                                     const std::vector<std::pair<std::string, float>>& layers,
                                     int fade_ms) {
    std::vector<waterengine::audio::MusicLayerWeight> weights;
    weights.reserve(layers.size());
    for (const auto& [name, volume] : layers) weights.push_back({name, volume});
    return director_.define_state(std::move(id), std::move(weights), fade_ms);
}

bool AudioPlayer::set_music_state(std::string_view id, waterengine::audio::MusicQuantize quantize) {
    return director_.set_state(std::string(id), quantize);
}

bool AudioPlayer::trigger_music_stinger(std::string_view id, float duck_gain, int duck_ms,
                                        waterengine::audio::MusicQuantize quantize) {
    return director_.trigger_stinger(std::string(id), duck_gain, duck_ms, quantize);
}

void AudioPlayer::apply_music_event(const waterengine::audio::MusicEvent& event) {
    using Kind = waterengine::audio::MusicEvent::Kind;
    if (event.kind == Kind::StateChanged) {
        const auto* def = director_.state(event.name);
        if (!def) return;
        std::vector<std::pair<std::string, float>> valid;
        for (const auto& layer : def->layers) {
            const auto it = named_.find(layer.layer);
            if (it != named_.end() && !it->second.empty()) valid.emplace_back(layer.layer, layer.volume);
        }
        (void)set_music_layers(valid, def->fade_ms);
        return;
    }
    if (event.kind == Kind::Stinger) {
        const auto it = named_.find(event.name);
        if (it == named_.end() || it->second.empty()) return;
        if (voices_.size() >= scheduler_.config().max_concurrent * 2u) voices_.erase(voices_.begin());
        voices_.push_back(ActiveVoice{&it->second, 0, 1.0f});
        duckTriggerGain_ = std::clamp(event.duck_gain, 0.0f, 1.0f);
        duckGain_ = std::min(duckGain_, duckTriggerGain_);
        duckHoldRemaining_ = size_t(std::max(0, event.duck_ms)) * size_t(kSampleRate) / 1000u;
    }
}

float AudioPlayer::next_duck_sample() {
    const float target = duckHoldRemaining_ > 0 ? duckTriggerGain_ : 1.0f;
    if (duckHoldRemaining_ > 0) --duckHoldRemaining_;
    const float coeff = target < duckGain_ ? 0.02f : 0.004f;
    duckGain_ += (target - duckGain_) * coeff;
    if (std::abs(target - duckGain_) < 1e-4f) duckGain_ = target;
    return duckGain_;
}

bool AudioPlayer::render_mix_segment(float* out, size_t count, std::span<const float> story) {
    const auto& intro = selected_intro();
    const auto& loop = selected_loop();
    const bool hasBgm = bgmPlaying_ && (!loop.empty() || !intro.empty());
    if (!hasBgm && voices_.empty() && layers_.empty() && story.empty()) {
        // Keep the stinger duck envelope moving even if only SFX are audible.
        for (size_t i = 0; i < count; ++i) (void)next_duck_sample();
        return false;
    }

    duckScratch_.resize(count);
    for (size_t i = 0; i < count; ++i) duckScratch_[i] = next_duck_sample();

    bool anySample = false;
    const float bgmGain = masterVolume_ * bgmVolume_;
    // Story stems share master/music gain and authored ducking, while legacy
    // short cues and the E7 layer cursors still use their original paths.
    for(std::size_t i=0;i<story.size();++i){
        const float v=story[i]*bgmGain*duckScratch_[i];
        out[i]+=v;
        anySample|=v!=0.f;
    }
    const auto bgm_filter_sample = [&](float sample) {
        if (filterRampRemaining_ > 0) {
            currentCutoffHz_ = std::clamp(currentCutoffHz_ + cutoffStep_, 20.0f, 24000.0f);
            currentFilterGain_ = std::clamp(currentFilterGain_ + filterGainStep_, 0.0f, 1.0f);
            if (--filterRampRemaining_ == 0) {
                currentCutoffHz_ = targetCutoffHz_;
                currentFilterGain_ = targetFilterGain_;
            }
        }
        float x = sample * currentFilterGain_;
        if (currentCutoffHz_ >= 23999.0f) {
            lowpassState_ = x;
            return x;
        }
        const float alpha = 1.0f - std::exp(-2.0f * kPi * currentCutoffHz_ / float(kSampleRate));
        lowpassState_ += alpha * (x - lowpassState_);
        return lowpassState_;
    };
    if (hasBgm) {
        size_t i = 0;
        while (i < count) {
            if (bgmIntroActive_ && !intro.empty()) {
                const size_t introLen = intro.size();
                const size_t take = std::min(count - i, introLen - bgmCursor_);
                for (size_t k = 0; k < take; ++k)
                    out[i + k] += bgm_filter_sample(intro[bgmCursor_ + k] * bgmGain) * duckScratch_[i + k];
                bgmCursor_ += take;
                i += take;
                if (bgmCursor_ >= introLen) {
                    bgmIntroActive_ = false;
                    bgmCursor_ = 0;
                }
                anySample = anySample || take > 0;
            } else {
                const size_t bgmLen = loop.size();
                if (bgmLen == 0) break;
                const size_t take = std::min(count - i, bgmLen - bgmCursor_);
                for (size_t k = 0; k < take; ++k)
                    out[i + k] += bgm_filter_sample(loop[bgmCursor_ + k] * bgmGain) * duckScratch_[i + k];
                bgmCursor_ += take;
                i += take;
                if (bgmCursor_ >= bgmLen) bgmCursor_ = 0;
                anySample = anySample || take > 0;
            }
        }
    }

    const float sfxGainScale = masterVolume_ * sfxVolume_;
    for (auto it = voices_.begin(); it != voices_.end(); ) {
        const auto& pcm = *it->pcm;
        const size_t avail = (it->cursor < pcm.size()) ? (pcm.size() - it->cursor) : 0;
        const size_t n = std::min(count, avail);
        const float vGain = it->gain * sfxGainScale;
        for (size_t i = 0; i < n; ++i) {
            out[i] += pcm[it->cursor + i] * vGain;
        }
        if (n > 0) anySample = true;
        it->cursor += n;
        if (it->cursor >= pcm.size()) {
            it = voices_.erase(it);
        } else {
            ++it;
        }
    }

    const bool layersActive = std::any_of(layers_.begin(), layers_.end(), [](const LayerVoice& l) {
        return l.gain > 1e-5f || l.target > 1e-5f;
    });
    if (anySample || layersActive) {
        const float layerScale = masterVolume_ * bgmVolume_;
        for (auto it = layers_.begin(); it != layers_.end(); ) {
            const auto& pcm = *it->pcm;
            if (pcm.empty()) { it = layers_.erase(it); continue; }
            for (size_t i = 0; i < count; ++i) {
                out[i] += pcm[it->cursor] * it->gain * layerScale * duckScratch_[i];
                if (it->fade_remaining > 0) {
                    const int remaining = it->fade_remaining;
                    it->gain += (it->target - it->gain) / float(std::max(remaining, 1));
                    if (--it->fade_remaining == 0) it->gain = it->target;
                }
                it->cursor += 1;
                if (it->cursor >= pcm.size()) it->cursor = 0;
            }
            if (!it->keep && it->gain <= 1e-5f && it->target <= 0.0f) it = layers_.erase(it);
            else ++it;
        }
        anySample = true;
    }

    // Soft-clip via tanh so concurrent BGM + SFX voices never clip or pop.
    for (size_t i = 0; i < count; ++i) {
        out[i] = std::tanh(out[i]);
    }
    return anySample;
}

size_t AudioPlayer::render_mix_samples(float* out, size_t count, std::span<const float> story) {
    story=story.first(std::min(story.size(),count));
    const auto batch = scheduler_.drain_pending();
    if (!scheduler_.suspended()) {
        for (const auto& cue : batch) {
            if (voices_.size() >= scheduler_.config().max_concurrent * 2u) {
                voices_.erase(voices_.begin());
            }
            voices_.push_back(ActiveVoice{&clipFor(cue.key.cue), 0, cue.gain});
        }
    }

    if (!out || count == 0 || scheduler_.suspended()) {
        return 0;
    }

    const auto advance = director_.advance(count);
    std::fill(out, out + count, 0.0f);
    bool anySample = false;
    size_t cursor = 0;
    size_t eventIndex = 0;
    while (cursor < count) {
        while (eventIndex < advance.events.size() &&
               size_t(advance.events[eventIndex].offset) <= cursor) {
            apply_music_event(advance.events[eventIndex]);
            ++eventIndex;
        }
        size_t next = count;
        if (eventIndex < advance.events.size())
            next = std::clamp<size_t>(size_t(advance.events[eventIndex].offset), cursor, count);
        if (next > cursor) {
            const auto start=std::min(cursor,story.size());
            if (render_mix_segment(out+cursor,next-cursor,
                    story.subspan(start,std::min(story.size()-start,next-cursor))))anySample=true;
            cursor = next;
        } else if (cursor == next && eventIndex < advance.events.size() &&
                   size_t(advance.events[eventIndex].offset) <= cursor) {
            // Apply events that land on the exact segment boundary before
            // rendering the following segment.
            apply_music_event(advance.events[eventIndex]);
            ++eventIndex;
        } else {
            break;
        }
    }
    return anySample ? count : 0;
}

bool AudioPlayer::pump_story(std::span<const float> pcm) {
    if(!stream_ || scheduler_.suspended() || pcm.empty() || pcm.size()>800u)return false;
    std::array<float,800> out{};
    // While story transport is active keep queue delay under two 60Hz
    // frames (not a physical speaker-driver latency measurement).
    const int queued=SDL_GetAudioStreamQueued(stream_);
    const bool room=queued>=0 && queued+int(pcm.size()*sizeof(float))<=int(1600u*sizeof(float));
    (void)render_mix_samples(out.data(),pcm.size(),pcm);
    // Render legacy cursors even when late; discarding this block preserves
    // the current story time instead of serially replaying delayed blocks.
    return room && SDL_PutAudioStreamData(stream_,out.data(),int(pcm.size()*sizeof(float)));
}

void AudioPlayer::pump() {
    if (!stream_) {
        // Still drain pending cues in silent/fallback mode so scheduler counters stay accurate.
        float dummy[1]{};
        (void)render_mix_samples(dummy, 0);
        return;
    }

    // Keep buffered audio under ~60 ms to stay responsive without underrun.
    const int queuedBytes = SDL_GetAudioStreamQueued(stream_);
    const int maxQueueBytes = int(kChunkSamples * 3u * sizeof(float));
    if (queuedBytes >= maxQueueBytes) {
        return;
    }

    float mix[kChunkSamples]{};
    const size_t written = render_mix_samples(mix, kChunkSamples);
    if (written > 0) {
        SDL_PutAudioStreamData(stream_, mix, int(written * sizeof(float)));
    }
}

} // namespace desktop
