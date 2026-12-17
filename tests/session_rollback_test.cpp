#include "waterengine/session/rollback_window.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <new>

namespace {

std::atomic<uint64_t> g_allocs{0};
std::atomic<bool> g_track{false};

} // namespace

void* operator new(std::size_t sz) {
    if (g_track.load(std::memory_order_relaxed)) {
        g_allocs.fetch_add(1, std::memory_order_relaxed);
    }
    if (void* p = std::malloc(sz == 0 ? 1 : sz)) return p;
    throw std::bad_alloc{};
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }

namespace {

using namespace waterengine::session;

struct DemoInput {
    int32_t dx = 0;
    uint8_t btn = 0;
    bool operator==(const DemoInput&) const = default;
};

struct DemoState {
    std::array<int32_t, 2> pos{0, 100};
    uint32_t timer = 0;
    uint64_t event_hash = 14695981039346656037ULL;
    bool valid = true;
    bool operator==(const DemoState&) const = default;
};

DemoState step_demo(uint32_t tick, const DemoState& s, const std::array<DemoInput, 2>& in) noexcept {
    DemoState n = s;
    n.pos[0] += in[0].dx;
    n.pos[1] += in[1].dx;
    n.timer = tick + 1;
    if (in[0].btn || in[1].btn) {
        n.event_hash ^= (uint64_t(tick + 1) << 16) ^ uint64_t(in[0].btn * 31 + in[1].btn * 7);
        n.event_hash *= 1099511628211ULL;
    }
    return n;
}

bool check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << '\n';
        return false;
    }
    return true;
}

bool test_rollback_window_and_parity() {
    RollbackWindow<DemoState, DemoInput, 2, 8> win;
    DemoState clean{};

    // Truth inputs for 20 ticks: P1 starts moving and pressing button at tick 10.
    std::array<std::array<DemoInput, 2>, 20> truth{};
    for (uint32_t t = 0; t < 20; ++t) {
        truth[t][0] = {1, (t % 4 == 0) ? uint8_t{1} : uint8_t{0}};
        truth[t][1] = (t >= 10) ? DemoInput{-2, 1} : DemoInput{0, 0};
    }

    // Advance 15 ticks predicting P1 as idle from tick 10..14.
    for (uint32_t t = 0; t < 15; ++t) {
        const std::array<DemoInput, 2> in{truth[t][0], (t < 10) ? truth[t][1] : DemoInput{0, 0}};
        const std::array<bool, 2> auth{true, t < 10};
        win.advance(in, auth, step_demo);
    }

    // Confirm ticks 0..9.
    win.confirm_up_to(10);
    if (!check(win.confirmed_tick() == 10, "confirmed cursor == 10")) return false;

    // Late authoritative input for P1 at tick 10 arrives (5 ticks late <= 8 window).
    uint32_t cb_tick = 999;
    const auto out = win.apply_late_input(10, 1, truth[10][1], step_demo, [&](uint32_t t) { cb_tick = t; });
    if (!check(out.status == RollbackStatus::RolledBack && out.resimulated_ticks == 5 && cb_tick == 10,
               "late input rolled back 5 ticks")) return false;

    // Identical late input at tick 11 should be a no-op (already propagated!).
    const auto noop = win.apply_late_input(11, 1, truth[11][1], step_demo, [&](uint32_t) {});
    if (!check(noop.status == RollbackStatus::NoChange && noop.resimulated_ticks == 0,
               "matching late input is NoChange")) return false;

    // Advance remaining ticks 15..19.
    for (uint32_t t = 15; t < 20; ++t) {
        win.advance(truth[t], {true, true}, step_demo);
    }

    // Compare against clean run from tick 0.
    for (uint32_t t = 0; t < 20; ++t) {
        clean = step_demo(t, clean, truth[t]);
    }
    if (!check(win.state() == clean, "rollback state matches clean run identically")) return false;
    return true;
}

bool test_boundaries_and_resync() {
    RollbackWindow<DemoState, DemoInput, 2, 8> win;
    for (uint32_t t = 0; t < 14; ++t) {
        win.advance({DemoInput{1, 0}, DemoInput{0, 0}}, {true, false}, step_demo);
    }
    // oldest_tick == 6; tick 4 is out of window.
    const auto oow = win.apply_late_input(4, 1, DemoInput{-1, 0}, step_demo, [](uint32_t) {});
    if (!check(oow.status == RollbackStatus::OutOfWindow, "tick 4 rejected as OutOfWindow")) return false;

    // Confirm up to 10; tick 9 is before confirmed cursor.
    win.confirm_up_to(10);
    const auto bef = win.apply_late_input(9, 1, DemoInput{-1, 0}, step_demo, [](uint32_t) {});
    if (!check(bef.status == RollbackStatus::BeforeConfirmed, "tick 9 rejected as BeforeConfirmed")) return false;

    // Invalid player index & future tick rejected.
    const auto bad_p = win.apply_late_input(11, 2, DemoInput{}, step_demo, [](uint32_t) {});
    const auto bad_t = win.apply_late_input(14, 0, DemoInput{}, step_demo, [](uint32_t) {});
    if (!check(bad_p.status == RollbackStatus::InvalidInput && bad_t.status == RollbackStatus::InvalidInput,
               "invalid player/tick rejected")) return false;

    // Atomic resync: invalid snapshot rejected without mutating live state.
    const DemoState snapshot_before = win.state();
    DemoState invalid_state{};
    invalid_state.valid = false;
    const bool ok_bad = win.resync(20, invalid_state, [](const DemoState& s) { return s.valid; });
    if (!check(!ok_bad && win.state() == snapshot_before && win.current_tick() == 14,
               "invalid resync state rejected atomically")) return false;

    // Valid resync succeeds and resets window/confirmed cursor cleanly.
    DemoState auth_state{{50, 60}, 20, 12345ULL, true};
    const bool ok_good = win.resync(20, auth_state, [](const DemoState& s) { return s.valid; });
    if (!check(ok_good && win.state() == auth_state && win.current_tick() == 20 &&
               win.confirmed_tick() == 20 && win.oldest_tick() == 20,
               "valid resync updates frontier")) return false;
    return true;
}

bool test_zero_heap_allocs() {
    RollbackWindow<DemoState, DemoInput, 2, 8> win;
    g_allocs.store(0, std::memory_order_seq_cst);
    g_track.store(true, std::memory_order_seq_cst);

    for (uint32_t t = 0; t < 120; ++t) {
        win.advance({DemoInput{1, uint8_t(t & 1)}, DemoInput{0, 0}}, {true, false}, step_demo);
        if (t >= 6 && t % 5 == 0) {
            (void)win.apply_late_input(t - 4, 1, DemoInput{-1, 1}, step_demo, [](uint32_t) {});
            win.confirm_up_to(t - 5);
        }
    }

    g_track.store(false, std::memory_order_seq_cst);
    const uint64_t n = g_allocs.load(std::memory_order_seq_cst);
    if (!check(n == 0, "zero heap allocations on hot path")) {
        std::cerr << "Observed allocs: " << n << '\n';
        return false;
    }
    return true;
}

} // namespace

int main() {
    if (!test_rollback_window_and_parity()) return 1;
    if (!test_boundaries_and_resync()) return 1;
    if (!test_zero_heap_allocs()) return 1;
    std::cout << "WE_SESSION_ROLLBACK_TEST PASS (0 heap allocs on hot path)\n";
    return 0;
}
