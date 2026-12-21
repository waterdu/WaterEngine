#include "waterengine/animation/glb_clip.hpp"
#include "waterengine/animation/skinning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

using namespace waterengine::animation;

namespace {

#define CHECK(expr) do { if (!(expr)) { \
    std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); \
} } while (false)

bool near_float(float a, float b, float eps = 1e-5f) {
    return std::abs(a - b) < eps;
}

bool near_vec3(Vec3 a, Vec3 b, double eps = 1e-4) {
    return std::abs(double(a.x) - b.x) < eps &&
           std::abs(double(a.y) - b.y) < eps &&
           std::abs(double(a.z) - b.z) < eps;
}

void append_u32(std::vector<std::byte>& dst, std::uint32_t v) {
    dst.push_back(std::byte{static_cast<std::uint8_t>(v & 0xFFu)});
    dst.push_back(std::byte{static_cast<std::uint8_t>((v >> 8) & 0xFFu)});
    dst.push_back(std::byte{static_cast<std::uint8_t>((v >> 16) & 0xFFu)});
    dst.push_back(std::byte{static_cast<std::uint8_t>((v >> 24) & 0xFFu)});
}

void append_f32(std::vector<std::byte>& dst, float v) {
    std::uint32_t bits{};
    std::memcpy(&bits, &v, sizeof(float));
    append_u32(dst, bits);
}

std::vector<std::byte> pack_glb(std::string_view json, const std::vector<std::byte>& bin,
                                bool include_bin = true) {
    std::string padded_json(json);
    while ((padded_json.size() % 4) != 0) padded_json.push_back(' ');

    std::vector<std::byte> padded_bin = bin;
    while ((padded_bin.size() % 4) != 0) padded_bin.push_back(std::byte{0});

    std::size_t total = 12 + 8 + padded_json.size();
    if (include_bin) total += 8 + padded_bin.size();

    std::vector<std::byte> out;
    out.reserve(total);
    append_u32(out, 0x46546C67u); // "glTF"
    append_u32(out, 2u);
    append_u32(out, static_cast<std::uint32_t>(total));

    append_u32(out, static_cast<std::uint32_t>(padded_json.size()));
    append_u32(out, 0x4E4F534Au); // "JSON"
    for (char c : padded_json) out.push_back(static_cast<std::byte>(c));

    if (include_bin) {
        append_u32(out, static_cast<std::uint32_t>(padded_bin.size()));
        append_u32(out, 0x004E4942u); // "BIN\0"
        out.insert(out.end(), padded_bin.begin(), padded_bin.end());
    }
    return out;
}

// Build a valid 3-node skinned animated GLB:
// - Node 0 ("Root"): parent -1, children [1], translation [10, 3, -2], scale [2, 1, -3]
// - Node 1 ("Arm"):  parent 0,  children [2], translation [1, 2, 3], scale [1, 1, 0.5]
// - Node 2 ("Tip"):  parent 1,  matrix = translation (0, 1, 0)
// Skin "HeroSkin": joints [1, 0] (out-of-order joint_map!) with exact inverse bind matrices.
// Animation "Wave":
//   - Node 1 rotation LINEAR: t=0 -> identity, t=1 -> 90 deg around +Z (0,0,sin45,cos45)
//   - Node 0 translation STEP: t=0 -> (10,3,-2), t=0.5 -> (10,3,-2) (keeps analytical match at t=0.5)
std::vector<std::byte> make_valid_rig_glb() {
    std::vector<std::byte> bin;
    auto push_floats = [&](std::initializer_list<float> fs) -> std::pair<std::size_t, std::size_t> {
        const std::size_t off = bin.size();
        for (float f : fs) append_f32(bin, f);
        return {off, bin.size() - off};
    };

    // Exact bind model matrices for Node 0 and Node 1:
    // M0 = [[2,0,0,10], [0,1,0,3], [0,0,-3,-2], [0,0,0,1]]
    // inv(M0) = [[0.5,0,0,-5], [0,1,0,-3], [0,0,-1/3,-2/3], [0,0,0,1]]
    // M1 = M0 * [[1,0,0,1], [0,1,0,2], [0,0,0.5,3], [0,0,0,1]]
    //    = [[2,0,0,12], [0,1,0,5], [0,0,-1.5,-11], [0,0,0,1]]
    // inv(M1) = [[0.5,0,0,-6], [0,1,0,-5], [0,0,-2/3,-22/3], [0,0,0,1]]
    // Column-major order for skin joints [1, 0]:
    const float inv_m1_22 = -2.0f / 3.0f;
    const float inv_m1_23 = -22.0f / 3.0f;
    const float inv_m0_22 = -1.0f / 3.0f;
    const float inv_m0_23 = -2.0f / 3.0f;
    const auto [ibm_off, ibm_len] = push_floats({
        // Joint 0 -> Node 1 (inv(M1)) column-major
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, inv_m1_22, 0.0f,
        -6.0f, -5.0f, inv_m1_23, 1.0f,
        // Joint 1 -> Node 0 (inv(M0)) column-major
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, inv_m0_22, 0.0f,
        -5.0f, -3.0f, inv_m0_23, 1.0f
    });

    const auto [t_rot_off, t_rot_len] = push_floats({0.0f, 1.0f});
    const float s45 = static_cast<float>(std::sqrt(0.5));
    const auto [v_rot_off, v_rot_len] = push_floats({
        0.0f, 0.0f, 0.0f, 1.0f,
        0.0f, 0.0f, s45, s45
    });

    const auto [t_step_off, t_step_len] = push_floats({0.0f, 0.5f});
    const auto [v_step_off, v_step_len] = push_floats({
        10.0f, 3.0f, -2.0f,
        10.0f, 3.0f, -2.0f
    });

    const std::string json =
        std::string(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":)") +
        std::to_string(bin.size()) +
        R"(}],"bufferViews":[)" +
        R"({"buffer":0,"byteOffset":)" + std::to_string(ibm_off) + R"(,"byteLength":)" + std::to_string(ibm_len) + "}," +
        R"({"buffer":0,"byteOffset":)" + std::to_string(t_rot_off) + R"(,"byteLength":)" + std::to_string(t_rot_len) + "}," +
        R"({"buffer":0,"byteOffset":)" + std::to_string(v_rot_off) + R"(,"byteLength":)" + std::to_string(v_rot_len) + "}," +
        R"({"buffer":0,"byteOffset":)" + std::to_string(t_step_off) + R"(,"byteLength":)" + std::to_string(t_step_len) + "}," +
        R"({"buffer":0,"byteOffset":)" + std::to_string(v_step_off) + R"(,"byteLength":)" + std::to_string(v_step_len) + "}" +
        R"(],"accessors":[)" +
        R"({"bufferView":0,"componentType":5126,"count":2,"type":"MAT4"},)" +
        R"({"bufferView":1,"componentType":5126,"count":2,"type":"SCALAR"},)" +
        R"({"bufferView":2,"componentType":5126,"count":2,"type":"VEC4"},)" +
        R"({"bufferView":3,"componentType":5126,"count":2,"type":"SCALAR"},)" +
        R"({"bufferView":4,"componentType":5126,"count":2,"type":"VEC3"})" +
        R"(],"nodes":[)" +
        R"({"name":"Root","children":[1],"translation":[10,3,-2],"scale":[2,1,-3]},)" +
        R"({"name":"Arm","children":[2],"translation":[1,2,3],"scale":[1,1,0.5]},)" +
        R"({"name":"Tip","matrix":[1,0,0,0, 0,1,0,0, 0,0,1,0, 0,1,0,1]})" +
        R"(],"skins":[{"name":"HeroSkin","inverseBindMatrices":0,"joints":[1,0]}],)" +
        R"("animations":[{"name":"Wave","samplers":[)" +
        R"({"input":1,"output":2,"interpolation":"LINEAR"},)" +
        R"({"input":3,"output":4,"interpolation":"STEP"})" +
        R"(],"channels":[)" +
        R"({"sampler":0,"target":{"node":1,"path":"rotation"}},)" +
        R"({"sampler":1,"target":{"node":0,"path":"translation"}})" +
        R"(]}]})";

    return pack_glb(json, bin, true);
}

void valid_pipeline() {
    const auto glb = make_valid_rig_glb();
    const auto parsed = parse_glb(glb);
    CHECK(parsed.has_value());

    CHECK(parsed->bones.size() == 3);
    CHECK(parsed->node_names[0] == "Root");
    CHECK(parsed->node_names[1] == "Arm");
    CHECK(parsed->node_names[2] == "Tip");
    CHECK(parsed->node_skins == (std::vector<int>{-1, -1, -1}));
    const auto named_skin = parse_glb(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"name":"Shaped Mesh","skin":0}],"skins":[{"joints":[0]}]})",{},false));
    CHECK(named_skin && named_skin->node_skins == std::vector<int>{0});
    CHECK(!parse_glb(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"name":"Invalid Ref","skin":1}],"skins":[{"joints":[0]}]})",{},false)));
    CHECK(!parse_glb(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"name":"Invalid Ref","skin":-1}]})",{},false)));
    CHECK(parsed->bones[0].parent == -1);
    CHECK(parsed->bones[1].parent == 0);
    CHECK(parsed->bones[2].parent == 1);
    CHECK(near_vec3(parsed->bones[2].bind_pose.translation, {0, 1, 0}));

    CHECK(parsed->skins.size() == 1);
    CHECK(parsed->skins[0].name == "HeroSkin");
    CHECK(parsed->skins[0].joint_map == (std::vector<int>{1, 0}));
    CHECK(parsed->skins[0].inverse_bind.size() == 2);

    CHECK(parsed->animations.size() == 1);
    CHECK(parsed->animations[0].name == "Wave");
    CHECK(std::abs(parsed->animations[0].duration_seconds - 1.0) < 1e-6);
    CHECK(parsed->animations[0].tracks[0].translation.interpolation == Interpolation::Step);
    CHECK(parsed->animations[0].tracks[1].rotation.interpolation == Interpolation::Linear);

    // End-to-end integration: parse_glb -> Skeleton::create -> sample -> compute_skin_palette -> write_skin_mat4_col_major!
    auto skel = Skeleton::create(parsed->bones,
                                 parsed->animations[0].duration_seconds,
                                 parsed->animations[0].tracks);
    CHECK(skel.has_value());

    std::array<LocalPose, 3> local{};
    std::array<Affine3x4, 3> bind_model{};
    std::array<Affine3x4, 3> anim_model{};
    CHECK(skel->sample(0.0, local, bind_model));
    CHECK(skel->sample(0.5, local, anim_model));

    std::array<Affine3x4, 2> skin_bind{};
    std::array<Affine3x4, 2> skin_anim{};
    CHECK(compute_skin_palette(bind_model, parsed->skins[0].inverse_bind,
                               skin_bind, parsed->skins[0].joint_map));
    CHECK(compute_skin_palette(anim_model, parsed->skins[0].inverse_bind,
                               skin_anim, parsed->skins[0].joint_map));

    // At t = 0: both skinning matrices must be identity.
    const Affine3x4 id{};
    for (int j = 0; j < 2; ++j) {
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 4; ++c)
                CHECK(near_float(skin_bind[static_cast<std::size_t>(j)].m[r][c], id.m[r][c], 1e-5f));
    }

    // At t = 0.5: joint slot 0 maps to Node 1 ("Arm"). Transform bind-space point corresponding to local (1,2,4).
    const Vec3 local_pt{1.0f, 2.0f, 4.0f};
    const Vec3 bind_pt = bind_model[1].transform_point(local_pt);
    const Vec3 skinned_pt = skin_anim[0].transform_point(bind_pt);

    const double angle = std::numbers::pi / 4.0;
    const double rx = 12.0 + 2.0 * (std::cos(angle) - 2.0 * std::sin(angle));
    const double ry = 5.0 + std::sin(angle) + 2.0 * std::cos(angle);
    const double rz = -17.0;
    const double err = std::max({std::abs(double(skinned_pt.x) - rx),
                                 std::abs(double(skinned_pt.y) - ry),
                                 std::abs(double(skinned_pt.z) - rz)});
    std::printf("end_to_end_vertex_error_m=%.10g\n", err);
    CHECK(err < 1e-4);

    std::array<float, 32> mat4{};
    CHECK(write_skin_mat4_col_major(skin_anim, mat4));
    CHECK(near_float(mat4[15], 1.0f) && near_float(mat4[31], 1.0f));
}

void edge_features() {
    {
        std::vector<std::byte> bin;
        for (float v : {0.f,1.f,1.f,0.f,0.f,1.f}) append_f32(bin,v);
        std::string json=R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":24}],
          "bufferViews":[{"buffer":0,"byteLength":24}],
          "accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR"},
                       {"bufferView":0,"byteOffset":8,"componentType":5126,"count":4,"type":"SCALAR"}],
          "nodes":[{"mesh":0}],"meshes":[{"primitives":[{"targets":[{},{}]}]}],
          "animations":[{"samplers":[{"input":0,"output":1}],"channels":[
          {"sampler":0,"target":{"node":0,"path":"weights"}}]}]})";
        auto asset=parse_glb(pack_glb(json,bin));
        CHECK(asset && asset->animations.at(0).morph_tracks.size()==1);
        auto& track=asset->animations[0].morph_tracks[0];
        float w[2]{};
        CHECK(track.sample(.25,w) && w[0]==.75f && w[1]==.25f);
        track.interpolation=Interpolation::Step;
        CHECK(track.sample(.5,w) && w[0]==1 && w[1]==0);
        CHECK(track.sample(1,w) && w[1]==1);
        json.erase(json.find(",{}]"),3);
        CHECK(!parse_glb(pack_glb(json,bin)));
    }
    // 1. Minimal GLB without BIN chunk, skin without inverseBindMatrices (defaults to identity).
    const std::string json_no_bin =
        R"({"asset":{"version":"2.0"},"nodes":[{"name":"A","children":[1]},{"name":"B"}],"skins":[{"joints":[0,1]}]})";
    const auto glb_no_bin = pack_glb(json_no_bin, {}, false);
    const auto parsed = parse_glb(glb_no_bin);
    CHECK(parsed.has_value());
    CHECK(parsed->bones.size() == 2 && parsed->skins.size() == 1);
    CHECK(parsed->skins[0].inverse_bind.size() == 2);
    CHECK(near_float(parsed->skins[0].inverse_bind[0].m[0][0], 1.0f));
    CHECK(near_float(parsed->skins[0].inverse_bind[1].m[2][2], 1.0f));

    // 2. Interleaved bufferView with byteStride > element size + JSON string escape.
    std::vector<std::byte> bin;
    // Stride 16 bytes for VEC3 (12 bytes data + 4 bytes padding) x 2 keys + 2 float timestamps at offset 32.
    append_f32(bin, 1.0f); append_f32(bin, 2.0f); append_f32(bin, 3.0f); append_f32(bin, 999.0f);
    append_f32(bin, 4.0f); append_f32(bin, 5.0f); append_f32(bin, 6.0f); append_f32(bin, 888.0f);
    append_f32(bin, 0.0f); append_f32(bin, 2.0f);

    const std::string json_stride =
        R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":40}],"bufferViews":[)"
        R"({"buffer":0,"byteOffset":0,"byteLength":32,"byteStride":16},)"
        R"({"buffer":0,"byteOffset":32,"byteLength":8}],"accessors":[)"
        R"({"bufferView":1,"componentType":5126,"count":2,"type":"SCALAR"},)"
        R"({"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"}],"nodes":[{"name":"Bone\u0020\"0\""}],)"
        R"("animations":[{"samplers":[{"input":0,"output":1}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})";
    const auto glb_stride = pack_glb(json_stride, bin, true);
    const auto p_stride = parse_glb(glb_stride);
    CHECK(p_stride.has_value());
    CHECK(p_stride->node_names[0] == "Bone \"0\"");
    CHECK(p_stride->animations.size() == 1);
    CHECK(p_stride->animations[0].tracks[0].translation.keys.size() == 2);
    CHECK(near_vec3(p_stride->animations[0].tracks[0].translation.keys[1].value, {4, 5, 6}));
}

void malformed_negatives() {
    const auto good = make_valid_rig_glb();
    int rejected = 0;
    auto expect_fail = [&](const std::vector<std::byte>& data) {
        CHECK(!parse_glb(data).has_value());
        ++rejected;
    };

    // 1. Empty & truncated headers/payloads.
    expect_fail({});
    expect_fail(std::vector<std::byte>(good.begin(), good.begin() + 8));
    expect_fail(std::vector<std::byte>(good.begin(), good.end() - 4));
    expect_fail(std::vector<std::byte>(good.begin(), good.end() - 1));

    // 2. Bad magic.
    {
        auto b = good;
        b[0] = std::byte{'X'};
        expect_fail(b);
    }
    // 3. Bad GLB version (1 instead of 2).
    {
        auto b = good;
        b[4] = std::byte{1};
        expect_fail(b);
    }
    // 4. Declared total length mismatch.
    {
        auto b = good;
        b[8] = std::byte{static_cast<std::uint8_t>(std::to_integer<std::uint8_t>(b[8]) + 4)};
        expect_fail(b);
    }
    // 5. First chunk is BIN instead of JSON.
    {
        auto b = good;
        b[16] = std::byte{'B'}; b[17] = std::byte{'I'}; b[18] = std::byte{'N'}; b[19] = std::byte{0};
        expect_fail(b);
    }
    // 6. Malformed JSON / trailing garbage / deep nesting.
    expect_fail(pack_glb("{bad json", {}, false));
    expect_fail(pack_glb(R"({"asset":{"version":"2.0"}} trailing)", {}, false));
    {
        std::string deep(100, '[');
        deep.append(100, ']');
        expect_fail(pack_glb(deep, {}, false));
    }
    // 7. Unsupported glTF version 1.0.
    expect_fail(pack_glb(R"({"asset":{"version":"1.0"}})", {}, false));

    // 8. Out-of-bounds bufferView (exceeds BIN chunk).
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":16}]})",
        std::vector<std::byte>(4, std::byte{0}), true));

    // 9. Out-of-bounds accessor count beyond bufferView.
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":8}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8}],"accessors":[{"bufferView":0,"componentType":5126,"count":10,"type":"SCALAR"}],"nodes":[{}],"animations":[{"samplers":[{"input":0,"output":0}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})",
        std::vector<std::byte>(8, std::byte{0}), true));

    // 10. Unsupported componentType (UNSIGNED_SHORT = 5123 for animation timestamps).
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":16}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":16}],"accessors":[{"bufferView":0,"componentType":5123,"count":2,"type":"SCALAR"},{"bufferView":0,"componentType":5126,"count":2,"type":"VEC3"}],"nodes":[{}],"animations":[{"samplers":[{"input":0,"output":1}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})",
        std::vector<std::byte>(16, std::byte{0}), true));

    // 11. Unsupported CUBICSPLINE interpolation.
    {
        std::vector<std::byte> bin(40, std::byte{0});
        expect_fail(pack_glb(
            R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":40}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":32}],"accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"SCALAR"},{"bufferView":1,"componentType":5126,"count":1,"type":"VEC3"}],"nodes":[{}],"animations":[{"samplers":[{"input":0,"output":1,"interpolation":"CUBICSPLINE"}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})",
            bin, true));
    }

    // 12. Non-finite float (NaN) inside binary BIN payload.
    {
        std::vector<std::byte> bin;
        append_f32(bin, 0.0f);
        append_f32(bin, std::numeric_limits<float>::quiet_NaN());
        append_f32(bin, 0.0f);
        append_f32(bin, 0.0f);
        expect_fail(pack_glb(
            R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":16}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":4},{"buffer":0,"byteOffset":4,"byteLength":12}],"accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"SCALAR"},{"bufferView":1,"componentType":5126,"count":1,"type":"VEC3"}],"nodes":[{}],"animations":[{"samplers":[{"input":0,"output":1}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})",
            bin, true));
    }

    // 13. Zero-norm quaternion in node bind_pose.
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"rotation":[0,0,0,0]}]})", {}, false));

    // 14. Cyclic node hierarchy (0 -> 1 -> 0) and multi-parent node.
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"children":[1]},{"children":[0]}]})", {}, false));
    expect_fail(pack_glb(
        R"({"asset":{"version":"2.0"},"nodes":[{"children":[2]},{"children":[2]},{}]})", {}, false));

    // 15. Non-increasing timestamps in animation input.
    {
        std::vector<std::byte> bin;
        append_f32(bin, 1.0f); append_f32(bin, 1.0f);
        append_f32(bin, 0.0f); append_f32(bin, 0.0f); append_f32(bin, 0.0f);
        append_f32(bin, 1.0f); append_f32(bin, 1.0f); append_f32(bin, 1.0f);
        expect_fail(pack_glb(
            R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":32}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":24}],"accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR"},{"bufferView":1,"componentType":5126,"count":2,"type":"VEC3"}],"nodes":[{}],"animations":[{"samplers":[{"input":0,"output":1}],"channels":[{"sampler":0,"target":{"node":0,"path":"translation"}}]}]})",
            bin, true));
    }

    // 16. Non-affine inverse bind matrix (bottom row != [0,0,0,1]).
    {
        std::vector<std::byte> bin;
        const float bad_m[16] = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,2};
        for (float f : bad_m) append_f32(bin, f);
        expect_fail(pack_glb(
            R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":64}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":64}],"accessors":[{"bufferView":0,"componentType":5126,"count":1,"type":"MAT4"}],"nodes":[{}],"skins":[{"joints":[0],"inverseBindMatrices":0}]})",
            bin, true));
    }

    std::printf("rejected_negatives=%d\n", rejected);
    CHECK(rejected == 22);
}

} // namespace

int main(int argc, char** argv) {
    const std::string_view suite = argc > 1 ? argv[1] : "all";
    auto run = [&](std::string_view name, void (*fn)()) {
        if (suite == "all" || suite == name) fn();
    };
    run("valid_pipeline", valid_pipeline);
    run("edge_features", edge_features);
    run("malformed_negatives", malformed_negatives);
    return 0;
}
