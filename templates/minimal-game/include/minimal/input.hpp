#pragma once

#include "waterengine/input_frame.hpp"

#include <cstdint>

namespace minimal {

inline constexpr uint16_t kActionLeft   = 1u << 0;
inline constexpr uint16_t kActionRight  = 1u << 1;
inline constexpr uint16_t kActionAttack = 1u << 2;
inline constexpr uint16_t kActionDash   = 1u << 3;
inline constexpr uint16_t kActionMask   = kActionLeft | kActionRight | kActionAttack | kActionDash;

// Platform-independent device adapter: physical key edges are latched by ButtonLatch
// and consumed once per fixed tick.
class DeviceInput {
public:
    void set_button(uint16_t action, bool down);
    waterengine::input::Frame sample();
    void clear();

private:
    waterengine::input::ButtonLatch latch_{};
    bool left_ = false;
    bool right_ = false;
};

} // namespace minimal
