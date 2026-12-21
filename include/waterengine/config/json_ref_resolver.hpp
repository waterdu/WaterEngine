#pragma once
#include "waterengine/config/strict_json.hpp"
#include <filesystem>

namespace waterengine::config {
// Expand an author's single-key $ref nodes. Paths are POSIX, relative to their
// containing file, with both lexical and resolved containment in project_root.
struct JsonRefOptions {
    size_t max_depth=32, max_files=256, max_file_bytes=4*1024*1024;
    size_t max_total_bytes=16*1024*1024, max_nodes=250000;
};
bool resolve_json_refs(const std::filesystem::path& project_root,
                       const std::filesystem::path& current_file,
                       JsonValue& value, std::string& error,
                       bool* changed=nullptr, const JsonRefOptions& options={});
// Serialize a parsed tree only when an expanded textual payload is needed.
std::string encode_json_tree(const JsonValue&);
}
