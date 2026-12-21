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
        weather.rain_percent=60;weather.wetness_percent=45;
        const auto a=scene_weather_sample(weather,0);
        check(a.index==0&&a.fog_end_cm==11000&&a.flash==0&&a.ember_count==0,"clear state");
        check(std::abs(a.rain-.6f)<1e-5f&&std::abs(a.wetness-.45f)<1e-5f,"rain wetness sample");
        const auto b=scene_weather_sample(weather,840);
        check(b.index==1&&b.fog_end_cm>9500&&b.fog_end_cm<11000&&b.ambient<1,"smooth fog");
        const auto c=scene_weather_sample(weather,1700);
        check(c.index==2&&c.ember_count>11&&c.flash==0,"ash state");
        const auto d=scene_weather_sample(weather,1869);
        check(d.flash>.36&&d.flash<.39&&scene_weather_sample(weather,1878).flash==0,"single bounded flash");
        const auto e=scene_weather_sample(weather,2160);
        check(e.index==0&&e.fog_end_cm==8500,"seam continues previous state");
        check(!SceneEnvironment{}.weather,"default dynamic feature is off");
        check(!SceneEnvironment{}.water,"default water feature is off");
        check(std::abs(scene_weather_sample(SceneWeather{},0).surface_roughness-1.f)<1e-6f,
              "wetness 0 keeps roughness 1");
        SceneWeather wet;
        wet.phases={{720,11000,100,0,0x432034},{600,9500,85,0,0x3d1b2a}};
        wet.rain_percent=80; wet.wetness_percent=100;
        wet.rain_rgb=0x90a0b0; wet.rain_speed_percent=150;
        wet.rain_streak_length_percent=200; wet.rain_curtain_percent=75;
        const auto w=scene_weather_sample(wet,0);
        check(std::abs(w.rain-.8f)<1e-5f && std::abs(w.wetness-1.f)<1e-5f,"wet sample intensities");
        check(std::abs(w.surface_roughness-.35f)<1e-5f && std::abs(w.surface_reflectance-1.35f)<1e-5f,
              "wet surface roughness/reflectance interpolation");
        check(w.rain_rgb==0x90a0b0 && std::abs(w.rain_speed-1.5f)<1e-5f &&
              std::abs(w.rain_streak_length-2.f)<1e-5f && std::abs(w.rain_curtain-.75f)<1e-5f,
              "rain presentation controls");
        const auto noon=scene_daylight_sample(720);
        check(noon.sun_height==1.f && noon.daylight==1.f && noon.sky_night_mix==0.f &&
              noon.key_scale==1.f && noon.fill_scale==1.f,"noon daylight");
        const auto midnight=scene_daylight_sample(0);
        check(midnight.sun_height==0.f && std::abs(midnight.daylight-.38f)<1e-5f &&
              midnight.sky_night_mix==1.f && std::abs(midnight.key_scale-.22f)<1e-5f,"night daylight");
        const auto dawn=scene_daylight_sample(6*60+30);
        check(dawn.sun_height>0.f && dawn.sun_height<1.f && dawn.sky_night_mix>0.f && dawn.sky_night_mix<1.f,
              "dawn transition");
        SceneSkyGradient daySky{0x402040,0x306080,0x101018};
        const auto same=scene_daylight_sky(daySky,720);
        check(same.zenith_rgb==daySky.zenith_rgb && same.horizon_rgb==daySky.horizon_rgb,"day sky unchanged");
        const auto dark=scene_daylight_sky(daySky,0);
        check(dark.zenith_rgb!=daySky.zenith_rgb && dark.horizon_rgb!=daySky.horizon_rgb,"night sky tinted");
        SceneAmbientParticles ambient;
        check(!ambient.enabled && ambient.density_percent==60 && ambient.color_rgb==0xe8c98a &&
              ambient.fall_speed_percent==100 && ambient.size_percent==100 &&
              ambient.wind_follow_percent==100,"ambient particle defaults");
        SceneWater water;
        check(water.level_cm==0 && water.size_cm==6000 && water.center_x_cm==0 && water.center_z_cm==0 &&
              water.opacity_percent==55 && water.ripple_percent==60 && water.reflection_percent==60 &&
              water.reflection_scale_percent==50 && water.reflection_interval_frames==1 &&
              water.wave_amplitude_cm==4 && water.wave_scale_cm==300 && water.flow_yaw_deg==0 &&
              water.flow_speed_percent==100 && water.foam_percent==15 && water.absorption_percent==55 &&
              water.reflection_clip_below_water && water.refraction_percent==0 &&
              water.underwater_percent==0 && water.ripple_sources.empty() && SceneEnvironment{}.additional_waters.empty(),
              "water defaults");
        SceneWaterRipple ring{22,-60,15,60,200,40,75};
        check(sample_water_ripple(ring,14).alpha==0.f && sample_water_ripple(ring,75).alpha==0.f,"bounded water source time");
        const auto source=sample_water_ripple(ring,45);
        check(std::abs(source.x_m-.22f)<1.e-5f && std::abs(source.radius_m-1.f)<1.e-5f &&
            std::abs(source.alpha-.1875f)<1.e-5f && std::abs(source.width_m-.40f)<1.e-5f,"replayable source shape and speed");
        water.size_cm=500;water.center_x_cm=275;
        check(scene_water_contains(water,3.0,0)&&!scene_water_contains(water,-2.5,0),"bounded water footprint");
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
