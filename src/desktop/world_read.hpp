#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
namespace desktop::world_stream {
struct BlobSet {
    std::vector<uint8_t> base;
    std::array<std::vector<uint8_t>,2> lows;
    bool companion_failed=false;
};
inline uint32_t le32(const uint8_t* a) noexcept {
    return uint32_t(a[0]) | uint32_t(a[1])<<8 | uint32_t(a[2])<<16 | uint32_t(a[3])<<24;
}
inline std::vector<uint8_t> read(const std::filesystem::path& file,uint64_t limit) {
    std::ifstream in(file,std::ios::binary|std::ios::ate);
    const auto n=in?static_cast<std::streamoff>(in.tellg()):0;
    if(n<20 || uint64_t(n)>limit || n>128*1024*1024)
        throw std::runtime_error("world GLB size/open failed");
    std::array<uint8_t,20> header{};
    in.seekg(0);
    if(!in.read(reinterpret_cast<char*>(header.data()),20) ||
        le32(header.data())!=0x46546c67 || le32(header.data()+4)!=2 ||
        le32(header.data()+8)!=n || le32(header.data()+16)!=0x4e4f534a ||
        le32(header.data()+12)==0 || le32(header.data()+12)>uint64_t(n)-20)
        throw std::runtime_error("world GLB header mismatch");
    std::vector<uint8_t> bytes(static_cast<size_t>(n));
    std::copy(header.begin(),header.end(),bytes.begin());
    if(!in.read(reinterpret_cast<char*>(bytes.data()+20),n-20))
        throw std::runtime_error("world GLB file changed during read");
    return bytes;
}
inline BlobSet load(const std::filesystem::path& base,
                    const std::array<std::filesystem::path,2>& low,uint64_t max_bytes){
    BlobSet files;
    files.base=read(base,max_bytes);
    if(low[0].empty())return files;
    uint64_t n=max_bytes-files.base.size();
    try {
        for(size_t i=0;i<low.size();++i){
            files.lows[i]=read(low[i],n);
            n-=files.lows[i].size();
        }
    } catch(const std::exception&) {
        files.lows={};
        files.companion_failed=true;
    }
    return files;
}
}
