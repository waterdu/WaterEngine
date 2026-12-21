#pragma once
#include "waterengine/rendering/card_world.hpp"
#include <array>
#include <filesystem>
#include <vector>
namespace waterengine::runner {
namespace painted=waterengine::rendering::card_world;
struct WorldCards {
    painted::Atlas atlas;
    painted::Optics optics;
    std::filesystem::path texture;
    std::vector<painted::Card> cards;
    uint8_t style=0,art_count=0;
    uint32_t air_rgb=0xaebbbb;
    uint32_t horizon_rgb=0xaebbbb,night_rgb=0x243040;
    int horizon_distance_m=15000,horizon_mix_percent=0,night_mix_percent=0;
    bool enabled=true;
};
template<class Value,class Object,class Fields,class Int,class Boolean,class String,class Fail,class AssetRead,class ReadCards>
WorldCards parse_world_cards(const Value& raw,const std::string& k,Object& object,Fields& fields,
    Int& integer,Boolean& boolean,String& string,Fail& fail,AssetRead& asset,ReadCards& read_cards){
    const auto& o=object(raw,k);
    fields(o,k,{"schema","atlas_png","atlas_width","atlas_height","columns","rows","variant_stride","art_count",
      "cards","cards_file","style","enabled","fade_start_m","fade_end_m","wash_distance_m","foot_softness_cm","air_rgb",
      "horizon_rgb","horizon_distance_m","horizon_mix_percent","night_rgb","night_mix_percent",
      "visible_cap","buckets","near_lod_percent","far_lod_percent","far_stride"});
    const auto get=[&](const auto& obj,const std::string& path,const char* key)->const Value&{
        const auto i=obj.find(key);if(i==obj.end())fail(path+"."+key,"missing world cards property");
        return i->second;
    };
    if(string(get(o,k,"schema"),k+".schema")!="billboard-card-world-v1")
        fail(k+".schema","expected billboard-card-world-v1");
    WorldCards t;
    t.texture=asset(get(o,k,"atlas_png"),k+".atlas_png",".png");
    t.atlas={uint8_t(integer(o,"columns",k,0,1,16)),uint8_t(integer(o,"rows",k,0,1,16)),
       uint16_t(integer(o,"variant_stride",k,0,1,64)),uint16_t(integer(o,"atlas_width",k,0,64,3840)),
       uint16_t(integer(o,"atlas_height",k,0,64,2160))};
    t.enabled=boolean(o,"enabled",k,true);
    t.style=uint8_t(integer(o,"style",k,0,0,3));
    t.art_count=uint8_t(integer(o,"art_count",k,0,1,64));
    if(t.art_count>t.atlas.stride||!painted::cell(t.atlas,t.art_count-1u,t.style))
        fail(k+".atlas_width","four valid style rows within padded atlas are required");
    t.air_rgb=uint32_t(integer(o,"air_rgb",k,0xaebbbb,0,0xffffff));
    t.horizon_rgb=uint32_t(integer(o,"horizon_rgb",k,0xaebbbb,0,0xffffff));
    t.horizon_distance_m=integer(o,"horizon_distance_m",k,15000,50,18000);
    t.horizon_mix_percent=integer(o,"horizon_mix_percent",k,0,0,100);
    t.night_rgb=uint32_t(integer(o,"night_rgb",k,0x243040,0,0xffffff));
    t.night_mix_percent=integer(o,"night_mix_percent",k,0,0,100);
    t.optics={double(integer(o,"fade_start_m",k,7200,180,17800)),double(integer(o,"fade_end_m",k,12500,230,18000)),
      double(integer(o,"wash_distance_m",k,4200,50,18000)),integer(o,"foot_softness_cm",k,5500,0,45000)*.01,
      uint16_t(integer(o,"visible_cap",k,1000,1,1000)),uint16_t(integer(o,"buckets",k,32,1,32)),
      uint8_t(integer(o,"near_lod_percent",k,30,10,64)),uint8_t(integer(o,"far_lod_percent",k,62,30,90)),
      uint8_t(integer(o,"far_stride",k,1,1,4))};
    if(!painted::valid(t.optics))fail(k+".fade_end_m","end must be at least 50 m beyond fade start");
    std::optional<Value> loaded;
    const auto data=o.find("cards");
    const auto path=o.find("cards_file");
    if((data==o.end())==(path==o.end()))fail(k+".cards_file","supply exactly one of small inline cards or an external list");
    if(path!=o.end())loaded=read_cards(asset(path->second,k+".cards_file",".json"),k+".cards_file");
    const auto& all=loaded?*loaded:data->second;
    if(data!=o.end()&&all.is_array()&&all.as_array().size()>32)fail(k+".cards","inline limit 32; use cards_file");
    if(!all.is_array()||all.as_array().empty()||all.as_array().size()>painted::max_cards)
        fail(k+".cards","expected 1..1000 bounded cards");
    std::array<bool,1001> used{};
    for(const auto& row:all.as_array()){
        const auto field=k+".cards["+std::to_string(t.cards.size())+"]";
        const auto& a=object(row,field);
        fields(a,field,{"id","art","x_cm","y_cm","z_cm","width_cm","height_cm","yaw_millidegrees","face_camera","rise_tick",
                        "reveal_ticks","opacity_per_mille"});
        const auto val=[&](const char* f,int def,int lo,int hi){return integer(a,f,field,def,lo,hi);};
        painted::Card x;
        x.id=uint16_t(val("id",0,1,1000));x.art=uint16_t(val("art",0,0,t.art_count-1));
        x.base={val("x_cm",0,-1800000,1800000)*.01,val("y_cm",0,-1800000,1800000)*.01,
                val("z_cm",0,-1800000,1800000)*.01};
        x.width=val("width_cm",0,20,480000)*.01;x.height=val("height_cm",0,20,600000)*.01;
        x.yaw_mdeg=val("yaw_millidegrees",0,-180000,180000);x.face_yaw=boolean(a,"face_camera",field,true);
        x.release_tick=uint32_t(val("rise_tick",0,0,int(painted::max_tick)));
        x.reveal_ticks=uint16_t(val("reveal_ticks",0,0,720));
        x.base_opacity_permille=uint16_t(val("opacity_per_mille",1000,0,1000));
        if(!painted::valid(x,t.art_count)||used[x.id])fail(field+".id","card fields invalid or author ID not unique");
        used[x.id]=true;t.cards.push_back(x);
    }
    return t;
}
} // namespace waterengine::runner
