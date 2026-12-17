#include "minimal/input.hpp"
#include "minimal/session.hpp"

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace minimal;
using waterengine::input::Frame;

namespace {

void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

void test_input() {
    DeviceInput device;
    device.set_button(kActionAttack, true);
    device.set_button(kActionAttack, false);
    const auto tap = device.sample();
    check((tap.held & kActionAttack) == 0, "short tap should not stay held");
    check((tap.pressed & kActionAttack) != 0 && (tap.released & kActionAttack) != 0,
          "short tap edges missing");
    const auto next = device.sample();
    check(next == waterengine::input::Frame{}, "short tap edges must be consumed once");

    device.set_button(kActionRight, true);
    const auto right = device.sample();
    check(right.x == 127 && (right.held & kActionRight) != 0, "right axis/action missing");
    device.set_button(kActionLeft, true);
    const auto both = device.sample();
    check(both.x == 0 && (both.held & (kActionLeft | kActionRight)) == (kActionLeft | kActionRight),
          "opposite directions should cancel axis but retain held bits");
    device.clear();
    check(device.sample() == waterengine::input::Frame{}, "clear left residue");
}

void test_simulation() {
    Config cfg{};
    cfg.min_x = -1000;
    cfg.max_x = 1000;
    cfg.speed_per_tick = 500;
    State s{};
    const Result moved = step(cfg, s, Frame{127, 0, kActionRight, 0, 0});
    check(moved.next.x == 500 && moved.next.vx == 500 && moved.next.tick == 1, "move step mismatch");
    const Result clamped = step(cfg, State{1, 900, 0, 0}, Frame{127, 0, kActionRight, 0, 0});
    check(clamped.next.x == 1000 && clamped.next.vx == 100, "clamp/vx mismatch");

    State attackState{};
    const auto press = step(cfg, attackState, Frame{0, 0, kActionAttack, kActionAttack, 0});
    check(press.events.size() == 1 && press.events[0].kind == EventKind::Attack, "attack event missing");
    check(press.next.cooldown == cfg.attack_cooldown, "attack cooldown not set");
    const auto repeat = step(cfg, press.next, Frame{0, 0, kActionAttack, kActionAttack, 0});
    check(repeat.events.empty(), "attack bypassed cooldown");
    State cooled = press.next;
    cooled.cooldown = 1;
    const auto ready = step(cfg, cooled, Frame{0, 0, kActionAttack, kActionAttack, 0});
    check(ready.events.size() == 1, "attack should fire when cooldown expires");

    State a{};
    const auto r1 = step(cfg, a, Frame{64, 0, 0, 0, 0});
    const auto r2 = step(cfg, a, Frame{64, 0, 0, 0, 0});
    check(r1.next == r2.next && digest(r1.next) == digest(r2.next), "step not deterministic");
}

void test_replay() {
    Session session;
    DeviceInput device;
    for (uint32_t tick = 0; tick < 60; ++tick) {
        if (tick == 5) device.set_button(kActionRight, true);
        if (tick == 20) {
            device.set_button(kActionRight, false);
            device.set_button(kActionAttack, true);
        }
        if (tick == 21) device.set_button(kActionAttack, false);
        check(session.submit(device.sample()), "valid scripted input rejected");
    }
    const auto report = session.verify_replay();
    check(report.ok && report.ticks == 60, "clean replay failed");
    check(report.digest == digest(session.state()), "replay digest mismatch");

    auto history = session.history();
    history[10].held ^= kActionAttack;
    const auto bad = Session::replay(session.config(), session.initial_state(), history);
    check(!bad.ok, "tampered replay accepted");
    check(bad.first_divergence <= 10, "tampered first divergence not localized");
}

void test_invalid() {
    Session session;
    check(!session.submit(Frame{0, 0, uint16_t(1u << 15), 0, 0}), "out-of-mask action accepted");
    check(!session.submit(Frame{-128, 0, 0, 0, 0}), "axis sentinel accepted");
    const auto bad_history = [] {
        std::vector<Frame> frames{{0, 0, kActionAttack, 0, 0}};
        return Session::replay(Config{}, State{}, frames);
    }();
    check(!bad_history.ok && bad_history.first_divergence == 0, "invalid transition accepted");
}

} // namespace

int main(int argc, char** argv) {
    try {
        const std::string suite = (argc > 1) ? argv[1] : "";
        if (suite == "input") test_input();
        else if (suite == "simulation") test_simulation();
        else if (suite == "replay") test_replay();
        else if (suite == "invalid") test_invalid();
        else throw std::runtime_error("usage: minimal_tests input|simulation|replay|invalid");
        std::cout << "MINIMAL_TEST_OK suite=" << suite << "\n";
    } catch (const std::exception& e) {
        std::cerr << "MINIMAL_TEST_FAIL: " << e.what() << "\n";
        return 1;
    }
    return 0;
}
