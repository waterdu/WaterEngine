#include "waterengine/audio/music_director.hpp"

#include <iostream>

using waterengine::audio::MusicDirector;
using waterengine::audio::MusicEvent;
using waterengine::audio::MusicQuantize;

namespace {
int failures = 0;
void check(bool cond, const char* what) {
    if (!cond) {
        std::cerr << "FAIL: " << what << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    MusicDirector d;
    // Invalid configuration is rejected and leaves the director unconfigured.
    d.set_grid(0.0, 4);
    check(!d.configured(), "bpm 0 rejected");
    d.set_grid(120.0, 0);
    check(!d.configured(), "beats_per_bar 0 rejected");
    d.set_grid(120.0, 5, 1000);
    check(!d.configured(), "low sample rate rejected");

    d.set_grid(120.0, 4, 48000);
    check(d.configured(), "configured");
    check(d.beat_length_samples() == 24000, "120 BPM beat = 24000 samples");
    check(d.bar_length_samples() == 96000, "4/4 bar = 96000 samples");
    check(d.next_beat_sample() == 24000, "next beat from 0");
    check(d.next_bar_sample() == 96000, "next bar from 0");

    // State definitions validate their inputs.
    check(!d.define_state("", {{"a", 1.0f}}), "empty state id rejected");
    check(!d.define_state("bad", {}), "empty layer list rejected");
    check(!d.define_state("bad", {{"a", 1.5f}}), "layer volume out of range rejected");
    check(!d.define_state("bad", {{"a", 1.0f}}, -1), "negative fade rejected");
    check(d.define_state("calm", {{"music.base", 1.0f}, {"music.battle", 0.0f}}, 120), "define calm");
    check(d.define_state("battle", {{"music.base", 1.0f}, {"music.battle", 1.0f}}, 80), "define battle");
    check(d.has_state("calm") && !d.has_state("boss"), "has_state");
    check(!d.set_state("boss"), "unknown state rejected");

    // Immediate state change fires at offset 0 of the next advance.
    check(d.set_state("calm", MusicQuantize::Immediate), "set calm immediate");
    auto r = d.advance(960);
    check(r.events.size() == 1 && r.events[0].kind == MusicEvent::Kind::StateChanged &&
              r.events[0].name == "calm" && r.events[0].offset == 0,
          "immediate state event at offset 0");
    check(d.current_state() == "calm", "current state calm");

    // Beat-quantized switch waits for the next beat boundary, reported at the
    // exact sample offset within the buffer.
    d.reset_transport();
    // request at position 0; beat boundary is 24000. Advance 20000 -> no switch.
    check(d.set_state("battle", MusicQuantize::Beat), "queue battle on beat");
    r = d.advance(20000);
    check(r.events.empty() && d.current_state() == "calm" && d.pending_state() == "battle",
          "no premature beat switch");
    r = d.advance(10000); // covers [20000,30000), boundary at 24000 -> offset 4000
    check(r.events.size() == 1 && r.events[0].name == "battle" && r.events[0].offset == 4000,
          "beat-quantized switch at offset 4000");
    check(r.beats_crossed == 1 && r.bars_crossed == 0, "beat counters");
    check(d.current_state() == "battle" && d.pending_state().empty(), "pending cleared");

    // Bar-quantized switch ignores intermediate beats and fires on the bar line.
    d.reset_transport();
    check(d.set_state("calm", MusicQuantize::Immediate), "calm immediate again");
    r = d.advance(1);
    check(r.events.size() == 1 && r.events[0].name == "calm", "immediate flushed");
    check(d.set_state("battle", MusicQuantize::Bar), "queue battle on bar");
    r = d.advance(96000 - 1); // [1, 96000): no boundary reached yet
    check(r.events.empty() && d.pending_state() == "battle", "bar switch not before bar line");
    r = d.advance(10); // crosses sample 96000 at offset 0
    check(r.events.size() == 1 && r.events[0].name == "battle" && r.events[0].offset == 0,
          "bar switch at exact bar line");
    check(r.bars_crossed == 1 && d.bars_crossed() == 1, "bar counter");

    // Coalescing: a newer quantized request replaces the older one.
    d.reset_transport();
    check(d.set_state("calm", MusicQuantize::Bar), "old pending bar");
    check(d.set_state("battle", MusicQuantize::Beat), "new pending beat");
    r = d.advance(24000);
    check(r.events.size() == 0, "strictly after 0 the boundary is 24000");
    r = d.advance(1); // crosses 24000 at offset 0
    check(r.events.size() == 1 && r.events[0].name == "battle", "coalesced request won");

    // Stinger with ducking events, immediate and beat-quantized.
    check(!d.trigger_stinger("", 0.7f, 100), "empty stinger rejected");
    check(!d.trigger_stinger("hit", 1.5f, 100), "duck gain out of range rejected");
    check(!d.trigger_stinger("hit", 0.7f, -1), "negative duck duration rejected");
    d.reset_transport();
    check(d.trigger_stinger("stinger.win", 0.6f, 300, MusicQuantize::Immediate), "immediate stinger");
    r = d.advance(10);
    check(r.events.size() == 1 && r.events[0].kind == MusicEvent::Kind::Stinger &&
              r.events[0].name == "stinger.win" && r.events[0].duck_gain == 0.6f &&
              r.events[0].duck_ms == 300 && r.events[0].offset == 0,
          "stinger event payload");
    check(d.trigger_stinger("stinger.lose", 0.8f, 120, MusicQuantize::Beat), "beat stinger");
    r = d.advance(24000);
    check(r.events.size() == 1 && r.events[0].offset == 23990 && r.events[0].name == "stinger.lose",
          "beat stinger on boundary");

    // Tempo change rebases phase at the current position: no spurious boundary.
    d.reset_transport();
    (void)d.advance(10000);
    d.set_grid(180.0, 4, 48000);
    check(d.beat_length_samples() == 16000, "180 BPM = 16000 samples");
    check(d.beat_in_bar() == 0 && d.beat_phase() == 0.0f, "phase rebased");
    check(d.next_beat_sample() == 26000, "next beat after rebase");
    r = d.advance(100);
    check(r.events.empty() && r.beats_crossed == 0, "no spurious boundary after tempo change");

    // Multi-bar advance counts beats and bars accurately.
    d.reset_transport();
    d.set_grid(120.0, 4, 48000);
    r = d.advance(96000 * 2 + 24000 + 1);
    check(r.bars_crossed == 2 && r.beats_crossed == 9, "two bars plus one beat counted");

    if (failures) return 1;
    std::cout << "MUSIC_DIRECTOR_OK\n";
    return 0;
}