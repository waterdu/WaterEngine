
#pragma once

// Standalone Windows file adapter. It has no Filament, Lua, or wall-clock input.
// Native PNG dimensions and channel/bit depth are checked before WIC sees bytes.
#include "waterengine/rendering/plate_projection.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>


namespace desktop::plate_asset {
enum class PngKind {color_rgba8, depth_gray16, vegetation_gray8};
inline uint32_t big_u32(const uint8_t* p) noexcept {
    return (uint32_t(p[0])<<24)|(uint32_t(p[1])<<16)|(uint32_t(p[2])<<8)|p[3];
}
inline bool png_contract(std::span<const uint8_t> bytes,
        waterengine::rendering::plate::Shot shot,PngKind kind) noexcept {
    using namespace waterengine::rendering::plate;
    constexpr std::array<uint8_t,8> magic{137,80,78,71,13,10,26,10};
    if (!valid(shot)||bytes.size()<33||!std::equal(magic.begin(),magic.end(),bytes.begin())||
        big_u32(bytes.data()+8)!=13u||bytes[12]!='I'||bytes[13]!='H'||bytes[14]!='D'||bytes[15]!='R'||
        big_u32(bytes.data()+16)!=shot.width||big_u32(bytes.data()+20)!=shot.height||
        bytes[26]||bytes[27]||bytes[28]) return false; // standard, noninterlaced
    switch (kind) {
    case PngKind::color_rgba8: return bytes[24]==8 && bytes[25]==6;
    case PngKind::depth_gray16: return bytes[24]==16 && bytes[25]==0;
    case PngKind::vegetation_gray8: return bytes[24]==8 && bytes[25]==0;
    }
    return false;
}

inline uint32_t png_crc(std::span<const uint8_t> bytes) noexcept {
    static constexpr auto table=[]{
        std::array<uint32_t,256> values{};
        for(uint32_t k=0;k<values.size();++k){
            uint32_t v=k;
            for(int t=0;t<8;++t)v=(v&1u)?((v>>1)^0xedb88320u):(v>>1);
            values[k]=v;
        }
        return values;
    }();
    uint32_t c=0xffffffffu;
    for(auto b:bytes)c=table[(c^b)&255u]^(c>>8);
    return c^0xffffffffu;
}
// Windows image codecs can return a padded bitmap after a partial IDAT. Reject
// invalid framing and CRC before relying on the native decompressor.
inline bool complete_png(std::span<const uint8_t> blob) noexcept {
    if(blob.size()<45)return false;
    std::size_t off=8;
    bool ihdr=false,idat=false,after_idat=false;
    while(off<=blob.size()-12){
        const auto* p=blob.data()+off;
        const auto size=std::size_t(big_u32(p));
        if(size>blob.size()-off-12)return false;
        const auto tag=big_u32(p+4);
        if(png_crc(blob.subspan(off+4,4+size))!=big_u32(p+8+size))return false;
        if(!ihdr){
            if(tag!=0x49484452u||size!=13)return false;
            ihdr=true;
        }else if(tag==0x49444154u){
            if(after_idat)return false;
            idat=true;
        }else if(tag==0x49454e44u){
            return idat&&size==0&&off+12==blob.size();
        }else{
            if(tag==0x49484452u||((p[4]&32u)==0&&tag!=0x504c5445u))return false;
            if(idat)after_idat=true;
        }
        off+=12+size;
    }
    return false;
}

#ifdef _WIN32
std::vector<std::array<uint8_t,4>> color(const std::filesystem::path&,waterengine::rendering::plate::Shot);
std::vector<uint16_t> depth(const std::filesystem::path&,waterengine::rendering::plate::Shot);
std::vector<uint8_t> vegetation(const std::filesystem::path&,waterengine::rendering::plate::Shot);
#endif
} // namespace desktop::plate_asset
