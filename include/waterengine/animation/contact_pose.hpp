#pragma once

#include "waterengine/animation/skeleton.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace waterengine::animation::contacts {

inline constexpr std::size_t max_contact_nodes = 256;
inline constexpr std::size_t max_contact_chains = 4; // two feet plus two grips
// All goals and pole directions are +Y-up, actor-local model space in meters.
// The pole is a direction, not a point. Bind offsets/translations and scales
// are never modified. Geometry with non-uniform/negative chain ancestry falls
// back to the incoming animation; unrelated nodes can still use such scales.
struct Contact {
    int upper{-1}, lower{-1}, end{-1};
    Vec3 target{}, pole{};
    float weight{1};
    // Optionally rotate the end around its pivot after positional solve.
    bool align{false};
    Vec3 end_axis{}, goal_axis{};
};
struct Aim {
    int head{-1};
    Vec3 target{}, forward{};
    float weight{1}, max_degrees{75};
};
enum class Result : std::uint8_t { unchanged, applied, clamped, unsupported };
struct Report {
    Result result{Result::unchanged};
    unsigned chains{};
    float max_target_error_m{};
    bool aimed{};
};

// Replays directly from sampled local/model TRS, no wall-clock, mutable
// history, global RNG or heap work during solve. Empty option is a pixel-path
// no-op. All local/model outputs are unchanged on unsupported (including
// incompatible/overlapping chains, zero-length bones, or degenerate goals).
// model is the matching evaluated affine pose on input. All target anchors
// are resolved by the caller before solving; no scene or physics dependency.
class Plan final {
public:
    [[nodiscard]] static std::optional<Plan> create(std::span<const Bone> bones);
    [[nodiscard]] Report solve(std::span<LocalPose> local, std::span<Affine3x4> model,
                               std::span<const Contact> contacts,
                               std::optional<Aim> aim = {}) const noexcept;

private:
    Plan() = default;
    std::array<int, max_contact_nodes> parents_{}, order_{};
    std::size_t count_{};
};
}
