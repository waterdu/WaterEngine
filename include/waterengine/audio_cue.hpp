#pragma once

#include <cstddef>
#include <cstdint>
#include <set>
#include <tuple>
#include <vector>

namespace waterengine::audio {

enum class AudioCueId : uint16_t {
    CastSlash = 1,
    CastWheel = 2,
    HitConfirm = 3,
    LockToggle = 4,
    LowHpAlert = 5,
};

struct AudioEventKey {
    uint32_t tick = 0;
    uint32_t source_id = 0;
    AudioCueId cue = AudioCueId::CastSlash;

    bool operator==(const AudioEventKey& rhs) const {
        return tick == rhs.tick && source_id == rhs.source_id && cue == rhs.cue;
    }
    bool operator<(const AudioEventKey& rhs) const {
        return std::tie(tick, source_id, cue) < std::tie(rhs.tick, rhs.source_id, rhs.cue);
    }
};

struct PendingCue {
    AudioEventKey key;
    float gain = 1.0f;
};

struct AudioConfig {
    uint32_t max_concurrent = 4;
    uint32_t dedup_window_ticks = 600;
    float master_gain = 0.35f;
};

// Platform-independent headless audio cue scheduler with rollback deduplication,
// per-frame concurrency throttling, and foreground/background mute semantics.
class AudioScheduler {
public:
    explicit AudioScheduler(AudioConfig cfg = {});

    // Submit a presentation audio cue. Returns true if accepted for playback.
    bool submit(AudioEventKey key, float gain = 1.0f);

    // Notify rollback to `rollback_to_tick`: drops unplayed pending cues at/after
    // that tick while keeping already-played keys so re-simulation never double-plays.
    void on_rollback(uint32_t rollback_to_tick);

    // Prune dedup history strictly older than confirmed_tick - dedup_window_ticks.
    void on_confirmed_tick(uint32_t confirmed_tick);

    // Foreground/background transition. Suspending mutes new cues and flushes pending queue.
    void set_suspended(bool suspended);
    bool suspended() const { return suspended_; }

    // Drain accepted cues for the current frame and advance played counter.
    std::vector<PendingCue> drain_pending();

    void reset();

    uint64_t played_count() const { return played_count_; }
    uint64_t deduped_count() const { return deduped_count_; }
    uint64_t throttled_count() const { return throttled_count_; }
    uint64_t suppressed_bg_count() const { return suppressed_bg_count_; }
    size_t dedup_history_size() const { return seen_keys_.size(); }
    const AudioConfig& config() const { return cfg_; }

private:
    AudioConfig cfg_;
    bool suspended_ = false;
    std::set<AudioEventKey> seen_keys_;
    std::vector<PendingCue> pending_;
    uint64_t played_count_ = 0;
    uint64_t deduped_count_ = 0;
    uint64_t throttled_count_ = 0;
    uint64_t suppressed_bg_count_ = 0;
};

} // namespace waterengine::audio
