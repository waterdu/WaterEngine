#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace waterengine::runner::world_pack {
inline constexpr size_t max_chunks=24, max_models=128;
inline constexpr uint64_t mib=1024u*1024u;
struct Limits { uint32_t read_mib=24,resident_mib=96,animated_instances=16; };
inline constexpr bool valid(Limits q) noexcept {
    return q.read_mib>0 && q.read_mib<=64 && q.resident_mib>=q.read_mib &&
        q.resident_mib<=256 && q.animated_instances>0 && q.animated_instances<=64;
}
inline constexpr bool identifier(std::string_view s, size_t max) noexcept {
    if(s.empty() || s.size()>max)return false;
    for(char c:s) if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'||c=='-'))return false;
    return true;
}
struct CatalogSlot {uint32_t role=0;uint16_t chunk=0;uint16_t lod_companions=0;};
enum class Failure {none, invalid_budget, invalid_chunk, invalid_role, duplicate_role, invalid_lod_pair, invalid_total};
inline constexpr Failure validate(Limits limits,size_t chunks,std::span<const CatalogSlot> entries){
    if(!valid(limits))return Failure::invalid_budget;
    if(!chunks || chunks>max_chunks)return Failure::invalid_chunk;
    if(entries.empty() || entries.size()>max_models)return Failure::invalid_total;
    std::array<bool,65536> roles{};
    for(const auto e:entries){
        if(e.chunk>=chunks)return Failure::invalid_chunk;
        if(!e.role || e.role>=roles.size())return Failure::invalid_role;
        if(roles[e.role])return Failure::duplicate_role;
        roles[e.role]=true;
        if(e.lod_companions!=0 && e.lod_companions!=2)return Failure::invalid_lod_pair;
    }
    return Failure::none;
}
enum class Admission {start, defer, reject};
inline constexpr Admission admit_asset(uint64_t ready_bytes,uint64_t proposed_bytes,
                                       bool pending, Limits limits) noexcept {
    if(!valid(limits) || proposed_bytes<20 || proposed_bytes>limits.read_mib*mib)
        return Admission::reject;
    if(pending || ready_bytes>limits.resident_mib*mib-proposed_bytes)return Admission::defer;
    return Admission::start;
}
inline constexpr bool lod_chain(std::array<uint64_t,3> triangles) noexcept {
    return triangles[0]>triangles[1] && triangles[1]>triangles[2] && triangles[2]>0;
}
}
