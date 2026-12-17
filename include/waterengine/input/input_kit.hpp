#pragma once

#include "waterengine/input_frame.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace waterengine::input {

// Platform-agnostic virtual stick + action button adapter (touch / mobile / headless).
// Pure C++20, zero OS/SDL dependency.
class TouchInput {
public:
    explicit TouchInput(std::uint16_t button_mask = 0x01FFu, float deadzone = 0.12f) noexcept
        : button_mask_(button_mask), deadzone_(std::clamp(deadzone, 0.0f, 0.95f)) {}

    void stick(float nx, float nz) noexcept {
        if (!std::isfinite(nx) || !std::isfinite(nz)) {
            x_ = 0;
            z_ = 0;
            return;
        }
        const float cx = std::clamp(nx, -1.0f, 1.0f);
        const float cz = std::clamp(nz, -1.0f, 1.0f);
        x_ = (std::fabs(cx) < deadzone_) ? std::int8_t{0} : static_cast<std::int8_t>(std::lround(cx * 127.0f));
        z_ = (std::fabs(cz) < deadzone_) ? std::int8_t{0} : static_cast<std::int8_t>(std::lround(cz * 127.0f));
    }

    void cancel_stick() noexcept {
        x_ = 0;
        z_ = 0;
    }

    void button(std::uint16_t action_bit, bool down) noexcept {
        const std::uint16_t masked = static_cast<std::uint16_t>(action_bit & button_mask_);
        if (masked == 0) return;
        buttons_.update(masked, down);
    }

    [[nodiscard]] Frame sample() noexcept {
        return buttons_.consume(x_, z_);
    }

    void clear() noexcept {
        x_ = 0;
        z_ = 0;
        buttons_ = {};
    }

    [[nodiscard]] std::uint16_t button_mask() const noexcept { return button_mask_; }

private:
    std::uint16_t button_mask_{0x01FFu};
    float deadzone_{0.12f};
    std::int8_t x_{0};
    std::int8_t z_{0};
    ButtonLatch buttons_{};
};

enum class AxisRole : std::uint8_t {
    PosX = 0,
    NegX = 1,
    PosZ = 2,
    NegZ = 3
};

// Platform-agnostic multi-key alias mapper (supports up to 16 aliases per axis/action bit).
// Releasing one alias never prematurely releases an action while another alias remains held.
class ActionMap {
public:
    static constexpr std::size_t kMaxBindings = 64;

    explicit ActionMap(std::uint16_t button_mask = 0x01FFu) noexcept
        : button_mask_(button_mask) {}

    bool bind_axis(std::uint32_t keycode, AxisRole role) noexcept {
        if (binding_count_ >= kMaxBindings) return false;
        const std::size_t r = static_cast<std::size_t>(role);
        if (axis_alias_count_[r] >= 16u) return false;
        bindings_[binding_count_++] = Binding{keycode, true, role, 0, axis_alias_count_[r]++};
        return true;
    }

    bool bind_action(std::uint32_t keycode, std::uint16_t action_bit) noexcept {
        if (binding_count_ >= kMaxBindings) return false;
        const std::uint16_t masked = static_cast<std::uint16_t>(action_bit & button_mask_);
        if (masked == 0 || (masked & (masked - 1u)) != 0) return false; // single valid bit
        const unsigned bit_idx = bit_index(masked);
        if (bit_idx >= 16u || action_alias_count_[bit_idx] >= 16u) return false;
        bindings_[binding_count_++] = Binding{keycode, false, AxisRole::PosX, masked, action_alias_count_[bit_idx]++};
        return true;
    }

    void clear_bindings() noexcept {
        binding_count_ = 0;
        axis_alias_count_.fill(0);
        action_alias_count_.fill(0);
        clear_state();
    }

    void key(std::uint32_t keycode, bool down) noexcept {
        for (std::size_t i = 0; i < binding_count_; ++i) {
            const auto& b = bindings_[i];
            if (b.keycode != keycode) continue;
            const std::uint16_t alias_bit = static_cast<std::uint16_t>(1u << b.alias_slot);
            if (b.is_axis) {
                auto& mask = axis_held_[static_cast<std::size_t>(b.axis_role)];
                if (down) mask |= alias_bit;
                else mask = static_cast<std::uint16_t>(mask & ~alias_bit);
            } else {
                const unsigned idx = bit_index(b.action_bit);
                auto& mask = action_held_[idx];
                if (down) mask |= alias_bit;
                else mask = static_cast<std::uint16_t>(mask & ~alias_bit);
                buttons_.update(b.action_bit, mask != 0);
            }
        }
    }

    [[nodiscard]] Frame sample() noexcept {
        const int dx = (axis_held_[static_cast<std::size_t>(AxisRole::PosX)] != 0 ? 1 : 0) -
                       (axis_held_[static_cast<std::size_t>(AxisRole::NegX)] != 0 ? 1 : 0);
        const int dz = (axis_held_[static_cast<std::size_t>(AxisRole::PosZ)] != 0 ? 1 : 0) -
                       (axis_held_[static_cast<std::size_t>(AxisRole::NegZ)] != 0 ? 1 : 0);
        return buttons_.consume(static_cast<std::int8_t>(127 * dx),
                                static_cast<std::int8_t>(127 * dz));
    }

    [[nodiscard]] bool axis_active(AxisRole role) const noexcept {
        return axis_held_[static_cast<std::size_t>(role)] != 0;
    }

    void clear_state() noexcept {
        axis_held_.fill(0);
        action_held_.fill(0);
        buttons_ = {};
    }

private:
    struct Binding {
        std::uint32_t keycode{};
        bool is_axis{};
        AxisRole axis_role{};
        std::uint16_t action_bit{};
        std::uint8_t alias_slot{};
    };

    static constexpr unsigned bit_index(std::uint16_t single_bit) noexcept {
        unsigned idx = 0;
        while (idx < 16u && ((single_bit >> idx) & 1u) == 0u) ++idx;
        return idx;
    }

    std::uint16_t button_mask_{0x01FFu};
    std::array<Binding, kMaxBindings> bindings_{};
    std::size_t binding_count_{0};
    std::array<std::uint8_t, 4> axis_alias_count_{};
    std::array<std::uint8_t, 16> action_alias_count_{};
    std::array<std::uint16_t, 4> axis_held_{};
    std::array<std::uint16_t, 16> action_held_{};
    ButtonLatch buttons_{};
};

// Deterministically merges two sampled input frames (e.g., Desktop + Touch).
// Held buttons suppress spurious release edges from the other device.
[[nodiscard]] inline Frame merge_frames(const Frame& a,
                                        const Frame& b,
                                        std::uint16_t button_mask = 0x01FFu) noexcept {
    Frame out{};
    out.x = static_cast<std::int8_t>(std::clamp(int(a.x) + int(b.x), -127, 127));
    out.z = static_cast<std::int8_t>(std::clamp(int(a.z) + int(b.z), -127, 127));
    out.held = static_cast<std::uint16_t>((a.held | b.held) & button_mask);
    out.pressed = static_cast<std::uint16_t>((a.pressed | b.pressed) & button_mask);
    out.released = static_cast<std::uint16_t>(((a.released | b.released) & ~out.held) & button_mask);
    return out;
}

} // namespace waterengine::input
