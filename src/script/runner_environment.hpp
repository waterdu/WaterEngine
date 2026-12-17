#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>
#include <optional>
#include <string>
#include <utility>

namespace waterengine::runner {

struct SceneSkyGradient {
    uint32_t zenith_rgb{}, horizon_rgb{}, nadir_rgb{}; // encoded sRGB, 0xRRGGBB
    bool operator==(const SceneSkyGradient&) const = default;
};

struct SceneDistanceFog {
    uint32_t color_rgb{};
    int start_cm{}, end_cm{};
    bool operator==(const SceneDistanceFog&) const = default;
};

inline constexpr int scene_fog_max_cm = 100000;

inline bool valid_scene_sky(const SceneSkyGradient& s) {
    return s.zenith_rgb<=0xffffff && s.horizon_rgb<=0xffffff && s.nadir_rgb<=0xffffff;
}

inline bool valid_scene_fog(const SceneDistanceFog& f) {
    return f.start_cm>=0 && f.end_cm>f.start_cm && f.end_cm<=scene_fog_max_cm && f.color_rgb<=0xffffff;
}

struct ScenePointLight {
    int x_cm{},y_cm{},z_cm{},radius_cm{},lumens{};
    uint32_t color_rgb=0xffffff;
    int flicker_percent=0;
};
struct ScenePbr {
    int key_lux=55000,ambient_lux=16000,shadow_map_size=0;
    std::vector<ScenePointLight> point_lights;
};
struct SceneRadiance {
    std::filesystem::path sky,reflections;
    int reflection_intensity_lux=16000;
};
struct SceneMobile {
    int max_point_lights=2,max_shadow_map_size=256,sky_max_face=128,reflection_max_face=32;
};
struct SceneEnvironment {
    int exposure_tenths_ev = 0, contrast_percent = 100, saturation_percent = 100;
    int key_yaw_degrees = 41, key_elevation_degrees = 49;
    uint32_t key_rgb = 0xffffff, fill_rgb = 0xa899bd, background_rgb = 0x364255;
    std::optional<SceneSkyGradient> sky_gradient;
    std::optional<SceneDistanceFog> distance_fog;
    std::optional<ScenePbr> pbr;
    std::optional<SceneRadiance> radiance;
    SceneMobile mobile;
};

// Use the presentation parser's existing schema/number validation and
// diagnostic path conventions. These policies are optional per scene but
// are complete when present, so a partial edit cannot silently change a look.
template<class Value,class Object,class Fields,class Integer,class Fail,class Asset>
SceneEnvironment parse_scene_environment(const Value& value,const std::string& path,
        const Object& object,const Fields& fields,const Integer& integer,const Fail& fail,const Asset& asset) {
    const auto& values=object(value,path);
    fields(values,path,{"exposure_tenths_ev","contrast_percent","saturation_percent","key_yaw_degrees",
                        "key_elevation_degrees","key_rgb","fill_rgb","background_rgb","sky_gradient","distance_fog","pbr","radiance","mobile"});
    SceneEnvironment out;
    out.exposure_tenths_ev=integer(values,"exposure_tenths_ev",path,0,-30,30);
    out.contrast_percent=integer(values,"contrast_percent",path,100,60,145);
    out.saturation_percent=integer(values,"saturation_percent",path,100,0,160);
    out.key_yaw_degrees=integer(values,"key_yaw_degrees",path,41,-180,180);
    out.key_elevation_degrees=integer(values,"key_elevation_degrees",path,49,5,85);
    out.key_rgb=uint32_t(integer(values,"key_rgb",path,0xffffff,0,0xffffff));
    out.fill_rgb=uint32_t(integer(values,"fill_rgb",path,0xa899bd,0,0xffffff));
    out.background_rgb=uint32_t(integer(values,"background_rgb",path,0x364255,0,0xffffff));
    const auto need=[&](const auto& v,const char* key,const std::string& p,int lo,int hi) {
        if (!v.contains(key)) fail(p+"."+key,"required field");
        return integer(v,key,p,lo,lo,hi);
    };
    if (const auto it=values.find("sky_gradient");it!=values.end()) {
        const auto p=path+".sky_gradient";
        const auto& s=object(it->second,p);
        fields(s,p,{"zenith_rgb","horizon_rgb","nadir_rgb"});
        out.sky_gradient=SceneSkyGradient{
            uint32_t(need(s,"zenith_rgb",p,0,0xffffff)),
            uint32_t(need(s,"horizon_rgb",p,0,0xffffff)),
            uint32_t(need(s,"nadir_rgb",p,0,0xffffff))};
    }
    if (const auto it=values.find("distance_fog");it!=values.end()) {
        const auto p=path+".distance_fog";
        const auto& f=object(it->second,p);
        fields(f,p,{"color_rgb","start_cm","end_cm"});
        const SceneDistanceFog fog{uint32_t(need(f,"color_rgb",p,0,0xffffff)),
            need(f,"start_cm",p,0,scene_fog_max_cm),need(f,"end_cm",p,1,scene_fog_max_cm)};
        if (!valid_scene_fog(fog)) fail(p+".end_cm","must be greater than start_cm");
        out.distance_fog=fog;
    }
    if (const auto it=values.find("pbr");it!=values.end()) {
        const auto p=path+".pbr";
        const auto& spec=object(it->second,p);
        fields(spec,p,{"key_lux","ambient_lux","shadow_map_size","point_lights"});
        ScenePbr recipe;
        recipe.key_lux=integer(spec,"key_lux",p,55000,0,180000);
        recipe.ambient_lux=integer(spec,"ambient_lux",p,16000,0,120000);
        recipe.shadow_map_size=integer(spec,"shadow_map_size",p,0,0,1024);
        if (recipe.shadow_map_size!=0 && recipe.shadow_map_size!=256 &&
            recipe.shadow_map_size!=512 && recipe.shadow_map_size!=1024)
            fail(p+".shadow_map_size","expected 0, 256, 512 or 1024");
        if (const auto pts=spec.find("point_lights");pts!=spec.end()) {
            if (!pts->second.is_array() || pts->second.as_array().size()>4)
                fail(p+".point_lights","expected an array of at most four scene lights");
            size_t i=0;
            for (const auto& item:pts->second.as_array()) {
                const auto k=p+".point_lights["+std::to_string(++i)+"]";
                const auto& a=object(item,k);
                fields(a,k,{"x_cm","y_cm","z_cm","radius_cm","lumens","color_rgb","flicker_percent"});
                recipe.point_lights.push_back({need(a,"x_cm",k,-40000,40000),need(a,"y_cm",k,-40000,40000),
                    need(a,"z_cm",k,-40000,40000),need(a,"radius_cm",k,25,5000),need(a,"lumens",k,1,10000000),
                    uint32_t(integer(a,"color_rgb",k,0xffffff,0,0xffffff)),
                    integer(a,"flicker_percent",k,0,0,30)});
            }
        }
        out.pbr=std::move(recipe);
    }
    if (const auto it=values.find("radiance");it!=values.end()) {
        const auto p=path+".radiance";
        const auto& spec=object(it->second,p);
        fields(spec,p,{"sky","reflections","reflection_intensity_lux"});
        SceneRadiance recipe;
        if (const auto a=spec.find("sky");a!=spec.end()) recipe.sky=asset(a->second,p+".sky",false);
        if (const auto a=spec.find("reflections");a!=spec.end()) recipe.reflections=asset(a->second,p+".reflections",true);
        if (recipe.sky.empty() && recipe.reflections.empty()) fail(p,"requires sky or reflections");
        if (recipe.reflections.empty() && spec.contains("reflection_intensity_lux"))
            fail(p+".reflection_intensity_lux","requires reflections");
        if (!recipe.reflections.empty() && !out.pbr) fail(p+".reflections","requires environment.pbr");
        recipe.reflection_intensity_lux=integer(spec,"reflection_intensity_lux",p,16000,0,120000);
        out.radiance=std::move(recipe);
    }
    if (const auto it=values.find("mobile");it!=values.end()) {
        const auto p=path+".mobile";
        const auto& spec=object(it->second,p);
        fields(spec,p,{"max_point_lights","max_shadow_map_size","sky_max_face","reflection_max_face"});
        out.mobile.max_point_lights=integer(spec,"max_point_lights",p,2,0,4);
        out.mobile.max_shadow_map_size=integer(spec,"max_shadow_map_size",p,256,0,512);
        const auto d=out.mobile.max_shadow_map_size;
        if (d!=0 && d!=256 && d!=512) fail(p+".max_shadow_map_size","expected 0, 256 or 512");
        const auto face=[&](const char* key,int fallback,int max,bool zero) {
            const int n=integer(spec,key,p,fallback,zero?0:16,max);
            if (n!=0 && n!=16 && n!=32 && n!=64 && n!=128 && n!=256)
                fail(p+"."+key,"expected a permitted power-of-two face cap");
            return n;
        };
        out.mobile.sky_max_face=face("sky_max_face",128,256,false);
        out.mobile.reflection_max_face=face("reflection_max_face",32,64,true);
    }
    return out;
}
} // namespace waterengine::runner

