#pragma once
#include "waterengine/rendering/plate_foreground_math.hpp"
namespace waterengine::runner {
namespace plate_near=waterengine::rendering::plate_foreground;
struct PlateForeground {
    std::optional<std::filesystem::path> ground_mask;
    std::optional<std::filesystem::path> branch_mask;
    plate_near::Patch patch;
    uint16_t grass_count{},branch_count{};
    uint16_t grass_height_mm=230,branch_span_mm=470;
    uint16_t focus_mm=3900;
    uint8_t blur_px=8,wind=58;
    plate_near::Tier tier=plate_near::Tier::balanced;
    std::optional<plate_near::Weather> weather;
    uint16_t weather_near_mm=1400,weather_far_mm=6500;
    uint16_t weather_halfwidth_mm=4400,weather_halfheight_mm=2300;
    int16_t ground_y_mm=1250,wet_above_x_mm=8000;
    uint8_t weather_percent=85;
};
template<class Value,class Object,class Fields,class Int,class String,class Fail,class Sibling>
PlateForeground parse_plate_foreground(const Value& v,const std::filesystem::path& manifest,
        plate_near::p::Shot lens,const std::string& key,Object& object,Fields& fields,Int& integer,
        String& string,Fail& fail,Sibling& sibling){
    const auto& q=object(v,key);
    fields(q,key,{"schema","ground_mask","branch_mask","min_x","min_y","max_x","max_y","near_mm","far_mm",
           "discontinuity_mm","seed","grass_count","branch_count","grass_height_mm","branch_span_mm",
           "focus_mm","blur_px","wind_percent","quality","weather","weather_percent","weather_near_mm",
           "weather_far_mm","weather_halfwidth_mm","weather_halfheight_mm","ground_y_mm","wet_above_x_mm"});
    const auto req=[&](const char* n)->const Value&{
        const auto i=q.find(n);if(i==q.end())fail(key+"."+n,"missing field");
        return i->second;
    };
    if(string(req("schema"),key+".schema")!="plate-foreground-v1")fail(key+".schema","expected plate-foreground-v1");
    const auto f=[&](const char* n,int d,int lo,int hi){return integer(q,n,key,d,lo,hi);};
    const auto mask=[&](const char* n)->std::optional<std::filesystem::path>{
        const auto i=q.find(n);if(i==q.end())return {};
        return sibling(manifest,string(i->second,key+"."+n),key+"."+n,".png");
    };
    PlateForeground data;
    data.ground_mask=mask("ground_mask");data.branch_mask=mask("branch_mask");
    data.grass_count=uint16_t(f("grass_count",data.ground_mask?180:0,0,plate_near::max_root_points));
    data.branch_count=uint16_t(f("branch_count",data.branch_mask?18:0,0,96));
    if((data.grass_count&&!data.ground_mask)||(data.branch_count&&!data.branch_mask)||
       (data.ground_mask&&data.branch_mask&&*data.ground_mask==*data.branch_mask))
        fail(key,"supply separate explicit grass/branch masks for each enabled geometry group");
    if(unsigned(data.grass_count)+data.branch_count>plate_near::max_root_points)
        fail(key,"total rooted geometry budget is 768");
    data.patch={uint16_t(f("min_x",1,1,lens.width-4)),uint16_t(f("min_y",1,1,lens.height-4)),
       uint16_t(f("max_x",lens.width-2,4,lens.width-2)),uint16_t(f("max_y",lens.height-2,4,lens.height-2)),
       .001*f("near_mm",1100,100,89999),.001*f("far_mm",14000,101,90000),
       .001*f("discontinuity_mm",240,20,1200),uint32_t(f("seed",81,0,65535)),1};
    if(!plate_near::valid(lens,data.patch))fail(key,"invalid source crop or grounded depth guard");
    data.grass_height_mm=uint16_t(f("grass_height_mm",230,50,1200));
    data.branch_span_mm=uint16_t(f("branch_span_mm",470,120,1900));
    data.focus_mm=uint16_t(f("focus_mm",3900,150,40000));
    data.blur_px=uint8_t(f("blur_px",8,0,14));
    data.wind=uint8_t(f("wind_percent",58,0,100));
    if(const auto i=q.find("quality");i!=q.end()){
        const auto name=string(i->second,key+".quality");
        if(name=="low")data.tier=plate_near::Tier::low;
        else if(name=="balanced")data.tier=plate_near::Tier::balanced;
        else if(name=="high")data.tier=plate_near::Tier::high;
        else fail(key+".quality","expected low, balanced or high");
    }
    if(const auto i=q.find("weather");i!=q.end()){
        const auto name=string(i->second,key+".weather");
        if(name=="snow")data.weather=plate_near::Weather::snow;
        else if(name=="petals")data.weather=plate_near::Weather::petals;
        else if(name=="leaves")data.weather=plate_near::Weather::leaves;
        else if(name=="dust")data.weather=plate_near::Weather::dust;
        else fail(key+".weather","expected snow, petals, leaves or dust");
    }
    data.weather_near_mm=uint16_t(f("weather_near_mm",1400,180,39999));
    data.weather_far_mm=uint16_t(f("weather_far_mm",6500,181,40000));
    data.weather_halfwidth_mm=uint16_t(f("weather_halfwidth_mm",4400,121,12000));
    data.weather_halfheight_mm=uint16_t(f("weather_halfheight_mm",2300,121,8000));
    data.ground_y_mm=int16_t(f("ground_y_mm",1250,-4000,8000));
    data.wet_above_x_mm=int16_t(f("wet_above_x_mm",8000,-12000,12000));
    data.weather_percent=uint8_t(f("weather_percent",85,0,100));
    if(data.weather_far_mm<=data.weather_near_mm)fail(key+".weather_far_mm","must exceed near distance");
    if(!data.grass_count&&!data.branch_count&&!data.weather)fail(key,"empty foreground allocation");
    return data;
}
} // namespace waterengine::runner
