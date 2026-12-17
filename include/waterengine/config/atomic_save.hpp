#pragma once

#include <cstdint>
#include <string>
#include <filesystem>
#include <string_view>

namespace waterengine::config {

// Deterministic 32-bit FNV-1a hash for save/config integrity checks.
[[nodiscard]] std::uint32_t fnv1a_32(std::string_view data) noexcept;

// Appends "|sum=<fnv1a_32(body)>\n" to a single-line payload.
[[nodiscard]] std::string seal_checksum_line(std::string_view body);

// Strips trailing CR/LF, verifies "|sum=<uint32>" against body, and outputs body on success.
[[nodiscard]] bool verify_checksum_line(std::string_view raw, std::string& out_body);

// Atomically writes content to path via "<path>.tmp" + flush + rename.
[[nodiscard]] bool write_file_atomic(const std::filesystem::path& path, std::string_view content);

// Reads an entire file as binary text. Returns false if file cannot be opened.
[[nodiscard]] bool read_file_text(const std::filesystem::path& path, std::string& out_content);

} // namespace waterengine::config
