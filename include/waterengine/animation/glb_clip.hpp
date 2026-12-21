#pragma once

#include "waterengine/animation/skeleton.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace waterengine::animation {

struct GlbSkin {
    std::string name;
    std::vector<int> joint_map;         // Node indices into GlbAsset::bones
    std::vector<Affine3x4> inverse_bind; // Same length as joint_map
};

struct MorphTrack {
    std::size_t node{};
    Interpolation interpolation{Interpolation::Linear};
    std::vector<float> times;
    std::vector<float> values; // key-major, one weight per target
    [[nodiscard]] bool sample(double seconds, std::span<float> output) const noexcept;
};

struct GlbAnimation {
    std::string name;
    double duration_seconds{0.0};
    // Same length as GlbAsset::bones; can be passed directly to Skeleton::create.
    std::vector<BoneTracks> tracks;
    std::vector<MorphTrack> morph_tracks;
};

struct GlbAsset {
    std::vector<Bone> bones;
    std::vector<std::string> node_names;
    std::vector<int> node_skins; // Original GLB skin index for a skinned mesh node; -1 otherwise.
    std::vector<GlbSkin> skins;
    std::vector<GlbAnimation> animations;
};

// Zero-dependency read-only binary glTF 2.0 (.glb) parser for skeletal hierarchy,
// skinning inverse-bind matrices, and STEP/LINEAR TRS animation tracks.
//
// Supported subset:
// - GLB v2 container (JSON chunk + optional embedded BIN chunk, no external URI).
// - Node tree/forest (single parent per node, acyclic) with TRS or valid affine
//   orthogonal-rotation+scale matrix.
// - Skins: joints list and optional FLOAT MAT4 inverseBindMatrices (identity if omitted).
// - Animations: FLOAT SCALAR input timestamps (non-negative, strictly increasing) and
//   FLOAT VEC3/VEC4 outputs for translation, rotation, scale with STEP or LINEAR
//   interpolation, or FLOAT SCALAR weights with one value per morph target.
//
// Rejects truncated buffers, invalid header/chunk structure, malformed or deeply nested
// JSON, out-of-bounds bufferViews/accessors, sparse accessors, unsupported component
// types or CUBICSPLINE, duplicate node channels, non-finite numbers, and zero-norm
// quaternions, returning std::nullopt cleanly.
[[nodiscard]] std::optional<GlbAsset> parse_glb(std::span<const std::byte> bytes);

} // namespace waterengine::animation
