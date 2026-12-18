#pragma once

#include <optional>
#include <string_view>

namespace waterengine::runner {

// An explicitly chosen descriptor. Omission stays legacy, even as templates evolve.
enum class RenderProfile { legacy, studio_mobile_v1, studio_balanced_v1, studio_cinematic_v1, studio_hero_v1 };

inline constexpr std::optional<RenderProfile> parse_render_profile(std::string_view it) {
    if (it == "legacy") return RenderProfile::legacy;
    if (it == "studio-mobile-v1") return RenderProfile::studio_mobile_v1;
    if (it == "studio-balanced-v1") return RenderProfile::studio_balanced_v1;
    if (it == "studio-cinematic-v1") return RenderProfile::studio_cinematic_v1;
    if (it == "studio-hero-v1") return RenderProfile::studio_hero_v1;
    return std::nullopt;
}

inline constexpr std::string_view render_profile_name(RenderProfile p) {
    switch (p) {
        case RenderProfile::studio_mobile_v1: return "studio-mobile-v1";
        case RenderProfile::studio_balanced_v1: return "studio-balanced-v1";
        case RenderProfile::studio_cinematic_v1: return "studio-cinematic-v1";
        case RenderProfile::studio_hero_v1: return "studio-hero-v1";
        default: return "legacy";
    }
}

struct DesktopProfile {
    unsigned samples;
    bool fxaa;
    float bloom;
    int shadow_map;
    bool hero_effects;
};

// Requested desktop policy. Filament/backend may lower effective MSAA.
inline constexpr DesktopProfile desktop_render_profile(RenderProfile p) {
    switch (p) {
        case RenderProfile::studio_mobile_v1: return {1,true,0.f,256,false};
        case RenderProfile::studio_balanced_v1: return {4,false,0.f,512,false};
        case RenderProfile::studio_cinematic_v1: return {4,false,.13f,1024,false};
        case RenderProfile::studio_hero_v1: return {4,false,.13f,2048,true};
        default: return {1,false,0.f,0,false}; // never apply to an existing legacy View
    }
}

struct MobileProfile { int lights, shadow, sky, reflection; };
inline constexpr MobileProfile studio_android_budget() { return {1,256,128,32}; }

} // namespace waterengine::runner
