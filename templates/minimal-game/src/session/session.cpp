#include "minimal/session.hpp"

namespace minimal {

using waterengine::input::Frame;
using waterengine::input::normalize;
using waterengine::input::valid_sample;
using waterengine::input::valid_transition;

bool Session::submit(Frame raw) {
    if (!valid_sample(raw, kActionMask)) return false;
    const Frame frame = normalize(previous_held_, raw, kActionMask);
    if (!valid_transition(previous_held_, frame, kActionMask)) return false;
    const Result result = step(cfg_, state_, frame);
    state_ = result.next;
    previous_held_ = frame.held;
    history_.push_back(frame);
    return true;
}

ReplayReport Session::replay(const Config& cfg, const State& initial,
                             std::span<const Frame> inputs) {
    ReplayReport report{};
    report.ticks = uint32_t(inputs.size());
    State state = initial;
    uint16_t previous_held = 0;
    for (size_t i = 0; i < inputs.size(); ++i) {
        const Frame& frame = inputs[i];
        if (!valid_sample(frame, kActionMask) || !valid_transition(previous_held, frame, kActionMask)) {
            report.first_divergence = uint32_t(i);
            report.digest = digest(state);
            return report;
        }
        state = step(cfg, state, frame).next;
        previous_held = frame.held;
    }
    report.ok = true;
    report.digest = digest(state);
    return report;
}

ReplayReport Session::verify_replay() const {
    ReplayReport report = replay(cfg_, initial_, history_);
    if (report.ok && report.digest != digest(state_)) {
        report.ok = false;
        report.first_divergence = report.ticks;
    }
    return report;
}

} // namespace minimal
