#include "waterengine/script_runtime.hpp"

#include <fstream>
#include <sstream>

namespace waterengine::script {

bool EventRecorder::record_hint(uint32_t tick,
                                const std::string& step_id,
                                const std::string& message,
                                const std::string& resource_id,
                                const std::string& sound_id) {
    // Stable presentation dedup key: same (tick, step_id, sound_id) will never double-fire on rollback replay.
    const std::string key = std::to_string(tick) + "|" + step_id + "|" + sound_id;
    if (!dedup_keys_.insert(key).second) {
        return false;
    }
    events_.push_back(RecordedEvent{tick, step_id, message, resource_id, sound_id});
    return true;
}

ScriptRuntime::ScriptRuntime(bool dev_reload_enabled, HostLimits limits)
    : dev_reload_enabled_(dev_reload_enabled), limits_(limits) {}

void ScriptRuntime::register_resource(std::string resource_id) {
    resources_.insert(resource_id);
    if (active_) active_->register_resource(resource_id);
    if (pending_) pending_->register_resource(resource_id);
}

ReloadResult ScriptRuntime::build_candidate_chunk(std::string_view module_name,
                                                  std::string_view source,
                                                  std::unique_ptr<LuaHost>& out_host) {
    auto candidate = std::make_unique<LuaHost>(limits_);
    if (!candidate->valid()) {
        return {false, "candidate_vm_init_failed"};
    }
    for (const auto& r : resources_) {
        candidate->register_resource(r);
    }

    const auto loaded = candidate->load_chunk(module_name, source);
    if (!loaded.ok) {
        return {false, loaded.error};
    }

    // Dry-run validation against an inert summary so missing entrypoints, init aborts,
    // or bad return types are caught BEFORE touching the active runtime or external recorder.
    config::SimSummary probe{3, 0, 10000, 10000, 10000, 10000, 1000};
    const auto probed = candidate->eval_summary(probe);
    if (!probed.ok) {
        return {false, "candidate_validation_failed: " + probed.error};
    }
    // Discard any staged side effects from the validation probe.
    candidate->clear_emitted_hints();

    out_host = std::move(candidate);
    return {true, ""};
}

ReloadResult ScriptRuntime::load_initial_chunk(std::string_view module_name, std::string_view source) {
    std::unique_ptr<LuaHost> candidate;
    const auto res = build_candidate_chunk(module_name, source, candidate);
    if (!res.ok) return res;

    active_ = std::move(candidate);
    pending_.reset();
    generation_ = 1;
    active_subscriptions_ = {"sim.summary"};
    active_timers_ = {"hint.cooldown"};
    return {true, ""};
}

ReloadResult ScriptRuntime::load_initial_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {false, "cannot_open_script: " + path};
    std::ostringstream oss;
    oss << in.rdbuf();
    return load_initial_chunk(path, oss.str());
}

ReloadResult ScriptRuntime::stage_reload_chunk(std::string_view module_name, std::string_view source) {
    if (!dev_reload_enabled_) {
        return {false, "reload_disabled_in_release"};
    }
    std::unique_ptr<LuaHost> candidate;
    const auto res = build_candidate_chunk(module_name, source, candidate);
    if (!res.ok) {
        // Keep active_ and any existing state completely untouched.
        return res;
    }
    pending_ = std::move(candidate);
    return {true, ""};
}

ReloadResult ScriptRuntime::stage_reload_file(const std::string& path) {
    if (!dev_reload_enabled_) {
        return {false, "reload_disabled_in_release"};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) return {false, "cannot_open_script: " + path};
    std::ostringstream oss;
    oss << in.rdbuf();
    return stage_reload_chunk(path, oss.str());
}

bool ScriptRuntime::commit_frame_boundary() {
    if (!pending_) return false;
    // Unregister all old subscriptions & timers, then swap once on the frame boundary.
    active_subscriptions_.clear();
    active_timers_.clear();
    active_ = std::move(pending_);
    ++generation_;
    active_subscriptions_.push_back("sim.summary");
    active_timers_.push_back("hint.cooldown");
    return true;
}

CallResult ScriptRuntime::tick_summary(const config::SimSummary& summary, EventRecorder& recorder) {
    if (!active_) return {false, std::nullopt, "no_active_script"};
    if (background_) {
        // Paused in background: do not emit hints or mutate recorder.
        return {true, std::nullopt, ""};
    }

    active_->clear_emitted_hints();
    const auto res = active_->eval_summary(summary);
    if (!res.ok) return res;

    for (const auto& h : active_->emitted_hints()) {
        recorder.record_hint(summary.tick, h.step_id, h.message, h.resource_id, "sfx.low_hp");
    }
    return res;
}

} // namespace waterengine::script
