
#pragma once

#include "waterengine/rendering/plate_projection.hpp"
#include "runner_plate_water.hpp"
#include "runner_plate_foreground.hpp"
#include "runner_plate_relight.hpp"
#include "runner_flat_plate.hpp"
#include "waterengine/rendering/plate_cinematic_transition_math.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace waterengine::runner {
namespace plate=waterengine::rendering::plate;
namespace plate_cinema=waterengine::rendering::plate_cinematic;
struct PlateAsset {
    plate::Shot camera;
    std::filesystem::path descriptor,color,depth,sky_cube;
    std::array<std::filesystem::path,4> vegetation;
    uint32_t fallback_rgba=0x9ab6cdffu;
    bool outdoor=false;
    std::optional<PlateWater> water;
    std::optional<PlateForeground> foreground;
    std::optional<PlateRelight> relight;
    std::optional<FlatPlateAsset> flat;
};
struct PlateShot {
    uint32_t begin{}, end{}, blend_in_ticks{};
    uint8_t asset{};
    plate::Motion motion{plate::Motion::dolly};
    int amount=0;
    int exposure_percent=100,distance_haze_per_mille=15;
    int gust_percent=65,cloud_shadow_percent=18,leaf_glint_percent=12;
    std::optional<plate_cinema::Record> transition;
    std::optional<FlatPlateTake> flat;
};
struct PlateShow {
    std::vector<PlateAsset> assets;
    std::vector<PlateShot> shots;
    std::optional<plate_cinema::Grade> film_grade;
    uint32_t duration{};
};
struct PlateTime {
    const PlateShot* current{};
    const PlateShot* previous{};
    float blend{};
    uint32_t local_underlying_tick{};
};
inline constexpr std::array<std::string_view,8> plate_motions{
    "dolly","truck","zoom","pedestal","pan","tilt","roll","view_offset"};
inline PlateTime plate_sample(const PlateShow& program,uint32_t tick) noexcept {
    if(program.shots.empty())return {};
    if(tick>=program.duration)tick=program.duration;
    for(std::size_t i=0;i<program.shots.size();++i){
        const auto& s=program.shots[i];
        if(tick>=s.end && i+1<program.shots.size())continue;
        const bool mixing=i&&s.blend_in_ticks&&(tick<s.begin+s.blend_in_ticks);
        return {&s,mixing?&program.shots[i-1]:nullptr,mixing?float(plate::span(tick,s.begin,s.begin+s.blend_in_ticks)):1.f,tick};
    }
    return {};
}
template<class Value,class Object,class Fields,class Int,class String,class Fail,class AssetRead,class JsonRead,class Sibling>
PlateShow parse_plate_show(const Value& value,const std::string& key,Object&& object,Fields&& fields,Int&& integer,
        String&& string,Fail&& fail,AssetRead&& project_asset,JsonRead&& read_json,Sibling&& sibling) {
    // JSON, file I/O and host validation remain outside the pure plate math.
    const auto required_field=[&](const auto& o,const std::string& k,const char* n) -> const Value& {
        const auto i=o.find(n);
        if(i==o.end())fail(k+"."+n,"missing field");
        return i->second;
    };
    const auto& obj=object(value,key);fields(obj,key,{"shots","film_grade"});
    const auto& arr=required_field(obj,key,"shots");
    if(!arr.is_array()||arr.as_array().empty()||arr.as_array().size()>8) fail(key+".shots","expected 1..8 ordered shots");
    PlateShow out;
    if(const auto i=obj.find("film_grade");i!=obj.end()){
        const auto gkey=key+".film_grade";
        const auto& g=object(i->second,gkey);
        fields(g,gkey,{"schema","contrast_percent","saturation_percent","shoulder_percent","vignette_percent",
                       "grain_percent","halation_percent","corner_softness_percent"});
        if(string(required_field(g,gkey,"schema"),gkey+".schema")!="cinematic-transition-v1")
            fail(gkey+".schema","expected cinematic-transition-v1");
        const auto val=[&](const char* name,int def,int low,int high){
            return uint16_t(integer(g,name,gkey,def,low,high));
        };
        out.film_grade=plate_cinema::Grade{val("contrast_percent",100,55,160),
           val("saturation_percent",100,0,160),val("shoulder_percent",0,0,100),
           val("vignette_percent",0,0,100),val("grain_percent",0,0,100),
           val("halation_percent",0,0,100),val("corner_softness_percent",0,0,100)};
    }
    uint32_t last_end=0;
    for(const auto& entry:arr.as_array()){
        const std::string k=key+".shots["+std::to_string(out.shots.size())+"]";
        const auto& o=object(entry,k);
        fields(o,k,{"end_tick","blend_in_ticks","plate","outdoor","motion","strength_percent","exposure_percent",
                    "distance_haze_per_mille","gust_percent","cloud_shadow_percent","leaf_glint_percent","transition","flat_camera"});
        const auto path=project_asset(required_field(o,k,"plate"),k+".plate",".json");
        const auto& outside=required_field(o,k,"outdoor");
        if(!outside.is_bool())fail(k+".outdoor","expected boolean");
        const auto wants_sky=outside.as_bool();
        auto found=std::find_if(out.assets.begin(),out.assets.end(),
                                [&](const auto& a){return a.descriptor==path;});
        uint8_t asset_idx=uint8_t(found-out.assets.begin());
        if(found==out.assets.end()){
            if(out.assets.size()==2)fail(k+".plate","at most two distinct plate packs per level");
            const auto jkey=k+".plate";
            const auto loaded=read_json(path,jkey);
            const auto& j=object(loaded,jkey);
            const auto schema=string(required_field(j,jkey,"schema"),jkey+".schema");
            PlateAsset a;
            a.descriptor=path;a.outdoor=wants_sky;
            const auto& rgba=required_field(j,jkey,"fallback_rgba");
            if(!rgba.is_int()||rgba.as_int()<0||rgba.as_int()>int64_t(0xffffffffu))fail(jkey+".fallback_rgba","invalid RGBA");
            a.fallback_rgba=uint32_t(rgba.as_int());
            if(schema=="flat-layer-v1"){
                if(wants_sky)fail(k+".outdoor","an authored flat plate cannot select the 3D sky path");
                a.camera.width=uint32_t(integer(j,"width",jkey,0,16,2048));
                a.camera.height=uint32_t(integer(j,"height",jkey,0,16,2048));
                if(a.camera.width==0||a.camera.height==0||uint64_t(a.camera.width)*a.camera.height>2097152u)
                    fail(jkey,"flat image extent exceeds the two-megapixel budget");
                a.flat=parse_flat_assets(loaded,path,jkey,object,fields,integer,string,fail,sibling);
            } else {
            fields(j,jkey,{"schema","width","height","color","depth","vegetation","depth_near_mm","depth_far_mm",
                          "fov_horizontal_millidegrees","fallback_rgba","window_overscan_per_mille","sky_cube","water","foreground","sky_relight"});
            if(schema!="plate-compositor-v1")
                fail(jkey+".schema","expected plate-compositor-v1 or flat-layer-v1");
            a.camera={uint32_t(integer(j,"width",jkey,0,16,3840)),uint32_t(integer(j,"height",jkey,0,16,2160)),
              uint32_t(integer(j,"depth_near_mm",jkey,0,40,4000)),
              uint32_t(integer(j,"depth_far_mm",jkey,0,541,500000)),
              uint32_t(integer(j,"fov_horizontal_millidegrees",jkey,0,15000,105000)),
              uint32_t(integer(j,"window_overscan_per_mille",jkey,0,0,180))};
            if(!plate::valid(a.camera))fail(jkey,"invalid image extent, optical depth range or camera intrinsics");
            const auto img=[&](const Value& name,const std::string& error){
                return sibling(path,string(name,error),error,".png");
            };
            a.color=img(required_field(j,jkey,"color"),jkey+".color");
            a.depth=img(required_field(j,jkey,"depth"),jkey+".depth");
            const auto& cats=required_field(j,jkey,"vegetation");
            if(!cats.is_array()||cats.as_array().size()!=4)fail(jkey+".vegetation","expected exactly four grayscale 8-bit files");
            for(std::size_t i=0;i<4;++i){
                a.vegetation[i]=img(cats.as_array()[i],jkey+".vegetation["+std::to_string(i)+"]");
                for(std::size_t k=0;k<i;++k)if(a.vegetation[i]==a.vegetation[k])
                    fail(jkey+".vegetation","mask paths must be distinct");
            }
            if(const auto sky=j.find("sky_cube");sky!=j.end()){
                if(!a.outdoor)fail(jkey+".sky_cube","only used by transparent outdoor plates");
                const auto key=jkey+".sky_cube";
                a.sky_cube=sibling(path,string(sky->second,key),key,".ktx");
            }
            if(const auto w=j.find("water");w!=j.end()) {
                if(!a.outdoor)fail(jkey+".water","only supported on outdoor W20 plates");
                a.water=parse_plate_water(w->second,path,jkey+".water",object,fields,integer,string,fail,sibling);
                if(a.water->surface_mask_z==a.depth||a.water->bottom_z==a.depth||a.water->bottom_color==a.color)
                    fail(jkey+".water","separate wet and under-water exports are required");
            }
            if(const auto f=j.find("foreground");f!=j.end()){
                a.foreground=parse_plate_foreground(f->second,path,a.camera,jkey+".foreground",
                    object,fields,integer,string,fail,sibling);
            }
            if(const auto s=j.find("sky_relight");s!=j.end()){
                if(!wants_sky)fail(jkey+".sky_relight","outdoor plate sky holes are required");
                a.relight=parse_plate_relight(s->second,jkey+".sky_relight",object,fields,integer,string,fail,project_asset);
            }
            }
            out.assets.push_back(std::move(a));
        } else if(found->outdoor!=wants_sky)fail(k+".outdoor","same plate pack cannot change its sky policy");
        PlateShot s;
        s.asset=asset_idx;s.begin=last_end;
        s.end=uint32_t(integer(o,"end_tick",k,0,int(last_end)+12,216000));
        if(s.end<=last_end)fail(k+".end_tick","expected a monotonic shot end at least 12 ticks later");
        s.blend_in_ticks=uint32_t(integer(o,"blend_in_ticks",k,0,0,180));
        if(const auto i=o.find("transition");i!=o.end()){
            const auto tkey=k+".transition";
            const auto& t=object(i->second,tkey);
            fields(t,tkey,{"schema","mode","strength_percent","angle_degrees","seed","bpm","beats"});
            if(string(required_field(t,tkey,"schema"),tkey+".schema")!="cinematic-transition-v1")
                fail(tkey+".schema","expected cinematic-transition-v1");
            const auto name=string(required_field(t,tkey,"mode"),tkey+".mode");
            const auto m=std::find(plate_cinema::names.begin(),plate_cinema::names.end(),name);
            if(m==plate_cinema::names.end())fail(tkey+".mode","expected one of eight cinematic transition modes");
            plate_cinema::Record opts{plate_cinema::Mode(m-plate_cinema::names.begin()),
                uint8_t(integer(t,"strength_percent",tkey,65,0,100)),uint8_t(integer(t,"angle_degrees",tkey,0,0,180)),
                uint16_t(integer(t,"bpm",tkey,0,0,300)),uint32_t(integer(t,"seed",tkey,81,0,65535))};
            const auto beats=t.find("beats");
            if(opts.bpm||beats!=t.end()){
                if(o.find("blend_in_ticks")!=o.end())fail(tkey,"choose beat time or explicit blend_in_ticks, not both");
                if(beats==t.end())fail(tkey+".beats","required together with bpm");
                const auto n=plate_cinema::beat_ticks(opts.bpm,unsigned(integer(t,"beats",tkey,0,1,8)));
                if(!n)fail(tkey+".bpm","BPM/beat length outside the 8..180 tick guard");
                s.blend_in_ticks=n.value_or(0);
            }
            if(!plate_cinema::valid(opts)||!s.begin||s.blend_in_ticks<8)
                fail(tkey,"a cinematic transition needs a preceding shot and at least 8 ticks");
            s.transition=opts;
        }
        if((!s.begin&&s.blend_in_ticks)||s.blend_in_ticks>(s.end-s.begin)/2)
            fail(k+".blend_in_ticks","needs a preceding shot; maximum half of new shot");
        if(out.assets[s.asset].flat){
            for(const auto* old:{"motion","strength_percent","exposure_percent","distance_haze_per_mille",
                "gust_percent","cloud_shadow_percent","leaf_glint_percent"})
                if(o.find(old)!=o.end())fail(k+"."+old,"depth-plate control is incompatible with a paired flat asset");
            s.flat=parse_flat_take(required_field(o,k,"flat_camera"),k+".flat_camera",object,fields,integer,string,fail);
        } else {
        if(o.find("flat_camera")!=o.end())fail(k+".flat_camera","requires flat-layer-v1 plate assets");
        const auto m=string(required_field(o,k,"motion"),k+".motion");
        const auto it=std::find(plate_motions.begin(),plate_motions.end(),m);
        if(it==plate_motions.end())fail(k+".motion","unknown bounded camera preset");
        s.motion=plate::Motion(it-plate_motions.begin());
        s.amount=integer(o,"strength_percent",k,0,-100,100);
        s.exposure_percent=integer(o,"exposure_percent",k,100,30,240);
        s.distance_haze_per_mille=integer(o,"distance_haze_per_mille",k,15,0,160);
        s.gust_percent=integer(o,"gust_percent",k,65,0,100);
        s.cloud_shadow_percent=integer(o,"cloud_shadow_percent",k,18,0,70);
        s.leaf_glint_percent=integer(o,"leaf_glint_percent",k,12,0,60);
        }
        if(s.blend_in_ticks && out.shots.back().asset==s.asset)fail(k+".blend_in_ticks","crossfade requires two distinct pack sources");
        out.shots.push_back(s);last_end=s.end;
    }
    out.duration=last_end;
    return out;
}
} // namespace waterengine::runner
