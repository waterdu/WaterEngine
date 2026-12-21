#include "waterengine/rendering/plate_sky_relight.hpp"
#include <iostream>
#include <limits>
#define CHECK(x) do{if(!(x)){std::cerr<<"W26 pure gate "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(0)
using namespace waterengine::rendering;
int main(){
 using namespace plate_sky;
 constexpr std::array keys{Key{0,174,35,62,54,28,0xe7b28f,0xaa7e53},
   Key{140,-173,365,124,93,5,0x99c4ea,0xbdc4a3},
   Key{320,-110,-150,3,14,29,0x354d7d,0x53566c},
   Key{480,174,35,62,54,28,0xe7b28f,0xaa7e53}};
 CHECK(valid(keys,480));
 const auto morning=at(keys,480,0,false),whole=at(keys,480,480,true);
 CHECK(morning&&whole&&*morning==*whole&&at(keys,480,541,true)==at(keys,480,61,true));
 const auto bend=at(keys,480,70,false);CHECK(bend&&bend->azimuth>179&&bend->azimuth<182);
 const auto night=at(keys,480,320,false);CHECK(night&&night->star_weight>.99&&night->ambient<.15);
 auto bad=keys;bad[2].tick=130;CHECK(!at(bad,480,1,false));
 CHECK(!at(keys,2,1,false)&&!at(keys,480,216001,false));
 constexpr auto box=texture(Encoding::equirect_rgba16f);
 CHECK(box.w==4096&&box.h==1024&&box.stride==8);
 constexpr auto hills=texture(Encoding::mountain_rgba8_lut);
 CHECK(hills.w==8192&&hills.h==1024&&hills.stride==4);
 std::array<uint8_t,24> header_bytes{'W','E','S','K','Y','2','6',0,1,0,0,0,0,16,0,0,0,4,0,0,0,0,0,0};
 const auto bytes=24+uint64_t(4096)*1024*8;
 CHECK(header(header_bytes,Encoding::equirect_rgba16f,bytes));
 CHECK(!header(header_bytes,Encoding::equirect_rgba16f,bytes+1)&&!header(header_bytes,Encoding::mountain_rgba8_lut,bytes));
 header_bytes[7]=4;CHECK(!header(header_bytes,Encoding::equirect_rgba16f,bytes));
 const std::array<uint8_t,8> ok{0,80,0,0,0,60,0,60},nan{0,126,0,0,0,0,0,60},negative{0,61,0,128,0,0,0,60};
 CHECK(radiance_values(ok)&&!radiance_values(nan)&&!radiance_values(negative));
 const auto bounce=reflected({.414,.64,-.51},{0,1,0});
 const auto n=authored_sky::unit({.414,.64,-.51});
 CHECK(bounce&&n&&std::abs(bounce->x+n->x)<1e-8&&std::abs(bounce->y-n->y)<1e-8&&std::abs(bounce->z+n->z)<1e-8);
 CHECK(!reflected({}, {0,1,0}));
 std::cout<<"W26_PURE_HD_ASSET_CONTRACT_STABLE_SKY_REFLECTION_OK\n";
}
