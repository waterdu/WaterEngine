#pragma once

#include <math/vec3.h>
#include <cstdint>
#include <vector>

namespace sample {

struct Vertex {
    filament::math::float3 position;
    filament::math::float3 color;
};

// Triangle list with flat, baked face colors. No platform or asset dependencies.
std::vector<Vertex> makeIsland();

} // namespace sample
