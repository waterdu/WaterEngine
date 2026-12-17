#include "waterengine/config/atomic_save.hpp"

#include <charconv>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace waterengine::config {

std::uint32_t fnv1a_32(std::string_view data) noexcept {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : data) {
        h ^= static_cast<std::uint32_t>(c);
        h *= 16777619u;
    }
    return h;
}

std::string seal_checksum_line(std::string_view body) {
    std::string out;
    out.reserve(body.size() + 20);
    out.append(body);
    out.append("|sum=");
    out.append(std::to_string(fnv1a_32(body)));
    out.push_back('\n');
    return out;
}

bool verify_checksum_line(std::string_view raw, std::string& out_body) {
    while (!raw.empty() && (raw.back() == '\n' || raw.back() == '\r')) {
        raw.remove_suffix(1);
    }
    constexpr std::string_view kTag = "|sum=";
    const std::size_t pos = raw.rfind(kTag);
    if (pos == std::string_view::npos) return false;

    const std::string_view body = raw.substr(0, pos);
    const std::string_view sum_str = raw.substr(pos + kTag.size());
    if (sum_str.empty()) return false;

    std::uint32_t expected_sum = 0;
    const char* begin = sum_str.data();
    const char* end = begin + sum_str.size();
    const auto [ptr, ec] = std::from_chars(begin, end, expected_sum, 10);
    if (ec != std::errc{} || ptr != end) return false;
    if (fnv1a_32(body) != expected_sum) return false;

    out_body.assign(body);
    return true;
}

bool write_file_atomic(const std::filesystem::path& path, std::string_view content) {
    if (path.empty()) return false;
    namespace fs = std::filesystem;
    // Claim a sibling staging directory so competing writers never share temporary bytes.
    for (unsigned i = 0; i < 32; ++i) {
        auto staging = path;
        staging += ".tmp-" + std::to_string(i);
        std::error_code ec;
        if (!fs::create_directory(staging, ec)) {
            if (!ec || ec == std::errc::file_exists) continue;
            return false;
        }
        const auto temp = staging / "payload";
        bool written = false;
        {
            std::ofstream out(temp, std::ios::binary | std::ios::trunc);
            if (out) out.write(content.data(), static_cast<std::streamsize>(content.size()));
            out.close();
            written = bool(out);
        }
        // Never unlink the previous value. Rename either replaces it or leaves it intact.
        if (written) fs::rename(temp, path, ec);
        const bool committed = written && !ec;
        if (!committed) fs::remove(temp, ec);
        fs::remove(staging, ec);
        return committed;
    }
    return false;
}

bool read_file_text(const std::filesystem::path& path, std::string& out_content) {
    if (path.empty()) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out_content = ss.str();
    return true;
}

} // namespace waterengine::config
