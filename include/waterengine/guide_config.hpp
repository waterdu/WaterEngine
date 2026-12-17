#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine::config {

inline constexpr uint32_t kGuideSchemaVersion = 1;

// Read-only simulation summary passed into guide/UI evaluation.
struct SimSummary {
    uint16_t rules_version{};
    uint32_t tick{};
    uint32_t p1_hp{};
    uint32_t p1_max_hp{};
    uint32_t p2_hp{};
    uint32_t p2_max_hp{};
    uint32_t p1_mana{};
};

struct GuideStep {
    std::string id;
    int32_t hp_threshold_pct{}; // [1, 99]
    int32_t cooldown_ticks{};   // [0, 3600]
    std::string message;
    std::string next_step; // empty means terminal
};

struct GuideConfig {
    uint32_t schema_version{};
    uint32_t min_rules_version{};
    std::string entry_step;
    std::vector<GuideStep> steps;
};

struct LoadResult {
    bool ok = false;
    std::string file;
    std::string field;
    std::string reason;
};

struct GuidePrompt {
    std::string step_id;
    std::string message;
    std::string next_step;
};

// Keeps the last valid GuideConfig intact whenever a reload/load fails.
class GuideStore {
public:
    LoadResult load_json(std::string_view source_name, std::string_view json_text);
    LoadResult load_file(const std::string& path);

    bool has_active() const { return active_.has_value(); }
    const GuideConfig* active() const { return active_ ? &*active_ : nullptr; }
    const std::string& active_source() const { return active_source_; }

    // Pure read-only evaluation against a simulation summary.
    std::optional<GuidePrompt> evaluate(const SimSummary& summary,
                                        std::optional<uint32_t> last_trigger_tick,
                                        std::string_view current_step_id = {}) const;

private:
    std::optional<GuideConfig> active_;
    std::string active_source_;
};

} // namespace waterengine::config
