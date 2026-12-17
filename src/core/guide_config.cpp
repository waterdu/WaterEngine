#include "waterengine/guide_config.hpp"

#include <cctype>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <variant>

namespace waterengine::config {
namespace {

struct JsonValue;
using JsonObject = std::map<std::string, JsonValue>;
using JsonArray = std::vector<JsonValue>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, int64_t, std::string, JsonArray, JsonObject> data;

    bool is_object() const { return std::holds_alternative<JsonObject>(data); }
    bool is_array() const { return std::holds_alternative<JsonArray>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_int() const { return std::holds_alternative<int64_t>(data); }

    const JsonObject& as_object() const { return std::get<JsonObject>(data); }
    const JsonArray& as_array() const { return std::get<JsonArray>(data); }
    const std::string& as_string() const { return std::get<std::string>(data); }
    int64_t as_int() const { return std::get<int64_t>(data); }
};

class Parser {
public:
    explicit Parser(std::string_view src) : src_(src) {}

    bool parse(JsonValue& out, std::string& err_field, std::string& err_reason) {
        skip_ws();
        if (pos_ >= src_.size()) {
            err_field = "$";
            err_reason = "empty_or_truncated_json";
            return false;
        }
        if (!parse_value(out, "$", err_field, err_reason)) return false;
        skip_ws();
        if (pos_ != src_.size()) {
            err_field = "$";
            err_reason = "trailing_characters_after_root";
            return false;
        }
        return true;
    }

private:
    std::string_view src_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    bool parse_value(JsonValue& out, const std::string& path,
                     std::string& err_field, std::string& err_reason) {
        skip_ws();
        if (pos_ >= src_.size()) {
            err_field = path;
            err_reason = "unexpected_eof_truncated";
            return false;
        }
        const char c = src_[pos_];
        if (c == '{') return parse_object(out, path, err_field, err_reason);
        if (c == '[') return parse_array(out, path, err_field, err_reason);
        if (c == '"') {
            std::string s;
            if (!parse_string(s, path, err_field, err_reason)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_int(out, path, err_field, err_reason);
        }
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        err_field = path;
        err_reason = "invalid_json_token";
        return false;
    }

    bool parse_object(JsonValue& out, const std::string& path,
                      std::string& err_field, std::string& err_reason) {
        ++pos_; // '{'
        JsonObject obj;
        skip_ws();
        if (pos_ >= src_.size()) {
            err_field = path;
            err_reason = "unterminated_object_truncated";
            return false;
        }
        if (src_[pos_] == '}') {
            ++pos_;
            out.data = std::move(obj);
            return true;
        }
        while (true) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                err_field = path;
                err_reason = "expected_object_key_or_truncated";
                return false;
            }
            std::string key;
            if (!parse_string(key, path, err_field, err_reason)) return false;
            const std::string child_path = path == "$" ? key : (path + "." + key);
            if (obj.find(key) != obj.end()) {
                err_field = child_path;
                err_reason = "duplicate_json_key";
                return false;
            }
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                err_field = child_path;
                err_reason = "expected_colon_after_key";
                return false;
            }
            ++pos_;
            JsonValue val;
            if (!parse_value(val, child_path, err_field, err_reason)) return false;
            obj.emplace(std::move(key), std::move(val));
            skip_ws();
            if (pos_ >= src_.size()) {
                err_field = path;
                err_reason = "unterminated_object_truncated";
                return false;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                out.data = std::move(obj);
                return true;
            }
            if (src_[pos_] != ',') {
                err_field = path;
                err_reason = "expected_comma_or_closing_brace";
                return false;
            }
            ++pos_;
        }
    }

    bool parse_array(JsonValue& out, const std::string& path,
                     std::string& err_field, std::string& err_reason) {
        ++pos_; // '['
        JsonArray arr;
        skip_ws();
        if (pos_ >= src_.size()) {
            err_field = path;
            err_reason = "unterminated_array_truncated";
            return false;
        }
        if (src_[pos_] == ']') {
            ++pos_;
            out.data = std::move(arr);
            return true;
        }
        size_t idx = 0;
        while (true) {
            JsonValue elem;
            const std::string elem_path = path + "[" + std::to_string(idx) + "]";
            if (!parse_value(elem, elem_path, err_field, err_reason)) return false;
            arr.push_back(std::move(elem));
            ++idx;
            skip_ws();
            if (pos_ >= src_.size()) {
                err_field = path;
                err_reason = "unterminated_array_truncated";
                return false;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                out.data = std::move(arr);
                return true;
            }
            if (src_[pos_] != ',') {
                err_field = path;
                err_reason = "expected_comma_or_closing_bracket";
                return false;
            }
            ++pos_;
        }
    }

    bool parse_string(std::string& out, const std::string& path,
                      std::string& err_field, std::string& err_reason) {
        ++pos_; // '"'
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) {
                err_field = path;
                err_reason = "unescaped_control_char_in_string";
                return false;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err_field = path;
                    err_reason = "unterminated_escape_truncated";
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default:
                    err_field = path;
                    err_reason = "unsupported_string_escape";
                    return false;
                }
            } else {
                out.push_back(c);
            }
        }
        err_field = path;
        err_reason = "unterminated_string_truncated";
        return false;
    }

    bool parse_int(JsonValue& out, const std::string& path,
                   std::string& err_field, std::string& err_reason) {
        const size_t start = pos_;
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err_field = path;
            err_reason = "invalid_number";
            return false;
        }
        uint64_t acc = 0;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            const uint64_t digit = uint64_t(src_[pos_] - '0');
            if (acc > (uint64_t(std::numeric_limits<int64_t>::max()) - digit) / 10) {
                err_field = path;
                err_reason = "integer_overflow";
                return false;
            }
            acc = acc * 10 + digit;
            ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == '.' || src_[pos_] == 'e' || src_[pos_] == 'E')) {
            err_field = path;
            err_reason = "non_integer_number_not_allowed";
            return false;
        }
        if (pos_ == start) {
            err_field = path;
            err_reason = "invalid_number";
            return false;
        }
        out.data = neg ? -int64_t(acc) : int64_t(acc);
        return true;
    }
};

LoadResult fail(std::string_view file, std::string field, std::string reason) {
    return LoadResult{false, std::string(file), std::move(field), std::move(reason)};
}

} // namespace

LoadResult GuideStore::load_json(std::string_view source_name, std::string_view json_text) {
    JsonValue root;
    std::string err_field, err_reason;
    Parser parser(json_text);
    if (!parser.parse(root, err_field, err_reason)) {
        return fail(source_name, std::move(err_field), std::move(err_reason));
    }
    if (!root.is_object()) {
        return fail(source_name, "$", "root_must_be_object");
    }
    const auto& obj = root.as_object();

    // Reject unknown root keys so typos fail early.
    for (const auto& [k, _] : obj) {
        if (k != "schema_version" && k != "min_rules_version" && k != "entry_step" && k != "steps") {
            return fail(source_name, k, "unknown_field");
        }
    }

    auto require_int = [&](const JsonObject& o, const std::string& prefix, const char* key,
                           int64_t min_v, int64_t max_v, int64_t& out_v, LoadResult& err) -> bool {
        const std::string f = prefix.empty() ? std::string(key) : (prefix + "." + key);
        auto it = o.find(key);
        if (it == o.end()) { err = fail(source_name, f, "missing_required_field"); return false; }
        if (!it->second.is_int()) { err = fail(source_name, f, "expected_integer"); return false; }
        const int64_t v = it->second.as_int();
        if (v < min_v || v > max_v) { err = fail(source_name, f, "value_out_of_range"); return false; }
        out_v = v;
        return true;
    };

    auto require_str = [&](const JsonObject& o, const std::string& prefix, const char* key,
                           bool allow_empty, size_t max_len, std::string& out_s, LoadResult& err) -> bool {
        const std::string f = prefix.empty() ? std::string(key) : (prefix + "." + key);
        auto it = o.find(key);
        if (it == o.end()) { err = fail(source_name, f, "missing_required_field"); return false; }
        if (!it->second.is_string()) { err = fail(source_name, f, "expected_string"); return false; }
        const auto& s = it->second.as_string();
        if (!allow_empty && s.empty()) { err = fail(source_name, f, "empty_string_not_allowed"); return false; }
        if (s.size() > max_len) { err = fail(source_name, f, "string_too_long"); return false; }
        out_s = s;
        return true;
    };

    GuideConfig candidate;
    LoadResult err;
    int64_t schema_v = 0, min_rules_v = 0;
    if (!require_int(obj, "", "schema_version", 1, 1000000, schema_v, err)) return err;
    if (schema_v != int64_t(kGuideSchemaVersion)) {
        return fail(source_name, "schema_version", "unsupported_schema_version");
    }
    candidate.schema_version = uint32_t(schema_v);

    if (!require_int(obj, "", "min_rules_version", 1, 65535, min_rules_v, err)) return err;
    candidate.min_rules_version = uint32_t(min_rules_v);

    if (!require_str(obj, "", "entry_step", false, 64, candidate.entry_step, err)) return err;

    auto steps_it = obj.find("steps");
    if (steps_it == obj.end()) return fail(source_name, "steps", "missing_required_field");
    if (!steps_it->second.is_array()) return fail(source_name, "steps", "expected_array");
    const auto& arr = steps_it->second.as_array();
    if (arr.empty()) return fail(source_name, "steps", "steps_must_not_be_empty");

    std::map<std::string, size_t> id_to_index;
    candidate.steps.reserve(arr.size());
    for (size_t i = 0; i < arr.size(); ++i) {
        const std::string prefix = "steps[" + std::to_string(i) + "]";
        if (!arr[i].is_object()) return fail(source_name, prefix, "expected_object");
        const auto& sobj = arr[i].as_object();
        for (const auto& [k, _] : sobj) {
            if (k != "id" && k != "hp_threshold_pct" && k != "cooldown_ticks" &&
                k != "message" && k != "next_step") {
                return fail(source_name, prefix + "." + k, "unknown_field");
            }
        }
        GuideStep step;
        if (!require_str(sobj, prefix, "id", false, 64, step.id, err)) return err;
        if (!id_to_index.emplace(step.id, i).second) {
            return fail(source_name, prefix + ".id", "duplicate_step_id");
        }
        int64_t hp_pct = 0, cooldown = 0;
        if (!require_int(sobj, prefix, "hp_threshold_pct", 1, 99, hp_pct, err)) return err;
        if (!require_int(sobj, prefix, "cooldown_ticks", 0, 3600, cooldown, err)) return err;
        step.hp_threshold_pct = int32_t(hp_pct);
        step.cooldown_ticks = int32_t(cooldown);
        if (!require_str(sobj, prefix, "message", false, 128, step.message, err)) return err;
        if (sobj.find("next_step") != sobj.end()) {
            if (!require_str(sobj, prefix, "next_step", true, 64, step.next_step, err)) return err;
        }
        candidate.steps.push_back(std::move(step));
    }

    // Validate references.
    if (id_to_index.find(candidate.entry_step) == id_to_index.end()) {
        return fail(source_name, "entry_step", "invalid_step_reference");
    }
    for (size_t i = 0; i < candidate.steps.size(); ++i) {
        const auto& next = candidate.steps[i].next_step;
        if (!next.empty() && id_to_index.find(next) == id_to_index.end()) {
            return fail(source_name, "steps[" + std::to_string(i) + "].next_step", "invalid_step_reference");
        }
    }

    // Detect cycles across next_step links.
    for (size_t i = 0; i < candidate.steps.size(); ++i) {
        std::set<std::string> visited;
        std::string cur = candidate.steps[i].id;
        while (!cur.empty()) {
            if (!visited.insert(cur).second) {
                return fail(source_name, "steps[" + std::to_string(i) + "].next_step", "cyclic_step_reference");
            }
            cur = candidate.steps[id_to_index.at(cur)].next_step;
        }
    }

    active_ = std::move(candidate);
    active_source_ = std::string(source_name);
    return LoadResult{true, active_source_, "", ""};
}

LoadResult GuideStore::load_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return fail(path, "$", "cannot_open_file");
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    if (in.bad()) {
        return fail(path, "$", "file_read_error");
    }
    return load_json(path, oss.str());
}

std::optional<GuidePrompt> GuideStore::evaluate(const SimSummary& summary,
                                                std::optional<uint32_t> last_trigger_tick,
                                                std::string_view current_step_id) const {
    if (!active_) return std::nullopt;
    const auto& cfg = *active_;
    if (summary.rules_version < cfg.min_rules_version) return std::nullopt;
    if (summary.p1_max_hp == 0) return std::nullopt;

    const std::string_view target_id = current_step_id.empty() ? std::string_view(cfg.entry_step) : current_step_id;
    const GuideStep* step = nullptr;
    for (const auto& s : cfg.steps) {
        if (s.id == target_id) {
            step = &s;
            break;
        }
    }
    if (!step) return std::nullopt;

    if (last_trigger_tick) {
        if (summary.tick < *last_trigger_tick ||
            summary.tick - *last_trigger_tick < uint32_t(step->cooldown_ticks)) {
            return std::nullopt;
        }
    }

    // Integer comparison avoids floating point: p1_hp * 100 <= hp_threshold_pct * p1_max_hp
    const uint64_t lhs = uint64_t(summary.p1_hp) * 100u;
    const uint64_t rhs = uint64_t(step->hp_threshold_pct) * uint64_t(summary.p1_max_hp);
    if (lhs <= rhs) {
        return GuidePrompt{step->id, step->message, step->next_step};
    }
    return std::nullopt;
}

} // namespace waterengine::config
