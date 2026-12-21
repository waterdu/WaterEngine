#pragma once
#include "waterengine/rendering/style_front.hpp"
#include <array>
#include <string>
namespace waterengine::runner {
namespace bloom_style=waterengine::rendering::style_front;
template<class Value,class Object,class Fields,class Int,class Boolean,class String,class Fail>
bloom_style::Scene parse_style_front(const Value& raw,const std::string& k,Object& object,Fields& fields,
     Int& integer,Boolean& boolean,String& string,Fail& fail){
    const auto& o=object(raw,k);
    fields(o,k,{"schema","enabled","base_style","palettes","fronts","sky_reach_m"});
    const auto required=[&](const auto& a,const std::string& p,const char* key)->const Value&{
        const auto i=a.find(key);if(i==a.end())fail(p+"."+key,"missing style front field");return i->second;
    };
    if(string(required(o,k,"schema"),k+".schema")!="style-front-bloom-v1")
        fail(k+".schema","expected style-front-bloom-v1");
    bloom_style::Scene s;
    s.enabled=boolean(o,"enabled",k,true);
    s.sky_reach_m=integer(o,"sky_reach_m",k,2800,40,18000);
    s.base_style=uint8_t(integer(o,"base_style",k,0,0,3));
    const auto& palette=required(o,k,"palettes");
    if(!palette.is_array()||palette.as_array().size()!=4)fail(k+".palettes","must specify all four palettes");
    for(size_t j=0;j<4;++j){
        const auto p=k+".palettes["+std::to_string(j)+"]";const auto& q=object(palette.as_array()[j],p);
        fields(q,p,{"sky_rgb","haze_rgb","water_rgb"});
        const auto rgb=[&](const char* name){
            const auto& z=required(q,p,name);if(!z.is_int()||z.as_int()<0||z.as_int()>0xffffff)
                fail(p+"."+name,"expected packed 24-bit sRGB");
            return uint32_t(z.as_int());
        };
        s.colors[j]={rgb("sky_rgb"),rgb("haze_rgb"),rgb("water_rgb")};
    }
    const auto& rows=required(o,k,"fronts");
    if(!rows.is_array()||rows.as_array().size()>bloom_style::max_fronts)fail(k+".fronts","expected no more than three wavefronts");
    for(const auto& rr:rows.as_array()){
        const auto a=k+".fronts["+std::to_string(s.fronts)+"]";
        const auto& r=object(rr,a);
        fields(r,a,{"from_style","to_style","edge_glow_percent","keys","curve"});
        auto& f=s.f[s.fronts++];
        f.source=uint8_t(integer(r,"from_style",a,0,0,3));f.destination=uint8_t(integer(r,"to_style",a,1,0,3));
        if(const auto ci=r.find("curve");ci!=r.end()){
            const auto& c=string(ci->second,a+".curve");
            if(c=="linear")f.curve=bloom_style::Curve::linear;
            else if(c=="burst")f.curve=bloom_style::Curve::burst;
            else if(c!="custom")fail(a+".curve","expected linear, burst or custom");
        }
        f.edge_glow=integer(r,"edge_glow_percent",a,18,0,85)*.01;
        const auto& list=required(r,a,"keys");
        if(!list.is_array()||list.as_array().empty()||list.as_array().size()>bloom_style::max_keys)
            fail(a+".keys","expected 1..12 ordered key records");
        for(const auto& key:list.as_array()){
            const auto y=a+".keys["+std::to_string(f.count)+"]";const auto& q=object(key,y);
            fields(q,y,{"tick","x_m","y_m","z_m","radius_m","soft_m","noise_m"});
            const auto n=[&](const char* k,int d,int lo,int hi){return integer(q,k,y,d,lo,hi);};
            f.key[f.count++]={uint32_t(n("tick",0,0,216000)),
                 {double(n("x_m",0,-18000,18000)),double(n("y_m",0,-18000,18000)),double(n("z_m",0,-18000,18000))},
                 double(n("radius_m",0,0,22000)),double(n("soft_m",350,24,4300)),double(n("noise_m",110,0,2100))};
        }
        if(!bloom_style::valid(f))fail(a+".keys","invalid overlapping key times or style endpoints");
    }
    return s;
}
} // namespace waterengine::runner
