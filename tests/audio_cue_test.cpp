#include "waterengine/audio_cue.hpp"

#include <iostream>

using namespace waterengine::audio;

namespace {

int fail(const char* msg) {
    std::cerr << "AUDIO_CUE_TEST FAIL: " << msg << '\n';
    return 1;
}

} // namespace

int main() {
    // 1. Normal submission & playback.
    AudioConfig cfg{};
    cfg.max_concurrent = 3;
    cfg.dedup_window_ticks = 60;
    cfg.master_gain = 0.5f;
    AudioScheduler sched(cfg);

    if (!sched.submit({10, 1, AudioCueId::CastSlash}, 1.0f)) return fail("initial submit rejected");
    if (!sched.submit({10, 2, AudioCueId::CastSlash}, 1.0f)) return fail("distinct source rejected");
    if (!sched.submit({10, 1, AudioCueId::HitConfirm}, 0.8f)) return fail("distinct cue rejected");

    // 2. Per-frame concurrency cap (4th concurrent cue on same frame must be throttled).
    if (sched.submit({10, 3, AudioCueId::CastWheel}, 1.0f)) return fail("concurrency cap did not throttle");
    if (sched.throttled_count() != 1) return fail("expected throttled_count == 1");

    const auto batch1 = sched.drain_pending();
    if (batch1.size() != 3) return fail("expected 3 drained cues");
    if (sched.played_count() != 3) return fail("expected played_count == 3");

    // 3. Rollback & re-simulation deduplication: already-played keys must not double-play.
    sched.on_rollback(10);
    if (sched.submit({10, 1, AudioCueId::CastSlash}, 1.0f)) return fail("rollback replay was not deduplicated");
    if (sched.submit({10, 1, AudioCueId::HitConfirm}, 0.8f)) return fail("second rollback replay not deduplicated");
    if (sched.deduped_count() != 2) return fail("expected deduped_count == 2");
    if (!sched.drain_pending().empty()) return fail("rollback replay leaked into pending queue");

    // New event discovered during re-simulation at tick 11 must still play.
    if (!sched.submit({11, 1, AudioCueId::CastWheel}, 1.0f)) return fail("new resim event rejected");
    if (sched.drain_pending().size() != 1) return fail("new resim event not drained");

    // 4. Pending unplayed event cancelled by rollback before drain.
    if (!sched.submit({20, 1, AudioCueId::LockToggle}, 1.0f)) return fail("tick 20 submit failed");
    sched.on_rollback(20);
    if (!sched.drain_pending().empty()) return fail("unplayed rolled-back cue should be discarded");

    // 5. Foreground / background mute & resume semantics.
    if (!sched.submit({30, 1, AudioCueId::LowHpAlert}, 1.0f)) return fail("tick 30 pre-bg submit failed");
    sched.set_suspended(true); // Must flush unplayed pending queue
    if (!sched.suspended()) return fail("scheduler should report suspended");
    if (!sched.drain_pending().empty()) return fail("pending queue not cleared on suspend");

    if (sched.submit({31, 1, AudioCueId::CastSlash}, 1.0f)) return fail("cue accepted while suspended");
    if (sched.suppressed_bg_count() != 1) return fail("expected suppressed_bg_count == 1");

    sched.set_suspended(false);
    // Returning to foreground must NOT replay tick 31 that happened in background.
    if (sched.submit({31, 1, AudioCueId::CastSlash}, 1.0f)) return fail("stale background cue replayed after resume");
    // Fresh foreground event at tick 32 must play cleanly.
    if (!sched.submit({32, 1, AudioCueId::LockToggle}, 1.0f)) return fail("fresh foreground cue rejected after resume");
    if (sched.drain_pending().size() != 1) return fail("fresh foreground cue not drained");

    // 6. Confirmed tick window pruning keeps dedup history bounded.
    const size_t beforePrune = sched.dedup_history_size();
    sched.on_confirmed_tick(120); // cutoff = 60 -> prunes ticks 10, 11, 20, 30, 31, 32
    if (sched.dedup_history_size() != 0 || beforePrune == 0) {
        return fail("confirmed tick window failed to prune expired dedup keys");
    }

    std::cout << "AUDIO_CUE_TEST PASS: dedup/rollback/throttle/bg_mute/prune ok\n";
    return 0;
}
