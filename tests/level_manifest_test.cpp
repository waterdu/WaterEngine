#include "waterengine/level/level_manifest.hpp"

#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

namespace {

using namespace waterengine::level;
using namespace waterengine::geometry;

void check(bool ok, const std::string& msg) {
    if (!ok) throw std::runtime_error(msg);
}

const char* kValidJson = R"({
  "schema_version": 1,
  "id": "arena.sample",
  "asset_path": "levels/sample/stage.glb",
  "bounds": { "min": [-60000, 0, -30000], "max": [60000, 20000, 30000] },
  "spawns": [
    { "id": "p1", "position": [-16500, 0, 0], "facing": 1 },
    { "id": "p2", "position": [16500, 0, 0], "facing": -1 }
  ],
  "colliders": [
    { "id": "pillar_left", "box": { "min": [-5000, 0, -5000], "max": [0, 10000, 5000] }, "layer_mask": 1 },
    { "id": "wall_right",  "box": { "min": [20000, 0, -5000], "max": [25000, 10000, 5000] }, "layer_mask": 2 }
  ]
})";

void test_valid_and_queries() {
    LevelManifest level{};
    ManifestError err{};
    check(parse_level_manifest(kValidJson, level, err), "valid manifest failed: " + err.field + " " + err.reason);
    check(level.id == "arena.sample" && level.spawns.size() == 2 && level.colliders.size() == 2,
          "unexpected parsed counts");

    // Bounds clamping.
    const Point3 clamped = clamp_to_bounds(level, {90000, -500, 40000});
    check(clamped.x == 60000 && clamped.y == 0 && clamped.z == 30000, "clamp_to_bounds failed");

    // Sphere collider query with mask filtering.
    std::array<std::size_t, 4> hits{};
    std::size_t count = 0;
    check(query_sphere_colliders(level, Sphere{{1000, 5000, 0}, 1000}, 1u, hits, count),
          "sphere query failed");
    check(count == 1 && hits[0] == 0, "expected pillar_left tangent hit");

    // Buffer too small fails atomically.
    std::array<std::size_t, 0> empty_buf{};
    count = 99;
    check(!query_sphere_colliders(level, Sphere{{1000, 5000, 0}, 1000}, 1u, empty_buf, count) && count == 0,
          "expected buffer too small failure");

    // Segment cast across both colliders returns earliest hit (pillar_left).
    std::size_t hit_idx = 99;
    SegmentHit seg_hit{};
    check(cast_segment_colliders(level, Segment{{-10000, 5000, 0}, {30000, 5000, 0}}, 0u, hit_idx, seg_hit),
          "segment cast should hit");
    check(hit_idx == 0 && seg_hit.status == Overlap::Overlapping, "expected earliest collider index 0");

    // Mask 2 skips pillar_left and hits wall_right.
    check(cast_segment_colliders(level, Segment{{-10000, 5000, 0}, {30000, 5000, 0}}, 2u, hit_idx, seg_hit),
          "masked segment cast should hit wall_right");
    check(hit_idx == 1, "expected collider index 1");
}

void test_negatives_preserve_previous() {
    LevelManifest level{};
    ManifestError err{};
    check(parse_level_manifest(kValidJson, level, err), "seed valid failed");

    const char* bad_cases[] = {
        R"({"schema_version": 2, "id": "a", "asset_path": "x.glb", "bounds": {"min":[0,0,0],"max":[1,1,1]}, "spawns":[{"id":"p1","position":[0,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "C:/abs/x.glb", "bounds": {"min":[0,0,0],"max":[1,1,1]}, "spawns":[{"id":"p1","position":[0,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "../escape/x.glb", "bounds": {"min":[0,0,0],"max":[1,1,1]}, "spawns":[{"id":"p1","position":[0,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb", "bounds": {"min":[10,0,0],"max":[5,1,1]}, "spawns":[{"id":"p1","position":[5,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb", "bounds": {"min":[0,0,0],"max":[10,10,10]}, "spawns":[{"id":"p1","position":[20,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb", "bounds": {"min":[0,0,0],"max":[10,10,10]}, "spawns":[{"id":"p1","position":[0,0,0],"facing":0}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb", "bounds": {"min":[0,0,0],"max":[10,10,10]}, "spawns":[{"id":"p1","position":[0,0,0],"facing":1},{"id":"p1","position":[1,0,0],"facing":-1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb", "bounds": {"min":[0,0,0],"max":[10,10,10]}, "spawns":[{"id":"p1","position":[1.5,0,0],"facing":1}]})",
        R"({"schema_version": 1, "id": "a", "asset_path": "x.glb")", // truncated
        R"({"schema_version": 1, "id": "a", "id": "b"})" // duplicate key
    };

    for (std::size_t i = 0; i < std::size(bad_cases); ++i) {
        ManifestError e{};
        check(!parse_level_manifest(bad_cases[i], level, e),
              "bad case " + std::to_string(i) + " unexpectedly accepted");
        check(!e.field.empty() && !e.reason.empty(), "missing diagnostic on bad case");
        // Atomic failure: previous valid manifest stays intact.
        check(level.id == "arena.sample" && level.spawns.size() == 2,
              "failed parse mutated previous level");
    }

    // Missing file preserves previous manifest.
    check(!load_level_manifest_file("nonexistent_level_manifest.json", level, err),
          "missing file unexpectedly succeeded");
    check(level.id == "arena.sample", "missing file mutated previous level");
}

void test_objects_and_proxies() {
    const char* json = R"({
      "schema_version": 1,
      "id": "arena.objects",
      "asset_path": "levels/sample/stage.glb",
      "bounds": { "min": [-10000, 0, -10000], "max": [10000, 10000, 10000] },
      "spawns": [ { "id": "p1", "position": [0, 0, 0], "facing": 1 } ],
      "objects": [
        {
          "id": "door_north", "model": "models/door.glb", "position": [0, 0, -2000],
          "yaw_deg": 90, "scale_percent": 100, "visible": true, "clip": "Open", "loop": false,
          "collider": { "shape": "box", "box": { "min": [-100, 0, -20], "max": [100, 300, 20] }, "layer_mask": 1 }
        },
        {
          "id": "lamp", "model": "models/lamp.glb", "position": [500, 0, 0],
          "collider": { "shape": "sphere", "center": [0, 150, 0], "radius": 40, "layer_mask": 2 }
        },
        {
          "id": "cat", "model": "models/cat.glb", "position": [-500, 0, 0],
          "collider": { "shape": "capsule", "start": [0, 30, 0], "end": [0, 120, 0], "radius": 25, "layer_mask": 4 }
        },
        { "id": "prop", "model": "models/prop.glb", "position": [0, 0, 500], "visible": false }
      ]
    })";
    LevelManifest level{};
    ManifestError err{};
    check(parse_level_manifest(json, level, err), "object manifest failed: " + err.field + " " + err.reason);
    check(level.objects.size() == 4, "expected 4 objects");
    check(level.objects[0].id == "door_north" && level.objects[0].yaw_deg == 90 &&
          level.objects[0].clip == "Open" && !level.objects[0].loop, "door metadata");
    check(level.objects[3].collider.shape == ObjectColliderShape::None &&
          !level.objects[3].visible, "object without collider");

    Aabb door_box{};
    check(object_world_box(level.objects[0], door_box), "door world box");
    check(door_box.min.x == -100 && door_box.min.z == -2020 &&
          door_box.max.x == 100 && door_box.max.z == -1980, "door world box translated");

    std::array<std::size_t, 4> hits{};
    std::size_t count = 0;
    check(query_sphere_objects(level, Sphere{{0, 150, -2000}, 1}, 1u, hits, count) &&
          count == 1 && hits[0] == 0, "box object sphere query");
    check(query_sphere_objects(level, Sphere{{500, 150, 0}, 1}, 2u, hits, count) &&
          count == 1 && hits[0] == 1, "sphere object sphere query");
    check(query_sphere_objects(level, Sphere{{-500, 90, 0}, 1}, 0u, hits, count) &&
          count == 1 && hits[0] == 2, "capsule object sphere query");
    std::array<std::size_t, 0> empty{};
    count = 99;
    check(!query_sphere_objects(level, Sphere{{0, 150, -2000}, 1}, 1u, empty, count) && count == 0,
          "object query buffer overflow fails atomically");

    std::size_t hit_idx = 99;
    SegmentHit seg{};
    check(cast_segment_objects(level, Segment{{0, 150, -3000}, {0, 150, -1000}}, 1u, hit_idx, seg) &&
          hit_idx == 0 && seg.status == Overlap::Overlapping, "box object segment cast");
    check(cast_segment_objects(level, Segment{{-500, 90, -500}, {-500, 90, 500}}, 4u, hit_idx, seg) &&
          hit_idx == 2, "capsule object broadphase segment cast");

    // Dynamic state: enable/disable and move proxy without re-parsing.
    level.objects[0].collider_enabled = false;
    check(query_sphere_objects(level, Sphere{{0, 150, -2000}, 1}, 1u, hits, count) && count == 0,
          "disabled object collider skipped");
    check(!cast_segment_objects(level, Segment{{0, 150, -3000}, {0, 150, -1000}}, 1u, hit_idx, seg),
          "disabled object segment cast skipped");
    level.objects[0].collider_enabled = true;
    level.objects[0].position = {0, 0, 2000};
    check(query_sphere_objects(level, Sphere{{0, 150, -2000}, 1}, 1u, hits, count) && count == 0,
          "old object position no longer hits");
    check(query_sphere_objects(level, Sphere{{0, 150, 2000}, 1}, 1u, hits, count) &&
          count == 1 && hits[0] == 0, "moved object position hits new proxy");

    LevelManifest preserved = level;
    const char* bad[] = {
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0]},{"id":"o","model":"n.glb","position":[1,0,0]}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"../m.glb","position":[0,0,0]}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.gltf","position":[0,0,0]}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[20000,0,0]}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"loop":true}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"scale_percent":5}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"collider":{"shape":"wheel"}}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"collider":{"shape":"box","box":{"min":[2,0,0],"max":[1,1,1]}}}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"collider":{"shape":"sphere","center":[0,0,0],"radius":0}}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[0,0,0],"collider":{"shape":"capsule","start":[0,0,0],"radius":5}}]})",
        R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[{"id":"o","model":"m.glb","position":[10000,0,0],"collider":{"shape":"box","box":{"min":[0,0,0],"max":[24570000,1,1]}}}]})"
    };
    for (std::size_t i = 0; i < std::size(bad); ++i) {
        LevelManifest trial{};
        ManifestError e{};
        check(!parse_level_manifest(bad[i], trial, e), "bad object case " + std::to_string(i) + " accepted");
        check(!e.field.empty() && !e.reason.empty(), "missing object diagnostic");
    }
    ManifestError e{};
    check(!parse_level_manifest(bad[0], preserved, e), "atomic object failure");
    check(preserved.objects.size() == 4 && preserved.objects[0].position.z == 2000,
          "failed object parse mutated previous level");

    std::string too_many = R"({"schema_version":1,"id":"a","asset_path":"x.glb","bounds":{"min":[-100,0,-100],"max":[10000,10000,10000]},"spawns":[{"id":"p1","position":[0,0,0],"facing":1}],"objects":[)";
    for (std::size_t i = 0; i < kLevelMaxObjects + 1; ++i) {
        if (i) too_many += ",";
        too_many += R"({"id":"o)" + std::to_string(i) + R"(","model":"m.glb","position":[0,0,0]})";
    }
    too_many += "]}";
    LevelManifest too_many_level{};
    check(!parse_level_manifest(too_many, too_many_level, e) && e.reason == "too_many_objects",
          "object limit enforced");
}

} // namespace

int main() {
    try {
        test_valid_and_queries();
        test_objects_and_proxies();
        test_negatives_preserve_previous();
        std::cout << "WE-LEVEL-RUNTIME PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "WE-LEVEL-RUNTIME FAIL: " << e.what() << '\n';
        return 1;
    }
}
