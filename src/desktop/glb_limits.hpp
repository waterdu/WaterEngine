#pragma once
#include <cstdint>

namespace desktop {
constexpr bool valid_glb_size(std::int64_t bytes) noexcept {
    return bytes >= 20 && bytes <= 128 * 1024 * 1024;
}
}
