#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace waterengine::config {

struct JsonValue;
using JsonObject = std::map<std::string, JsonValue>;
using JsonArray = std::vector<JsonValue>;

// Strict integer-only JSON value tree shared across engine config/manifest loaders.
// Rejects duplicate keys, trailing data, floats, and truncated inputs with field-level diagnostics.
struct JsonValue {
    std::variant<std::nullptr_t, bool, std::int64_t, std::string, JsonArray, JsonObject> data{nullptr};

    [[nodiscard]] bool is_null() const noexcept { return std::holds_alternative<std::nullptr_t>(data); }
    [[nodiscard]] bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }
    [[nodiscard]] bool is_int() const noexcept { return std::holds_alternative<std::int64_t>(data); }
    [[nodiscard]] bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
    [[nodiscard]] bool is_array() const noexcept { return std::holds_alternative<JsonArray>(data); }
    [[nodiscard]] bool is_object() const noexcept { return std::holds_alternative<JsonObject>(data); }

    [[nodiscard]] bool as_bool() const { return std::get<bool>(data); }
    [[nodiscard]] std::int64_t as_int() const { return std::get<std::int64_t>(data); }
    [[nodiscard]] const std::string& as_string() const { return std::get<std::string>(data); }
    [[nodiscard]] const JsonArray& as_array() const { return std::get<JsonArray>(data); }
    [[nodiscard]] const JsonObject& as_object() const { return std::get<JsonObject>(data); }
};

[[nodiscard]] bool parse_strict_json(std::string_view src,
                                     JsonValue& out,
                                     std::string& err_field,
                                     std::string& err_reason);

} // namespace waterengine::config
