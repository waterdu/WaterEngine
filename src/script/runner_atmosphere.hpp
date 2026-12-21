#pragma once
#include "waterengine/runner/atmosphere_timeline.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace waterengine::runner {
struct AtmosphereCycle {
    uint32_t duration{};
    bool loop=true,preview=true;
    int rain_streaks=48,rain_curtains=3,rain_ripples=5;
    float soft_depth_m=.17f;
    float rain_radius_m=7.f,rain_height_m=6.f,rain_floor_m=0.f;
    uint32_t rain_rgb=0xcbdce8u;
    float fog_start_cm=500.f;
    std::vector<atmosphere::Key> keys;
    [[nodiscard]] atmosphere::State at(uint64_t tick) const {
        return atmosphere::sample(keys,tick,duration,loop);
    }
};
inline atmosphere::LinearRgb atmosphere_srgb(uint32_t packed) {
    atmosphere::LinearRgb color{};
    for(int i=0;i<3;++i){
        const float c=float((packed>>(16-8*i))&255)/255.f;
        color[i]=(c<=.04045f)?c/12.92f:std::pow((c+.055f)/1.055f,2.4f);
    }
    return color;
}
template<class Value,class Obj,class Fields,class Integer,class Boolean,class Fail>
AtmosphereCycle parse_atmosphere_cycle(const Value& value,const std::string& path,const Obj& object,
          const Fields& fields,const Integer& integer,const Boolean& boolean,const Fail& fail) {
    AtmosphereCycle out;
    const auto& v=object(value,path);
    fields(v,path,{"duration_ticks","loop","preview","keys","fog_start_cm","precipitation"});
    if(!v.contains("duration_ticks"))fail(path+".duration_ticks","required");
    out.duration=uint32_t(integer(v,"duration_ticks",path,180,1,216000));
    out.loop=boolean(v,path,"loop",true);
    out.preview=boolean(v,path,"preview",true);
    out.fog_start_cm=float(integer(v,"fog_start_cm",path,500,0,60000));
    if(const auto it=v.find("precipitation");it!=v.end()){
        const auto q=path+".precipitation";const auto& src=object(it->second,q);
        fields(src,q,{"streaks","curtains","water_ripples","radius_cm","height_cm","floor_cm","rgb","soft_depth_cm"});
        out.rain_streaks=integer(src,"streaks",q,48,0,96);
        out.rain_curtains=integer(src,"curtains",q,3,0,4);
        out.rain_ripples=integer(src,"water_ripples",q,5,0,8);
        out.rain_radius_m=.01f*integer(src,"radius_cm",q,700,60,1800);
        out.rain_height_m=.01f*integer(src,"height_cm",q,600,80,1400);
        out.rain_floor_m=.01f*integer(src,"floor_cm",q,0,-20000,20000);
        out.soft_depth_m=.01f*integer(src,"soft_depth_cm",q,17,0,125);
        out.rain_rgb=uint32_t(integer(src,"rgb",q,0xcbdce8,0,0xffffff));
    }
    const auto it=v.find("keys");
    if(it==v.end()||!it->second.is_array()||it->second.as_array().size()<2||it->second.as_array().size()>24)
        fail(path+".keys","expected 2..24 absolute project environment keys");
    for(const auto& raw:it->second.as_array()){
        const auto q=path+".keys["+std::to_string(out.keys.size())+"]";const auto& k=object(raw,q);
        fields(k,q,{"tick","sun_yaw","sun_elevation","sun_kelvin","sun_percent","ambient_percent",
                     "zenith_rgb","horizon_rgb","nadir_rgb","cloud_rgb","cloud_percent","fog_rgb",
                     "fog_density_millionths","exposure_tenths_ev","point_light_percent","stars_percent",
                     "rain_percent","wetness_percent"});
        if(!k.contains("tick"))fail(q+".tick","required");
        const uint32_t tick=uint32_t(integer(k,"tick",q,0,0,int(out.duration)));
        if(out.keys.empty()?tick!=0:tick<=out.keys.back().tick)
            fail(q+".tick","first key is 0, then sorted strictly increasing");
        const auto color=[&](const char* label,uint32_t fallback){
            return atmosphere_srgb(uint32_t(integer(k,label,q,int(fallback),0,0xffffff)));
        };
        atmosphere::Frame f{};
        f.sun_yaw_degrees=float(integer(k,"sun_yaw",q,0,-360,360));
        f.sun_elevation_degrees=float(integer(k,"sun_elevation",q,40,-85,85));
        f.cct_kelvin=float(integer(k,"sun_kelvin",q,6500,2000,20000));
        f.key_percent=float(integer(k,"sun_percent",q,100,0,300));
        f.ambient_percent=float(integer(k,"ambient_percent",q,100,0,300));
        f.zenith=color("zenith_rgb",0x4b82cb);f.horizon=color("horizon_rgb",0xb8c3cb);
        f.nadir=color("nadir_rgb",0x25323f);f.cloud=color("cloud_rgb",0xc5d8e4);f.fog=color("fog_rgb",0xa7bdce);
        f.fog_density_per_m=.000001f*integer(k,"fog_density_millionths",q,0,0,250000);
        f.exposure_ev=.1f*integer(k,"exposure_tenths_ev",q,0,-20,40);
        f.lamps_percent=float(integer(k,"point_light_percent",q,100,0,300));
        f.stars_percent=float(integer(k,"stars_percent",q,0,0,100));
        f.cloud_cover_percent=float(integer(k,"cloud_percent",q,0,0,100));
        f.rain_percent=float(integer(k,"rain_percent",q,0,0,100));
        f.wet_percent=float(integer(k,"wetness_percent",q,0,0,100));
        out.keys.push_back({tick,f});
    }
    if(out.keys.back().tick!=out.duration)fail(path+".keys","last key must equal duration_ticks");
    if(out.loop && !(out.keys.back().frame==out.keys.front().frame))
        fail(path+".keys","loop must close on the exact first key's values");
    return out;
}
} // namespace waterengine::runner
