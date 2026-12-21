#include "waterengine/runner/atmosphere_timeline.hpp"
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
using namespace waterengine::runner::atmosphere;
int main(){
    const auto mixValue=[](float in){ Frame f;f.sun_yaw_degrees=in;f.cloud={.1f,.2f,.3f};f.rain_percent=in<0?70.f:20.f;return f;};
    const std::array keys{Key{0,mixValue(175)},Key{60,mixValue(-175)},Key{120,mixValue(175)}};
    const auto at=[&](uint64_t tick){return sample(keys,tick,120,true);};
    const auto midpoint=at(30);
    assert(std::abs(midpoint.frame.sun_yaw_degrees)>179.99f);
    assert(midpoint.frame.rain_percent==45.f&&midpoint.frame.cloud==keys[0].frame.cloud);
    assert(at(0)==at(120)&&at(30)==at(630)&&at(30)==midpoint);
    assert(sample(keys,200,120,false).frame==keys.back().frame);
    const auto p=raindrop(10,169,3,8,5,0,8);
    assert(raindrop(10,169,3,8,5,0,8)==p);
    assert(!(raindrop(10,170,3,8,5,0,8)==p));
    assert(p.y>=0&&p.y<=8&&p.x>=-2&&p.x<=8.7f&&p.z>=3&&p.z<=13);
}
