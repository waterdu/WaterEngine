#include "waterengine/audio_cue.hpp"

#include <algorithm>

namespace waterengine::audio {

AudioScheduler::AudioScheduler(AudioConfig cfg) : cfg_(cfg) {
    if (cfg_.max_concurrent == 0) cfg_.max_concurrent = 1;
    cfg_.master_gain = std::clamp(cfg_.master_gain, 0.0f, 1.0f);
}

bool AudioScheduler::submit(AudioEventKey key, float gain) {
    if (seen_keys_.find(key) != seen_keys_.end()) {
        ++deduped_count_;
        return false;
    }

    if (suspended_) {
        // Record the key so returning to foreground never replays stale background events.
        seen_keys_.insert(key);
        ++suppressed_bg_count_;
        return false;
    }

    if (pending_.size() >= cfg_.max_concurrent) {
        ++throttled_count_;
        return false;
    }

    seen_keys_.insert(key);
    const float clamped = std::clamp(gain, 0.0f, 1.0f) * cfg_.master_gain;
    pending_.push_back(PendingCue{key, clamped});
    return true;
}

void AudioScheduler::on_rollback(uint32_t rollback_to_tick) {
    // Discard unplayed pending cues at/after rollback_to_tick, while keeping
    // seen_keys_ intact so already-triggered events do not double-play on resimulation.
    pending_.erase(
        std::remove_if(pending_.begin(), pending_.end(),
                       [rollback_to_tick](const PendingCue& c) {
                           return c.key.tick >= rollback_to_tick;
                       }),
        pending_.end());
}

void AudioScheduler::on_confirmed_tick(uint32_t confirmed_tick) {
    if (confirmed_tick <= cfg_.dedup_window_ticks) return;
    const uint32_t cutoff = confirmed_tick - cfg_.dedup_window_ticks;
    for (auto it = seen_keys_.begin(); it != seen_keys_.end(); ) {
        if (it->tick < cutoff) {
            it = seen_keys_.erase(it);
        } else {
            // std::set<AudioEventKey> is ordered by tick first.
            break;
        }
    }
}

void AudioScheduler::set_suspended(bool suspended) {
    if (suspended_ == suspended) return;
    suspended_ = suspended;
    if (suspended_) {
        pending_.clear();
    }
}

std::vector<PendingCue> AudioScheduler::drain_pending() {
    std::vector<PendingCue> out;
    out.swap(pending_);
    played_count_ += out.size();
    return out;
}

void AudioScheduler::reset() {
    suspended_ = false;
    seen_keys_.clear();
    pending_.clear();
    played_count_ = 0;
    deduped_count_ = 0;
    throttled_count_ = 0;
    suppressed_bg_count_ = 0;
}

} // namespace waterengine::audio
