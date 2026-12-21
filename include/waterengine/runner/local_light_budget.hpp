#pragma once
#include <algorithm>
#include <cstdint>

namespace waterengine::runner {
inline constexpr unsigned default_scene_local_lights=4;
inline constexpr unsigned max_scene_local_lights=16;
inline constexpr unsigned default_scene_local_shadow_faces=7;
inline constexpr unsigned max_scene_local_shadow_faces=8;

enum class LocalLightKind : uint8_t { point, spot };
struct LocalLightAllocation {
    bool illuminated=false, shadowed=false;
    unsigned shadow_faces=0;
    bool operator==(const LocalLightAllocation&) const = default;
};

// Author order is the priority. A refused shadow doesn't waste its maps or
// suppress illumination; a refused light consumes neither resource. Point
// shadows must always be admitted as a whole six-face cubemap.
class LocalLightBudget {
public:
    constexpr LocalLightBudget(unsigned lamps,unsigned faces) noexcept
        : lamps_(std::min(lamps,max_scene_local_lights)), faces_(std::min(faces,max_scene_local_shadow_faces)) {}
    constexpr LocalLightAllocation claim(LocalLightKind kind,bool wants_shadow) noexcept {
        if (!lamps_) return {};
        --lamps_;
        const unsigned cost=kind==LocalLightKind::point?6u:1u;
        if (!wants_shadow || faces_<cost) return {true,false,0};
        faces_-=cost;
        return {true,true,cost};
    }
    constexpr unsigned remaining_lights() const noexcept { return lamps_; }
    constexpr unsigned remaining_faces() const noexcept { return faces_; }
private:
    unsigned lamps_{},faces_{};
};
} // namespace waterengine::runner
