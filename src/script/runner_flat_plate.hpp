#pragma once
#include "waterengine/rendering/flat_plate_math.hpp"
#include <filesystem>
#include <optional>
#include <string>
#include <vector>
namespace waterengine::runner {
namespace flat_plate=waterengine::rendering::flat_plate;
struct FlatPlateAsset {
    std::filesystem::path back,front,mask;
    int vignette=0;
};
struct FlatVisualEffect {
    flat_plate::Effect value;
    uint8_t procedural_id=0;
    bool neutral=false;
    unsigned shader_id()const noexcept{return procedural_id?procedural_id:unsigned(value.kind)+1;}
};
struct FlatPlateTake {
    flat_plate::Lane back,front;
    std::vector<FlatVisualEffect> effects;
    unsigned kick_ticks=0,kick_percent=0,flash_percent=0;
};
template<class Value,class Object,class Fields,class Int,class String,class Fail,class Sibling>
FlatPlateAsset parse_flat_assets(const Value& raw,const std::filesystem::path& dir,const std::string& k,
  Object& object,Fields& fields,Int& integer,String& string,Fail& fail,Sibling& sibling){
    const auto& o=object(raw,k);
    fields(o,k,{"schema","width","height","background","foreground","mask","vignette_percent","fallback_rgba"});
    const auto get=[&](const char* key){
        const auto i=o.find(key);
        if(i==o.end())fail(k+"."+key,"missing flat plate image");
        return sibling(dir,string(i->second,k+"."+key),k+"."+key,".png");
    };
    FlatPlateAsset a{get("background"),get("foreground"),get("mask"),integer(o,"vignette_percent",k,0,0,100)};
    if(a.back==a.front||a.front==a.mask||a.back==a.mask)fail(k,"independent color layers and grayscale mask required");
    return a;
}
template<class Value,class Object,class Fields,class Int,class String,class Fail>
FlatPlateTake parse_flat_take(const Value& raw,const std::string& k,
  Object& object,Fields& fields,Int& integer,String& string,Fail& fail){
    const auto& o=object(raw,k);
    fields(o,k,{"background","foreground","effects","kick_ticks","kick_percent","flash_percent"});
    FlatPlateTake t;
    const auto lane=[&](const char* label){
        const auto i=o.find(label);const auto set=k+"."+label;
        if(i==o.end())fail(set,"flat take needs two affine camera tracks");
        const auto& x=object(i->second,set);fields(x,set,{"from","to","parallax_percent"});
        const auto point=[&](const char* n){
            const auto j=x.find(n);const auto key=set+"."+n;
            if(j==x.end())fail(key,"flat affine endpoint required");
            const auto& a=object(j->second,key);
            fields(a,key,{"x_per_mille","y_per_mille","zoom_per_mille","angle_millidegrees"});
            return flat_plate::Mark{integer(a,"x_per_mille",key,0,-260,260),integer(a,"y_per_mille",key,0,-260,260),
                integer(a,"zoom_per_mille",key,1000,850,1900),integer(a,"angle_millidegrees",key,0,-19000,19000)};
        };
        return flat_plate::Lane{point("from"),point("to"),unsigned(integer(x,"parallax_percent",set,100,0,200))};
    };
    t.back=lane("background");t.front=lane("foreground");
    t.kick_ticks=unsigned(integer(o,"kick_ticks",k,0,0,30));
    t.kick_percent=unsigned(integer(o,"kick_percent",k,0,0,38));
    t.flash_percent=unsigned(integer(o,"flash_percent",k,0,0,50));
    if(!t.kick_ticks&&(t.kick_percent||t.flash_percent))fail(k+".kick_ticks","a nonzero kick or flash needs a bounded duration");
    if(const auto b=o.find("effects");b!=o.end()){
        if(!b->second.is_array()||b->second.as_array().size()>3)fail(k+".effects","at most three inline fx2d-layer-v1 templates");
        for(const auto& row:b->second.as_array()){
            const auto n=k+".effects["+std::to_string(t.effects.size())+"]";
            const auto& a=object(row,n);
            fields(a,n,{"schema","mode","strength_percent","scale_percent","speed_percent","seed",
                       "subsamples","center_x_per_mille","center_y_per_mille","neutral_preview"});
            const auto get=[&](const char* s){
                const auto i=a.find(s);if(i==a.end())fail(n+"."+s,"missing effect selector");
                return string(i->second,n+"."+s);
            };
            const auto entry_schema=get("schema");
            if(entry_schema!="fx2d-layer-v1"&&entry_schema!="procedural-material-lib-v1")
                fail(n+".schema","expected fx2d-layer-v1 or procedural-material-lib-v1");
            const auto name=get("mode");
            FlatVisualEffect record{};
            if(entry_schema=="fx2d-layer-v1"){
                const auto f=std::find(flat_plate::names.begin(),flat_plate::names.end(),name);
                if(f==flat_plate::names.end())fail(n+".mode","unknown bounded 2D effect");
                record.value.kind=flat_plate::Fx(f-flat_plate::names.begin());
            }else{
                const auto f=std::find(flat_plate::procedural_names.begin(),flat_plate::procedural_names.end(),name);
                if(f==flat_plate::procedural_names.end())fail(n+".mode","unknown procedural material kernel");
                record.procedural_id=uint8_t(flat_plate::procedural_first+f-flat_plate::procedural_names.begin());
            }
            if(const auto x=a.find("neutral_preview");x!=a.end()){
                if(!record.procedural_id||!x->second.is_bool())fail(n+".neutral_preview","requires a procedural material boolean");
                record.neutral=x->second.as_bool();
            }
            flat_plate::Effect q{record.value.kind,uint16_t(integer(a,"strength_percent",n,60,0,100)),
                uint16_t(integer(a,"scale_percent",n,95,25,250)),uint16_t(integer(a,"speed_percent",n,100,0,250)),
                uint16_t(integer(a,"seed",n,27,0,65535)),uint8_t(integer(a,"subsamples",n,1,1,4)),
                {.001*integer(a,"center_x_per_mille",n,500,0,1000),.001*integer(a,"center_y_per_mille",n,500,0,1000)}};
            if(!flat_plate::valid(q))fail(n+".subsamples","expected 1, 2 or 4 samples");
            record.value=q;t.effects.push_back(record);
        }
    }
    return t;
}
} // namespace waterengine::runner
