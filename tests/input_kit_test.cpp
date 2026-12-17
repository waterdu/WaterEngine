#include "waterengine/input/input_kit.hpp"

#include <iostream>
#include <limits>
#include <stdexcept>

namespace {

void check(bool ok, const char* msg) {
    if (!ok) throw std::runtime_error(msg);
}

void test_touch_input() {
    using namespace waterengine::input;
    TouchInput touch(0x000Fu, 0.12f);

    // Deadzone suppresses noise.
    touch.stick(0.05f, -0.11f);
    check(touch.sample() == Frame{}, "deadzone failed");

    // NaN resets stick safely.
    touch.stick(std::numeric_limits<float>::quiet_NaN(), 1.0f);
    check(touch.sample() == Frame{}, "nan stick not cleared");

    // Full stick + single-tick tap + cancel_stick.
    touch.stick(1.0f, -0.5f);
    touch.button(1u << 0, true);
    touch.button(1u << 0, false);
    touch.button(1u << 8, true); // outside button_mask 0x000F -> ignored
    const Frame f1 = touch.sample();
    check(f1.x == 127 && f1.z == -64 && f1.pressed == 1u && f1.released == 1u && f1.held == 0u,
          "touch tap edge failed");

    touch.cancel_stick();
    const Frame f2 = touch.sample();
    check(f2 == Frame{}, "cancel_stick failed");
}

void test_action_map_aliases_and_clear() {
    using namespace waterengine::input;
    ActionMap map(0x000Fu);

    check(map.bind_axis(10, AxisRole::PosX), "bind PosX #1");
    check(map.bind_axis(11, AxisRole::PosX), "bind PosX #2");
    check(map.bind_axis(12, AxisRole::NegX), "bind NegX");
    check(map.bind_action(20, 1u << 0), "bind action A #1");
    check(map.bind_action(21, 1u << 0), "bind action A #2");
    check(!map.bind_action(22, 0u), "reject zero bit");
    check(!map.bind_action(22, 3u), "reject multi-bit");
    check(!map.bind_action(22, 1u << 9), "reject out-of-mask bit");

    // Hold two aliases for action A, release first -> action A must remain held without released edge.
    map.key(20, true);
    map.key(21, true);
    const Frame f1 = map.sample();
    check(f1.held == 1u && f1.pressed == 1u && f1.released == 0u, "alias initial press");

    map.key(20, false);
    const Frame f2 = map.sample();
    check(f2.held == 1u && f2.pressed == 0u && f2.released == 0u, "alias premature release");

    map.key(21, false);
    const Frame f3 = map.sample();
    check(f3.held == 0u && f3.pressed == 0u && f3.released == 1u, "alias final release");

    // Multi-key axis + lost focus clear_state.
    map.key(10, true);
    map.key(11, true);
    map.key(10, false);
    check(map.axis_active(AxisRole::PosX) && map.sample().x == 127, "axis alias hold");
    map.clear_state();
    check(!map.axis_active(AxisRole::PosX) && map.sample() == Frame{}, "clear_state residue");
}

void test_merge_frames() {
    using namespace waterengine::input;
    const Frame a{100, -50, 1u, 1u, 0u};
    const Frame b{80, 127, 2u, 0u, 1u};
    const Frame m = merge_frames(a, b, 0x000Fu);
    check(m.x == 127 && m.z == 77, "merge clamp failed");
    check(m.held == 3u && m.pressed == 1u && m.released == 0u, "merge held suppression failed");
}

} // namespace

int main() {
    try {
        test_touch_input();
        test_action_map_aliases_and_clear();
        test_merge_frames();
        std::cout << "WE-INPUT-KIT PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "WE-INPUT-KIT FAIL: " << e.what() << '\n';
        return 1;
    }
}
