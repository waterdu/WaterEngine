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

bool valid_identifier(std::string_view text, std::size_t max_len) {
    if (text.empty() || text.size() > max_len) return false;
    for (const unsigned char c : text) {
        if (c < 0x20 || c == 0x7f) return false;
    }
    return true;
}

bool read_optional_bool(const JsonObject& obj,
                        const char* key,
                        bool fallback,
                        const std::string& base_path,
                        bool& out,
                        ManifestError& err) {
    const auto it = obj.find(key);
    if (it == obj.end()) {
        out = fallback;
        return true;
    }
    if (!it->second.is_bool()) {
        err = {base_path + "." + key, "expected_boolean"};
        return false;
    }
    out = it->second.as_bool();
    return true;
}

bool read_optional_int32(const JsonObject& obj,
                         const char* key,
                         std::int32_t fallback,
                         std::int32_t lo,
                         std::int32_t hi,
                         const std::string& base_path,
                         std::int32_t& out,
                         ManifestError& err) {
    if (obj.find(key) == obj.end()) {
        out = fallback;
        return true;
    }
    return read_int32_range(obj, key, lo, hi, base_path, out, err);
}

bool coord_in_world_range(std::int32_t local, std::int32_t position) noexcept {
    const std::int64_t value = std::int64_t(local) + std::int64_t(position);
    return value >= -kLevelMaxCoord && value <= kLevelMaxCoord;
}

bool read_object_collider(const JsonValue& val,
                          const geometry::Point3& position,
                          const std::string& path,
                          ObjectCollider& out,
                          ManifestError& err) {
    if (!val.is_object()) {
        err = {path, "expected_collider_object"};
        return false;
    }
    const auto& obj = val.as_object();
    const auto it_shape = obj.find("shape");
    if (it_shape == obj.end() || !it_shape->second.is_string()) {
        err = {path + ".shape", "missing_or_invalid_shape"};
        return false;
    }
    const std::string& shape = it_shape->second.as_string();
    ObjectCollider candidate{};
    if (shape == "box") candidate.shape = ObjectColliderShape::Box;
    else if (shape == "sphere") candidate.shape = ObjectColliderShape::Sphere;
    else if (shape == "capsule") candidate.shape = ObjectColliderShape::Capsule;
    else {
        err = {path + ".shape", "unknown_collider_shape"};
        return false;
    }
    const auto it_mask = obj.find("layer_mask");
    if (it_mask != obj.end()) {
        if (!it_mask->second.is_int() || it_mask->second.as_int() < 0 ||
            it_mask->second.as_int() > 0xFFFFFFFFLL) {
            err = {path + ".layer_mask", "invalid_layer_mask"};
            return false;
        }
        candidate.layer_mask = static_cast<std::uint32_t>(it_mask->second.as_int());
    }
    if (candidate.shape == ObjectColliderShape::Box) {
        const auto it_box = obj.find("box");
        if (it_box == obj.end()) {
            err = {path + ".box", "missing_required_field"};
            return false;
        }
        if (!read_aabb(it_box->second, path + ".box", candidate.box, err)) return false;
        if (!coord_in_world_range(candidate.box.min.x, position.x) ||
            !coord_in_world_range(candidate.box.min.y, position.y) ||
            !coord_in_world_range(candidate.box.min.z, position.z) ||
            !coord_in_world_range(candidate.box.max.x, position.x) ||
            !coord_in_world_range(candidate.box.max.y, position.y) ||
            !coord_in_world_range(candidate.box.max.z, position.z)) {
            err = {path + ".box", "collider_out_of_range"};
            return false;
        }
    } else if (candidate.shape == ObjectColliderShape::Sphere) {
        const auto it_center = obj.find("center");
        if (it_center == obj.end()) {
            err = {path + ".center", "missing_required_field"};
            return false;
        }
        if (!read_point3(it_center->second, path + ".center", candidate.center, err)) return false;
        if (!read_int32_range(obj, "radius", 1, kLevelMaxObjectRadius, path, candidate.radius, err))
            return false;
        if (!coord_in_world_range(candidate.center.x, position.x) ||
            !coord_in_world_range(candidate.center.y, position.y) ||
            !coord_in_world_range(candidate.center.z, position.z)) {
            err = {path + ".center", "collider_out_of_range"};
            return false;
        }
    } else {
        const auto it_start = obj.find("start");
        const auto it_end = obj.find("end");
        if (it_start == obj.end()) {
            err = {path + ".start", "missing_required_field"};
            return false;
        }
        if (it_end == obj.end()) {
            err = {path + ".end", "missing_required_field"};
            return false;
        }
        if (!read_point3(it_start->second, path + ".start", candidate.axis.start, err)) return false;
        if (!read_point3(it_end->second, path + ".end", candidate.axis.end, err)) return false;
        if (!read_int32_range(obj, "radius", 1, kLevelMaxObjectRadius, path, candidate.radius, err))
            return false;
        if (!coord_in_world_range(candidate.axis.start.x, position.x) ||
            !coord_in_world_range(candidate.axis.start.y, position.y) ||
            !coord_in_world_range(candidate.axis.start.z, position.z) ||
            !coord_in_world_range(candidate.axis.end.x, position.x) ||
            !coord_in_world_range(candidate.axis.end.y, position.y) ||
            !coord_in_world_range(candidate.axis.end.z, position.z)) {
            err = {path, "collider_out_of_range"};
            return false;
        }
    }
    out = candidate;
    return true;
}

geometry::Point3 translate_point(const geometry::Point3& p, const geometry::Point3& offset) noexcept {
    return {
        static_cast<std::int32_t>(std::int64_t(p.x) + offset.x),
        static_cast<std::int32_t>(std::int64_t(p.y) + offset.y),
        static_cast<std::int32_t>(std::int64_t(p.z) + offset.z)
    };
}

geometry::Aabb translate_box(const geometry::Aabb& box, const geometry::Point3& offset) noexcept {
    return {translate_point(box.min, offset), translate_point(box.max, offset)};
}

geometry::Aabb sphere_world_box(const geometry::Point3& center, std::int32_t radius) noexcept {
    return {
        {static_cast<std::int32_t>(std::int64_t(center.x) - radius),
         static_cast<std::int32_t>(std::int64_t(center.y) - radius),
         static_cast<std::int32_t>(std::int64_t(center.z) - radius)},
        {static_cast<std::int32_t>(std::int64_t(center.x) + radius),
         static_cast<std::int32_t>(std::int64_t(center.y) + radius),
         static_cast<std::int32_t>(std::int64_t(center.z) + radius)}
    };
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

    const auto it_objects = obj.find("objects");
    if (it_objects != obj.end()) {
        if (!it_objects->second.is_array()) {
            err = {"$.objects", "expected_array"};
            return false;
        }
        const auto& objects_arr = it_objects->second.as_array();
        if (objects_arr.size() > kLevelMaxObjects) {
            err = {"$.objects", "too_many_objects"};
            return false;
        }
        std::set<std::string> seen_objects;
        candidate.objects.reserve(objects_arr.size());
        for (std::size_t i = 0; i < objects_arr.size(); ++i) {
            const std::string opath = "$.objects[" + std::to_string(i) + "]";
            if (!objects_arr[i].is_object()) {
                err = {opath, "expected_object"};
                return false;
            }
            const auto& oo = objects_arr[i].as_object();
            const auto oid = oo.find("id");
            if (oid == oo.end() || !oid->second.is_string() ||
                !valid_identifier(oid->second.as_string(), 80)) {
                err = {opath + ".id", "missing_or_invalid_object_id"};
                return false;
            }
            if (!seen_objects.insert(oid->second.as_string()).second) {
                err = {opath + ".id", "duplicate_object_id"};
                return false;
            }
            const auto omodel = oo.find("model");
            if (omodel == oo.end() || !omodel->second.is_string() ||
                !is_safe_relative_path(omodel->second.as_string()) ||
                !omodel->second.as_string().ends_with(".glb")) {
                err = {opath + ".model", "invalid_or_unsafe_glb_path"};
                return false;
            }
            const auto opos = oo.find("position");
            if (opos == oo.end()) {
                err = {opath + ".position", "missing_required_field"};
                return false;
            }
            LevelObject object{};
            object.id = oid->second.as_string();
            object.model_path = omodel->second.as_string();
            if (!read_point3(opos->second, opath + ".position", object.position, err)) return false;
            if (!point_inside_aabb(object.position, candidate.bounds)) {
                err = {opath + ".position", "object_outside_level_bounds"};
                return false;
            }
            if (!read_optional_int32(oo, "yaw_deg", 0, -360, 360, opath, object.yaw_deg, err) ||
                !read_optional_int32(oo, "pitch_deg", 0, -360, 360, opath, object.pitch_deg, err) ||
                !read_optional_int32(oo, "roll_deg", 0, -360, 360, opath, object.roll_deg, err) ||
                !read_optional_int32(oo, "scale_percent", 100, 10, 1000, opath,
                                     object.scale_percent, err) ||
                !read_optional_bool(oo, "visible", true, opath, object.visible, err) ||
                !read_optional_bool(oo, "loop", false, opath, object.loop, err) ||
                !read_optional_bool(oo, "collider_enabled", true, opath,
                                    object.collider_enabled, err)) {
                return false;
            }
            const auto oclip = oo.find("clip");
            if (oclip != oo.end()) {
                if (!oclip->second.is_string() ||
                    !valid_identifier(oclip->second.as_string(), 64)) {
                    err = {opath + ".clip", "invalid_clip_name"};
                    return false;
                }
                object.clip = oclip->second.as_string();
            }
            if (object.loop && object.clip.empty()) {
                err = {opath + ".loop", "loop_requires_clip"};
                return false;
            }
            const auto ocollider = oo.find("collider");
            if (ocollider != oo.end() &&
                !read_object_collider(ocollider->second, object.position,
                                      opath + ".collider", object.collider, err)) {
                return false;
            }
            candidate.objects.push_back(std::move(object));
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

bool object_world_box(const LevelObject& object, geometry::Aabb& out) noexcept {
    switch (object.collider.shape) {
        case ObjectColliderShape::None:
            return false;
        case ObjectColliderShape::Box:
            out = translate_box(object.collider.box, object.position);
            return true;
        case ObjectColliderShape::Sphere:
            out = sphere_world_box(translate_point(object.collider.center, object.position),
                                   object.collider.radius);
            return true;
        case ObjectColliderShape::Capsule: {
            const geometry::Point3 a = translate_point(object.collider.axis.start, object.position);
            const geometry::Point3 b = translate_point(object.collider.axis.end, object.position);
            const auto r = object.collider.radius;
            out = {
                {std::min(a.x, b.x) - r, std::min(a.y, b.y) - r, std::min(a.z, b.z) - r},
                {std::max(a.x, b.x) + r, std::max(a.y, b.y) + r, std::max(a.z, b.z) + r}
            };
            return true;
        }
    }
    return false;
}

bool query_sphere_objects(const LevelManifest& level,
                          const geometry::Sphere& sphere,
                          std::uint32_t layer_mask,
                          std::span<std::size_t> out_indices,
                          std::size_t& out_count) noexcept {
    out_count = 0;
    if (sphere.radius < 0) return false;
    std::size_t count = 0;
    for (std::size_t i = 0; i < level.objects.size(); ++i) {
        const auto& object = level.objects[i];
        if (!object.collider_enabled || object.collider.shape == ObjectColliderShape::None) continue;
        const auto& col = object.collider;
        const bool match = (layer_mask != 0) ? ((col.layer_mask & layer_mask) != 0) : (col.layer_mask != 0);
        if (!match) continue;
        geometry::Overlap ov = geometry::Overlap::Disjoint;
        if (col.shape == ObjectColliderShape::Box) {
            geometry::Aabb box{};
            if (!object_world_box(object, box)) continue;
            ov = geometry::overlap(sphere, box);
        } else if (col.shape == ObjectColliderShape::Sphere) {
            const geometry::Point3 center = translate_point(col.center, object.position);
            ov = geometry::overlap(sphere, geometry::Sphere{center, col.radius});
        } else {
            const geometry::Capsule capsule{
                {translate_point(col.axis.start, object.position),
                 translate_point(col.axis.end, object.position)},
                col.radius
            };
            ov = geometry::overlap(sphere, capsule);
        }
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

bool cast_segment_objects(const LevelManifest& level,
                          const geometry::Segment& segment,
                          std::uint32_t layer_mask,
                          std::size_t& out_object_index,
                          geometry::SegmentHit& out_hit) noexcept {
    bool found = false;
    std::size_t best_idx = 0;
    geometry::SegmentHit best_hit{};
    for (std::size_t i = 0; i < level.objects.size(); ++i) {
        const auto& object = level.objects[i];
        if (!object.collider_enabled || object.collider.shape == ObjectColliderShape::None) continue;
        const auto& col = object.collider;
        const bool match = (layer_mask != 0) ? ((col.layer_mask & layer_mask) != 0) : (col.layer_mask != 0);
        if (!match) continue;
        geometry::Aabb box{};
        if (!object_world_box(object, box)) continue;
        const geometry::SegmentHit h = geometry::cast_segment(segment, box);
        if (h.status == geometry::Overlap::Invalid) return false;
        if (h.status == geometry::Overlap::Overlapping) {
            if (!found || geometry::compare_hit_time(h, best_hit) < 0) {
                found = true;
                best_idx = i;
                best_hit = h;
            }
        }
    }
    if (found) {
        out_object_index = best_idx;
        out_hit = best_hit;
    }
    return found;
}

} // namespace waterengine::level
