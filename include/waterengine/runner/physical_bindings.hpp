#pragma once

#include "waterengine/input_frame.hpp"

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace waterengine::runner {

// Device-neutral IDs. Zero is reserved for no physical input; numbering is
// supplied by the platform adapter and is not part of the gameplay protocol.
class PhysicalBindings {
public:
    static constexpr std::size_t max_physical_id = 516;

    // An input may drive one action; many distinct inputs may drive that action.
    constexpr bool bind(std::size_t physical, std::uint16_t single_bit) {
        if (!valid_id(physical) || !std::has_single_bit(single_bit) || map_[physical]) return false;
        map_[physical] = single_bit;
        return true;
    }

private:
    friend class PhysicalButtons;
    static constexpr bool valid_id(std::size_t physical) {
        return physical != 0 && physical <= max_physical_id;
    }
    std::array<std::uint16_t, max_physical_id + 1> map_{};
};

// Aggregate physical levels first, then latch the logical edges between ticks.
// A releasing alias cannot release the logical button while another is down.
class PhysicalButtons {
public:
    PhysicalButtons() = default;
    explicit PhysicalButtons(PhysicalBindings bindings) : bindings_(bindings) {}

    void update(std::size_t physical, bool down, bool repeat = false) {
        if (!PhysicalBindings::valid_id(physical)) return;
        const auto bit = bindings_.map_[physical];
        if (!bit) return;
        auto& state = states_[physical];
        if (!down) {
            if (state == State::down) release(bit);
            state = State::up; // Also acknowledges releases of suppressed inputs.
        } else if (!repeat && state == State::up) {
            state = State::down;
            if (refs_[std::countr_zero(bit)]++ == 0) latch_.update(bit, true);
        }
    }

    // Use for a DOWN owned by another route (e.g. UI). It may not arm until UP.
    void suppress(std::size_t physical) {
        if (!PhysicalBindings::valid_id(physical)) return;
        const auto bit = bindings_.map_[physical];
        if (!bit) return;
        auto& state = states_[physical];
        if (state == State::down) release(bit);
        state = State::suppressed;
    }

    // Ownership boundary: discard old levels and edges, but don't let keys
    // held across the boundary re-arm. Forward UP even when another owns input.
    void clear() {
        for (auto& state : states_) {
            if (state == State::down) state = State::suppressed;
        }
        refs_.fill(0);
        latch_ = {};
    }

    input::Frame consume(std::int8_t x, std::int8_t z) { return latch_.consume(x, z); }

private:
    enum class State : std::uint8_t { up, down, suppressed };

    void release(std::uint16_t bit) {
        if (--refs_[std::countr_zero(bit)] == 0) latch_.update(bit, false);
    }

    PhysicalBindings bindings_{};
    std::array<State, PhysicalBindings::max_physical_id + 1> states_{};
    std::array<std::size_t,16> refs_{};
    input::ButtonLatch latch_;
};

} // namespace waterengine::runner
