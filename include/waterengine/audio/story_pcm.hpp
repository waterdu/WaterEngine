#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <istream>
#include <optional>
#include <span>

namespace waterengine::audio::story {
inline constexpr uint32_t sample_rate=48000,ticks_per_second=60,frames_per_tick=sample_rate/ticks_per_second;
inline constexpr uint32_t max_ticks=216000;
struct WaveLayout { uint64_t byte_offset{};uint32_t frames{};uint16_t channels{}; };
inline uint32_t u32(const unsigned char* b){
    return uint32_t(b[0])|uint32_t(b[1])<<8|uint32_t(b[2])<<16|uint32_t(b[3])<<24;
}
inline uint16_t u16(const unsigned char* b){return uint16_t(b[0])|uint16_t(b[1])<<8;}
inline bool four(const unsigned char* bytes,const char* id) {
    for(unsigned i=0;i<4;++i)if(bytes[i]!=static_cast<unsigned char>(id[i]))return false;
    return true;
}
inline bool read_exact(std::istream& source,unsigned char* bytes,std::size_t n){
    return bool(source.read(reinterpret_cast<char*>(bytes),static_cast<std::streamsize>(n)));
}
// Reusable small-file/long-file decoder index. Does not allocate a PCM buffer.
inline std::optional<WaveLayout> probe(std::istream& source,uint64_t file_bytes){
    if(file_bytes<44 || file_bytes>734003200u)return {};
    std::array<unsigned char,24> b{};
    if(!read_exact(source,b.data(),12) || !four(b.data(),"RIFF") || !four(b.data()+8,"WAVE"))return {};
    const auto end=uint64_t(u32(b.data()+4))+8u;
    if(end>file_bytes || end<44)return {};
    uint16_t channels=0;uint64_t data_at=0;uint32_t data_bytes=0;
    for(uint64_t at=12,n=0;at+8<=end && n<512;++n) {
        source.seekg(static_cast<std::streamoff>(at),std::ios::beg);
        if(!read_exact(source,b.data(),8))return {};
        const uint64_t size=u32(b.data()+4);
        if(size>end-at-8)return {};
        if(four(b.data(),"fmt ")){
            if(channels||size<16||!read_exact(source,b.data()+8,16))return {};
            const auto* fmt=b.data()+8;
            channels=u16(fmt+2);
            if(u16(fmt)!=1 || (channels!=1 && channels!=2) || u32(fmt+4)!=sample_rate ||
               u32(fmt+8)!=sample_rate*channels*2u || u16(fmt+12)!=channels*2 || u16(fmt+14)!=16)return {};
        }else if(four(b.data(),"data")){
            if(data_at)return {};
            data_at=at+8;data_bytes=static_cast<uint32_t>(size);
        }
        if(channels && data_at){
            const uint32_t stride=channels*2u;
            if(data_bytes%stride || !data_bytes || data_bytes/stride>frames_per_tick*max_ticks)return {};
            return WaveLayout{data_at,data_bytes/stride,channels};
        }
        at+=8u+size+(size&1u);
    }
    return {};
}
inline float decode_mono(const unsigned char* src,uint16_t channels){
    const auto read=[](const unsigned char* b){
        const auto val=u16(b);
        return float(val>=32768u ? int(val)-65536 : int(val))*(1.f/32768.f);
    };
    return channels==2 ? .5f*(read(src)+read(src+2)):read(src);
}
struct Clip {
    uint32_t start_tick{},trim_tick{},length_tick{};
    float gain=1.f;
};
inline std::optional<uint32_t> source_frame(const Clip& c,uint64_t story_frame,uint32_t file_frames){
    const uint64_t start=uint64_t(c.start_tick)*frames_per_tick;
    if(story_frame<start)return {};
    const uint64_t pos=story_frame-start,end=uint64_t(c.length_tick)*frames_per_tick;
    if(c.length_tick && pos>=end)return {};
    const uint64_t seek=pos+uint64_t(c.trim_tick)*frames_per_tick;
    if(seek>=file_frames)return {};
    return static_cast<uint32_t>(seek);
}
inline float pre_roll(uint32_t frames_since_jump,uint32_t ramp_frames=240) {
    // ~5 ms with first sample zero. Avoid hard discontinuities when seeking or
    // recovering a late page, without changing the absolute story clock.
    const float v=ramp_frames?std::min(1.f,float(frames_since_jump)/ramp_frames):1.f;
    return v*v*(3.f-2.f*v);
}
} // namespace waterengine::audio::story
