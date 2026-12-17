#pragma once

#include "waterengine/input/input_kit.hpp"

#include <SDL3/SDL_scancode.h>

#include <cstdint>

namespace desktop {

// Thin SDL3 keyboard adapter built on waterengine::input::ActionMap.
// Isolates SDL3 headers strictly inside src/desktop/ so waterengine_core remains platform-free.
class DesktopActionInput {
public:
    explicit DesktopActionInput(std::uint16_t button_mask = 0x01FFu) noexcept
        : map_(button_mask) {}

    bool bind_axis(SDL_Scancode code, waterengine::input::AxisRole role) noexcept {
        return map_.bind_axis(static_cast<std::uint32_t>(code), role);
    }

    bool bind_action(SDL_Scancode code, std::uint16_t action_bit) noexcept {
        return map_.bind_action(static_cast<std::uint32_t>(code), action_bit);
    }

    void key(SDL_Scancode code, bool down) noexcept {
        map_.key(static_cast<std::uint32_t>(code), down);
    }

    [[nodiscard]] waterengine::input::Frame sample() noexcept {
        return map_.sample();
    }

    [[nodiscard]] bool left() const noexcept {
        return map_.axis_active(waterengine::input::AxisRole::NegX);
    }

    [[nodiscard]] bool right() const noexcept {
        return map_.axis_active(waterengine::input::AxisRole::PosX);
    }

    void clear() noexcept { map_.clear_state(); }
    void clear_bindings() noexcept { map_.clear_bindings(); }

private:
    waterengine::input::ActionMap map_;
};

} // namespace desktop
