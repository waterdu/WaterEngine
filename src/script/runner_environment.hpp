#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string_view>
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
enum class SceneToneMapper { aces, agx, filmic, pbr_neutral };
enum class SceneAoQuality { low, medium, high, ultra };
enum class SceneAoType { gtao, sao };
enum class SceneShadowType { pcf, pcss, vsm };

inline constexpr std::string_view scene_tonemap_name(SceneToneMapper t) {
    switch (t) {
        case SceneToneMapper::agx: return "agx";
        case SceneToneMapper::filmic: return "filmic";
        case SceneToneMapper::pbr_neutral: return "pbr_neutral";
        default: return "aces";
    }
}
inline constexpr std::string_view scene_shadow_type_name(SceneShadowType t) {
    switch (t) {
        case SceneShadowType::pcss: return "pcss";
        case SceneShadowType::vsm: return "vsm";
        default: return "pcf";
    }
}

// Optional screen-space effects authored per level. When present it replaces
// the render profile's effect defaults; omitted fields keep these defaults.
struct SceneAoEffects {
    bool enabled=false;
    SceneAoType type=SceneAoType::gtao;
    int radius_cm=35, intensity_percent=100;
    SceneAoQuality quality=SceneAoQuality::high;
    // Filament 1.81.2 GTAO bentNormals corrupts specular on the OpenGL backend
    // (black halo on metals), so it stays opt-in and defaults off.
    bool bent_normals=false;
};
struct SceneSsrEffects { bool enabled=false; int max_distance_cm=500; };
struct SceneTaaEffects { bool enabled=false; int feedback_percent=12; };
struct SceneDofEffects { bool enabled=false; int coc_scale_percent=100, max_aperture_mm=10; };
struct SceneVignetteEffects { bool enabled=false; int mid_point_percent=50, feather_percent=50; };
enum class SceneAntialiasing { project, fxaa };
struct SceneEffects {
    SceneAntialiasing antialiasing=SceneAntialiasing::project;
    SceneAoEffects ao;
    SceneSsrEffects ssr;
    SceneTaaEffects taa;
    SceneDofEffects dof;
    SceneVignetteEffects vignette;
    bool dithering=true;
    SceneShadowType shadows=SceneShadowType::pcf;
    int penumbra_percent=100;
};

struct ScenePbr {
    int key_lux=55000,ambient_lux=16000,shadow_map_size=0;
    std::vector<ScenePointLight> point_lights;
};
struct SceneRadiance {
    std::filesystem::path sky,reflections,mobile_sky;
    int reflection_intensity_lux=16000;
    // Optional baked 3-band irradiance SH (assets/*.json, see
    // bake_irradiance_sh.py; mean diffuse luminance = 1 when multiplied by
    // ambient_lux). Empty keeps the legacy 1-band fill color.
    std::filesystem::path irradiance;
    std::array<std::array<float,3>,9> irradiance_sh{};
    bool has_irradiance_sh=false;
};
struct SceneMobile {
    int max_point_lights=2,max_shadow_map_size=256,sky_max_face=128,reflection_max_face=32;
};
struct SceneWeatherPhase {
    int ticks{},fog_end_cm{},ambient_percent{},embers{};
    uint32_t fog_rgb{};
};
// Visual-only settings; optional, with invariant fog start supplied by the level.
struct SceneWeather {
    std::vector<SceneWeatherPhase> phases;
    int flash_phase=-1,flash_after_ticks{},flash_ticks{},flash_percent{};
    uint32_t ember_rgb=0xff7a39;
};
struct SceneWeatherSample {
    unsigned index{};
    int fog_end_cm{};
    float ambient=1.f,ember_count{},flash{};
    uint32_t fog_rgb{};
};

inline SceneWeatherSample scene_weather_sample(const SceneWeather& w,uint64_t tick) {
    if(w.phases.empty()) return {};
    uint64_t total=0;
    for(const auto& p:w.phases) total+=uint64_t(p.ticks);
    if(!total)return {};
    unsigned i=0;
    auto elapsed=tick%total;
    while(i+1<w.phases.size() && elapsed>=uint64_t(w.phases[i].ticks))
        elapsed-=uint64_t(w.phases[i++].ticks);
    const auto& next=w.phases[i];
    const auto& prev=(!i && tick<total)?next:w.phases[i?i-1:w.phases.size()-1];
    const auto mix=1.f-std::exp(-float(elapsed)*(.55f/60.f));
    const auto blend=[&](float a,float b){return std::lerp(a,b,mix);};
    uint32_t color=0;
    for(unsigned shift:{0u,8u,16u})
        color|=uint32_t(std::lround(blend(float((prev.fog_rgb>>shift)&255),float((next.fog_rgb>>shift)&255))))<<shift;
    float flash=0;
    if(int(i)==w.flash_phase && elapsed>=uint64_t(w.flash_after_ticks)){
        const auto age=elapsed-uint64_t(w.flash_after_ticks);
        if(age<uint64_t(w.flash_ticks)){
            // Single eased pulse, no hard camera exposure or rapid repeated strobe.
            const auto t=float(age)/float(w.flash_ticks);
            flash=std::sin(3.14159265f*t)*(w.flash_percent*.01f);
        }
    }
    return {i,int(std::lround(blend(float(prev.fog_end_cm),float(next.fog_end_cm)))),
            .01f*blend(float(prev.ambient_percent),float(next.ambient_percent)),
            blend(float(prev.embers),float(next.embers)),flash,color};
}

struct SceneEnvironment {
    int exposure_tenths_ev = 0, contrast_percent = 100, saturation_percent = 100;
    SceneToneMapper tonemap = SceneToneMapper::aces;
    int key_yaw_degrees = 41, key_elevation_degrees = 49;
    uint32_t key_rgb = 0xffffff, fill_rgb = 0xa899bd, background_rgb = 0x364255;
    std::optional<SceneSkyGradient> sky_gradient;
    std::optional<SceneDistanceFog> distance_fog;
    std::optional<ScenePbr> pbr;
    std::optional<SceneRadiance> radiance;
    std::optional<SceneEffects> effects;
    std::optional<SceneWeather> weather;
    SceneMobile mobile;
};

// Use the presentation parser's existing schema/number validation and
// diagnostic path conventions. These policies are optional per scene but
// are complete when present, so a partial edit cannot silently change a look.
template<class Value,class Object,class Fields,class Integer,class Fail,class Asset>
SceneEnvironment parse_scene_environment(const Value& value,const std::string& path,
        const Object& object,const Fields& fields,const Integer& integer,const Fail& fail,const Asset& asset) {
    const auto& values=object(value,path);
    fields(values,path,{"exposure_tenths_ev","contrast_percent","saturation_percent","tonemap","key_yaw_degrees",
                        "key_elevation_degrees","key_rgb","fill_rgb","background_rgb","sky_gradient","distance_fog","pbr","radiance","effects","mobile","weather"});
    SceneEnvironment out;
    out.exposure_tenths_ev=integer(values,"exposure_tenths_ev",path,0,-120,120);
    if (const auto it=values.find("tonemap");it!=values.end()) {
        const auto name=std::string(it->second.is_string()?it->second.as_string():"");
        if (name=="agx") out.tonemap=SceneToneMapper::agx;
        else if (name=="filmic") out.tonemap=SceneToneMapper::filmic;
        else if (name=="pbr_neutral") out.tonemap=SceneToneMapper::pbr_neutral;
        else if (name=="aces") out.tonemap=SceneToneMapper::aces;
        else fail(path+".tonemap","expected aces, agx, filmic or pbr_neutral");
    }
    const auto boolean=[&](const auto& obj,const std::string& where,const char* key,bool fallback) {
        const auto it=obj.find(key);
        if (it==obj.end()) return fallback;
        if (!it->second.is_bool()) fail(where+"."+key,"expected boolean");
        return it->second.as_bool();
    };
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
        recipe.shadow_map_size=integer(spec,"shadow_map_size",p,0,0,2048);
        if (recipe.shadow_map_size!=0 && recipe.shadow_map_size!=256 &&
            recipe.shadow_map_size!=512 && recipe.shadow_map_size!=1024 && recipe.shadow_map_size!=2048)
            fail(p+".shadow_map_size","expected 0, 256, 512, 1024 or 2048");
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
        fields(spec,p,{"sky","reflections","reflection_intensity_lux","mobile_sky","irradiance"});
        SceneRadiance recipe;
        if (const auto a=spec.find("sky");a!=spec.end()) recipe.sky=asset(a->second,p+".sky",false);
        if (const auto a=spec.find("reflections");a!=spec.end()) recipe.reflections=asset(a->second,p+".reflections",true);
        if (const auto a=spec.find("irradiance");a!=spec.end()) recipe.irradiance=asset(a->second,p+".irradiance",false);
        if (const auto a=spec.find("mobile_sky");a!=spec.end()) {
            if(recipe.sky.empty())fail(p+".mobile_sky","requires sky");
            recipe.mobile_sky=asset(a->second,p+".mobile_sky",false);
        }
        if (recipe.sky.empty() && recipe.reflections.empty()) fail(p,"requires sky or reflections");
        if (recipe.reflections.empty() && spec.contains("reflection_intensity_lux"))
            fail(p+".reflection_intensity_lux","requires reflections");
        if (!recipe.reflections.empty() && !out.pbr) fail(p+".reflections","requires environment.pbr");
        if (!recipe.irradiance.empty() && !out.pbr) fail(p+".irradiance","requires environment.pbr");
        recipe.reflection_intensity_lux=integer(spec,"reflection_intensity_lux",p,16000,0,120000);
        out.radiance=std::move(recipe);
    }
    if (const auto it=values.find("effects");it!=values.end()) {
        const auto p=path+".effects";
        const auto& fx=object(it->second,p);
        fields(fx,p,{"ao","ssr","taa","dof","vignette","dithering","shadows","penumbra_percent","antialiasing"});
        SceneEffects spec;
        if (const auto aa=fx.find("antialiasing");aa!=fx.end()) {
            const auto name=aa->second.is_string()?aa->second.as_string():std::string_view{};
            if (name=="fxaa") spec.antialiasing=SceneAntialiasing::fxaa;
            else if (name!="project") fail(p+".antialiasing","expected project or fxaa");
        }
        if (const auto a=fx.find("ao");a!=fx.end()) {
            const auto q=p+".ao";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","type","radius_cm","intensity_percent","quality","bent_normals"});
            spec.ao.enabled=boolean(o,q,"enabled",false);
            if (const auto itq=o.find("type");itq!=o.end()) {
                const auto name=std::string(itq->second.is_string()?itq->second.as_string():"");
                if (name=="gtao") spec.ao.type=SceneAoType::gtao;
                else if (name=="sao") spec.ao.type=SceneAoType::sao;
                else fail(q+".type","expected gtao or sao");
            }
            spec.ao.radius_cm=integer(o,"radius_cm",q,35,5,500);
            spec.ao.intensity_percent=integer(o,"intensity_percent",q,100,0,200);
            spec.ao.bent_normals=boolean(o,q,"bent_normals",false);
            if (const auto itq=o.find("quality");itq!=o.end()) {
                const auto name=std::string(itq->second.is_string()?itq->second.as_string():"");
                if (name=="low") spec.ao.quality=SceneAoQuality::low;
                else if (name=="medium") spec.ao.quality=SceneAoQuality::medium;
                else if (name=="high") spec.ao.quality=SceneAoQuality::high;
                else if (name=="ultra") spec.ao.quality=SceneAoQuality::ultra;
                else fail(q+".quality","expected low, medium, high or ultra");
            }
        }
        if (const auto a=fx.find("ssr");a!=fx.end()) {
            const auto q=p+".ssr";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","max_distance_cm"});
            spec.ssr.enabled=boolean(o,q,"enabled",false);
            spec.ssr.max_distance_cm=integer(o,"max_distance_cm",q,500,20,5000);
        }
        if (const auto a=fx.find("taa");a!=fx.end()) {
            const auto q=p+".taa";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","feedback_percent"});
            spec.taa.enabled=boolean(o,q,"enabled",false);
            spec.taa.feedback_percent=integer(o,"feedback_percent",q,12,4,50);
        }
        if (spec.antialiasing==SceneAntialiasing::fxaa && spec.taa.enabled)
            fail(p+".taa.enabled","must be false when antialiasing is fxaa");
        if (const auto a=fx.find("dof");a!=fx.end()) {
            const auto q=p+".dof";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","coc_scale_percent","max_aperture_mm"});
            spec.dof.enabled=boolean(o,q,"enabled",false);
            spec.dof.coc_scale_percent=integer(o,"coc_scale_percent",q,100,10,400);
            spec.dof.max_aperture_mm=integer(o,"max_aperture_mm",q,10,1,60);
        }
        if (const auto a=fx.find("vignette");a!=fx.end()) {
            const auto q=p+".vignette";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","mid_point_percent","feather_percent"});
            spec.vignette.enabled=boolean(o,q,"enabled",false);
            spec.vignette.mid_point_percent=integer(o,"mid_point_percent",q,50,0,100);
            spec.vignette.feather_percent=integer(o,"feather_percent",q,50,0,100);
        }
        spec.dithering=boolean(fx,p,"dithering",true);
        if (const auto itq=fx.find("shadows");itq!=fx.end()) {
            const auto name=std::string(itq->second.is_string()?itq->second.as_string():"");
            if (name=="pcf") spec.shadows=SceneShadowType::pcf;
            else if (name=="pcss") spec.shadows=SceneShadowType::pcss;
            else if (name=="vsm") spec.shadows=SceneShadowType::vsm;
            else fail(p+".shadows","expected pcf, pcss or vsm");
        }
        spec.penumbra_percent=integer(fx,"penumbra_percent",p,100,25,400);
        out.effects=spec;
    }
    if(const auto it=values.find("weather");it!=values.end()){
        const auto p=path+".weather";
        if(!out.distance_fog || !out.pbr)fail(p,"weather needs distance_fog and pbr");
        const auto& v=object(it->second,p);
        fields(v,p,{"phases","flash","ember_rgb"});
        SceneWeather weather;
        weather.ember_rgb=uint32_t(integer(v,"ember_rgb",p,0xff7a39,0,0xffffff));
        const auto phases=v.find("phases");
        if(phases==v.end() || !phases->second.is_array() || phases->second.as_array().size()<2 ||
           phases->second.as_array().size()>4)
            fail(p+".phases","requires two to four phases");
        unsigned n=0;
        for(const auto& entry:phases->second.as_array()){
            const auto k=p+".phases["+std::to_string(++n)+"]";
            const auto& a=object(entry,k);
            fields(a,k,{"ticks","fog_end_cm","fog_rgb","ambient_percent","embers"});
            weather.phases.push_back({need(a,"ticks",k,120,7200),
                need(a,"fog_end_cm",k,out.distance_fog->start_cm+1,scene_fog_max_cm),
                need(a,"ambient_percent",k,40,140),need(a,"embers",k,0,12),uint32_t(need(a,"fog_rgb",k,0,0xffffff))});
        }
        if(const auto f=v.find("flash");f!=v.end()){
            const auto k=p+".flash";const auto& a=object(f->second,k);
            fields(a,k,{"phase","after_ticks","ticks","strength_percent"});
            weather.flash_phase=need(a,"phase",k,1,int(weather.phases.size()))-1;
            weather.flash_ticks=need(a,"ticks",k,12,36);
            const auto& phase=weather.phases.at(unsigned(weather.flash_phase));
            weather.flash_after_ticks=need(a,"after_ticks",k,0,phase.ticks-weather.flash_ticks);
            weather.flash_percent=need(a,"strength_percent",k,1,50);
        }
        out.weather=std::move(weather);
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
