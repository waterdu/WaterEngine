#pragma once
#include "runner_atmosphere.hpp"

#include "runner_reflection_probes.hpp"
#include "waterengine/runner/local_light_budget.hpp"
#include "waterengine/vfx/ambient_petals.hpp"
#include "waterengine/vfx/debris_emission.hpp"
#include "waterengine/vfx/plant_wind.hpp"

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
// Desktop v1 additional local lights. Preserve the fixed legacy point-light
// vector and ABI used by the current Android scene encoding.
struct SceneLocalLight {
    ScenePointLight source;
    LocalLightKind kind=LocalLightKind::point;
    int yaw_degrees=0,pitch_degrees=-45,inner_degrees=20,outer_degrees=35,shadow_map_size=0;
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
    // Retain authored intent. The desktop OpenGL GTAO path resolves an enabled
    // request to scalar AO; the runtime keeps the existing default off here.
    bool bent_normals=false;
};
struct SceneSsrEffects { bool enabled=false; int max_distance_cm=500; };
struct SceneTaaEffects { bool enabled=false; int feedback_percent=12; };
struct SceneDofEffects {
    bool enabled=false;
    int coc_scale_percent=100, max_aperture_mm=10;
    // W16-a / W8: optional physical lens mode. fstop_x10 = f-number * 10
    // (0 keeps the legacy coc_scale/max_aperture path). focal_length_mm = 0
    // derives the focal length from the current vertical FOV on a 24 mm sensor;
    // focus_distance_cm = 0 focuses the camera look-at target (plus optional
    // focus_bias_cm). ring_count 0 = Filament default; max_coc_px 0 = default.
    int focal_length_mm=0, fstop_x10=0, focus_distance_cm=0, focus_bias_cm=0;
    int ring_count=0, max_coc_px=0;
};
struct SceneVignetteEffects { bool enabled=false; int mid_point_percent=50, feather_percent=50; };
enum class SceneAntialiasing { project, fxaa };
enum class SceneBloomQuality { low, medium, high };
// Optional HDR bloom + screen-space lens flare on Filament's built-in View
// post-processing. Absent keeps the render profile's legacy bloom untouched.
struct SceneBloomEffects {
    bool enabled=false;
    int strength_percent=10;
    bool threshold=true;
    int levels=6;
    SceneBloomQuality quality=SceneBloomQuality::low;
    bool lens_flare=false;
    bool starburst=true;
    int chromatic_aberration_ppm=5000;
    int ghost_count=4;
    int ghost_spacing_percent=60;
    int ghost_threshold=10;
    int halo_thickness_percent=10;
    int halo_radius_percent=40;
    int halo_threshold=10;
    int highlight=1000;
};
// Optional deterministic film detail pass (film-post-v2): grain/dither/halation/
// highlight rolloff. Disabled unless authored; absent keeps legacy output.
struct SceneFilmEffects {
    bool enabled=false;
    int grain_percent=0, grain_size_percent=100, dither_percent=0;
    int halation_percent=0, halation_threshold_percent=70, highlight_rolloff_percent=0;
};
// Optional local lens pass (lens-ray-v1; lens-ray-v2 adds opt-in source
// separation and a thin analytic photon ring). Defaults keep v1 behaviour.
struct SceneLensEffects {
    bool enabled=false;
    int center_x_permille=500, center_y_permille=500;
    int radius_percent=35, strength_percent=100, edge_fade_percent=12;
    bool bend_volume=true, thin_ring=false;
    int ring_width_px_percent=100, ring_gain_percent=100;
    std::filesystem::path deflection_lut;
};
// W16-b: ground-hugging screen-space atmosphere slab. Depth-clipped against the
// scene, height-graded with animated horizontal noise advection; default off.
struct SceneGroundFogEffects {
    bool enabled=false;
    int ground_y_cm=0, height_cm=180, density_percent=55;
    int color_rgb=0xc8d4dc;
    int noise_scale_percent=100, noise_speed_percent=100;
    int max_distance_cm=6000, steps=14, top_fade_percent=60;
};
// W16-c: narrative stage grade applied in linear HDR before tonemapping.
struct SceneGradeEffects {
    bool enabled=false;
    int temperature_percent=0, tint_percent=0;
    int contrast_percent=100, saturation_percent=100;
    // W2 stylized grade preset: 0 none, 1 filmic, 2 rainy, 3 paper, 4 animation.
    int style=0;
    // W2 optional 3D color grading LUT (.wegclut) and linear-HDR mix strength.
    std::filesystem::path lut;
    int lut_strength_percent=100;
};
// W16-d: camera shutter motion blur via previous-frame view-projection
// reprojection. shutter_degrees is the shutter opening (180 = half frame).
struct SceneMotionBlurEffects {
    bool enabled=false, objects=false;
    int shutter_degrees=180, samples=6, max_blur_px=48;
};
// W16-e: dual-channel threshold bloom (soft-knee core + wide halo) gathered
// from the raw HDR scene before tonemapping.
struct SceneThresholdBloomEffects {
    bool enabled=false;
    int threshold_percent=100, knee_percent=40;
    int core_radius_px=8, halo_radius_px=28;
    int intensity_percent=100, halo_percent=45;
};
// W4 (first slice): deterministic global wind for batched static scene meshes.
// Sway is a pure function of presentation tick + world position; direction
// yaw 0 blows toward +Z, positive yaw rotates toward +X.
struct SceneWindEffects {
    bool enabled=false;
    int direction_yaw_deg=45;
    int amplitude_cm=12, height_cm=200, ground_y_cm=0;
    int frequency_percent=100, gust_percent=35;
    waterengine::vfx::PlantWindProfile profile=waterengine::vfx::PlantWindProfile::legacy;
};
// W5: deterministic world-space ambient particle field (falling petals /
// drifting motes / surface skimmers), driven only by the presentation tick.
struct SceneAmbientParticles {
    bool enabled=false;
    int density_percent=60;
    int color_rgb=0xe8c98a;
    int fall_speed_percent=100;
    int size_percent=100;
    int wind_follow_percent=100;
    struct Region { std::string id; waterengine::vfx::PetalRegion shape; };
    std::vector<Region> regions;
    waterengine::vfx::AmbientQuality quality=waterengine::vfx::AmbientQuality::balanced;
    std::array<int,3> distance_density_percent{100,82,55};
    bool reflect_in_water=false;
};
// CG-WE-06: one opt-in local burst, sampled at 60 Hz presentation ticks.
struct SceneGpuDebris {
    vfx::DebrisEmission emission;
    int origin_x_cm=0, origin_y_cm=0, origin_z_cm=0;
    int gravity_cm_s2=980, floor_cm=0;
    uint32_t light_rgb=0xd4a173, dark_rgb=0x59453c;
};
struct SceneEffects {
    SceneAntialiasing antialiasing=SceneAntialiasing::project;
    SceneAoEffects ao;
    SceneSsrEffects ssr;
    SceneTaaEffects taa;
    SceneDofEffects dof;
    SceneVignetteEffects vignette;
    std::optional<SceneBloomEffects> bloom;
    SceneFilmEffects film;
    SceneLensEffects lens;
    SceneGroundFogEffects ground_fog;
    SceneGradeEffects grade;
    SceneMotionBlurEffects motion_blur;
    SceneThresholdBloomEffects threshold_bloom;
    SceneWindEffects wind;
    SceneAmbientParticles ambient_particles;
    SceneGpuDebris gpu_debris;
    bool dithering=true;
    SceneShadowType shadows=SceneShadowType::pcf;
    int penumbra_percent=100;
};

struct ScenePbr {
    int key_lux=55000,ambient_lux=16000,shadow_map_size=0;
    std::vector<ScenePointLight> point_lights;
    std::vector<SceneLocalLight> local_lights;
    int max_local_lights=default_scene_local_lights,max_local_shadow_faces=default_scene_local_shadow_faces;
    int key_shadow_far_cm=4200;
    bool authored_local_budget=false;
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
    // Optional weather intensity: rain 0..100, wetness 0..100. Both default to 0,
    // keeping legacy author files bit-identical.
    int rain_percent=0, wetness_percent=0;
    // E4 rain presentation controls (all optional, defaults preserve legacy look).
    uint32_t rain_rgb=0xb8c6d4;
    int rain_speed_percent=100, rain_streak_length_percent=100, rain_curtain_percent=50;
};
// Fixed author-source data; no wall clock, floating history or renderer state.
struct SceneWaterRipple {
    int x_cm{}, z_cm{};
    uint32_t start_tick{}, life_ticks{150};
    int speed_cm_sec{145}, width_cm{37}, strength_percent{65};
};
struct SceneWaterRippleSample {
    float x_m{}, z_m{}, radius_m{}, width_m{}, alpha{};
};
inline SceneWaterRippleSample sample_water_ripple(const SceneWaterRipple& r,uint64_t tick) {
    if (tick<r.start_tick || tick-uint64_t(r.start_tick)>=r.life_ticks || r.strength_percent==0)
        return {};
    const double age=double(tick-uint64_t(r.start_tick));
    const double remain=1.0-age/double(r.life_ticks);
    return {float(r.x_cm)*.01f,float(r.z_cm)*.01f,
        float(age*double(r.speed_cm_sec)/6000.0),float(r.width_cm)*.01f,
        float(remain*remain*double(r.strength_percent)/100.0)};
}
struct SceneWater {
    int level_cm=0, size_cm=6000;
    int center_x_cm=0, center_z_cm=0;
    uint32_t color_rgb=0x2d4a5c;
    int opacity_percent=55, ripple_percent=60;
    // W3 water-surface-v1: planar reflection + deterministic wave/foam/absorption.
    // New fields are optional; legacy E4 water files keep their authored
    // level/size/color/opacity/ripple values and gain the real surface shader.
    int reflection_percent=60, reflection_scale_percent=50, reflection_interval_frames=1;
    int wave_amplitude_cm=4, wave_scale_cm=300;
    int flow_yaw_deg=0, flow_speed_percent=100;
    int foam_percent=15, absorption_percent=55;
    // Oblique near plane on the mirrored reflection camera clips geometry below
    // the water surface (e.g. riverbed / submerged platform halves).
    bool reflection_clip_below_water=true;
    int refraction_percent=0, underwater_percent=0;
    std::vector<SceneWaterRipple> ripple_sources;
};
inline constexpr size_t scene_water_max_surfaces=3,scene_water_max_ripples=8;
inline bool scene_water_contains(const SceneWater& w,double x_m,double z_m) {
    const double half=double(w.size_cm)*.005;
    return std::abs(x_m-double(w.center_x_cm)*.01)<=half &&
           std::abs(z_m-double(w.center_z_cm)*.01)<=half;
}
struct SceneWeatherSample {
    unsigned index{};
    int fog_end_cm{};
    float ambient=1.f,ember_count{},flash{};
    uint32_t fog_rgb{};
    float rain{}, wetness{};
    // E4 derived surface interpolation: wetness 0 keeps roughness/reflectance 1,
    // wetness 1 reaches 0.35 roughness and 1.35 reflectance.
    float surface_roughness=1.f, surface_reflectance=1.f;
    float rain_speed=1.f, rain_streak_length=1.f, rain_curtain=0.f;
    uint32_t rain_rgb=0xb8c6d4;
};
// Deterministic time-of-day lighting curve (minute_of_day 0..1439).
// key_scale multiplies key light; fill_scale multiplies ambient fill;
// sky_night_mix blends toward the night sky palette (0 day, 1 night).
struct SceneDaylightSample {
    float sun_height=1.f, daylight=1.f, key_scale=1.f, fill_scale=1.f, sky_night_mix=0.f;
};
inline SceneDaylightSample scene_daylight_sample(int minute_of_day) {
    SceneDaylightSample s;
    if (minute_of_day<0 || minute_of_day>=1440) return s;
    const float hour=float(minute_of_day)/60.f;
    const float sun=std::clamp(std::sin(3.14159265f*(hour-6.f)/12.f),0.f,1.f);
    s.sun_height=sun;
    s.daylight=0.38f+0.62f*sun;
    const float twilight=std::clamp(sun/0.28f,0.f,1.f);
    const float smooth=twilight*twilight*(3.f-2.f*twilight);
    s.sky_night_mix=1.f-smooth;
    s.key_scale=0.22f+0.78f*smooth;
    s.fill_scale=0.30f+0.70f*smooth;
    return s;
}
inline SceneSkyGradient scene_daylight_sky(const SceneSkyGradient& day,int minute_of_day) {
    const auto t=scene_daylight_sample(minute_of_day);
    if (t.sky_night_mix<=0.f) return day;
    const auto mix=[&](uint32_t a,uint32_t b) {
        uint32_t out=0;
        for(unsigned shift:{0u,8u,16u}) {
            const float ca=float((a>>shift)&255u), cb=float((b>>shift)&255u);
            const auto v=uint32_t(std::lround(std::clamp(ca+(cb-ca)*t.sky_night_mix,0.f,255.f)));
            out|=v<<shift;
        }
        return out;
    };
    return {mix(day.zenith_rgb,0x0b1026),mix(day.horizon_rgb,0x1b2540),mix(day.nadir_rgb,0x05070d)};
}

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
    const float rain=w.rain_percent*.01f, wet=w.wetness_percent*.01f;
    return {i,int(std::lround(blend(float(prev.fog_end_cm),float(next.fog_end_cm)))),
            .01f*blend(float(prev.ambient_percent),float(next.ambient_percent)),
            blend(float(prev.embers),float(next.embers)),flash,color,
            rain,wet,
            1.f-0.65f*wet,1.f+0.35f*wet,
            float(w.rain_speed_percent)*.01f,float(w.rain_streak_length_percent)*.01f,
            float(w.rain_curtain_percent)*.01f,rain>0.f?w.rain_rgb:0xb8c6d4};
}

enum class SceneUpscaler { fsr1, bilinear };
struct SceneWorldGpuBudget {
    int min_scale_percent=75, max_scale_percent=100, budget_us=14000;
    bool operator==(const SceneWorldGpuBudget&) const = default;
};
struct SceneWorldRender {
    int scale_percent=100;
    SceneUpscaler upscaler=SceneUpscaler::fsr1;
    std::optional<SceneWorldGpuBudget> adaptive;
    bool operator==(const SceneWorldRender&) const = default;
};

struct PanoramaCycle {
    std::filesystem::path sky;
    int reference_yaw_degrees=0, blend_percent=70, moon_yaw_offset_degrees=180, moon_altitude_degrees=28;
    int sun_radius_tenths=13, moon_radius_tenths=13, sun_luminance_percent=240, moon_luminance_percent=135;
    int ambient_interval_ticks=0, ambient_lux=10000;
};
struct DirectionalShadowStability {
    bool stable=true;
    int cascades=2, near_hint_cm=100, normal_bias_percent=100, constant_bias_mm=1;
    std::array<float,3> split{.24f,.52f,.76f};
};
struct SceneEnvironment {
    int exposure_tenths_ev = 0, contrast_percent = 100, saturation_percent = 100;
    SceneToneMapper tonemap = SceneToneMapper::aces;
    int key_yaw_degrees = 41, key_elevation_degrees = 49;
    uint32_t key_rgb = 0xffffff, fill_rgb = 0xa899bd, background_rgb = 0x364255;
    std::optional<SceneSkyGradient> sky_gradient;
    std::optional<SceneDistanceFog> distance_fog;
    std::optional<ScenePbr> pbr;
    std::optional<SceneRadiance> radiance;
    std::vector<SceneReflectionProbe> reflection_probes;
    int reflection_probe_blend_cm=0;
    std::optional<SceneEffects> effects;
    SceneWorldRender world_render;
    std::optional<SceneWeather> weather;
    std::optional<AtmosphereCycle> day_cycle;
    std::optional<PanoramaCycle> panorama_cycle;
    std::optional<DirectionalShadowStability> directional_shadows;
    std::optional<SceneWater> water; // primary, also the legacy single-surface interface
    std::vector<SceneWater> additional_waters;
    // Optional visual-only clock (minutes since midnight, 0..1439). -1 = unset.
    int minute_of_day=-1;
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
                        "key_elevation_degrees","key_rgb","fill_rgb","background_rgb","sky_gradient","distance_fog","pbr","radiance","reflection_probes","reflection_probe_blend_cm","effects","world_render","mobile","weather","water","water_surfaces","minute_of_day","day_cycle","panorama_cycle","directional_shadows"});
    SceneEnvironment out;
    out.exposure_tenths_ev=integer(values,"exposure_tenths_ev",path,0,-120,120);
    if (const auto it=values.find("minute_of_day");it!=values.end())
        out.minute_of_day=integer(values,"minute_of_day",path,-1,-1,1439);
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
    if(const auto it=values.find("day_cycle");it!=values.end()){
        if(out.minute_of_day>=0)fail(path+".day_cycle","use either day_cycle or minute_of_day");
        out.day_cycle=parse_atmosphere_cycle(it->second,path+".day_cycle",object,fields,integer,boolean,fail);
    }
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
    if (const auto it=values.find("world_render");it!=values.end()) {
        const auto p=path+".world_render";
        const auto& w=object(it->second,p);
        fields(w,p,{"scale_percent","upscaler","adaptive"});
        if (const auto budget=w.find("adaptive");budget!=w.end()) {
            if (w.contains("scale_percent")) fail(p,"scale_percent and adaptive are mutually exclusive");
            const auto sub=p+".adaptive";
            const auto& a=object(budget->second,sub);
            fields(a,sub,{"min_scale_percent","max_scale_percent","gpu_budget_us"});
            const auto min_scale=need(a,"min_scale_percent",sub,50,99);
            const auto max_scale=integer(a,"max_scale_percent",sub,100,51,100);
            if (max_scale<=min_scale) fail(sub+".max_scale_percent","must exceed min_scale_percent");
            out.world_render.adaptive=SceneWorldGpuBudget{min_scale,max_scale,
                need(a,"gpu_budget_us",sub,5000,50000)};
            out.world_render.scale_percent=max_scale;
        } else out.world_render.scale_percent=need(w,"scale_percent",p,50,100);
        if (const auto name=w.find("upscaler");name!=w.end()) {
            const auto v=name->second.is_string() ? name->second.as_string() : std::string_view{};
            if (v=="bilinear") out.world_render.upscaler=SceneUpscaler::bilinear;
            else if (v!="fsr1") fail(p+".upscaler","expected fsr1 or bilinear");
        }
    }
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
        fields(spec,p,{"key_lux","ambient_lux","shadow_map_size","point_lights","local_lights",
                       "max_local_lights","max_local_shadow_faces","key_shadow_far_cm"});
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
        recipe.max_local_lights=integer(spec,"max_local_lights",p,default_scene_local_lights,0,max_scene_local_lights);
        recipe.max_local_shadow_faces=integer(spec,"max_local_shadow_faces",p,
            default_scene_local_shadow_faces,0,max_scene_local_shadow_faces);
        recipe.key_shadow_far_cm=integer(spec,"key_shadow_far_cm",p,4200,100,20000);
        recipe.authored_local_budget=spec.find("max_local_lights")!=spec.end() ||
            spec.find("max_local_shadow_faces")!=spec.end() || spec.find("local_lights")!=spec.end();
        if (const auto src=spec.find("local_lights");src!=spec.end()) {
            if (!src->second.is_array() || src->second.as_array().size()>max_scene_local_lights)
                fail(p+".local_lights","expected an array of at most sixteen local lights");
            size_t i=0;
            for(const auto& item:src->second.as_array()) {
                const auto k=p+".local_lights["+std::to_string(++i)+"]";
                const auto& a=object(item,k);
                fields(a,k,{"type","x_cm","y_cm","z_cm","radius_cm","lumens","color_rgb","flicker_percent",
                    "yaw_degrees","pitch_degrees","inner_degrees","outer_degrees","shadow_map_size"});
                const auto mode=a.find("type");
                if (mode==a.end() || !mode->second.is_string())fail(k+".type","expected point or spot");
                const auto name=std::string_view(mode->second.as_string());
                if (name!="point" && name!="spot")fail(k+".type","expected point or spot");
                SceneLocalLight q;
                q.kind=name=="spot"?LocalLightKind::spot:LocalLightKind::point;
                q.source={need(a,"x_cm",k,-40000,40000),need(a,"y_cm",k,-40000,40000),
                    need(a,"z_cm",k,-40000,40000),need(a,"radius_cm",k,25,5000),need(a,"lumens",k,1,10000000),
                    uint32_t(integer(a,"color_rgb",k,0xffffff,0,0xffffff)),integer(a,"flicker_percent",k,0,0,30)};
                q.shadow_map_size=integer(a,"shadow_map_size",k,0,0,512);
                if(q.shadow_map_size!=0 && q.shadow_map_size!=256 && q.shadow_map_size!=512)
                    fail(k+".shadow_map_size","expected 0, 256 or 512");
                if(q.kind==LocalLightKind::spot){
                    q.yaw_degrees=integer(a,"yaw_degrees",k,0,-360,360);
                    q.pitch_degrees=integer(a,"pitch_degrees",k,-45,-90,90);
                    q.outer_degrees=integer(a,"outer_degrees",k,35,2,80);
                    q.inner_degrees=integer(a,"inner_degrees",k,std::min(20,q.outer_degrees-1),0,79);
                    if(q.inner_degrees>=q.outer_degrees)fail(k+".inner_degrees","must be less than outer_degrees");
                } else {
                    for (const auto* angle:{"yaw_degrees","pitch_degrees","inner_degrees","outer_degrees"})
                        if(a.find(angle)!=a.end())fail(k+"."+angle,"spot light field not accepted for point light");
                }
                recipe.local_lights.push_back(q);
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
    if (const auto probes=values.find("reflection_probes");probes!=values.end()) {
        const auto p=path+".reflection_probes";
        if (!out.pbr) fail(p,"requires environment.pbr");
        out.reflection_probes=parse_reflection_probes(probes->second,p,object,fields,integer,fail,asset);
    }
    out.reflection_probe_blend_cm=integer(values,"reflection_probe_blend_cm",path,0,0,400);
    if (out.reflection_probe_blend_cm && out.reflection_probes.empty())
        fail(path+".reflection_probe_blend_cm","requires authored reflection_probes");
    if (const auto it=values.find("effects");it!=values.end()) {
        const auto p=path+".effects";
        const auto& fx=object(it->second,p);
        fields(fx,p,{"ao","ssr","taa","dof","vignette","dithering","shadows","penumbra_percent","antialiasing","bloom","film","lens","ground_fog","grade","motion_blur","threshold_bloom","wind","ambient_particles","gpu_debris"});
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
            fields(o,q,{"enabled","coc_scale_percent","max_aperture_mm","focal_length_mm","fstop_x10",
                        "focus_distance_cm","focus_bias_cm","ring_count","max_coc_px"});
            spec.dof.enabled=boolean(o,q,"enabled",false);
            spec.dof.coc_scale_percent=integer(o,"coc_scale_percent",q,100,10,400);
            spec.dof.max_aperture_mm=integer(o,"max_aperture_mm",q,10,1,60);
            spec.dof.focal_length_mm=integer(o,"focal_length_mm",q,0,0,300);
            spec.dof.fstop_x10=integer(o,"fstop_x10",q,0,0,320);
            spec.dof.focus_distance_cm=integer(o,"focus_distance_cm",q,0,0,100000);
            spec.dof.focus_bias_cm=integer(o,"focus_bias_cm",q,0,-10000,10000);
            spec.dof.ring_count=integer(o,"ring_count",q,0,0,17);
            spec.dof.max_coc_px=integer(o,"max_coc_px",q,0,0,32);
            if (spec.dof.fstop_x10>0 && spec.dof.fstop_x10<8)
                fail(q+".fstop_x10","must be 0 (legacy) or at least 8 (f/0.8)");
            if (spec.dof.focal_length_mm>0 && spec.dof.fstop_x10==0)
                fail(q+".focal_length_mm","requires fstop_x10");
        }
        if (const auto a=fx.find("vignette");a!=fx.end()) {
            const auto q=p+".vignette";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","mid_point_percent","feather_percent"});
            spec.vignette.enabled=boolean(o,q,"enabled",false);
            spec.vignette.mid_point_percent=integer(o,"mid_point_percent",q,50,0,100);
            spec.vignette.feather_percent=integer(o,"feather_percent",q,50,0,100);
        }
        if (const auto a=fx.find("bloom");a!=fx.end()) {
            const auto q=p+".bloom";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","strength_percent","threshold","levels","quality","lens_flare",
                        "starburst","chromatic_aberration_ppm","ghost_count","ghost_spacing_percent",
                        "ghost_threshold","halo_thickness_percent","halo_radius_percent","halo_threshold","highlight"});
            SceneBloomEffects bloom;
            bloom.enabled=boolean(o,q,"enabled",false);
            bloom.strength_percent=integer(o,"strength_percent",q,10,0,500);
            bloom.threshold=boolean(o,q,"threshold",true);
            bloom.levels=integer(o,"levels",q,6,1,11);
            if (const auto itq=o.find("quality");itq!=o.end()) {
                const auto name=std::string(itq->second.is_string()?itq->second.as_string():"");
                if (name=="low") bloom.quality=SceneBloomQuality::low;
                else if (name=="medium") bloom.quality=SceneBloomQuality::medium;
                else if (name=="high") bloom.quality=SceneBloomQuality::high;
                else fail(q+".quality","expected low, medium or high");
            }
            bloom.lens_flare=boolean(o,q,"lens_flare",false);
            bloom.starburst=boolean(o,q,"starburst",true);
            bloom.chromatic_aberration_ppm=integer(o,"chromatic_aberration_ppm",q,5000,0,30000);
            bloom.ghost_count=integer(o,"ghost_count",q,4,0,16);
            bloom.ghost_spacing_percent=integer(o,"ghost_spacing_percent",q,60,0,200);
            bloom.ghost_threshold=integer(o,"ghost_threshold",q,10,1,100);
            bloom.halo_thickness_percent=integer(o,"halo_thickness_percent",q,10,0,100);
            bloom.halo_radius_percent=integer(o,"halo_radius_percent",q,40,0,100);
            bloom.halo_threshold=integer(o,"halo_threshold",q,10,1,100);
            bloom.highlight=integer(o,"highlight",q,1000,10,100000);
            spec.bloom=bloom;
        }
        if (const auto a=fx.find("film");a!=fx.end()) {
            const auto q=p+".film";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","grain_percent","grain_size_percent","dither_percent",
                        "halation_percent","halation_threshold_percent","highlight_rolloff_percent"});
            spec.film.enabled=boolean(o,q,"enabled",false);
            spec.film.grain_percent=integer(o,"grain_percent",q,0,0,200);
            spec.film.grain_size_percent=integer(o,"grain_size_percent",q,100,25,400);
            spec.film.dither_percent=integer(o,"dither_percent",q,0,0,100);
            spec.film.halation_percent=integer(o,"halation_percent",q,0,0,100);
            spec.film.halation_threshold_percent=integer(o,"halation_threshold_percent",q,70,1,100);
            spec.film.highlight_rolloff_percent=integer(o,"highlight_rolloff_percent",q,0,0,100);
        }
        if (const auto a=fx.find("lens");a!=fx.end()) {
            const auto q=p+".lens";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","center_x_permille","center_y_permille","radius_percent","strength_percent","edge_fade_percent","deflection_lut","bend_volume","thin_ring","ring_width_px_percent","ring_gain_percent"});
            spec.lens.enabled=boolean(o,q,"enabled",false);
            spec.lens.center_x_permille=integer(o,"center_x_permille",q,500,0,1000);
            spec.lens.center_y_permille=integer(o,"center_y_permille",q,500,0,1000);
            spec.lens.radius_percent=integer(o,"radius_percent",q,35,5,100);
            spec.lens.strength_percent=integer(o,"strength_percent",q,100,0,300);
            spec.lens.edge_fade_percent=integer(o,"edge_fade_percent",q,12,0,40);
            spec.lens.bend_volume=boolean(o,q,"bend_volume",true);
            spec.lens.thin_ring=boolean(o,q,"thin_ring",false);
            spec.lens.ring_width_px_percent=integer(o,"ring_width_px_percent",q,100,50,400);
            spec.lens.ring_gain_percent=integer(o,"ring_gain_percent",q,100,0,300);
            if(const auto lut=o.find("deflection_lut");lut!=o.end())
                spec.lens.deflection_lut=asset(lut->second,q+".deflection_lut",false);
            if(spec.lens.enabled && spec.lens.deflection_lut.empty())
                fail(q+".deflection_lut","required when lens is enabled");
        }
        if (const auto a=fx.find("ground_fog");a!=fx.end()) {
            const auto q=p+".ground_fog";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","ground_y_cm","height_cm","density_percent","color_rgb",
                        "noise_scale_percent","noise_speed_percent","max_distance_cm","steps","top_fade_percent"});
            spec.ground_fog.enabled=boolean(o,q,"enabled",false);
            spec.ground_fog.ground_y_cm=integer(o,"ground_y_cm",q,0,-100000,100000);
            spec.ground_fog.height_cm=integer(o,"height_cm",q,180,20,5000);
            spec.ground_fog.density_percent=integer(o,"density_percent",q,55,1,400);
            spec.ground_fog.color_rgb=integer(o,"color_rgb",q,0xc8d4dc,0,0xffffff);
            spec.ground_fog.noise_scale_percent=integer(o,"noise_scale_percent",q,100,10,400);
            spec.ground_fog.noise_speed_percent=integer(o,"noise_speed_percent",q,100,0,400);
            spec.ground_fog.max_distance_cm=integer(o,"max_distance_cm",q,6000,200,100000);
            spec.ground_fog.steps=integer(o,"steps",q,14,4,48);
            spec.ground_fog.top_fade_percent=integer(o,"top_fade_percent",q,60,0,100);
        }
        if (const auto a=fx.find("grade");a!=fx.end()) {
            const auto q=p+".grade";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","temperature_percent","tint_percent","contrast_percent","saturation_percent","style","lut","lut_strength_percent"});
            spec.grade.enabled=boolean(o,q,"enabled",false);
            spec.grade.temperature_percent=integer(o,"temperature_percent",q,0,-100,100);
            spec.grade.tint_percent=integer(o,"tint_percent",q,0,-100,100);
            spec.grade.contrast_percent=integer(o,"contrast_percent",q,100,0,300);
            spec.grade.saturation_percent=integer(o,"saturation_percent",q,100,0,200);
            if(const auto s=o.find("style");s!=o.end()) {
                const auto name=std::string(s->second.is_string()?s->second.as_string():"");
                if(name=="none") spec.grade.style=0;
                else if(name=="filmic") spec.grade.style=1;
                else if(name=="rainy") spec.grade.style=2;
                else if(name=="paper") spec.grade.style=3;
                else if(name=="animation") spec.grade.style=4;
                else fail(q+".style","expected none, filmic, rainy, paper or animation");
            }
            if(const auto l=o.find("lut");l!=o.end())
                spec.grade.lut=asset(l->second,q+".lut",false);
            spec.grade.lut_strength_percent=integer(o,"lut_strength_percent",q,100,0,100);
        }
        if (const auto a=fx.find("motion_blur");a!=fx.end()) {
            const auto q=p+".motion_blur";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","objects","shutter_degrees","samples","max_blur_px"});
            spec.motion_blur.enabled=boolean(o,q,"enabled",false);
            spec.motion_blur.objects=boolean(o,q,"objects",false);
            spec.motion_blur.shutter_degrees=integer(o,"shutter_degrees",q,180,1,360);
            spec.motion_blur.samples=integer(o,"samples",q,6,2,16);
            spec.motion_blur.max_blur_px=integer(o,"max_blur_px",q,48,1,128);
        }
        if (const auto a=fx.find("threshold_bloom");a!=fx.end()) {
            const auto q=p+".threshold_bloom";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","threshold_percent","knee_percent","core_radius_px",
                        "halo_radius_px","intensity_percent","halo_percent"});
            spec.threshold_bloom.enabled=boolean(o,q,"enabled",false);
            spec.threshold_bloom.threshold_percent=integer(o,"threshold_percent",q,100,0,1000);
            spec.threshold_bloom.knee_percent=integer(o,"knee_percent",q,40,0,200);
            spec.threshold_bloom.core_radius_px=integer(o,"core_radius_px",q,8,1,64);
            spec.threshold_bloom.halo_radius_px=integer(o,"halo_radius_px",q,28,2,128);
            spec.threshold_bloom.intensity_percent=integer(o,"intensity_percent",q,100,0,500);
            spec.threshold_bloom.halo_percent=integer(o,"halo_percent",q,45,0,200);
        }
        if (const auto a=fx.find("wind");a!=fx.end()) {
            const auto q=p+".wind";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","direction_yaw_deg","amplitude_cm","height_cm",
                        "ground_y_cm","frequency_percent","gust_percent","profile"});
            spec.wind.enabled=boolean(o,q,"enabled",false);
            spec.wind.direction_yaw_deg=integer(o,"direction_yaw_deg",q,45,0,360);
            spec.wind.amplitude_cm=integer(o,"amplitude_cm",q,12,1,100);
            spec.wind.height_cm=integer(o,"height_cm",q,200,50,2000);
            spec.wind.ground_y_cm=integer(o,"ground_y_cm",q,0,-10000,10000);
            spec.wind.frequency_percent=integer(o,"frequency_percent",q,100,20,400);
            spec.wind.gust_percent=integer(o,"gust_percent",q,35,0,100);
            if(const auto it=o.find("profile");it!=o.end()){
                using Profile=waterengine::vfx::PlantWindProfile;
                const auto name=it->second.is_string()?std::string_view(it->second.as_string()):std::string_view{};
                if(name=="grass")spec.wind.profile=Profile::grass;
                else if(name=="crop")spec.wind.profile=Profile::crop;
                else if(name!="legacy")fail(q+".profile","expected legacy, grass or crop");
            }
        }
        if (const auto a=fx.find("ambient_particles");a!=fx.end()) {
            const auto q=p+".ambient_particles";const auto& o=object(a->second,q);
            fields(o,q,{"enabled","density_percent","color_rgb","fall_speed_percent",
                        "size_percent","wind_follow_percent","regions","quality","near_density_percent",
                        "middle_density_percent","far_density_percent","reflect_in_water"});
            spec.ambient_particles.enabled=boolean(o,q,"enabled",false);
            spec.ambient_particles.density_percent=integer(o,"density_percent",q,60,0,100);
            spec.ambient_particles.color_rgb=integer(o,"color_rgb",q,0xe8c98a,0,0xffffff);
            spec.ambient_particles.fall_speed_percent=integer(o,"fall_speed_percent",q,100,25,300);
            spec.ambient_particles.size_percent=integer(o,"size_percent",q,100,25,300);
            spec.ambient_particles.wind_follow_percent=integer(o,"wind_follow_percent",q,100,0,200);
            auto& ap=spec.ambient_particles;
            if(const auto quality=o.find("quality");quality!=o.end()){
                const auto mode=quality->second.is_string()?std::string_view(quality->second.as_string()):std::string_view{};
                if(mode=="low")ap.quality=waterengine::vfx::AmbientQuality::low;
                else if(mode=="balanced")ap.quality=waterengine::vfx::AmbientQuality::balanced;
                else if(mode=="high")ap.quality=waterengine::vfx::AmbientQuality::high;
                else fail(q+".quality","expected low, balanced or high");
            }
            ap.distance_density_percent={
                integer(o,"near_density_percent",q,100,0,100),
                integer(o,"middle_density_percent",q,82,0,100),
                integer(o,"far_density_percent",q,55,0,100)};
            ap.reflect_in_water=boolean(o,q,"reflect_in_water",false);
            if(const auto it=o.find("regions");it!=o.end()){
                if(!it->second.is_array()||it->second.as_array().empty()||
                   it->second.as_array().size()>waterengine::vfx::ambient_max_regions)
                    fail(q+".regions","expected one to four canopy regions");
                for(const auto& value:it->second.as_array()){
                    const auto w=q+".regions["+std::to_string(ap.regions.size())+"]";
                    const auto& region=object(value,w);
                    fields(region,w,{"id","seed","center_x_cm","center_z_cm","width_cm","depth_cm",
                                     "canopy_y_cm","ground_y_cm","density_percent","accumulation_ticks"});
                    const auto name=region.find("id");
                    if(name==region.end()||!name->second.is_string())fail(w+".id","required canopy region ID");
                    const std::string id(name->second.as_string());
                    if(id.empty()||id.size()>32||id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=id.npos)
                        fail(w+".id","expected 1..32 a-z, digit, hyphen or underscore characters");
                    for(const auto& prior:ap.regions)if(prior.id==id)fail(w+".id","duplicate canopy region");
                    uint32_t h=2166136261u;
                    for(const unsigned char c:id)h=(h^c)*16777619u;
                    const auto cy=integer(region,"canopy_y_cm",w,300,-100000,100000);
                    const auto gy=integer(region,"ground_y_cm",w,0,-100000,100000);
                    if(cy-gy<20 || cy-gy>3000)
                        fail(w+".canopy_y_cm","canopy must be 20 to 3000 cm above the floor");
                    ap.regions.push_back({id,waterengine::vfx::PetalRegion{
                        uint32_t(integer(region,"seed",w,int(h&0x7fffffffu),0,2147483647)),
                        integer(region,"center_x_cm",w,0,-100000,100000)*.01f,
                        integer(region,"center_z_cm",w,0,-100000,100000)*.01f,
                        integer(region,"width_cm",w,400,100,5000)*.005f,
                        integer(region,"depth_cm",w,400,100,5000)*.005f,
                        cy*.01f,gy*.01f,
                        unsigned(integer(region,"density_percent",w,100,0,100)),
                        unsigned(integer(region,"accumulation_ticks",w,480,0,3600))}});
                }
            }
        }
        if (const auto a=fx.find("gpu_debris");a!=fx.end()) {
            const auto q=p+".gpu_debris"; const auto& o=object(a->second,q);
            fields(o,q,{"enabled","seed","count","start_tick","spread_ticks","lifetime_ticks","spread_cm",
                        "speed_cm_s","size_cm","origin_x_cm","origin_y_cm","origin_z_cm","floor_cm",
                        "gravity_cm_s2","light_rgb","dark_rgb"});
            SceneGpuDebris d;
            auto& s=d.emission;
            s.enabled=boolean(o,q,"enabled",false);
            s.seed=uint32_t(integer(o,"seed",q,1,0,2147483647));
            s.count=uint32_t(integer(o,"count",q,1024,1,vfx::max_debris_particles));
            s.start_tick=uint32_t(integer(o,"start_tick",q,0,0,2147483647));
            s.spread_ticks=uint32_t(integer(o,"spread_ticks",q,12,0,vfx::max_debris_spread_ticks));
            s.lifetime_ticks=uint32_t(integer(o,"lifetime_ticks",q,240,1,vfx::max_debris_lifetime_ticks));
            s.spread_cm=integer(o,"spread_cm",q,220,1,1600);
            s.speed_cm_s=integer(o,"speed_cm_s",q,650,10,1800);
            s.size_cm=integer(o,"size_cm",q,4,1,30);
            d.origin_x_cm=integer(o,"origin_x_cm",q,0,-100000,100000);
            d.origin_y_cm=integer(o,"origin_y_cm",q,0,-100000,100000);
            d.origin_z_cm=integer(o,"origin_z_cm",q,0,-100000,100000);
            d.floor_cm=integer(o,"floor_cm",q,0,-100000,100000);
            if (d.floor_cm>d.origin_y_cm) fail(q+".floor_cm","must be at or below the emission origin");
            d.gravity_cm_s2=integer(o,"gravity_cm_s2",q,980,1,4000);
            d.light_rgb=uint32_t(integer(o,"light_rgb",q,0xd4a173,0,0xffffff));
            d.dark_rgb=uint32_t(integer(o,"dark_rgb",q,0x59453c,0,0xffffff));
            spec.gpu_debris=d;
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
        fields(v,p,{"phases","flash","ember_rgb","rain_percent","wetness_percent",
                    "rain_rgb","rain_speed_percent","rain_streak_length_percent","rain_curtain_percent"});
        SceneWeather weather;
        weather.ember_rgb=uint32_t(integer(v,"ember_rgb",p,0xff7a39,0,0xffffff));
        weather.rain_percent=integer(v,"rain_percent",p,0,0,100);
        weather.wetness_percent=integer(v,"wetness_percent",p,0,0,100);
        weather.rain_rgb=uint32_t(integer(v,"rain_rgb",p,0xb8c6d4,0,0xffffff));
        weather.rain_speed_percent=integer(v,"rain_speed_percent",p,100,40,250);
        weather.rain_streak_length_percent=integer(v,"rain_streak_length_percent",p,100,40,300);
        weather.rain_curtain_percent=integer(v,"rain_curtain_percent",p,50,0,100);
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
    const auto read_water=[&](const auto& value,const std::string& p) {
        const auto& w=object(value,p);
        fields(w,p,{"level_cm","size_cm","center_x_cm","center_z_cm","color_rgb","opacity_percent",
                    "ripple_percent","reflection_percent","reflection_scale_percent",
                    "reflection_interval_frames","wave_amplitude_cm","wave_scale_cm",
                    "flow_yaw_deg","flow_speed_percent","foam_percent","absorption_percent",
                    "reflection_clip_below_water","refraction_percent","underwater_percent","ripple_sources"});
        SceneWater water{
            integer(w,"level_cm",p,0,-100000,100000),
            integer(w,"size_cm",p,6000,500,50000),
            integer(w,"center_x_cm",p,0,-100000,100000),
            integer(w,"center_z_cm",p,0,-100000,100000),
            uint32_t(integer(w,"color_rgb",p,0x2d4a5c,0,0xffffff)),
            integer(w,"opacity_percent",p,55,5,100),
            integer(w,"ripple_percent",p,60,0,100),
            integer(w,"reflection_percent",p,60,0,100),
            integer(w,"reflection_scale_percent",p,50,25,100),
            integer(w,"reflection_interval_frames",p,1,1,4),
            integer(w,"wave_amplitude_cm",p,4,0,30),
            integer(w,"wave_scale_cm",p,300,50,5000),
            integer(w,"flow_yaw_deg",p,0,-360,360),
            integer(w,"flow_speed_percent",p,100,0,400),
            integer(w,"foam_percent",p,15,0,100),
            integer(w,"absorption_percent",p,55,0,100),
            boolean(w,p,"reflection_clip_below_water",true)};
        if (water.reflection_scale_percent!=25 && water.reflection_scale_percent!=50 &&
            water.reflection_scale_percent!=100)
            fail(p+".reflection_scale_percent","expected 25, 50 or 100");
        water.refraction_percent=integer(w,"refraction_percent",p,0,0,100);
        water.underwater_percent=integer(w,"underwater_percent",p,0,0,100);
        if (const auto it=w.find("ripple_sources");it!=w.end()) {
            const auto k=p+".ripple_sources";
            if (!it->second.is_array() || it->second.as_array().size()>scene_water_max_ripples)
                fail(k,"expected at most 8 source objects");
            for (const auto& value:it->second.as_array()) {
                const auto i=k+"["+std::to_string(water.ripple_sources.size())+"]";
                const auto& q=object(value,i);
                fields(q,i,{"x_cm","z_cm","start_tick","life_ticks","speed_cm_sec","width_cm","strength_percent"});
                auto s=SceneWaterRipple{
                    integer(q,"x_cm",i,water.center_x_cm,-100000,100000),
                    integer(q,"z_cm",i,water.center_z_cm,-100000,100000),
                    uint32_t(integer(q,"start_tick",i,0,0,216000)),
                    uint32_t(integer(q,"life_ticks",i,150,2,3600)),
                    integer(q,"speed_cm_sec",i,145,1,4000),
                    integer(q,"width_cm",i,37,2,500),
                    integer(q,"strength_percent",i,65,0,100)};
                if (!scene_water_contains(water,s.x_cm*.01,s.z_cm*.01))
                    fail(i,"ripple center must be inside its surface");
                water.ripple_sources.push_back(s);
            }
        }
        return water;
    };
    if (const auto it=values.find("water");it!=values.end())
        out.water=read_water(it->second,path+".water");
    if (const auto it=values.find("water_surfaces");it!=values.end()) {
        const auto p=path+".water_surfaces";
        if (out.water) fail(p,"specify either water or water_surfaces, not both");
        if (!it->second.is_array() || it->second.as_array().empty() ||
            it->second.as_array().size()>scene_water_max_surfaces)
            fail(p,"expected 1..3 water surfaces");
        size_t i=0;
        for (const auto& value:it->second.as_array()) {
            auto surface=read_water(value,p+"["+std::to_string(i)+"]");
            if (i++==0) out.water=std::move(surface);
            else out.additional_waters.push_back(std::move(surface));
        }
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
    if(const auto it=values.find("panorama_cycle");it!=values.end()){
        const auto p=path+".panorama_cycle";
        if(!out.day_cycle)fail(p,"requires environment.day_cycle");
        const auto& src=object(it->second,p);
        fields(src,p,{"sky","reference_yaw_degrees","blend_percent","moon_yaw_offset_degrees","moon_altitude_degrees",
                       "sun_radius_tenths","moon_radius_tenths","sun_luminance_percent","moon_luminance_percent",
                       "ambient_interval_ticks","ambient_lux"});
        PanoramaCycle sky;
        const auto file=src.find("sky");
        if(file==src.end())fail(p+".sky","required cubemap KTX1 asset");
        sky.sky=asset(file->second,p+".sky",false);
        sky.reference_yaw_degrees=integer(src,"reference_yaw_degrees",p,0,-180,180);
        sky.blend_percent=integer(src,"blend_percent",p,70,0,100);
        sky.moon_yaw_offset_degrees=integer(src,"moon_yaw_offset_degrees",p,180,-180,180);
        sky.moon_altitude_degrees=integer(src,"moon_altitude_degrees",p,28,4,75);
        sky.sun_radius_tenths=integer(src,"sun_radius_tenths",p,13,3,50);
        sky.moon_radius_tenths=integer(src,"moon_radius_tenths",p,13,3,50);
        sky.sun_luminance_percent=integer(src,"sun_luminance_percent",p,240,0,800);
        sky.moon_luminance_percent=integer(src,"moon_luminance_percent",p,135,0,500);
        sky.ambient_interval_ticks=integer(src,"ambient_interval_ticks",p,0,0,1800);
        if(sky.ambient_interval_ticks && sky.ambient_interval_ticks<60)
            fail(p+".ambient_interval_ticks","use 0 (off) or 60..1800 ticks");
        if(sky.ambient_interval_ticks && !out.pbr)fail(p+".ambient_interval_ticks","requires environment.pbr");
        if(sky.ambient_interval_ticks && (out.reflection_probe_blend_cm || !out.reflection_probes.empty() ||
                                          (out.radiance && (!out.radiance->reflections.empty() || !out.radiance->irradiance.empty()))))
            fail(p+".ambient_interval_ticks","dynamic ambient cannot supersede explicit reflection/irradiance probes");
        if(!sky.ambient_interval_ticks && src.contains("ambient_lux"))
            fail(p+".ambient_lux","requires nonzero ambient_interval_ticks");
        sky.ambient_lux=integer(src,"ambient_lux",p,10000,1,60000);
        out.panorama_cycle=std::move(sky);
    }
    if(const auto it=values.find("directional_shadows");it!=values.end()){
        const auto p=path+".directional_shadows";
        if(!out.pbr || !out.pbr->key_lux || !out.pbr->shadow_map_size)
            fail(p,"requires a PBR directional key with a shadow map");
        if(out.effects && out.effects->shadows!=SceneShadowType::pcf)
            fail(p,"requires effects.shadows=pcf");
        const auto& src=object(it->second,p);
        fields(src,p,{"stable","cascades","split_1_percent","split_2_percent","split_3_percent",
                       "near_hint_cm","normal_bias_percent","constant_bias_mm"});
        DirectionalShadowStability shadows;
        shadows.stable=boolean(src,p,"stable",true);
        shadows.cascades=integer(src,"cascades",p,2,1,4);
        int previous=0;
        constexpr int defaults[]{24,52,76};
        for(int i=0;i<3;++i){
            const auto name="split_"+std::to_string(i+1)+"_percent";
            if(i>=shadows.cascades-1 && src.contains(name))fail(p+"."+name,"unused by the requested cascade count");
            const auto split=integer(src,name.c_str(),p,defaults[i],5,95);
            if(i<shadows.cascades-1 && split<=previous+3)fail(p+"."+name,"must be at least four points beyond previous split");
            shadows.split[i]=float(split)*.01f;previous=split;
        }
        shadows.near_hint_cm=integer(src,"near_hint_cm",p,100,20,2000);
        if(out.pbr->key_shadow_far_cm && shadows.near_hint_cm>=out.pbr->key_shadow_far_cm)
            fail(p+".near_hint_cm","must precede key_shadow_far_cm");
        shadows.normal_bias_percent=integer(src,"normal_bias_percent",p,100,20,250);
        shadows.constant_bias_mm=integer(src,"constant_bias_mm",p,1,0,12);
        out.directional_shadows=shadows;
    }
    return out;
}
} // namespace waterengine::runner

