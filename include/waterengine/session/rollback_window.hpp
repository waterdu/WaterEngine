#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>

namespace waterengine::session {

// Generic, header-only, zero-heap-allocation fixed-tick input history ring and
// rollback window scheduler (WE-SESSION-ROLLBACK).
// Intentionally free of any game rules, wire protocol, or serialization format;
// games supply their own deterministic StateT, InputT, step callable, and optional
// state validator/rollback hooks.

enum class RollbackStatus : uint8_t {
    NoChange = 0,
    RolledBack = 1,
    OutOfWindow = 2,
    BeforeConfirmed = 3,
    InvalidInput = 4,
};

struct RollbackOutcome {
    RollbackStatus status = RollbackStatus::NoChange;
    uint32_t resimulated_ticks = 0;
    uint32_t rollback_to_tick = 0;
};

template <class InputT, size_t MaxPlayers, size_t Capacity>
class InputHistoryRing {
    static_assert(MaxPlayers >= 1, "MaxPlayers must be >= 1");
    static_assert(Capacity >= 2, "Capacity must be >= 2");

public:
    struct Entry {
        bool valid = false;
        uint32_t tick = 0;
        std::array<InputT, MaxPlayers> inputs{};
        std::array<bool, MaxPlayers> authoritative{};
    };

    void clear() noexcept {
        for (auto& e : ring_) {
            e.valid = false;
            e.tick = 0;
            e.authoritative.fill(false);
        }
    }

    void record(uint32_t tick,
                const std::array<InputT, MaxPlayers>& inputs,
                const std::array<bool, MaxPlayers>& authoritative) noexcept {
        auto& slot = ring_[tick % Capacity];
        slot.valid = true;
        slot.tick = tick;
        slot.inputs = inputs;
        slot.authoritative = authoritative;
    }

    const Entry* find(uint32_t tick) const noexcept {
        const auto& slot = ring_[tick % Capacity];
        return (slot.valid && slot.tick == tick) ? &slot : nullptr;
    }

    Entry* find(uint32_t tick) noexcept {
        auto& slot = ring_[tick % Capacity];
        return (slot.valid && slot.tick == tick) ? &slot : nullptr;
    }

    // Updates a single player's input at `tick`. Returns false if `tick` is not in the ring
    // or `player >= MaxPlayers`. Sets `out_changed` true iff the value differed.
    bool patch(uint32_t tick, size_t player, const InputT& input, bool& out_changed) noexcept {
        if (player >= MaxPlayers) return false;
        Entry* entry = find(tick);
        if (!entry) return false;
        out_changed = !(entry->inputs[player] == input);
        entry->inputs[player] = input;
        entry->authoritative[player] = true;
        return true;
    }

private:
    std::array<Entry, Capacity> ring_{};
};

template <class StateT, class InputT, size_t MaxPlayers = 2, size_t MaxWindow = 8>
class RollbackWindow {
    static_assert(MaxPlayers >= 1, "MaxPlayers must be >= 1");
    static_assert(MaxWindow >= 1, "MaxWindow must be >= 1");

public:
    static constexpr size_t kHistoryCapacity = MaxWindow + 2;

    explicit RollbackWindow(const StateT& initial_state = StateT{}, uint32_t start_tick = 0) noexcept {
        reset(initial_state, start_tick);
    }

    void reset(const StateT& initial_state, uint32_t start_tick = 0) noexcept {
        current_state_ = initial_state;
        current_tick_ = start_tick;
        oldest_tick_ = start_tick;
        confirmed_tick_ = start_tick;
        for (auto& slot : snapshots_) {
            slot.valid = false;
            slot.tick = 0;
        }
        inputs_.clear();
        store_snapshot(start_tick, initial_state);
    }

    // Advances simulation by one fixed tick from current_tick_ -> current_tick_ + 1.
    // `step_fn` signature: StateT(uint32_t tick, const StateT& state, const std::array<InputT, MaxPlayers>& inputs)
    template <class StepFn>
    const StateT& advance(const std::array<InputT, MaxPlayers>& inputs,
                          const std::array<bool, MaxPlayers>& authoritative,
                          StepFn&& step_fn) noexcept(noexcept(step_fn(0u, current_state_, inputs))) {
        const uint32_t tick = current_tick_;
        store_snapshot(tick, current_state_);
        inputs_.record(tick, inputs, authoritative);
        current_state_ = step_fn(tick, current_state_, inputs);
        ++current_tick_;
        store_snapshot(current_tick_, current_state_);
        if (current_tick_ > MaxWindow && current_tick_ - MaxWindow > oldest_tick_) {
            oldest_tick_ = current_tick_ - static_cast<uint32_t>(MaxWindow);
        }
        return current_state_;
    }

    // Applies a late authoritative input for (tick, player).
    // If tick is within [max(oldest_tick_, confirmed_tick_), current_tick_) and differs from predicted input:
    //   1. Restores pre-step snapshot S[tick]
    //   2. Invokes `on_rollback(tick)` (so presentation/audio/VFX can revoke unconfirmed cues)
    //   3. Re-simulates [tick, current_tick_) using stored inputs (propagating the updated input to
    //      subsequent non-authoritative ticks for `player` if `propagate_prediction == true`)
    template <class StepFn, class OnRollbackFn>
    RollbackOutcome apply_late_input(uint32_t tick,
                                     size_t player,
                                     const InputT& auth_input,
                                     StepFn&& step_fn,
                                     OnRollbackFn&& on_rollback,
                                     bool propagate_prediction = true) noexcept {
        if (player >= MaxPlayers || tick >= current_tick_) {
            return {RollbackStatus::InvalidInput, 0, tick};
        }
        if (tick < confirmed_tick_) {
            return {RollbackStatus::BeforeConfirmed, 0, tick};
        }
        if (tick < oldest_tick_) {
            return {RollbackStatus::OutOfWindow, 0, tick};
        }

        const SnapshotSlot* snap = find_snapshot(tick);
        if (!snap) {
            return {RollbackStatus::OutOfWindow, 0, tick};
        }

        bool changed = false;
        if (!inputs_.patch(tick, player, auth_input, changed)) {
            return {RollbackStatus::OutOfWindow, 0, tick};
        }

        // Propagate corrected input into subsequent predicted (non-authoritative) frames for this player.
        if (propagate_prediction) {
            for (uint32_t t = tick + 1; t < current_tick_; ++t) {
                auto* entry = inputs_.find(t);
                if (!entry || entry->authoritative[player]) break;
                if (!(entry->inputs[player] == auth_input)) {
                    entry->inputs[player] = auth_input;
                    changed = true;
                }
            }
        }

        if (!changed) {
            return {RollbackStatus::NoChange, 0, tick};
        }

        // Restore pre-step state and re-simulate [tick, current_tick_).
        current_state_ = snap->state;
        on_rollback(tick);

        uint32_t resim = 0;
        for (uint32_t t = tick; t < current_tick_; ++t) {
            const auto* entry = inputs_.find(t);
            if (!entry) {
                return {RollbackStatus::OutOfWindow, resim, tick};
            }
            store_snapshot(t, current_state_);
            current_state_ = step_fn(t, current_state_, entry->inputs);
            ++resim;
        }
        store_snapshot(current_tick_, current_state_);
        return {RollbackStatus::RolledBack, resim, tick};
    }

    // Advances the monotonic confirmed cursor up to min(up_to_tick, current_tick_).
    // Ticks strictly less than confirmed_tick_ can no longer be rolled back.
    uint32_t confirm_up_to(uint32_t up_to_tick) noexcept {
        const uint32_t clamped = (up_to_tick <= current_tick_) ? up_to_tick : current_tick_;
        if (clamped > confirmed_tick_) {
            confirmed_tick_ = clamped;
        }
        return confirmed_tick_;
    }

    // Atomically replaces session state from an authoritative snapshot (e.g. after OutOfWindow).
    // Returns false and leaves live state untouched if `validator(auth_state)` returns false.
    template <class ValidatorFn>
    bool resync(uint32_t auth_tick, const StateT& auth_state, ValidatorFn&& validator) noexcept {
        if (!validator(auth_state)) {
            return false;
        }
        reset(auth_state, auth_tick);
        return true;
    }

    const StateT& state() const noexcept { return current_state_; }
    uint32_t current_tick() const noexcept { return current_tick_; }
    uint32_t oldest_tick() const noexcept { return oldest_tick_; }
    uint32_t confirmed_tick() const noexcept { return confirmed_tick_; }

    const StateT* snapshot_at(uint32_t tick) const noexcept {
        const SnapshotSlot* s = find_snapshot(tick);
        return s ? &s->state : nullptr;
    }

    const typename InputHistoryRing<InputT, MaxPlayers, kHistoryCapacity>::Entry*
    input_at(uint32_t tick) const noexcept {
        return inputs_.find(tick);
    }

private:
    struct SnapshotSlot {
        bool valid = false;
        uint32_t tick = 0;
        StateT state{};
    };

    void store_snapshot(uint32_t tick, const StateT& st) noexcept {
        auto& slot = snapshots_[tick % kHistoryCapacity];
        slot.valid = true;
        slot.tick = tick;
        slot.state = st;
    }

    const SnapshotSlot* find_snapshot(uint32_t tick) const noexcept {
        const auto& slot = snapshots_[tick % kHistoryCapacity];
        return (slot.valid && slot.tick == tick) ? &slot : nullptr;
    }

    StateT current_state_{};
    uint32_t current_tick_ = 0;
    uint32_t oldest_tick_ = 0;
    uint32_t confirmed_tick_ = 0;
    std::array<SnapshotSlot, kHistoryCapacity> snapshots_{};
    InputHistoryRing<InputT, MaxPlayers, kHistoryCapacity> inputs_{};
};

} // namespace waterengine::session
