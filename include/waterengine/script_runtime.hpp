#pragma once

#include "waterengine/lua_host.hpp"

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine::script {

struct RecordedEvent {
    uint32_t tick{};
    std::string step_id;
    std::string message;
    std::string resource_id;
    std::string sound_id;
};

// Headless presentation event recorder with rollback-safe deduplication.
class EventRecorder {
public:
    // Returns true if recorded (first time for key), false if deduplicated.
    bool record_hint(uint32_t tick,
                     const std::string& step_id,
                     const std::string& message,
                     const std::string& resource_id,
                     const std::string& sound_id);

    const std::vector<RecordedEvent>& events() const { return events_; }
    size_t count() const { return events_.size(); }
    void clear() {
        events_.clear();
        dedup_keys_.clear();
    }

private:
    std::vector<RecordedEvent> events_;
    std::set<std::string> dedup_keys_;
};

struct ReloadResult {
    bool ok = false;
    std::string error;
};

// Manages safe dev-only hot reload with candidate staging, frame-boundary swap,
// automatic subscription/timer teardown, background pause, and rollback dedup.
class ScriptRuntime {
public:
    explicit ScriptRuntime(bool dev_reload_enabled, HostLimits limits = {});

    void register_resource(std::string resource_id);

    // Initial load (allowed in both dev and release).
    ReloadResult load_initial_chunk(std::string_view module_name, std::string_view source);
    ReloadResult load_initial_file(const std::string& path);

    // Dev-only hot reload: validates into isolated candidate without touching active_.
    ReloadResult stage_reload_chunk(std::string_view module_name, std::string_view source);
    ReloadResult stage_reload_file(const std::string& path);

    // Commits staged candidate atomically on frame boundary and clears old subscriptions/timers.
    bool commit_frame_boundary();

    // Foreground/background lifecycle.
    void set_background(bool in_background) { background_ = in_background; }
    bool is_background() const { return background_; }

    // Evaluates read-only simulation summary and emits deduplicated events into recorder.
    CallResult tick_summary(const config::SimSummary& summary, EventRecorder& recorder);

    bool has_active() const { return active_ != nullptr; }
    bool has_pending_reload() const { return pending_ != nullptr; }
    uint32_t active_generation() const { return generation_; }
    size_t active_subscription_count() const { return active_subscriptions_.size(); }
    size_t active_timer_count() const { return active_timers_.size(); }

private:
    ReloadResult build_candidate_chunk(std::string_view module_name,
                                       std::string_view source,
                                       std::unique_ptr<LuaHost>& out_host);

    bool dev_reload_enabled_ = false;
    bool background_ = false;
    HostLimits limits_;
    std::set<std::string> resources_;

    std::unique_ptr<LuaHost> active_;
    std::unique_ptr<LuaHost> pending_;
    uint32_t generation_ = 0;

    // Subscriptions and timers owned by the active generation; torn down atomically on swap.
    std::vector<std::string> active_subscriptions_;
    std::vector<std::string> active_timers_;
};

} // namespace waterengine::script
