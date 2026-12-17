#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>

namespace waterengine::runner {
inline constexpr uint32_t projectile_atlas_max_slots=15;
inline constexpr uint32_t projectile_atlas_max_bytes=1u<<20;
struct ProjectileAtlasSize { uint32_t w{},h{}; };
inline constexpr ProjectileAtlasSize projectile_atlas_size(std::string_view bytes) noexcept {
    const auto at=[&](size_t i){return static_cast<unsigned char>(bytes[i]);};
    constexpr std::array<unsigned char,16> prefix{
        137,80,78,71,13,10,26,10,0,0,0,13,73,72,68,82};
    if (bytes.size()<33 || bytes.size()>projectile_atlas_max_bytes) return {};
    for (size_t i=0;i<prefix.size();++i) if (at(i)!=prefix[i]) return {};
    const auto be32=[&](size_t i){
        return (uint32_t(at(i))<<24)|(uint32_t(at(i+1))<<16)|(uint32_t(at(i+2))<<8)|at(i+3);
    };
    const auto w=be32(16),h=be32(20);
    // RGBA8 non-interlaced, bounded before calling the actual image decoder.
    if (w<8 || w>1024 || h<8 || h>256 || at(24)!=8 || at(25)!=6 ||
        at(26)!=0 || at(27)!=0 || at(28)!=0) return {};
    return {w,h};
}
} // namespace waterengine::runner