#pragma once
#include "waterengine/rendering/cloud_sea.hpp"
#include <filesystem>
#include <vector>
#include <string>
#include <optional>
namespace waterengine::runner {
namespace sea=waterengine::rendering::cloud_sea;
struct CloudSea {
    sea::Layer layer;
    std::optional<sea::Bump> bump;
    std::vector<sea::Bank> fog;
    bool enabled=true, authored_night=false;
    uint32_t day=0xcbd8d4,shadow=0x748994,night=0x384b62,night_begin{},night_end{};
    std::filesystem::path painted_night;
};
template<class Value,class Object,class Fields,class Int,class Boolean,class String,class Fail,class AssetRead>
CloudSea parse_cloud_sea(const Value& raw,const std::string& k,Object& object,Fields& fields,
       Int& integer,Boolean& boolean,String& string,Fail& fail,AssetRead& asset){
    const auto& o=object(raw,k);
    fields(o,k,{"schema","enabled","altitude_m","near_radius_m","outer_radius_m","noise_m","sharpness_percent",
               "coverage_percent","opacity_percent","speed_mps","near_grid","far_grid","day_rgb","shadow_rgb",
               "night_rgb","night_begin","night_end","painted_night","ring","fog_banks"});
    const auto name=o.find("schema");
    if(name==o.end()||string(name->second,k+".schema")!="cloud-sea-v1")fail(k+".schema","expected cloud-sea-v1");
    const auto v=[&](const char* n,int d,int lo,int hi){return integer(o,n,k,d,lo,hi);};
    CloudSea x;
    x.enabled=boolean(o,"enabled",k,true);
    x.layer={double(v("altitude_m",105,-450,5500)),double(v("near_radius_m",1150,210,5200)),
      double(v("outer_radius_m",11600,400,18000)),double(v("noise_m",540,40,2200)),
      v("sharpness_percent",48,10,80)*.01,v("coverage_percent",62,5,97)*.01,v("opacity_percent",85,0,100)*.01,
      double(v("speed_mps",12,0,100)),uint16_t(v("near_grid",72,12,128)),uint16_t(v("far_grid",42,12,80))};
    if(!sea::valid(x.layer))fail(k+".outer_radius_m","cloud outer radius should exceed near radius by at least 1.9x");
    x.day=uint32_t(v("day_rgb",0xcbd8d4,0,0xffffff));x.shadow=uint32_t(v("shadow_rgb",0x748994,0,0xffffff));
    x.night=uint32_t(v("night_rgb",0x384b62,0,0xffffff));x.night_begin=uint32_t(v("night_begin",0,0,216000));
    x.night_end=uint32_t(v("night_end",0,0,216000));
    if((x.night_begin&&!x.night_end)||(x.night_end&&x.night_end<=x.night_begin))
      fail(k+".night_end","night transition must have positive length");
    if(const auto night=o.find("painted_night");night!=o.end()){
         x.authored_night=true;
         x.painted_night=asset(night->second,k+".painted_night");
     }
    if(const auto i=o.find("ring");i!=o.end()){
        const auto p=k+".ring";const auto& z=object(i->second,p);
        fields(z,p,{"x_m","z_m","radius_m","amplitude_m","band_percent","peak_tick","width_ticks"});
        const auto f=[&](const char* n,int d,int lo,int hi){return integer(z,n,p,d,lo,hi);};
        x.bump=sea::Bump{{double(f("x_m",0,-18000,18000)),x.layer.base_m,double(f("z_m",0,-18000,18000))},
             double(f("radius_m",590,140,3000)),double(f("amplitude_m",53,-320,320)),
             f("band_percent",64,20,90)*.01,uint32_t(f("peak_tick",1027,0,216000)),uint32_t(f("width_ticks",92,8,1200))};
        if(!sea::valid(*x.bump))fail(p,"invalid bounded cloud ring");
    }
    if(const auto i=o.find("fog_banks");i!=o.end()){
       if(!i->second.is_array()||i->second.as_array().size()>3)fail(k+".fog_banks","expected at most three bounded fog banks");
       for(const auto& row:i->second.as_array()){
          const auto p=k+".fog_banks["+std::to_string(x.fog.size())+"]";
          const auto& z=object(row,p);fields(z,p,{"radius_m","height_m","opacity_percent","forward_m"});
          const auto f=[&](const char* n,int d,int lo,int hi){return integer(z,n,p,d,lo,hi);};
          x.fog.push_back({double(f("radius_m",900,240,6000)),double(f("height_m",85,30,450)),
                           f("opacity_percent",22,0,80)*.01,double(f("forward_m",720,140,7000))});
       }
    }
    return x;
}
} // namespace waterengine::runner
