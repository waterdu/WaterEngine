#include "waterengine/level/level_manifest.hpp"

#include "waterengine/config/strict_json.hpp"

#include <algorithm>
#include <fstream>
#include <set>
#include <sstream>

namespace waterengine::level {
namespace {

using waterengine::config::JsonArray;
using waterengine::config::JsonObject;
using waterengine::config::JsonValue;

bool is_safe_relative_path(const std::string& p) {
    if (p.empty()) return false;
    if (p[0] == '/' || p[0] == '\\') return false;
    if (p.size() >= 2 && p[1] == ':') return false; // Windows drive letter
    // Reject any ".." path traversal segment.
    std::size_t i = 0;
    while (i < p.size()) {
        std::size_t j = i;
        while (j < p.size() && p[j] != '/' && p[j] != '\\') ++j;
        if (j - i == 2 && p[i] == '.' && p[i + 1] == '.') return false;
        i = j + 1;
    }
    return true;
}

bool read_int32_range(const JsonObject& obj,
                      const char* key,
                      std::int32_t lo,
                      std::int32_t hi,
                      const std::string& base_path,
                      std::int32_t& out,
                      ManifestError& err) {
    const auto it = obj.find(key);
    if (it == obj.end()) {
        err = {base_path + "." + key, "missing_required_field"};
        return false;
    }
    if (!it->second.is_int()) {
        err = {base_path + "." + key, "expected_integer"};
        return false;
    }
    const std::int64_t v = it->second.as_int();
    if (v < lo || v > hi) {
        err = {base_path + "." + key, "integer_out_of_range"};
        return false;
    }
    out = static_cast<std::int32_t>(v);
    return true;
}

bool read_point3(const JsonValue& val,
                 const std::string& path,
                 geometry::Point3& out,
                 ManifestError& err) {
    if (!val.is_array() || val.as_array().size() != 3) {
        err = {path, "expected_int3_array"};
        return false;
    }
    const auto& arr = val.as_array();
    std::int32_t coords[3]{};
    for (std::size_t i = 0; i < 3; ++i) {
        if (!arr[i].is_int()) {
            err = {path + "[" + std::to_string(i) + "]", "expected_integer"};
            return false;
        }
        const std::int64_t v = arr[i].as_int();
        if (v < -kLevelMaxCoord || v > kLevelMaxCoord) {
            err = {path + "[" + std::to_string(i) + "]", "coordinate_out_of_range"};
            return false;
        }
        coords[i] = static_cast<std::int32_t>(v);
    }
    out = {coords[0], coords[1], coords[2]};
    return true;
}

bool read_aabb(const JsonValue& val,
               const std::string& path,
               geometry::Aabb& out,
               ManifestError& err) {
    if (!val.is_object()) {
        err = {path, "expected_aabb_object"};
        return false;
    }
    const auto& obj = val.as_object();
    const auto it_min = obj.find("min");
    const auto it_max = obj.find("max");
    if (it_min == obj.end() || it_max == obj.end()) {
        err = {path, "missing_aabb_min_or_max"};
        return false;
    }
    geometry::Point3 mn{}, mx{};
    if (!read_point3(it_min->second, path + ".min", mn, err)) return false;
    if (!read_point3(it_max->second, path + ".max", mx, err)) return false;
    if (mn.x > mx.x || mn.y > mx.y || mn.z > mx.z) {
        err = {path, "inverted_aabb_bounds"};
        return false;
    }
    out = {mn, mx};
    return true;
}

bool point_inside_aabb(const geometry::Point3& p, const geometry::Aabb& b) noexcept {
    return p.x >= b.min.x && p.x <= b.max.x &&
           p.y >= b.min.y && p.y <= b.max.y &&
           p.z >= b.min.z && p.z <= b.max.z;
}

} // namespace

bool parse_level_manifest(std::string_view json_text,
                          LevelManifest& out,
                          ManifestError& err) {
    JsonValue root;
    if (!config::parse_strict_json(json_text, root, err.field, err.reason)) {
        return false;
    }
    if (!root.is_object()) {
        err = {"$", "expected_root_object"};
        return false;
    }
    const auto& obj = root.as_object();

    LevelManifest candidate{};
    if (!read_int32_range(obj, "schema_version", kLevelSchemaVersion, kLevelSchemaVersion,
                          "$", candidate.schema_version, err)) {
        return false;
    }

    const auto it_id = obj.find("id");
    if (it_id == obj.end() || !it_id->second.is_string() || it_id->second.as_string().empty()) {
        err = {"$.id", "missing_or_empty_id"};
        return false;
    }
    candidate.id = it_id->second.as_string();

    const auto it_asset = obj.find("asset_path");
    if (it_asset == obj.end() || !it_asset->second.is_string() ||
        !is_safe_relative_path(it_asset->second.as_string())) {
        err = {"$.asset_path", "invalid_or_unsafe_asset_path"};
        return false;
    }
    candidate.asset_path = it_asset->second.as_string();

    const auto it_bounds = obj.find("bounds");
    if (it_bounds == obj.end()) {
        err = {"$.bounds", "missing_required_field"};
        return false;
    }
    if (!read_aabb(it_bounds->second, "$.bounds", candidate.bounds, err)) {
        return false;
    }

    const auto it_spawns = obj.find("spawns");
    if (it_spawns == obj.end() || !it_spawns->second.is_array() || it_spawns->second.as_array().empty()) {
        err = {"$.spawns", "missing_or_empty_spawns"};
        return false;
    }
    std::set<std::string> seen_spawns;
    const auto& spawns_arr = it_spawns->second.as_array();
    candidate.spawns.reserve(spawns_arr.size());
    for (std::size_t i = 0; i < spawns_arr.size(); ++i) {
        const std::string sp_path = "$.spawns[" + std::to_string(i) + "]";
        if (!spawns_arr[i].is_object()) {
            err = {sp_path, "expected_spawn_object"};
            return false;
        }
        const auto& so = spawns_arr[i].as_object();
        const auto sid = so.find("id");
        if (sid == so.end() || !sid->second.is_string() || sid->second.as_string().empty()) {
            err = {sp_path + ".id", "missing_or_empty_spawn_id"};
            return false;
        }
        if (!seen_spawns.insert(sid->second.as_string()).second) {
            err = {sp_path + ".id", "duplicate_spawn_id"};
            return false;
        }
        const auto spos = so.find("position");
        if (spos == so.end()) {
            err = {sp_path + ".position", "missing_required_field"};
            return false;
        }
        SpawnPoint sp{};
        sp.id = sid->second.as_string();
        if (!read_point3(spos->second, sp_path + ".position", sp.position, err)) return false;
        if (!point_inside_aabb(sp.position, candidate.bounds)) {
            err = {sp_path + ".position", "spawn_outside_level_bounds"};
            return false;
        }
        std::int32_t facing_i32 = 1;
        if (!read_int32_range(so, "facing", -1, 1, sp_path, facing_i32, err) || facing_i32 == 0) {
            err = {sp_path + ".facing", "facing_must_be_pos1_or_neg1"};
            return false;
        }
        sp.facing = static_cast<std::int8_t>(facing_i32);
        candidate.spawns.push_back(std::move(sp));
    }

    const auto it_cols = obj.find("colliders");
    if (it_cols != obj.end()) {
        if (!it_cols->second.is_array()) {
            err = {"$.colliders", "expected_array"};
            return false;
        }
        std::set<std::string> seen_cols;
        const auto& cols_arr = it_cols->second.as_array();
        candidate.colliders.reserve(cols_arr.size());
        for (std::size_t i = 0; i < cols_arr.size(); ++i) {
            const std::string cpath = "$.colliders[" + std::to_string(i) + "]";
            if (!cols_arr[i].is_object()) {
                err = {cpath, "expected_collider_object"};
                return false;
            }
            const auto& co = cols_arr[i].as_object();
            const auto cid = co.find("id");
            if (cid == co.end() || !cid->second.is_string() || cid->second.as_string().empty()) {
                err = {cpath + ".id", "missing_or_empty_collider_id"};
                return false;
            }
            if (!seen_cols.insert(cid->second.as_string()).second) {
                err = {cpath + ".id", "duplicate_collider_id"};
                return false;
            }
            const auto cbox = co.find("box");
            if (cbox == co.end()) {
                err = {cpath + ".box", "missing_required_field"};
                return false;
            }
            StaticCollider sc{};
            sc.id = cid->second.as_string();
            if (!read_aabb(cbox->second, cpath + ".box", sc.box, err)) return false;
            const auto cmask = co.find("layer_mask");
            if (cmask != co.end()) {
                if (!cmask->second.is_int() || cmask->second.as_int() < 0 || cmask->second.as_int() > 0xFFFFFFFFLL) {
                    err = {cpath + ".layer_mask", "invalid_layer_mask"};
                    return false;
                }
                sc.layer_mask = static_cast<std::uint32_t>(cmask->second.as_int());
            } else {
                sc.layer_mask = 1u;
            }
            candidate.colliders.push_back(std::move(sc));
        }
    }

    out = std::move(candidate);
    err = {};
    return true;
}

bool load_level_manifest_file(const std::string& path,
                              LevelManifest& out,
                              ManifestError& err) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = {"$", "file_not_found"};
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return parse_level_manifest(ss.str(), out, err);
}

geometry::Point3 clamp_to_bounds(const LevelManifest& level,
                                 const geometry::Point3& p) noexcept {
    return {
        std::clamp(p.x, level.bounds.min.x, level.bounds.max.x),
        std::clamp(p.y, level.bounds.min.y, level.bounds.max.y),
        std::clamp(p.z, level.bounds.min.z, level.bounds.max.z)
    };
}

bool query_sphere_colliders(const LevelManifest& level,
                            const geometry::Sphere& sphere,
                            std::uint32_t layer_mask,
                            std::span<std::size_t> out_indices,
                            std::size_t& out_count) noexcept {
    out_count = 0;
    if (sphere.radius < 0) return false;

    std::size_t count = 0;
    for (std::size_t i = 0; i < level.colliders.size(); ++i) {
        const auto& col = level.colliders[i];
        const bool match = (layer_mask != 0) ? ((col.layer_mask & layer_mask) != 0) : (col.layer_mask != 0);
        if (!match) continue;
        const geometry::Overlap ov = geometry::overlap(sphere, col.box);
        if (ov == geometry::Overlap::Invalid) {
            out_count = 0;
            return false;
        }
        if (ov == geometry::Overlap::Overlapping) {
            if (count >= out_indices.size()) {
                out_count = 0;
                return false;
            }
            out_indices[count++] = i;
        }
    }
    out_count = count;
    return true;
}

bool cast_segment_colliders(const LevelManifest& level,
                            const geometry::Segment& segment,
                            std::uint32_t layer_mask,
                            std::size_t& out_collider_index,
                            geometry::SegmentHit& out_hit) noexcept {
    bool found = false;
    std::size_t best_idx = 0;
    geometry::SegmentHit best_hit{};

    for (std::size_t i = 0; i < level.colliders.size(); ++i) {
        const auto& col = level.colliders[i];
        const bool match = (layer_mask != 0) ? ((col.layer_mask & layer_mask) != 0) : (col.layer_mask != 0);
        if (!match) continue;
        const geometry::SegmentHit h = geometry::cast_segment(segment, col.box);
        if (h.status == geometry::Overlap::Invalid) {
            return false;
        }
        if (h.status == geometry::Overlap::Overlapping) {
            if (!found || geometry::compare_hit_time(h, best_hit) < 0) {
                found = true;
                best_idx = i;
                best_hit = h;
            }
        }
    }

    if (found) {
        out_collider_index = best_idx;
        out_hit = best_hit;
    }
    return found;
}

} // namespace waterengine::level
