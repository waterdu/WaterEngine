#include "minimal/input.hpp"

namespace minimal {

void DeviceInput::set_button(uint16_t action, bool down) {
    if (action & kActionLeft) left_ = down;
    if (action & kActionRight) right_ = down;
    latch_.update(action, down);
}

waterengine::input::Frame DeviceInput::sample() {
    int8_t x = 0;
    if (left_ != right_) x = right_ ? 127 : -127;
    return latch_.consume(x, 0);
}

void DeviceInput::clear() {
    latch_ = {};
    left_ = false;
    right_ = false;
}

} // namespace minimal
