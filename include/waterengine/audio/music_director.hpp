#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace waterengine::audio {

// Sample-accurate beat grid and quantized music state machine.
// Deterministic, platform-independent (no SDL/clock/thread dependency) so the
// same timing can be shared by the desktop mixer and headless unit tests.
enum class MusicQuantize : uint8_t { Immediate = 0, Beat = 1, Bar = 2 };

struct MusicLayerWeight {
    std::string layer;
    float volume = 1.0f;
    bool operator==(const MusicLayerWeight&) const = default;
};

struct MusicStateDef {
    std::string id;
    std::vector<MusicLayerWeight> layers;
    int fade_ms = 80;
    bool operator==(const MusicStateDef&) const = default;
};

struct MusicEvent {
    enum class Kind : uint8_t { StateChanged = 0, Stinger = 1 };
    Kind kind = Kind::StateChanged;
    // Offset in samples relative to the start of the advance() buffer.
    int offset = 0;
    std::string name;
    float duck_gain = 1.0f;
    int duck_ms = 0;
    bool operator==(const MusicEvent&) const = default;
};

struct MusicAdvanceResult {
    std::vector<MusicEvent> events;
    uint32_t beats_crossed = 0;
    uint32_t bars_crossed = 0;
};

class MusicDirector {
public:
    static constexpr int kDefaultSampleRate = 48000;
    static constexpr double kMinBpm = 20.0;
    static constexpr double kMaxBpm = 400.0;
    static constexpr int kMinBeatsPerBar = 1;
    static constexpr int kMaxBeatsPerBar = 16;

    void set_grid(double bpm, int beats_per_bar, int sample_rate = kDefaultSampleRate) {
        if (!std::isfinite(bpm) || bpm < kMinBpm || bpm > kMaxBpm) return;
        if (beats_per_bar < kMinBeatsPerBar || beats_per_bar > kMaxBeatsPerBar) return;
        if (sample_rate < 8000 || sample_rate > 192000) return;
        bpm_ = bpm;
        beats_per_bar_ = beats_per_bar;
        sample_rate_ = sample_rate;
        // Rebase phase at the current transport position so a live tempo change
        // never jumps the audible beat backwards or fires a spurious boundary.
        grid_origin_ = position_;
        beats_crossed_ = 0;
        bars_crossed_ = 0;
        configured_ = true;
        if (pending_state_) pending_state_->due = next_boundary(position_, pending_state_->quantize);
        if (pending_stinger_) pending_stinger_->due = next_boundary(position_, pending_stinger_->quantize);
    }

    bool configured() const { return configured_; }
    double bpm() const { return bpm_; }
    int beats_per_bar() const { return beats_per_bar_; }
    int sample_rate() const { return sample_rate_; }
    uint64_t position_samples() const { return position_; }
    uint64_t beat_length_samples() const {
        return uint64_t(std::llround(double(sample_rate_) * 60.0 / std::max(bpm_, kMinBpm)));
    }
    uint64_t bar_length_samples() const { return beat_length_samples() * uint64_t(beats_per_bar_); }
    uint32_t beats_crossed() const { return beats_crossed_; }
    uint32_t bars_crossed() const { return bars_crossed_; }
    // Beat index within the current bar, 0-based.
    uint32_t beat_in_bar() const {
        const uint64_t beat = beat_length_samples();
        if (!configured_ || beat == 0) return 0;
        return uint32_t(((position_ - grid_origin_) / beat) % uint64_t(beats_per_bar_));
    }
    float beat_phase() const {
        const uint64_t beat = beat_length_samples();
        if (!configured_ || beat == 0) return 0.0f;
        return float((position_ - grid_origin_) % beat) / float(beat);
    }
    // Next quantized boundary strictly after the current position.
    uint64_t next_beat_sample() const { return next_boundary(position_, MusicQuantize::Beat); }
    uint64_t next_bar_sample() const { return next_boundary(position_, MusicQuantize::Bar); }
    uint64_t next_state_sample() const { return pending_state_ ? pending_state_->due : position_; }
    uint64_t next_stinger_sample() const { return pending_stinger_ ? pending_stinger_->due : position_; }

    bool define_state(std::string id, std::vector<MusicLayerWeight> layers, int fade_ms = 80) {
        if (id.empty() || layers.empty() || fade_ms < 0 || fade_ms > 5000) return false;
        for (const auto& l : layers) {
            if (l.layer.empty() || !std::isfinite(l.volume) || l.volume < 0.0f || l.volume > 1.0f)
                return false;
        }
        for (auto& s : states_) {
            if (s.id == id) {
                s.layers = std::move(layers);
                s.fade_ms = fade_ms;
                return true;
            }
        }
        states_.push_back(MusicStateDef{std::move(id), std::move(layers), fade_ms});
        return true;
    }

    bool has_state(std::string_view id) const {
        return std::any_of(states_.begin(), states_.end(), [&](const MusicStateDef& s) { return s.id == id; });
    }
    const MusicStateDef* state(std::string_view id) const {
        for (const auto& s : states_)
            if (s.id == id) return &s;
        return nullptr;
    }
    const std::vector<MusicStateDef>& states() const { return states_; }

    // Request a state change. Immediate events fire at offset 0 of the next
    // non-zero advance() call; Beat/Bar events wait for the next boundary
    // strictly after the request position. A newer request coalesces an older
    // pending request.
    bool set_state(std::string id, MusicQuantize quantize = MusicQuantize::Bar) {
        if (!has_state(id)) return false;
        pending_state_ = PendingState{std::move(id), quantize, next_boundary(position_, quantize)};
        return true;
    }

    bool trigger_stinger(std::string id, float duck_gain = 0.72f, int duck_ms = 260,
                         MusicQuantize quantize = MusicQuantize::Immediate) {
        if (id.empty() || !std::isfinite(duck_gain) || duck_gain < 0.0f || duck_gain > 1.0f ||
            duck_ms < 0 || duck_ms > 5000)
            return false;
        pending_stinger_ = PendingStinger{std::move(id), std::clamp(duck_gain, 0.0f, 1.0f), duck_ms, quantize,
                                          next_boundary(position_, quantize)};
        return true;
    }

    const std::string& current_state() const { return current_state_; }
    const std::string& pending_state() const { return pending_state_ ? pending_state_->id : empty_; }
    const std::string& pending_stinger() const { return pending_stinger_ ? pending_stinger_->id : empty_; }

    // Advance the transport by `frames` samples and return every state/stinger
    // event whose quantized boundary falls inside [position, position+frames),
    // with offsets relative to the start of this advance.
    MusicAdvanceResult advance(uint64_t frames) {
        MusicAdvanceResult out;
        if (frames == 0) return out;

        // Events due at the exact buffer start (immediate requests or a
        // boundary reached at the previous buffer's end) land at offset 0.
        if (pending_state_ && pending_state_->due <= position_) {
            current_state_ = pending_state_->id;
            out.events.push_back(MusicEvent{MusicEvent::Kind::StateChanged, 0, current_state_, 1.0f, 0});
            pending_state_.reset();
        }
        if (pending_stinger_ && pending_stinger_->due <= position_) {
            out.events.push_back(MusicEvent{MusicEvent::Kind::Stinger, 0, pending_stinger_->id,
                                            pending_stinger_->duck_gain, pending_stinger_->duck_ms});
            pending_stinger_.reset();
        }

        const uint64_t start = position_;
        const uint64_t end = start + frames;
        if (configured_) {
            const uint64_t beat = beat_length_samples();
            const uint64_t bar = bar_length_samples();
            // A boundary reached exactly at the previous buffer's end belongs
            // to this buffer's offset 0; count it once here (never grid origin).
            const uint64_t rel0 = position_ - grid_origin_;
            if (rel0 > 0 && beat > 0 && rel0 % beat == 0) ++out.beats_crossed;
            if (rel0 > 0 && bar > 0 && rel0 % bar == 0) ++out.bars_crossed;
            uint64_t cur = start;
            while (cur < end) {
                const uint64_t rel = cur - grid_origin_;
                const uint64_t to_beat = beat - rel % beat;
                const uint64_t to_bar = bar - rel % bar;
                const uint64_t step = std::min(to_beat, to_bar);
                const uint64_t bound = cur + step;
                if (bound >= end) break;
                const int offset = int(bound - start);
                if (to_beat == step) ++out.beats_crossed;
                if (to_bar == step) ++out.bars_crossed;
                if (pending_state_ && pending_state_->due == bound) {
                    current_state_ = pending_state_->id;
                    out.events.push_back(MusicEvent{MusicEvent::Kind::StateChanged, offset, current_state_, 1.0f, 0});
                    pending_state_.reset();
                }
                if (pending_stinger_ && pending_stinger_->due == bound) {
                    out.events.push_back(MusicEvent{MusicEvent::Kind::Stinger, offset, pending_stinger_->id,
                                                    pending_stinger_->duck_gain, pending_stinger_->duck_ms});
                    pending_stinger_.reset();
                }
                cur = bound;
            }
            beats_crossed_ += out.beats_crossed;
            bars_crossed_ += out.bars_crossed;
        }
        position_ = end;
        return out;
    }

    void reset_transport() {
        position_ = 0;
        grid_origin_ = 0;
        beats_crossed_ = 0;
        bars_crossed_ = 0;
        pending_state_.reset();
        pending_stinger_.reset();
    }

private:
    struct PendingState {
        std::string id;
        MusicQuantize quantize = MusicQuantize::Bar;
        uint64_t due = 0;
    };
    struct PendingStinger {
        std::string id;
        float duck_gain = 0.72f;
        int duck_ms = 260;
        MusicQuantize quantize = MusicQuantize::Immediate;
        uint64_t due = 0;
    };

    uint64_t next_boundary(uint64_t from, MusicQuantize q) const {
        if (q == MusicQuantize::Immediate || !configured_) return from;
        const uint64_t span = q == MusicQuantize::Beat ? beat_length_samples() : bar_length_samples();
        if (span == 0) return from;
        const uint64_t rel = from >= grid_origin_ ? from - grid_origin_ : 0;
        return from + (span - rel % span);
    }

    bool configured_ = false;
    double bpm_ = 120.0;
    int beats_per_bar_ = 4;
    int sample_rate_ = kDefaultSampleRate;
    uint64_t position_ = 0;
    uint64_t grid_origin_ = 0;
    uint32_t beats_crossed_ = 0;
    uint32_t bars_crossed_ = 0;
    std::string current_state_;
    std::string empty_;
    std::vector<MusicStateDef> states_;
    std::optional<PendingState> pending_state_;
    std::optional<PendingStinger> pending_stinger_;
};

} // namespace waterengine::audio