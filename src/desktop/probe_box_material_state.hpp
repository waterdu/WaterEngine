#pragma once

#include <filament/Texture.h>
#include <math/vec3.h>
#include <math/vec4.h>
#include <array>

namespace desktop {
struct BoxProbeMaterialState {
    static constexpr size_t locals=4, global=4;
    bool enabled=false;
    std::array<filament::Texture*,5> textures{};
    filament::math::float4 intensity{}, mip_max{};
    float global_lux=0.f,global_mip=0.f;
    std::array<filament::math::float3,locals> lo{},hi{};
    std::array<filament::math::float4,locals> center{};
};
} // namespace desktop

