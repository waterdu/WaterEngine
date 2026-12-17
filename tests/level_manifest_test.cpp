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

} // namespace

int main() {
    try {
        test_valid_and_queries();
        test_negatives_preserve_previous();
        std::cout << "WE-LEVEL-RUNTIME PASS\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "WE-LEVEL-RUNTIME FAIL: " << e.what() << '\n';
        return 1;
    }
}
