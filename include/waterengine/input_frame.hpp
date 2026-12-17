#pragma once
#include <cstdint>

namespace waterengine::input {

// One fixed simulation tick. The owner supplies the seat and tick in its history.
// Storage layout is not a wire format. Encode individual fields explicitly.
struct Frame {
    int8_t x{}, z{};
    uint16_t held{}, pressed{}, released{};
    bool operator==(const Frame&) const = default;
};

constexpr bool valid_sample(Frame sample, uint16_t mask) {
    return sample.x != -128 && sample.z != -128 &&
           ((sample.held | sample.pressed | sample.released) & ~mask) == 0;
}

// Normalize local samples or rebase stored device samples after a correction.
// Simultaneous press/release survives when both endpoints have the same level.
constexpr Frame normalize(uint16_t previous, Frame sample, uint16_t mask) {
    if (sample.x == -128) sample.x = -127;
    if (sample.z == -128) sample.z = -127;
    sample.held &= mask;
    const uint16_t changed = (previous ^ sample.held) & mask;
    const uint16_t taps = sample.pressed & sample.released & mask & ~changed;
    sample.pressed = (changed & sample.held) | taps;
    sample.released = (changed & ~sample.held) | taps;
    return sample;
}

constexpr bool valid_transition(uint16_t previous, Frame frame, uint16_t mask) {
    return !(previous & ~mask) && normalize(previous,frame,mask) == frame;
}

constexpr Frame predict(Frame previous) {
    return {previous.x,previous.z,previous.held,0,0};
}

// Record all transitions between fixed ticks. Held levels survive consume().
class ButtonLatch {
public:
    void update(uint16_t button, bool down) {
        if (down) {
            pressed_ |= button & ~held_;
            held_ |= button;
        } else {
            released_ |= button & held_;
            held_ &= ~button;
        }
    }
    Frame consume(int8_t x, int8_t z) {
        Frame frame{x,z,held_,pressed_,released_};
        pressed_ = released_ = 0;
        return frame;
    }
private:
    uint16_t held_{}, pressed_{}, released_{};
};
} // namespace waterengine::input
