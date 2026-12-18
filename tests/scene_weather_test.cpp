#include "../src/script/runner_environment.hpp"
#include "../src/script/runner_radiance.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
using namespace waterengine::runner;
static void check(bool ok,const char* label) { if(!ok) throw std::runtime_error(label); }
int main() {
    try {
        SceneWeather weather;
        weather.phases={{720,11000,100,0,0x432034},{600,9500,85,0,0x3d1b2a},
                        {840,8500,72,12,0x371827}};
        weather.flash_phase=2;weather.flash_after_ticks=540;
        weather.flash_ticks=18;weather.flash_percent=38;
        const auto a=scene_weather_sample(weather,0);
        check(a.index==0&&a.fog_end_cm==11000&&a.flash==0&&a.ember_count==0,"clear state");
        const auto b=scene_weather_sample(weather,840);
        check(b.index==1&&b.fog_end_cm>9500&&b.fog_end_cm<11000&&b.ambient<1,"smooth fog");
        const auto c=scene_weather_sample(weather,1700);
        check(c.index==2&&c.ember_count>11&&c.flash==0,"ash state");
        const auto d=scene_weather_sample(weather,1869);
        check(d.flash>.36&&d.flash<.39&&scene_weather_sample(weather,1878).flash==0,"single bounded flash");
        const auto e=scene_weather_sample(weather,2160);
        check(e.index==0&&e.fog_end_cm==8500,"seam continues previous state");
        check(!SceneEnvironment{}.weather,"default dynamic feature is off");
        constexpr unsigned n=512;
        std::string cube(68+6*n*n*4,'\0');
        const unsigned char sign[]{0xab,0x4b,0x54,0x58,0x20,0x31,0x31,0xbb,0x0d,0x0a,0x1a,0x0a};
        for(unsigned k=0;k<12;++k)cube[k]=char(sign[k]);
        const uint32_t fields[]{0x04030201,0x8c3b,4,0x1907,0x8c3a,0x1907,n,n,0,0,6,1,0,n*n*4};
        for(unsigned k=0;k<14;++k)for(unsigned byte=0;byte<4;++byte)
            cube[12+k*4+byte]=char(fields[k]>>(byte*8));
        RadianceLayout layout;
        std::string why;
        check(parse_radiance_ktx(cube,false,layout,why)&&layout.mips[0].side==512,"512 desktop sky");
        check(!parse_radiance_ktx(cube,true,layout,why),"reject 512 reflections");
        cube[69]=7;cube[68]=char(0xc0);
        check(!parse_radiance_ktx(cube,false,layout,why),"reject nonfinite sky");
        std::cout<<"SCENE_WEATHER_SKY positive and negative cases passed\n";
        return 0;
    } catch(const std::exception& ex) {
        std::cerr<<ex.what()<<'\n'; return 1;
    }
}
