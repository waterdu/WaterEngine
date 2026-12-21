#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace waterengine::runner {
// Standard KTX1 subset: tightly packed, little-endian, square six-face
// GL_R11F_G11F_B10F. Reflectance needs authored mips to 1x1, no runtime blur.
// Sky allows up to 512 desktop, reflections remain at most 256; caps include mips and metadata.
inline constexpr std::size_t radiance_asset_max=8500000;
struct RadianceMip { unsigned side{}; std::size_t offset{}, bytes_per_face{}; };
struct RadianceLayout { std::array<RadianceMip,10> mips{}; unsigned count{}; };
inline bool parse_radiance_ktx(std::string_view data,bool reflections,
                               RadianceLayout& output,std::string& error) {
    output={};
    error.clear();
    constexpr std::array<unsigned char,12> header{0xab,0x4b,0x54,0x58,0x20,0x31,0x31,0xbb,0x0d,0x0a,0x1a,0x0a};
    const auto fail=[&](const char* reason){error=reason;return false;};
    if(data.size()<64 || data.size()>radiance_asset_max) return fail("KTX1 asset size out of bounds");
    for(std::size_t i=0;i<header.size();++i)
        if(static_cast<unsigned char>(data[i])!=header[i]) return fail("expected KTX1 cubemap");
    const auto u32=[&](std::size_t i){
        return std::uint32_t(static_cast<unsigned char>(data[i])) |
            (std::uint32_t(static_cast<unsigned char>(data[i+1]))<<8) |
            (std::uint32_t(static_cast<unsigned char>(data[i+2]))<<16) |
            (std::uint32_t(static_cast<unsigned char>(data[i+3]))<<24);
    };
    if(u32(12)!=0x04030201 || u32(16)!=0x8c3b || u32(20)!=4 || u32(24)!=0x1907 ||
       u32(28)!=0x8c3a || u32(32)!=0x1907)
        return fail("expected little-endian packed linear RGB R11F_G11F_B10F");
    const unsigned side=u32(36), levels=u32(56), metadata=u32(60);
    if(side<4 || side>(reflections?256u:512u) || (side & (side-1u)) != 0 || u32(40)!=side ||
       u32(44)!=0 || u32(48)!=0 || u32(52)!=6)
        return fail(reflections?"expected six reflection faces, power-of-two side 4..256":
                                "expected six sky faces, power-of-two side 4..512");
    unsigned full=0;
    for (auto dim=side; dim!=0; dim>>=1) ++full;
    if(levels!=full && (reflections || levels!=1))
        return fail(reflections?"prefiltered reflections require a complete mip chain":"sky requires one level or a complete mip chain");
    if(metadata>16384 || metadata%4 || std::size_t(metadata)+64>data.size())
        return fail("invalid KTX1 metadata span");
    std::size_t offset=64+metadata;
    RadianceLayout candidate{};
    for(unsigned level=0;level<levels;++level) {
        const unsigned n=side>>level;
        const std::size_t face=std::size_t(n)*n*4;
        if(data.size()-offset<4 || u32(offset)!=face || (data.size()-offset-4)<face*6)
            return fail("invalid KTX1 face span");
        offset+=4;
        const auto stop=offset+face*6;
        for(std::size_t i=offset;i<stop;i+=4) {
            const auto rgb=u32(i);
            if((rgb&0x7c0)==0x7c0 || (rgb&0x3e0000)==0x3e0000 || (rgb&0xf8000000)==0xf8000000)
                return fail("radiance must contain only finite packed values");
        }
        candidate.mips[level]={n,offset,face};
        offset=stop;
    }
    if(offset!=data.size()) return fail("unexpected bytes after KTX1 mip chain");
    candidate.count=levels;
    output=candidate;
    return true;
}
} // namespace waterengine::runner
