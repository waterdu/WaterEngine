#include "waterengine/config/strict_json.hpp"

#include <cctype>
#include <limits>

namespace waterengine::config {
namespace {

class StrictJsonParser {
public:
    explicit StrictJsonParser(std::string_view src) : src_(src) {}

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
    std::size_t pos_{0};
    int depth_{0};
    static constexpr int kMaxDepth = 32;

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
        if (++depth_ > kMaxDepth) {
            err_field = path;
            err_reason = "json_nesting_too_deep";
            return false;
        }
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
            --depth_;
            out.data = std::move(obj);
            return true;
        }
        while (true) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                err_field = path;
                err_reason = "expected_object_key_string";
                return false;
            }
            std::string key;
            if (!parse_string(key, path, err_field, err_reason)) return false;
            const std::string child_path = path + "." + key;
            if (obj.find(key) != obj.end()) {
                err_field = child_path;
                err_reason = "duplicate_object_key";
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
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == '}') {
                ++pos_;
                --depth_;
                out.data = std::move(obj);
                return true;
            }
            err_field = path;
            err_reason = "expected_comma_or_closing_brace";
            return false;
        }
    }

    bool parse_array(JsonValue& out, const std::string& path,
                     std::string& err_field, std::string& err_reason) {
        if (++depth_ > kMaxDepth) {
            err_field = path;
            err_reason = "json_nesting_too_deep";
            return false;
        }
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
            --depth_;
            out.data = std::move(arr);
            return true;
        }
        while (true) {
            const std::string elem_path = path + "[" + std::to_string(arr.size()) + "]";
            JsonValue val;
            if (!parse_value(val, elem_path, err_field, err_reason)) return false;
            arr.push_back(std::move(val));
            skip_ws();
            if (pos_ >= src_.size()) {
                err_field = path;
                err_reason = "unterminated_array_truncated";
                return false;
            }
            if (src_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (src_[pos_] == ']') {
                ++pos_;
                --depth_;
                out.data = std::move(arr);
                return true;
            }
            err_field = path;
            err_reason = "expected_comma_or_closing_bracket";
            return false;
        }
    }

    bool parse_string(std::string& out, const std::string& path,
                      std::string& err_field, std::string& err_reason) {
        ++pos_; // '"'
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20u) {
                err_field = path;
                err_reason = "unescaped_control_char_in_string";
                return false;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err_field = path;
                    err_reason = "unterminated_escape_sequence";
                    return false;
                }
                const char esc = src_[pos_++];
                switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                default:
                    err_field = path;
                    err_reason = "unsupported_escape_sequence";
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
        bool neg = false;
        if (src_[pos_] == '-') {
            neg = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err_field = path;
            err_reason = "invalid_integer_literal";
            return false;
        }
        if (src_[pos_] == '0' && pos_ + 1 < src_.size() &&
            std::isdigit(static_cast<unsigned char>(src_[pos_ + 1]))) {
            err_field = path;
            err_reason = "leading_zero_in_integer";
            return false;
        }
        std::uint64_t mag = 0;
        const std::uint64_t limit = neg
            ? static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1ull
            : static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max());
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            const std::uint64_t digit = static_cast<std::uint64_t>(src_[pos_++] - '0');
            if (mag > (limit - digit) / 10ull) {
                err_field = path;
                err_reason = "integer_overflow";
                return false;
            }
            mag = mag * 10ull + digit;
        }
        if (pos_ < src_.size() && (src_[pos_] == '.' || src_[pos_] == 'e' || src_[pos_] == 'E')) {
            err_field = path;
            err_reason = "floating_point_not_allowed";
            return false;
        }
        if (neg) {
            if (mag == static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1ull) {
                out.data = std::numeric_limits<std::int64_t>::min();
            } else {
                out.data = -static_cast<std::int64_t>(mag);
            }
        } else {
            out.data = static_cast<std::int64_t>(mag);
        }
        return true;
    }
};

} // namespace

bool parse_strict_json(std::string_view src,
                       JsonValue& out,
                       std::string& err_field,
                       std::string& err_reason) {
    StrictJsonParser parser(src);
    return parser.parse(out, err_field, err_reason);
}

} // namespace waterengine::config
