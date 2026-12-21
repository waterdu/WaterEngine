#pragma once
#include "waterengine/rendering/plate_sky_relight.hpp"
#include <filesystem>
#include <vector>
namespace waterengine::runner {
namespace plate_sky=waterengine::rendering::plate_sky;
struct PlateRelight {
    std::filesystem::path hdr,lut;
    std::vector<plate_sky::Key> keys;
    uint32_t duration{};
    int yaw_trim_degrees=0,sky_percent=100,mountain_percent=70,reflection_percent=90,horizon_milliradians=0;
    bool loop=false;
};
template<class Value,class Object,class Fields,class Int,class String,class Fail,class AssetRead>
PlateRelight parse_plate_relight(const Value& value,const std::string& key,
        Object& object,Fields& fields,Int& integer,String& string,Fail& fail,AssetRead& asset){
    const auto& doc=object(value,key);
    fields(doc,key,{"schema","hdr_equirect","mountain_lut","duration_ticks","keys","loop","yaw_trim_degrees",
                    "sky_percent","mountain_percent","reflection_percent","horizon_milliradians"});
    const auto req=[&](const auto& o,const std::string& where,const char* name)->const Value&{
        const auto i=o.find(name);if(i==o.end())fail(where+"."+name,"missing field");
        return i->second;
    };
    if(string(req(doc,key,"schema"),key+".schema")!="plate-sky-relight-v1")
        fail(key+".schema","expected plate-sky-relight-v1");
    PlateRelight data;
    data.hdr=asset(req(doc,key,"hdr_equirect"),key+".hdr_equirect",".we26");
    data.lut=asset(req(doc,key,"mountain_lut"),key+".mountain_lut",".we26");
    if(data.hdr==data.lut)fail(key,"sky and mountains need distinct image objects");
    data.duration=uint32_t(integer(doc,"duration_ticks",key,0,12,216000));
    data.yaw_trim_degrees=integer(doc,"yaw_trim_degrees",key,0,-180,180);
    data.sky_percent=integer(doc,"sky_percent",key,100,5,150);
    data.mountain_percent=integer(doc,"mountain_percent",key,70,0,100);
    data.reflection_percent=integer(doc,"reflection_percent",key,90,0,120);
    data.horizon_milliradians=integer(doc,"horizon_milliradians",key,0,-420,420);
    if(const auto p=doc.find("loop");p!=doc.end()){
        if(!p->second.is_bool())fail(key+".loop","expected boolean");
        data.loop=p->second.as_bool();
    }
    const auto& ks=req(doc,key,"keys");
    if(!ks.is_array()||ks.as_array().size()<2||ks.as_array().size()>plate_sky::max_keys)
        fail(key+".keys","needs two to eight ordered day phase keys");
    for(const auto& raw:ks.as_array()){
        const auto k=key+".keys["+std::to_string(data.keys.size())+"]";
        const auto& o=object(raw,k);
        fields(o,k,{"tick","yaw_degrees","elevation_tenths","key_percent","ambient_percent","haze_per_mille","horizon_rgb","ground_rgb"});
        data.keys.push_back({uint32_t(integer(o,"tick",k,0,0,216000)),
            int16_t(integer(o,"yaw_degrees",k,0,-180,180)),int16_t(integer(o,"elevation_tenths",k,0,-450,850)),
            uint16_t(integer(o,"key_percent",k,70,0,250)),uint16_t(integer(o,"ambient_percent",k,65,0,180)),
            uint16_t(integer(o,"haze_per_mille",k,20,0,180)),uint32_t(integer(o,"horizon_rgb",k,0xc89d8d,0,0xffffff)),
            uint32_t(integer(o,"ground_rgb",k,0x9f8b71,0,0xffffff))});
    }
    if(!plate_sky::valid(data.keys,data.duration))fail(key+".keys","ordered keys from zero to the exact last tick");
    if(data.loop){
        const auto a=data.keys.front(),z=data.keys.back();
        if(a.yaw_deg!=z.yaw_deg||a.elevation_tenths!=z.elevation_tenths||a.key_percent!=z.key_percent||
           a.ambient_percent!=z.ambient_percent||a.haze_per_mille!=z.haze_per_mille||
           a.horizon_rgb!=z.horizon_rgb||a.ground_rgb!=z.ground_rgb)
            fail(key+".keys","loop endpoints must have the same lighting");
    }
    return data;
}
} // namespace waterengine::runner
