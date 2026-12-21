#include "waterengine/animation/glb_clip.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>

namespace waterengine::animation {
namespace {

constexpr std::uint32_t kGlbMagic = 0x46546C67u;      // "glTF"
constexpr std::uint32_t kGlbVersion = 2u;
constexpr std::uint32_t kChunkJson = 0x4E4F534Au;     // "JSON"
constexpr std::uint32_t kChunkBin = 0x004E4942u;      // "BIN\0"
constexpr int kComponentFloat = 5126;
constexpr int kMaxJsonDepth = 64;

std::uint32_t read_u32_le(const std::byte* p) noexcept {
    return static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[0])) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[1])) << 8) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[2])) << 16) |
           (static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(p[3])) << 24);
}

float read_f32_le(const std::byte* p) noexcept {
    const std::uint32_t bits = read_u32_le(p);
    float value{};
    std::memcpy(&value, &bits, sizeof(float));
    return value;
}

bool finite_vec3(Vec3 v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

bool normalize_quat(Quaternion& q) noexcept {
    if (!std::isfinite(q.x) || !std::isfinite(q.y) ||
        !std::isfinite(q.z) || !std::isfinite(q.w)) {
        return false;
    }
    const double sq = double(q.x) * q.x + double(q.y) * q.y +
                      double(q.z) * q.z + double(q.w) * q.w;
    if (!std::isfinite(sq) || sq < 1e-16) {
        return false;
    }
    const double inv = 1.0 / std::sqrt(sq);
    q = {float(q.x * inv), float(q.y * inv), float(q.z * inv), float(q.w * inv)};
    return true;
}

// Convert 3x3 orthogonal rotation matrix (row-major r[row][col]) to unit quaternion.
bool mat3_to_quat(const double r[3][3], Quaternion& out) noexcept {
    const double trace = r[0][0] + r[1][1] + r[2][2];
    double x{}, y{}, z{}, w{};
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        w = 0.25 * s;
        x = (r[2][1] - r[1][2]) / s;
        y = (r[0][2] - r[2][0]) / s;
        z = (r[1][0] - r[0][1]) / s;
    } else if (r[0][0] > r[1][1] && r[0][0] > r[2][2]) {
        const double s = std::sqrt(1.0 + r[0][0] - r[1][1] - r[2][2]) * 2.0;
        w = (r[2][1] - r[1][2]) / s;
        x = 0.25 * s;
        y = (r[0][1] + r[1][0]) / s;
        z = (r[0][2] + r[2][0]) / s;
    } else if (r[1][1] > r[2][2]) {
        const double s = std::sqrt(1.0 + r[1][1] - r[0][0] - r[2][2]) * 2.0;
        w = (r[0][2] - r[2][0]) / s;
        x = (r[0][1] + r[1][0]) / s;
        y = 0.25 * s;
        z = (r[1][2] + r[2][1]) / s;
    } else {
        const double s = std::sqrt(1.0 + r[2][2] - r[0][0] - r[1][1]) * 2.0;
        w = (r[1][0] - r[0][1]) / s;
        x = (r[0][2] + r[2][0]) / s;
        y = (r[1][2] + r[2][1]) / s;
        z = 0.25 * s;
    }
    out = {float(x), float(y), float(z), float(w)};
    return normalize_quat(out);
}

// Decompose a column-major glTF 4x4 affine matrix into LocalPose (T * R * S).
bool decompose_col_major_mat4(const double m[16], LocalPose& out) noexcept {
    for (int i = 0; i < 16; ++i) {
        if (!std::isfinite(m[i])) return false;
    }
    // Check last row [m3, m7, m11, m15] ~= [0, 0, 0, 1].
    if (std::abs(m[3]) > 1e-4 || std::abs(m[7]) > 1e-4 ||
        std::abs(m[11]) > 1e-4 || std::abs(m[15] - 1.0) > 1e-4) {
        return false;
    }

    out.translation = {float(m[12]), float(m[13]), float(m[14])};
    if (!finite_vec3(out.translation)) return false;

    double sx = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
    double sy = std::sqrt(m[4] * m[4] + m[5] * m[5] + m[6] * m[6]);
    double sz = std::sqrt(m[8] * m[8] + m[9] * m[9] + m[10] * m[10]);

    const double det = m[0] * (m[5] * m[10] - m[9] * m[6]) -
                       m[4] * (m[1] * m[10] - m[9] * m[2]) +
                       m[8] * (m[1] * m[6] - m[5] * m[2]);
    if (det < 0.0) {
        sx = -sx;
    }
    out.scale = {float(sx), float(sy), float(sz)};
    if (!finite_vec3(out.scale)) return false;

    if (std::abs(sx) < 1e-12 || std::abs(sy) < 1e-12 || std::abs(sz) < 1e-12) {
        out.rotation = {0.0f, 0.0f, 0.0f, 1.0f};
        return true;
    }

    const double r[3][3] = {
        {m[0] / sx, m[4] / sy, m[8] / sz},
        {m[1] / sx, m[5] / sy, m[9] / sz},
        {m[2] / sx, m[6] / sy, m[10] / sz}
    };
    return mat3_to_quat(r, out.rotation);
}

// ---------- Minimal Strict RFC 8259 JSON DOM Parser ----------

struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::vector<std::pair<std::string, JsonValue>>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, double, std::string, JsonArray, JsonObject> data{nullptr};

    bool is_object() const noexcept { return std::holds_alternative<JsonObject>(data); }
    bool is_array() const noexcept { return std::holds_alternative<JsonArray>(data); }
    bool is_string() const noexcept { return std::holds_alternative<std::string>(data); }
    bool is_number() const noexcept { return std::holds_alternative<double>(data); }
    bool is_bool() const noexcept { return std::holds_alternative<bool>(data); }

    const JsonObject* as_object() const noexcept { return std::get_if<JsonObject>(&data); }
    const JsonArray* as_array() const noexcept { return std::get_if<JsonArray>(&data); }
    const std::string* as_string() const noexcept { return std::get_if<std::string>(&data); }
    const double* as_number() const noexcept { return std::get_if<double>(&data); }
    const bool* as_bool() const noexcept { return std::get_if<bool>(&data); }

    const JsonValue* find(std::string_view key) const noexcept {
        const auto* obj = as_object();
        if (!obj) return nullptr;
        for (const auto& [k, v] : *obj) {
            if (k == key) return &v;
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view text) noexcept : text_(text) {}

    std::optional<JsonValue> parse() {
        skip_ws();
        auto value = parse_value(0);
        if (!value) return std::nullopt;
        skip_ws();
        if (pos_ != text_.size()) return std::nullopt;
        return value;
    }

private:
    std::string_view text_;
    std::size_t pos_{0};

    void skip_ws() noexcept {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool consume(char expected) noexcept {
        if (pos_ < text_.size() && text_[pos_] == expected) {
            ++pos_;
            return true;
        }
        return false;
    }

    std::optional<JsonValue> parse_value(int depth) {
        if (depth > kMaxJsonDepth || pos_ >= text_.size()) return std::nullopt;
        const char c = text_[pos_];
        if (c == '{') return parse_object(depth + 1);
        if (c == '[') return parse_array(depth + 1);
        if (c == '"') {
            auto s = parse_string();
            if (!s) return std::nullopt;
            return JsonValue{std::move(*s)};
        }
        if (c == 't') return parse_literal("true", JsonValue{true});
        if (c == 'f') return parse_literal("false", JsonValue{false});
        if (c == 'n') return parse_literal("null", JsonValue{nullptr});
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        return std::nullopt;
    }

    std::optional<JsonValue> parse_literal(std::string_view lit, JsonValue val) {
        if (text_.substr(pos_, lit.size()) != lit) return std::nullopt;
        pos_ += lit.size();
        return val;
    }

    static bool parse_hex4(std::string_view s, std::uint32_t& out) noexcept {
        if (s.size() < 4) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = s[static_cast<std::size_t>(i)];
            std::uint32_t d = 0;
            if (c >= '0' && c <= '9') d = static_cast<std::uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') d = static_cast<std::uint32_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') d = static_cast<std::uint32_t>(10 + c - 'A');
            else return false;
            out = (out << 4) | d;
        }
        return true;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        if (cp <= 0x7Fu) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            out.push_back(static_cast<char>(0xC0u | (cp >> 6)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            out.push_back(static_cast<char>(0xE0u | (cp >> 12)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            out.push_back(static_cast<char>(0xF0u | (cp >> 18)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
            out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    std::optional<std::string> parse_string() {
        if (!consume('"')) return std::nullopt;
        std::string out;
        while (pos_ < text_.size()) {
            const unsigned char uc = static_cast<unsigned char>(text_[pos_++]);
            if (uc == '"') return out;
            if (uc < 0x20u) return std::nullopt; // Unescaped control char forbidden by RFC 8259
            if (uc != '\\') {
                out.push_back(static_cast<char>(uc));
                continue;
            }
            if (pos_ >= text_.size()) return std::nullopt;
            const char esc = text_[pos_++];
            switch (esc) {
            case '"':  out.push_back('"'); break;
            case '\\': out.push_back('\\'); break;
            case '/':  out.push_back('/'); break;
            case 'b':  out.push_back('\b'); break;
            case 'f':  out.push_back('\f'); break;
            case 'n':  out.push_back('\n'); break;
            case 'r':  out.push_back('\r'); break;
            case 't':  out.push_back('\t'); break;
            case 'u': {
                if (pos_ + 4 > text_.size()) return std::nullopt;
                std::uint32_t cp = 0;
                if (!parse_hex4(text_.substr(pos_, 4), cp)) return std::nullopt;
                pos_ += 4;
                if (cp >= 0xD800u && cp <= 0xDBFFu) {
                    if (pos_ + 6 > text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
                        return std::nullopt;
                    }
                    std::uint32_t low = 0;
                    if (!parse_hex4(text_.substr(pos_ + 2, 4), low) || low < 0xDC00u || low > 0xDFFFu) {
                        return std::nullopt;
                    }
                    pos_ += 6;
                    cp = 0x10000u + (((cp - 0xD800u) << 10) | (low - 0xDC00u));
                } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
                    return std::nullopt;
                }
                append_utf8(out, cp);
                break;
            }
            default:
                return std::nullopt;
            }
        }
        return std::nullopt;
    }

    std::optional<JsonValue> parse_number() {
        const std::size_t start = pos_;
        if (pos_ < text_.size() && text_[pos_] == '-') ++pos_;
        if (pos_ >= text_.size()) return std::nullopt;

        if (text_[pos_] == '0') {
            ++pos_;
            if (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') {
                return std::nullopt; // Leading zero forbidden
            }
        } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        } else {
            return std::nullopt;
        }

        if (pos_ < text_.size() && text_[pos_] == '.') {
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') return std::nullopt;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }

        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') return std::nullopt;
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }

        const std::string token(text_.substr(start, pos_ - start));
        char* end_ptr = nullptr;
        const double val = std::strtod(token.c_str(), &end_ptr);
        if (!end_ptr || static_cast<std::size_t>(end_ptr - token.c_str()) != token.size() ||
            !std::isfinite(val)) {
            return std::nullopt;
        }
        return JsonValue{val};
    }

    std::optional<JsonValue> parse_array(int depth) {
        if (!consume('[')) return std::nullopt;
        JsonArray arr;
        skip_ws();
        if (consume(']')) return JsonValue{std::move(arr)};
        while (true) {
            skip_ws();
            auto elem = parse_value(depth);
            if (!elem) return std::nullopt;
            arr.push_back(std::move(*elem));
            skip_ws();
            if (consume(']')) return JsonValue{std::move(arr)};
            if (!consume(',')) return std::nullopt;
        }
    }

    std::optional<JsonValue> parse_object(int depth) {
        if (!consume('{')) return std::nullopt;
        JsonObject obj;
        skip_ws();
        if (consume('}')) return JsonValue{std::move(obj)};
        while (true) {
            skip_ws();
            auto key = parse_string();
            if (!key) return std::nullopt;
            skip_ws();
            if (!consume(':')) return std::nullopt;
            skip_ws();
            auto val = parse_value(depth);
            if (!val) return std::nullopt;
            obj.emplace_back(std::move(*key), std::move(*val));
            skip_ws();
            if (consume('}')) return JsonValue{std::move(obj)};
            if (!consume(',')) return std::nullopt;
        }
    }
};

// ---------- JSON extraction helpers ----------

bool get_nonneg_int(const JsonValue* v, std::size_t& out) noexcept {
    if (!v) return false;
    const double* n = v->as_number();
    if (!n || !std::isfinite(*n) || *n < 0.0 || std::floor(*n) != *n) return false;
    if (*n > 4294967295.0) return false;
    out = static_cast<std::size_t>(*n);
    return true;
}

bool get_opt_nonneg_int(const JsonValue& obj, std::string_view key, std::size_t& out,
                        std::size_t default_val) noexcept {
    const JsonValue* v = obj.find(key);
    if (!v) {
        out = default_val;
        return true;
    }
    return get_nonneg_int(v, out);
}

bool read_number_array(const JsonValue* v, double* dst, std::size_t count) noexcept {
    if (!v) return false;
    const auto* arr = v->as_array();
    if (!arr || arr->size() != count) return false;
    for (std::size_t i = 0; i < count; ++i) {
        const double* n = (*arr)[i].as_number();
        if (!n || !std::isfinite(*n)) return false;
        dst[i] = *n;
    }
    return true;
}

struct BufferViewInfo {
    std::size_t byte_offset{0};
    std::size_t byte_length{0};
    std::size_t byte_stride{0};
};

struct AccessorInfo {
    std::size_t buffer_view{0};
    std::size_t byte_offset{0};
    std::size_t count{0};
    int component_type{0};
    std::string type;
    bool has_buffer_view{false};
};

bool read_float_accessor(const std::vector<BufferViewInfo>& views,
                         const std::vector<AccessorInfo>& accessors,
                         std::span<const std::byte> bin,
                         std::size_t accessor_idx,
                         std::string_view expected_type,
                         std::size_t components,
                         std::vector<float>& out) {
    if (accessor_idx >= accessors.size()) return false;
    const AccessorInfo& acc = accessors[accessor_idx];
    if (!acc.has_buffer_view || acc.buffer_view >= views.size()) return false;
    if (acc.component_type != kComponentFloat || acc.type != expected_type) return false;
    if (acc.byte_offset % 4 != 0) return false;

    const BufferViewInfo& view = views[acc.buffer_view];
    const std::size_t elem_bytes = components * sizeof(float);
    const std::size_t stride = view.byte_stride == 0 ? elem_bytes : view.byte_stride;
    if (stride < elem_bytes || stride % 4 != 0) return false;

    out.clear();
    if (acc.count == 0) return true;

    const std::uint64_t last_rel =
        static_cast<std::uint64_t>(acc.byte_offset) +
        static_cast<std::uint64_t>(acc.count - 1) * static_cast<std::uint64_t>(stride) +
        static_cast<std::uint64_t>(elem_bytes);
    if (last_rel > static_cast<std::uint64_t>(view.byte_length)) return false;

    const std::uint64_t base_offset =
        static_cast<std::uint64_t>(view.byte_offset) + static_cast<std::uint64_t>(acc.byte_offset);
    if (base_offset + (last_rel - acc.byte_offset) > static_cast<std::uint64_t>(bin.size())) {
        return false;
    }

    if (acc.count > (std::numeric_limits<std::size_t>::max() / components)) return false;
    out.resize(acc.count * components);
    for (std::size_t i = 0; i < acc.count; ++i) {
        const std::byte* elem_ptr = bin.data() + static_cast<std::size_t>(base_offset) + i * stride;
        for (std::size_t c = 0; c < components; ++c) {
            const float val = read_f32_le(elem_ptr + c * sizeof(float));
            if (!std::isfinite(val)) return false;
            out[i * components + c] = val;
        }
    }
    return true;
}

bool validate_forest_acyclic(std::span<const Bone> bones) {
    enum class Mark : std::uint8_t { Unvisited, Visiting, Done };
    std::vector<Mark> marks(bones.size(), Mark::Unvisited);
    std::vector<int> stack;
    for (std::size_t i = 0; i < bones.size(); ++i) {
        int cur = static_cast<int>(i);
        while (cur != -1) {
            if (cur < 0 || static_cast<std::size_t>(cur) >= bones.size()) return false;
            if (marks[static_cast<std::size_t>(cur)] == Mark::Visiting) return false;
            if (marks[static_cast<std::size_t>(cur)] == Mark::Done) break;
            marks[static_cast<std::size_t>(cur)] = Mark::Visiting;
            stack.push_back(cur);
            cur = bones[static_cast<std::size_t>(cur)].parent;
        }
        while (!stack.empty()) {
            marks[static_cast<std::size_t>(stack.back())] = Mark::Done;
            stack.pop_back();
        }
    }
    return true;
}

} // namespace

bool MorphTrack::sample(double seconds, std::span<float> output) const noexcept {
    if (!std::isfinite(seconds) || times.empty() || output.empty() ||
        values.size() % times.size() || values.size()/times.size() != output.size()) return false;
    const auto next = std::upper_bound(times.begin(), times.end(), seconds);
    const auto a = next == times.begin() ? 0u : std::size_t(next - times.begin() - 1);
    const auto b = std::min(a + 1, times.size() - 1);
    const float t = a == b || interpolation == Interpolation::Step || seconds <= times[a]
        ? 0.f : float((seconds - times[a]) / (times[b] - times[a]));
    for (std::size_t i=0; i<output.size(); ++i)
        output[i] = std::lerp(values[a*output.size()+i], values[b*output.size()+i], t);
    return true;
}

std::optional<GlbAsset> parse_glb(std::span<const std::byte> bytes) {
    // 1. Validate GLB 12-byte header.
    if (bytes.size() < 12 || (bytes.size() % 4) != 0) {
        return std::nullopt;
    }
    const std::uint32_t magic = read_u32_le(bytes.data());
    const std::uint32_t version = read_u32_le(bytes.data() + 4);
    const std::uint32_t total_len = read_u32_le(bytes.data() + 8);
    if (magic != kGlbMagic || version != kGlbVersion ||
        static_cast<std::size_t>(total_len) != bytes.size()) {
        return std::nullopt;
    }

    // 2. Parse chunks: first must be JSON, optional BIN chunk follows.
    std::size_t offset = 12;
    if (offset + 8 > bytes.size()) return std::nullopt;
    const std::uint32_t json_len = read_u32_le(bytes.data() + offset);
    const std::uint32_t json_type = read_u32_le(bytes.data() + offset + 4);
    offset += 8;
    if (json_type != kChunkJson || (json_len % 4) != 0 ||
        static_cast<std::uint64_t>(offset) + json_len > bytes.size()) {
        return std::nullopt;
    }
    const std::string_view json_text(
        reinterpret_cast<const char*>(bytes.data() + offset), json_len);
    offset += json_len;

    std::span<const std::byte> bin_chunk{};
    bool seen_bin = false;
    while (offset < bytes.size()) {
        if (offset + 8 > bytes.size()) return std::nullopt;
        const std::uint32_t chunk_len = read_u32_le(bytes.data() + offset);
        const std::uint32_t chunk_type = read_u32_le(bytes.data() + offset + 4);
        offset += 8;
        if ((chunk_len % 4) != 0 ||
            static_cast<std::uint64_t>(offset) + chunk_len > bytes.size()) {
            return std::nullopt;
        }
        if (chunk_type == kChunkBin) {
            if (seen_bin) return std::nullopt;
            seen_bin = true;
            bin_chunk = bytes.subspan(offset, chunk_len);
        } else if (chunk_type == kChunkJson) {
            return std::nullopt; // Duplicate JSON chunk
        }
        offset += chunk_len;
    }

    // 3. Parse JSON root and validate glTF 2.x asset header.
    JsonParser parser(json_text);
    const auto root_opt = parser.parse();
    if (!root_opt || !root_opt->is_object()) return std::nullopt;
    const JsonValue& root = *root_opt;

    const JsonValue* asset_val = root.find("asset");
    if (!asset_val || !asset_val->is_object()) return std::nullopt;
    const JsonValue* ver_val = asset_val->find("version");
    if (!ver_val || !ver_val->is_string()) return std::nullopt;
    const std::string& gltf_ver = *ver_val->as_string();
    if (gltf_ver.size() < 2 || gltf_ver[0] != '2' || gltf_ver[1] != '.') {
        return std::nullopt;
    }

    // 4. Validate embedded buffer (if present).
    if (const JsonValue* buffers_val = root.find("buffers")) {
        const auto* buffers = buffers_val->as_array();
        if (!buffers) return std::nullopt;
        if (!buffers->empty()) {
            const JsonValue& b0 = (*buffers)[0];
            if (!b0.is_object()) return std::nullopt;
            if (b0.find("uri") != nullptr) return std::nullopt; // External URI not supported
            std::size_t declared_len = 0;
            if (!get_nonneg_int(b0.find("byteLength"), declared_len)) return std::nullopt;
            if (declared_len > bin_chunk.size()) return std::nullopt;
        }
    }

    // 5. Parse bufferViews.
    std::vector<BufferViewInfo> buffer_views;
    if (const JsonValue* bv_val = root.find("bufferViews")) {
        const auto* arr = bv_val->as_array();
        if (!arr) return std::nullopt;
        buffer_views.reserve(arr->size());
        for (const JsonValue& item : *arr) {
            if (!item.is_object()) return std::nullopt;
            std::size_t buf_idx = 0;
            std::size_t byte_len = 0;
            std::size_t byte_off = 0;
            std::size_t byte_stride = 0;
            if (!get_nonneg_int(item.find("buffer"), buf_idx) || buf_idx != 0) return std::nullopt;
            if (!get_nonneg_int(item.find("byteLength"), byte_len)) return std::nullopt;
            if (!get_opt_nonneg_int(item, "byteOffset", byte_off, 0)) return std::nullopt;
            if (!get_opt_nonneg_int(item, "byteStride", byte_stride, 0)) return std::nullopt;
            if (static_cast<std::uint64_t>(byte_off) + byte_len > bin_chunk.size()) {
                return std::nullopt;
            }
            buffer_views.push_back({byte_off, byte_len, byte_stride});
        }
    }

    // 6. Parse accessors metadata.
    std::vector<AccessorInfo> accessors;
    if (const JsonValue* acc_val = root.find("accessors")) {
        const auto* arr = acc_val->as_array();
        if (!arr) return std::nullopt;
        accessors.reserve(arr->size());
        for (const JsonValue& item : *arr) {
            if (!item.is_object()) return std::nullopt;
            if (item.find("sparse") != nullptr) return std::nullopt;
            if (const JsonValue* norm = item.find("normalized")) {
                if (!norm->is_bool() || *norm->as_bool()) return std::nullopt;
            }
            AccessorInfo info{};
            if (const JsonValue* bv = item.find("bufferView")) {
                if (!get_nonneg_int(bv, info.buffer_view)) return std::nullopt;
                info.has_buffer_view = true;
            }
            if (!get_opt_nonneg_int(item, "byteOffset", info.byte_offset, 0)) return std::nullopt;
            if (!get_nonneg_int(item.find("count"), info.count)) return std::nullopt;
            std::size_t comp = 0;
            if (!get_nonneg_int(item.find("componentType"), comp)) return std::nullopt;
            info.component_type = static_cast<int>(comp);
            const JsonValue* type_val = item.find("type");
            if (!type_val || !type_val->is_string()) return std::nullopt;
            info.type = *type_val->as_string();
            accessors.push_back(std::move(info));
        }
    }

    // 7. Parse nodes -> Bone hierarchy + names.
    GlbAsset result;
    if (const JsonValue* nodes_val = root.find("nodes")) {
        const auto* nodes = nodes_val->as_array();
        if (!nodes) return std::nullopt;
        if (nodes->size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
            return std::nullopt;
        }
        result.bones.resize(nodes->size());
        result.node_names.resize(nodes->size());
        result.node_skins.assign(nodes->size(), -1);

        for (std::size_t i = 0; i < nodes->size(); ++i) {
            const JsonValue& node = (*nodes)[i];
            if (!node.is_object()) return std::nullopt;
            if (const JsonValue* name_val = node.find("name")) {
                if (!name_val->is_string()) return std::nullopt;
                result.node_names[i] = *name_val->as_string();
            }

            if (const JsonValue* skin = node.find("skin")) {
                std::size_t index = 0;
                if (!get_nonneg_int(skin, index) ||
                    index > static_cast<std::size_t>(std::numeric_limits<int>::max()))
                    return std::nullopt;
                result.node_skins[i] = static_cast<int>(index);
            }

            const JsonValue* mat_val = node.find("matrix");
            const JsonValue* t_val = node.find("translation");
            const JsonValue* r_val = node.find("rotation");
            const JsonValue* s_val = node.find("scale");
            if (mat_val != nullptr && (t_val != nullptr || r_val != nullptr || s_val != nullptr)) {
                return std::nullopt; // glTF 2.0 forbids combining matrix with TRS
            }

            LocalPose pose{};
            if (mat_val != nullptr) {
                double m[16]{};
                if (!read_number_array(mat_val, m, 16) || !decompose_col_major_mat4(m, pose)) {
                    return std::nullopt;
                }
            } else {
                if (t_val != nullptr) {
                    double t[3]{};
                    if (!read_number_array(t_val, t, 3)) return std::nullopt;
                    pose.translation = {float(t[0]), float(t[1]), float(t[2])};
                    if (!finite_vec3(pose.translation)) return std::nullopt;
                }
                if (r_val != nullptr) {
                    double r[4]{};
                    if (!read_number_array(r_val, r, 4)) return std::nullopt;
                    pose.rotation = {float(r[0]), float(r[1]), float(r[2]), float(r[3])};
                    if (!normalize_quat(pose.rotation)) return std::nullopt;
                }
                if (s_val != nullptr) {
                    double s[3]{};
                    if (!read_number_array(s_val, s, 3)) return std::nullopt;
                    pose.scale = {float(s[0]), float(s[1]), float(s[2])};
                    if (!finite_vec3(pose.scale)) return std::nullopt;
                }
            }
            result.bones[i].bind_pose = pose;
        }

        // Link children -> parent (enforce single parent per node and acyclic forest).
        for (std::size_t i = 0; i < nodes->size(); ++i) {
            const JsonValue* children_val = (*nodes)[i].find("children");
            if (!children_val) continue;
            const auto* children = children_val->as_array();
            if (!children) return std::nullopt;
            for (const JsonValue& child_v : *children) {
                std::size_t child_idx = 0;
                if (!get_nonneg_int(&child_v, child_idx) || child_idx >= nodes->size()) {
                    return std::nullopt;
                }
                if (child_idx == i || result.bones[child_idx].parent != -1) {
                    return std::nullopt; // Self-parent or multiple parents
                }
                result.bones[child_idx].parent = static_cast<int>(i);
            }
        }
        if (!validate_forest_acyclic(result.bones)) {
            return std::nullopt;
        }
    }

    // 8. Parse skins -> joint_map + Affine3x4 inverse_bind.
    if (const JsonValue* skins_val = root.find("skins")) {
        const auto* skins = skins_val->as_array();
        if (!skins) return std::nullopt;
        result.skins.reserve(skins->size());
        std::vector<float> raw_mats;
        for (const JsonValue& skin_obj : *skins) {
            if (!skin_obj.is_object()) return std::nullopt;
            GlbSkin skin{};
            if (const JsonValue* name_val = skin_obj.find("name")) {
                if (!name_val->is_string()) return std::nullopt;
                skin.name = *name_val->as_string();
            }
            const JsonValue* joints_val = skin_obj.find("joints");
            if (!joints_val || !joints_val->is_array()) return std::nullopt;
            const auto& joints = *joints_val->as_array();
            if (joints.empty()) return std::nullopt;

            skin.joint_map.reserve(joints.size());
            for (const JsonValue& jv : joints) {
                std::size_t node_idx = 0;
                if (!get_nonneg_int(&jv, node_idx) || node_idx >= result.bones.size()) {
                    return std::nullopt;
                }
                skin.joint_map.push_back(static_cast<int>(node_idx));
            }

            if (const JsonValue* ibm_val = skin_obj.find("inverseBindMatrices")) {
                std::size_t acc_idx = 0;
                if (!get_nonneg_int(ibm_val, acc_idx)) return std::nullopt;
                if (!read_float_accessor(buffer_views, accessors, bin_chunk,
                                         acc_idx, "MAT4", 16, raw_mats)) {
                    return std::nullopt;
                }
                if (raw_mats.size() != skin.joint_map.size() * 16) return std::nullopt;
                skin.inverse_bind.resize(skin.joint_map.size());
                for (std::size_t j = 0; j < skin.joint_map.size(); ++j) {
                    const float* m = raw_mats.data() + j * 16;
                    // glTF MAT4 is column-major; verify affine last row [0, 0, 0, 1].
                    if (std::abs(m[3]) > 1e-4f || std::abs(m[7]) > 1e-4f ||
                        std::abs(m[11]) > 1e-4f || std::abs(m[15] - 1.0f) > 1e-4f) {
                        return std::nullopt;
                    }
                    skin.inverse_bind[j] = {{{m[0], m[4], m[8], m[12]},
                                             {m[1], m[5], m[9], m[13]},
                                             {m[2], m[6], m[10], m[14]}}};
                }
            } else {
                skin.inverse_bind.assign(skin.joint_map.size(), Affine3x4{});
            }
            result.skins.push_back(std::move(skin));
        }
    }

    for(const int skin:result.node_skins)
        if(skin>=0 && static_cast<std::size_t>(skin)>=result.skins.size())return std::nullopt;

    // 9. Parse animations -> BoneTracks (matching result.bones.size()).
    if (const JsonValue* anims_val = root.find("animations")) {
        const auto* anims = anims_val->as_array();
        if (!anims) return std::nullopt;
        result.animations.reserve(anims->size());

        std::vector<float> times;
        std::vector<float> values;
        for (const JsonValue& anim_obj : *anims) {
            if (!anim_obj.is_object()) return std::nullopt;
            GlbAnimation anim{};
            if (const JsonValue* name_val = anim_obj.find("name")) {
                if (!name_val->is_string()) return std::nullopt;
                anim.name = *name_val->as_string();
            }
            anim.tracks.resize(result.bones.size());

            const JsonValue* samplers_val = anim_obj.find("samplers");
            const JsonValue* channels_val = anim_obj.find("channels");
            if (!samplers_val || !samplers_val->is_array() ||
                !channels_val || !channels_val->is_array()) {
                return std::nullopt;
            }
            const auto& samplers = *samplers_val->as_array();
            const auto& channels = *channels_val->as_array();

            // Track duplicate (node, path) assignments within one animation.
            std::vector<std::uint8_t> assigned_mask(result.bones.size(), 0);

            for (const JsonValue& ch : channels) {
                if (!ch.is_object()) return std::nullopt;
                std::size_t sampler_idx = 0;
                if (!get_nonneg_int(ch.find("sampler"), sampler_idx) ||
                    sampler_idx >= samplers.size()) {
                    return std::nullopt;
                }
                const JsonValue* target_val = ch.find("target");
                if (!target_val || !target_val->is_object()) return std::nullopt;
                const JsonValue* path_val = target_val->find("path");
                if (!path_val || !path_val->is_string()) return std::nullopt;
                const std::string& path = *path_val->as_string();

                const JsonValue* node_val = target_val->find("node");
                if (!node_val) continue; // Per glTF 2.0, channel without node is ignored
                std::size_t node_idx = 0;
                if (!get_nonneg_int(node_val, node_idx) || node_idx >= result.bones.size()) {
                    return std::nullopt;
                }

                std::uint8_t path_bit = 0;
                if (path == "translation") path_bit = 1;
                else if (path == "rotation") path_bit = 2;
                else if (path == "scale") path_bit = 4;
                else if (path == "weights") path_bit = 8;
                else return std::nullopt;

                if ((assigned_mask[node_idx] & path_bit) != 0) return std::nullopt;
                assigned_mask[node_idx] |= path_bit;

                const JsonValue& sampler = samplers[sampler_idx];
                if (!sampler.is_object()) return std::nullopt;
                std::size_t input_acc = 0;
                std::size_t output_acc = 0;
                if (!get_nonneg_int(sampler.find("input"), input_acc) ||
                    !get_nonneg_int(sampler.find("output"), output_acc)) {
                    return std::nullopt;
                }

                Interpolation interp = Interpolation::Linear;
                if (const JsonValue* interp_val = sampler.find("interpolation")) {
                    if (!interp_val->is_string()) return std::nullopt;
                    const std::string& is = *interp_val->as_string();
                    if (is == "LINEAR") interp = Interpolation::Linear;
                    else if (is == "STEP") interp = Interpolation::Step;
                    else return std::nullopt; // Reject CUBICSPLINE / unknown
                }

                if (!read_float_accessor(buffer_views, accessors, bin_chunk,
                                         input_acc, "SCALAR", 1, times)) {
                    return std::nullopt;
                }
                if (times.empty()) return std::nullopt;
                double prev_t = -1.0;
                for (float ft : times) {
                    const double t = double(ft);
                    if (!(t >= 0.0 && t > prev_t)) return std::nullopt;
                    prev_t = t;
                }
                if (prev_t > anim.duration_seconds) {
                    anim.duration_seconds = prev_t;
                }

                if (path_bit == 8) {
                    const auto& node = (*root.find("nodes")->as_array())[node_idx];
                    const auto* meshes = root.find("meshes");
                    std::size_t mesh{};
                    if (!meshes || !meshes->is_array() || !get_nonneg_int(node.find("mesh"),mesh)
                        || mesh >= meshes->as_array()->size()) return std::nullopt;
                    const auto* prims = (*meshes->as_array())[mesh].find("primitives");
                    if (!prims || !prims->is_array() || prims->as_array()->empty() ||
                        !read_float_accessor(buffer_views,accessors,bin_chunk,output_acc,"SCALAR",1,values)
                        || values.empty() || values.size()%times.size()) return std::nullopt;
                    for (const auto& prim : *prims->as_array()) {
                        const auto* targets = prim.find("targets");
                        if (!targets || !targets->is_array() ||
                            targets->as_array()->size()!=values.size()/times.size()) return std::nullopt;
                    }
                    anim.morph_tracks.push_back({node_idx,interp,times,values});
                } else if (path_bit == 1 || path_bit == 4) {
                    if (!read_float_accessor(buffer_views, accessors, bin_chunk,
                                             output_acc, "VEC3", 3, values) ||
                        values.size() != times.size() * 3) {
                        return std::nullopt;
                    }
                    auto& dst = (path_bit == 1) ? anim.tracks[node_idx].translation
                                                : anim.tracks[node_idx].scale;
                    dst.interpolation = interp;
                    dst.keys.reserve(times.size());
                    for (std::size_t k = 0; k < times.size(); ++k) {
                        dst.keys.push_back({
                            double(times[k]),
                            {values[k * 3 + 0], values[k * 3 + 1], values[k * 3 + 2]}
                        });
                    }
                } else {
                    if (!read_float_accessor(buffer_views, accessors, bin_chunk,
                                             output_acc, "VEC4", 4, values) ||
                        values.size() != times.size() * 4) {
                        return std::nullopt;
                    }
                    auto& dst = anim.tracks[node_idx].rotation;
                    dst.interpolation = interp;
                    dst.keys.reserve(times.size());
                    for (std::size_t k = 0; k < times.size(); ++k) {
                        Quaternion q{values[k * 4 + 0], values[k * 4 + 1],
                                     values[k * 4 + 2], values[k * 4 + 3]};
                        if (!normalize_quat(q)) return std::nullopt;
                        dst.keys.push_back({double(times[k]), q});
                    }
                }
            }
            result.animations.push_back(std::move(anim));
        }
    }

    return result;
}

} // namespace waterengine::animation
