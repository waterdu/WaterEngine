#include "waterengine/config/json_ref_resolver.hpp"
#include "waterengine/config/strict_json.hpp"
#include "waterengine/config/atomic_save.hpp"
#include "waterengine/lua_host.hpp"
#include "waterengine/version.hpp"
#include "waterengine/runner/content_recipe.hpp"
#include "native_match.hpp"
#include "waterengine/runner/duel_intro.hpp"
#include "match_replay.hpp"
#include "runner_presentation.hpp"
#include "waterengine/runner/projectile_atlas.hpp"
#include "runner_radiance.hpp"
#include "author_ui_preview.hpp"
#include "waterengine/runner/render_profile.hpp"
#ifdef __ANDROID__
#include "android_window.hpp"
#endif
#ifdef WATERENGINE_RUNNER_DESKTOP
#include "runner_desktop.hpp"
#endif

#include <algorithm>
#include <charconv>
#include <chrono>
#include <thread>
#include <cmath>
#include <type_traits>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <locale>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace {
namespace fs = std::filesystem;
using waterengine::config::JsonObject;
using waterengine::config::JsonValue;

struct Game {
    std::string id;
    std::string title;
    std::string entry;
    std::string level;
    std::string module;
    std::string recipe_data;
    std::string recipe_script;
    std::string presentation;
    std::string flow;
    std::string catalog;
    std::string touch, desktop_controls, window_icon;
    int width = 0;
    int height = 0;
    bool frame_rate_overlay=false;
    waterengine::runner::RenderProfile render_profile=waterengine::runner::RenderProfile::legacy;
};

[[noreturn]] void fail(std::string field, std::string message) {
    throw std::runtime_error(std::move(field) + ": " + std::move(message));
}

const JsonValue& required(const JsonObject& object, const char* key, std::string_view prefix) {
    const auto found = object.find(key);
    if (found == object.end()) fail(std::string(prefix) + key, "required field");
    return found->second;
}

bool contains_control(std::string_view s) {
    return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
}

std::string read_string(const JsonObject& object, const char* key, size_t max_length) {
    const auto& value = required(object, key, "game.json.");
    if (!value.is_string() || value.as_string().empty() || value.as_string().size() > max_length ||
        contains_control(value.as_string())) {
        fail(std::string("game.json.") + key, "expected a non-empty string of at most " +
             std::to_string(max_length) + " bytes without control characters");
    }
    return value.as_string();
}

bool valid_id(std::string_view id) {
    return !id.empty() && std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

bool valid_relative(std::string_view path) {
    if (path.empty() || path.front() == '/' ||
        path.find_first_of("\\:<>\"|?*") != std::string_view::npos) {
        return false;
    }
    while (!path.empty()) {
        const auto slash = path.find('/');
        const auto segment = path.substr(0, slash);
        if (segment.empty() || segment.back() == '.' || segment.back() == ' ') return false;
        if (slash == std::string_view::npos) break;
        path.remove_prefix(slash + 1);
    }
    return true;
}

bool valid_lua_path(std::string_view path) {
    // The manifest chooses the Lua layout; file reads still enforce the project root.
    return path.ends_with(".lua") && valid_relative(path);
}

Game parse_game(std::string_view content) {
    JsonValue value;
    std::string field, reason;
    if (!waterengine::config::parse_strict_json(content, value, field, reason)) {
        fail("game.json " + field, reason);
    }
    if (!value.is_object()) fail("game.json", "expected an object");
    const auto& object = value.as_object();
    const auto& schema = required(object, "schema", "game.json.");
    if (!schema.is_int() || schema.as_int() != 1) fail("game.json.schema", "supported version is 1");
    if (object.contains("native_modules")) fail("game.json.native_modules", "not supported by this runner");
    Game game;
    game.id = read_string(object, "id", 64);
    if (!valid_id(game.id)) fail("game.json.id", "expected [a-z0-9_-]");
    game.title = read_string(object, "title", 128);
    game.entry = read_string(object, "entry_script", 256);
    if (!valid_lua_path(game.entry)) fail("game.json.entry_script", "expected a relative .lua path inside the project");
    if (object.contains("default_level")) {
        game.level = read_string(object, "default_level", 64);
        if (!valid_id(game.level)) fail("game.json.default_level", "expected [a-z0-9_-]");
    }
    if (object.contains("match_module")) {
        game.module = read_string(object, "match_module", 64);
        if (!valid_id(game.module)) fail("game.json.match_module", "expected a registered module ID");
    }
    if (const auto it = object.find("match_recipe"); it != object.end()) {
        if (game.module.empty() || !it->second.is_object()) {
            fail("game.json.match_recipe", "requires a native match_module and a recipe object");
        }
        const auto& recipe = it->second.as_object();
        game.recipe_data = read_string(recipe, "data", 256);
        game.recipe_script = read_string(recipe, "script", 256);
        if (recipe.size() != 2 || !valid_relative(game.recipe_data) || !game.recipe_data.ends_with(".json") ||
            !valid_lua_path(game.recipe_script)) {
            fail("game.json.match_recipe", "expected safe project-relative .json and .lua paths");
        }
    }
    if (object.contains("desktop_controls")) {
        game.desktop_controls = read_string(object, "desktop_controls", 256);
        if (!valid_relative(game.desktop_controls) || !game.desktop_controls.ends_with(".json"))
            fail("game.json.desktop_controls", "expected a project-relative JSON path");
    }
    if (object.contains("touch_layout")) {
        game.touch = read_string(object, "touch_layout", 256);
        if (!valid_relative(game.touch) || !game.touch.ends_with(".json"))
            fail("game.json.touch_layout", "expected a project-relative JSON path");
    }
    if (object.contains("match_catalog")) {
        game.catalog = read_string(object, "match_catalog", 256);
        if (!valid_relative(game.catalog) || !game.catalog.ends_with(".json"))
            fail("game.json.match_catalog", "expected a project-relative JSON path");
    }
    if (object.contains("flow_script")) {
        game.flow = read_string(object, "flow_script", 256);
        if (!valid_lua_path(game.flow)) fail("game.json.flow_script", "expected a relative .lua path inside the project");
    }
    if (object.contains("presentation")) {
        game.presentation = read_string(object, "presentation", 256);
        if (!valid_relative(game.presentation) || !game.presentation.ends_with(".json"))
            fail("game.json.presentation", "expected a project-relative JSON path");
    }
    if(const auto fps=object.find("frame_rate_overlay");fps!=object.end()) {
        if(!fps->second.is_bool()) fail("game.json.frame_rate_overlay","expected boolean");
        game.frame_rate_overlay=fps->second.as_bool();
    }
    if (object.contains("render_profile")) {
        const auto profile=waterengine::runner::parse_render_profile(read_string(object,"render_profile",40));
        if (!profile) fail("game.json.render_profile","unknown profile (expected legacy or a supported studio-*-v1 name)");
        game.render_profile=*profile;
    }
    const auto& window = required(object, "window", "game.json.");
    if (!window.is_object()) fail("game.json.window", "expected an object");
    const auto dimension = [&](const char* key) {
        const auto& v = required(window.as_object(), key, "game.json.window.");
        if (!v.is_int() || v.as_int() < 1 || v.as_int() > 8192) {
            fail(std::string("game.json.window.") + key, "expected an integer between 1 and 8192");
        }
        return static_cast<int>(v.as_int());
    };
    game.width = dimension("width");
    game.height = dimension("height");
    if (const auto icon = window.as_object().find("icon"); icon != window.as_object().end()) {
        if (!icon->second.is_string()) fail("game.json.window.icon", "expected a project-relative assets/*.ico path");
        const auto& path = icon->second.as_string();
        if (path.size() > 256 || contains_control(path) || !path.starts_with("assets/") ||
            !path.ends_with(".ico") || !valid_relative(path))
            fail("game.json.window.icon", "expected a project-relative assets/*.ico path");
        game.window_icon = path;
    }
    return game;
}

std::string read_project_file(const fs::path& root, const fs::path& relative,
                              std::string_view label, size_t limit) {
    std::error_code ec;
    const auto file = fs::canonical(root / relative, ec);
    if (ec || !fs::is_regular_file(file, ec)) fail(std::string(label), "file not found or unreadable");
    const auto [parent, child] = std::mismatch(root.begin(), root.end(), file.begin(), file.end());
    if (parent != root.end() || child == file.end()) {
        fail(std::string(label), "resolved path is outside the project");
    }
    std::ifstream input(file, std::ios::binary);
    if (!input) fail(std::string(label), "cannot open file");
    std::string content(limit + 1, '\0');
    input.read(content.data(), static_cast<std::streamsize>(content.size()));
    const auto n = static_cast<size_t>(input.gcount());
    if (input.bad()) fail(std::string(label), "read failed");
    if (n > limit) fail(std::string(label), "file exceeds size limit");
    content.resize(n);
    if (content.starts_with("\xef\xbb\xbf")) content.erase(0, 3);
    return content;
}

std::string read_project_json(const fs::path& root,const fs::path& relative,std::string_view label,size_t limit) {
    auto text=read_project_file(root,relative,label,limit);
    // The data without a candidate key follows the exact historical read path,
    // retaining byte identity for native content fingerprints.
    if(text.find(R"("$ref")")==std::string::npos && text.find(R"(\u)")==std::string::npos) return text;
    JsonValue parsed;
    std::string field,why;
    auto source=std::string_view(text);
    if(source.starts_with("\xef\xbb\xbf")) source.remove_prefix(3);
    if(!waterengine::config::parse_strict_json(source,parsed,field,why))
        fail(std::string(label)+" "+field,why);
    bool changed=false;
    if(!waterengine::config::resolve_json_refs(root, relative, parsed, why, &changed))
        fail(std::string(label),why);
    if(!changed) return text;
    text=waterengine::config::encode_json_tree(parsed);
    if(text.size()>limit) fail(std::string(label),"expanded JSON exceeds this reader's byte limit");
    return text;
}

fs::path project_file(const fs::path& root, const fs::path& relative, std::string_view label) {
    std::error_code ec;
    const auto file = fs::canonical(root / relative, ec);
    if (ec || !fs::is_regular_file(file, ec)) fail(std::string(label), "file not found or unreadable");
    const auto [parent, child] = std::mismatch(root.begin(), root.end(), file.begin(), file.end());
    if (parent != root.end() || child == file.end()) fail(std::string(label), "resolved path is outside the project");
    return file;
}

waterengine::runner::Presentation read_presentation(const fs::path& root,
                                                     std::string_view relative,
                                                                                                          const std::string& initial_level, bool native_assets) {
    using namespace waterengine::runner;
    const auto label = std::string(relative);
    const auto fail_field = [&](const std::string& field, const char* message) {
        fail(label + "." + field, message);
    };
    const auto object = [&](const JsonValue& v, const std::string& k) -> const JsonObject& {
        if (!v.is_object()) fail_field(k, "expected an object");
        return v.as_object();
    };
    const auto string = [&](const JsonValue& v, const std::string& k) -> const std::string& {
        if (!v.is_string() || v.as_string().empty() || v.as_string().size() > 256 || contains_control(v.as_string()))
            fail_field(k, "expected a non-empty string of at most 256 bytes");
        return v.as_string();
    };
    const auto asset = [&](const JsonValue& v, const std::string& k, std::string_view extension) {
        const auto& path = string(v, k);
        if (!valid_relative(path) || !path.ends_with(extension)) fail_field(k, "invalid relative asset path or extension");
        const auto file = project_file(root, fs::u8path(path), label + "." + k + " (" + path + ")");
        std::error_code ec;
        const auto size = fs::file_size(file, ec);
        if (ec || size < 12 || size > 128u * 1024u * 1024u) fail_field(k, "invalid asset size");
        return file;
    };
    const auto story_wav = [&](const JsonValue& v,const std::string& k) -> fs::path {
        const auto& path=string(v,k);
        if(!valid_relative(path)||!path.starts_with("assets/")||!path.ends_with(".wav"))
            fail_field(k,"expected a safe relative assets/… .wav path");
        std::error_code ec;
        // Unlike required short cues, a missing or unreadable long stem is
        // a silent per-track fallback. Still canonicalize existing parents
        // and reject references outside the project through symlinks.
        const auto file=fs::weakly_canonical(root/fs::u8path(path),ec);
        if(ec)return {};
        const auto [a,b]=std::mismatch(root.begin(),root.end(),file.begin(),file.end());
        if(a!=root.end()||b==file.end())fail_field(k,"resolved path is outside the project");
        return file;
    };
    const auto integer = [&](const JsonObject& obj, std::string_view key, const std::string& prefix,
                             int fallback, int min, int max) {
        const auto it = obj.find(std::string(key));
        if (it == obj.end()) return fallback;
        if (!it->second.is_int() || it->second.as_int() < min || it->second.as_int() > max)
            fail_field(prefix + "." + std::string(key), "integer outside supported range");
        return static_cast<int>(it->second.as_int());
    };
    const auto boolean = [&](const JsonObject& values, const char* key, const std::string& where, bool fallback) {
        if (const auto it = values.find(key); it != values.end()) {
            if (!it->second.is_bool()) fail_field(where + "." + key, "expected boolean");
            return it->second.as_bool();
        }
        return fallback;
    };
    const auto fields = [&](const JsonObject& values, const std::string& where,
                            std::initializer_list<std::string_view> allowed) {
        for (const auto& [name, _] : values)
            if (std::find(allowed.begin(), allowed.end(), name) == allowed.end())
                fail_field(where + "." + name, "unknown field");
    };
    const auto model = [&](const JsonObject& def, const std::string& k, ModelDefinition& m) {
        m.model = asset(required(def, "model", label + "." + k + "."), k + ".model", ".glb");
        if (const auto it = def.find("scale_percent"); it != def.end()) {
            const auto& v = it->second;
            if (!v.is_int() || v.as_int() < 1 || v.as_int() > 10000)
                fail_field(k + ".scale_percent", "expected integer 1..10000");
            m.scale_percent = static_cast<int>(v.as_int());
        }
        m.yaw_degrees = integer(def, "yaw_degrees", k, 0, -360, 360);
        m.offset_y_cm = integer(def, "offset_y_cm", k, 0, -2500, 2500);
        m.footstep_grass = boolean(def,"footstep_grass",k,false);
        if (const auto it = def.find("ground_to_bounds"); it != def.end()) {
            if (!it->second.is_bool()) fail_field(k + ".ground_to_bounds", "expected boolean");
            m.ground_to_bounds = it->second.as_bool();
        }
        if (def.contains("lod1_distance_cm") || def.contains("lod2_distance_cm")) {
            m.lod1_distance_cm = integer(def, "lod1_distance_cm", k, 5000, 1, 100000);
            m.lod2_distance_cm = integer(def, "lod2_distance_cm", k, 12000, 1, 100000);
            if (m.lod2_distance_cm <= m.lod1_distance_cm)
                fail_field(k + ".lod2_distance_cm", "must be greater than lod1_distance_cm");
        }
        if (const auto it=def.find("material_overrides");it!=def.end()) {
            const auto prefix=k+".material_overrides";
            const auto& overrides=object(it->second,prefix);
            if (overrides.size()>16) fail_field(prefix,"at most 16 material slots");
            for (const auto& [slot,value]:overrides) {
                const auto path=prefix+"."+slot;
                if (slot.empty() || slot.size()>128 || contains_control(slot))
                    fail_field(path,"expected a non-empty exact GLB material name up to 128 bytes");
                const auto& options=object(value,path);
                fields(options,path,{"seat","tint_rgb","emissive_rgb","emissive_strength_percent","translucency_percent","wetness_percent","emissive_pulse_percent","emissive_pulse_ticks","procedural_cutout_percent","skin_wrap_percent","triplanar_rock_percent","surface_class","vertex_color_percent"});
                ToonSlotOverride spec;
                if (options.contains("seat")) spec.seat=integer(options,"seat",path,1,1,2);
                if (options.contains("tint_rgb")) spec.tint_rgb=integer(options,"tint_rgb",path,0xffffff,0,0xffffff);
                if (options.contains("emissive_rgb"))
                    spec.emissive_rgb=integer(options,"emissive_rgb",path,0,0,0xffffff);
                if (options.contains("translucency_percent"))
                    spec.translucency_percent=integer(options,"translucency_percent",path,0,0,200);
                if (options.contains("wetness_percent"))
                    spec.wetness_percent=integer(options,"wetness_percent",path,0,0,200);
                if (options.contains("emissive_pulse_percent"))
                    spec.emissive_pulse_percent=integer(options,"emissive_pulse_percent",path,0,0,100);
                if (options.contains("emissive_pulse_ticks"))
                    spec.emissive_pulse_ticks=integer(options,"emissive_pulse_ticks",path,60,2,600);
                if (options.contains("procedural_cutout_percent"))
                    spec.procedural_cutout_percent=integer(options,"procedural_cutout_percent",path,0,0,100);
                if (options.contains("skin_wrap_percent"))
                    spec.skin_wrap_percent=integer(options,"skin_wrap_percent",path,0,0,100);
                if (options.contains("triplanar_rock_percent"))
                    spec.triplanar_rock_percent=integer(options,"triplanar_rock_percent",path,0,0,100);
                if (options.contains("surface_class"))
                    spec.surface_class=integer(options,"surface_class",path,0,0,3);
                if (options.contains("vertex_color_percent"))
                    spec.vertex_color_percent=integer(options,"vertex_color_percent",path,0,0,100);
                if ((spec.emissive_pulse_percent || options.contains("emissive_pulse_ticks")) &&
                    !spec.emissive_rgb)
                    fail_field(path+".emissive_pulse_percent","requires emissive_rgb");
                if (!spec.tint_rgb && !spec.emissive_rgb && !spec.translucency_percent &&
                    !spec.wetness_percent && !spec.procedural_cutout_percent &&
                    !spec.skin_wrap_percent && !spec.triplanar_rock_percent &&
                    !spec.surface_class && !spec.vertex_color_percent)
                    fail_field(path,"requires tint_rgb, emissive_rgb, translucency_percent, wetness_percent, procedural_cutout_percent, skin_wrap_percent, triplanar_rock_percent, surface_class or vertex_color_percent");
                if (!spec.emissive_rgb && options.contains("emissive_strength_percent"))
                    fail_field(path+".emissive_strength_percent","requires emissive_rgb");
                spec.emissive_strength_percent=integer(options,"emissive_strength_percent",path,100,0,500);
                m.material_overrides.emplace(slot,spec);
            }
        }
    };
    const auto text = read_project_json(root, fs::u8path(relative), label, 64 * 1024);
    JsonValue data;
    std::string field, reason;
    if (!waterengine::config::parse_strict_json(text, data, field, reason)) fail(label + " " + field, reason);
    const auto& top = object(data, "");
    const auto& schema = required(top, "schema", label + ".");
    if (!schema.is_int() || schema.as_int() != 1) fail_field("schema", "supported version is 1");
    const JsonObject empty{};
    const auto collection = [&](const char* name) -> const JsonObject& {
        if (const auto it=top.find(name);it!=top.end()) return object(it->second,name);
        if (native_assets) fail_field(name,"missing required native presentation collection");
        return empty;
    };
    Presentation p;
    if(const auto flows=top.find("flow_ribbons");flows!=top.end()){
        const auto& definitions=object(flows->second,"flow_ribbons");
        if(definitions.size()>waterengine::vfx::flow_max_presets)
            fail_field("flow_ribbons","at most 16 path presets");
        for(const auto& [id,value]:definitions){
            const auto key="flow_ribbons."+id;
            if(!waterengine::vfx::valid_flow_id(id))fail_field(key,"invalid flow ribbon preset ID");
            const auto& r=object(value,key);
            fields(r,key,{"points_cm","width_cm","rgb","pulse_rgb","opacity_percent","edge_percent",
                "glow_percent","pulse_glow_percent","speed_cm_sec","pulse_width_cm","loop","volume","local_volume"});
            waterengine::vfx::FlowRibbon d;
            const int width=integer(r,"width_cm",key,32,1,1000);
            d.rgb=integer(r,"rgb",key,d.rgb,0,0xffffff);
            d.pulse_rgb=integer(r,"pulse_rgb",key,d.pulse_rgb,0,0xffffff);
            d.opacity_percent=integer(r,"opacity_percent",key,d.opacity_percent,0,100);
            d.edge_percent=integer(r,"edge_percent",key,d.edge_percent,1,100);
            d.glow_percent=integer(r,"glow_percent",key,d.glow_percent,0,3000);
            d.pulse_glow_percent=integer(r,"pulse_glow_percent",key,d.pulse_glow_percent,0,3000);
            d.speed_cm_sec=integer(r,"speed_cm_sec",key,d.speed_cm_sec,-20000,20000);
            d.pulse_width_cm=integer(r,"pulse_width_cm",key,d.pulse_width_cm,1,10000);
            d.loop=boolean(r,"loop",key,d.loop);
            if(const auto vol=r.find("volume");vol!=r.end()){
                const auto vkey=key+".volume";
                const auto& v=object(vol->second,vkey);
                fields(v,vkey,{"enabled","layers","width_percent","opacity_percent","noise_percent"});
                d.volume.enabled=boolean(v,"enabled",vkey,true);
                d.volume.layers=integer(v,"layers",vkey,d.volume.layers,1,3);
                d.volume.width_percent=integer(v,"width_percent",vkey,d.volume.width_percent,120,400);
                d.volume.opacity_percent=integer(v,"opacity_percent",vkey,d.volume.opacity_percent,1,100);
                d.volume.noise_percent=integer(v,"noise_percent",vkey,d.volume.noise_percent,0,100);
            }
            if(const auto lv=r.find("local_volume");lv!=r.end()){
                const auto lkey=key+".local_volume";
                const auto& v=object(lv->second,lkey);
                fields(v,lkey,{"enabled","min_cm","max_cm","color_rgb","emission_percent","absorption_percent",
                    "noise_scale_percent","noise_speed_percent","steps","seed","falloff_percent","hole_percent",
                    "field","smoke_absorption_percent","self_shadow_percent",
                    "detail_erosion_percent","detail_scale_percent","detail_speed_percent",
                    "warp_percent","swirl_percent","core_power_percent"});
                auto& vol=d.local_volume;
                vol.enabled=boolean(v,"enabled",lkey,true);
                const auto vec3=[&](const char* field,std::array<int,3>& out,bool required) {
                    const auto it=v.find(field);
                    if(it==v.end()){ if(required) fail_field(lkey+"."+field,"required field"); return; }
                    if(!it->second.is_array() || it->second.as_array().size()!=3)
                        fail_field(lkey+"."+field,"expected [x_cm,y_cm,z_cm]");
                    size_t axis=0;
                    for(const auto& q:it->second.as_array()){
                        if(!q.is_int() || q.as_int()<-100000 || q.as_int()>100000)
                            fail_field(lkey+"."+field,"coordinate outside -100000..100000 cm");
                        out[axis++]=int(q.as_int());
                    }
                };
                vec3("min_cm",vol.min_cm,true);
                vec3("max_cm",vol.max_cm,true);
                vol.color_rgb=integer(v,"color_rgb",lkey,vol.color_rgb,0,0xffffff);
                vol.emission_percent=integer(v,"emission_percent",lkey,vol.emission_percent,0,4000);
                vol.absorption_percent=integer(v,"absorption_percent",lkey,vol.absorption_percent,0,400);
                vol.noise_scale_percent=integer(v,"noise_scale_percent",lkey,vol.noise_scale_percent,10,1000);
                vol.noise_speed_percent=integer(v,"noise_speed_percent",lkey,vol.noise_speed_percent,0,1000);
                vol.steps=integer(v,"steps",lkey,vol.steps,8,64);
                vol.seed=integer(v,"seed",lkey,vol.seed,0,999);
                vol.falloff_percent=integer(v,"falloff_percent",lkey,vol.falloff_percent,5,95);
                vol.hole_percent=integer(v,"hole_percent",lkey,vol.hole_percent,0,80);
                if(const auto f=v.find("field");f!=v.end()){
                    const auto fkey=lkey+".field";
                    const auto& relative=string(f->second,fkey);
                    if(!valid_relative(relative)||!relative.ends_with(".wevol"))
                        fail_field(fkey,"invalid relative .wevol asset path");
                    const auto file=project_file(root,fs::u8path(relative),label+"."+fkey+" ("+relative+")");
                    std::error_code ec;
                    const auto size=fs::file_size(file,ec);
                    if(ec||size<16||size>64u*1024u*1024u) fail_field(fkey,"invalid volume atlas size");
                    vol.field=file;
                }
                vol.smoke_absorption_percent=integer(v,"smoke_absorption_percent",lkey,vol.smoke_absorption_percent,0,400);
                vol.self_shadow_percent=integer(v,"self_shadow_percent",lkey,vol.self_shadow_percent,0,100);
                vol.detail_erosion_percent=integer(v,"detail_erosion_percent",lkey,vol.detail_erosion_percent,0,100);
                vol.detail_scale_percent=integer(v,"detail_scale_percent",lkey,vol.detail_scale_percent,25,800);
                vol.detail_speed_percent=integer(v,"detail_speed_percent",lkey,vol.detail_speed_percent,0,400);
                vol.warp_percent=integer(v,"warp_percent",lkey,vol.warp_percent,0,200);
                vol.swirl_percent=integer(v,"swirl_percent",lkey,vol.swirl_percent,0,300);
                vol.core_power_percent=integer(v,"core_power_percent",lkey,vol.core_power_percent,25,300);
                if(!vol.valid()) fail_field(lkey,"local volume bounds or parameters outside supported range");
            }
            const auto& points=required(r,"points_cm",label+"."+key+".");
            if(!points.is_array()||points.as_array().size()<2 ||
                 points.as_array().size()>waterengine::vfx::flow_max_points)
                fail_field(key+".points_cm","expected 2..128 point rows");
            for(const auto& v:points.as_array()){
                const auto at=key+".points_cm["+std::to_string(d.points.size()+1)+"]";
                if(!v.is_array() || v.as_array().size()<3 || v.as_array().size()>5)
                    fail_field(at,"expected [x_cm,y_cm,z_cm,width_cm?,opacity_percent?]");
                const auto& row=v.as_array();
                waterengine::vfx::FlowPoint point;point.width_cm=width;
                for(size_t i=0;i<row.size();++i){
                    const int lo=i<3?-100000:i==3?1:0;
                    const int hi=i<3?100000:i==3?1000:100;
                    if(!row[i].is_int()||row[i].as_int()<lo||row[i].as_int()>hi)
                        fail_field(at,"point coordinate, width or opacity outside supported integer range");
                    const auto q=int(row[i].as_int());
                    if(i<3)point.cm[i]=q;else if(i==3)point.width_cm=q;else point.opacity_percent=q;
                }
                d.points.push_back(point);
            }
            if(const auto err=waterengine::vfx::validate_flow_path(d.points);!err.empty())
                fail_field(key+".points_cm",err.data());
            p.flow_ribbons.emplace(id,std::move(d));
        }
    }
    if (const auto fonts=top.find("ui_fonts");fonts!=top.end()){
        for(const auto& [id,v]:object(fonts->second,"ui_fonts")){
            const auto k="ui_fonts."+id;
            if(p.ui_fonts.size()>=4 || id.empty() || id.size()>40 ||
               id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-")!=std::string::npos)
                fail_field(k,"expected 1..4 registered fonts with short lowercase IDs");
            const auto& path=string(v,k);
            if(!path.starts_with("assets/")||!valid_relative(path) ||
               (!path.ends_with(".ttf") && !path.ends_with(".otf")))
                fail_field(k,"expected a project .ttf/.otf asset (do not install it into Windows)");
            const auto file=project_file(root,fs::u8path(path),label+"."+k);
            std::error_code ec;
            const auto n=fs::file_size(file,ec);
            if(ec || n<12 || n>16u*1024u*1024u)fail_field(k,"font file outside the 16 MiB authored limit");
            p.ui_fonts.emplace(id,file);
        }
    }
    if (const auto images = top.find("ui_images"); images != top.end()) {
        for (const auto& [id, value] : object(images->second, "ui_images")) {
            const auto k = "ui_images." + id;
            if (p.ui_images.size() >= 64 || !waterengine::script::valid_ui_image_id(id))
                fail_field(k, "expected one of at most 64 logical image IDs");
            const auto& relative = string(value, k);
            if (!relative.starts_with("assets/")) fail_field(k, "images must be below assets/");
            const auto ext=relative.ends_with(".jpg") ? ".jpg" : relative.ends_with(".jpeg") ? ".jpeg" : ".png";
            const auto file = asset(value,k,ext);
            std::error_code ec;
            const auto size = fs::file_size(file,ec);
            if (ec || size > 8u * 1024u * 1024u) fail_field(k,"image is larger than 8 MiB");
            p.ui_images.emplace(id,file);
        }
    }
    if (const auto effects = top.find("effects"); effects != top.end()) {
        for (const auto& [id, value] : object(effects->second,"effects")) {
            const auto k = "effects." + id;
            if (!valid_id(id) || p.effects.size() >= 48) fail_field(k,"expected one of at most 48 effect IDs");
            const auto& v = object(value,k);
            fields(v,k,{"shape","rgb","rgb_end","size_cm","life_ticks","rise_cm","texture","frames","frame_ticks",
                        "scale_start_percent","scale_end_percent","alpha_start_percent","alpha_end_percent","additive",
                        "scale_curve","alpha_curve","velocity_cm","stretch","layers","soft_depth_cm","local_light"});
            EffectDefinition effect;
            effect.soft_depth_cm=integer(v,"soft_depth_cm",k,0,0,150);
            if(const auto local=v.find("local_light");local!=v.end()) {
                const auto lk=k+".local_light";
                const auto& def=object(local->second,lk);
                fields(def,lk,{"rgb","radius_cm","intensity_percent","reduced_percent"});
                auto& light=effect.local_light.emplace();
                light.rgb=uint32_t(integer(def,"rgb",lk,integer(v,"rgb",k,0xffffff,0,0xffffff),0,0xffffff));
                light.radius_cm=integer(def,"radius_cm",lk,250,10,650);
                light.intensity_percent=integer(def,"intensity_percent",lk,100,0,250);
                light.reduced_percent=integer(def,"reduced_percent",lk,32,0,100);
            }
            if (const auto shape = v.find("shape"); shape != v.end()) {
                const auto& name = string(shape->second,k + ".shape");
                if (name == "ring") effect.shape = EffectDefinition::Shape::ring;
                else if (name == "slash") effect.shape = EffectDefinition::Shape::slash;
                else if (name == "slash_triple") effect.shape = EffectDefinition::Shape::slash_triple;
                else if (name == "impact_burst") effect.shape = EffectDefinition::Shape::impact_burst;
                else if (name == "spark_spray") effect.shape = EffectDefinition::Shape::spark_spray;
                else if (name == "fragment_spray") effect.shape = EffectDefinition::Shape::fragment_spray;
                else if (name == "sprite") effect.shape = EffectDefinition::Shape::sprite;
                else if (name != "spark") fail_field(k + ".shape","expected spark, ring, slash, slash_triple, impact_burst, spark_spray, fragment_spray, or sprite");
            }
            effect.rgb = integer(v,"rgb",k,0xffffff,0,0xffffff);
            effect.rgb_end = integer(v,"rgb_end",k,int(effect.rgb),0,0xffffff);
            effect.size_cm = integer(v,"size_cm",k,100,10,500);
            effect.life_ticks = integer(v,"life_ticks",k,15,1,180);
            effect.rise_cm = integer(v,"rise_cm",k,45,-200,200);
            effect.frames = integer(v,"frames",k,1,1,8);
            effect.frame_ticks = integer(v,"frame_ticks",k,0,0,180);
            effect.scale_start = float(integer(v,"scale_start_percent",k,100,10,300)) * .01f;
            effect.scale_end = float(integer(v,"scale_end_percent",k,100,10,300)) * .01f;
            effect.alpha_start = float(integer(v,"alpha_start_percent",k,100,0,100)) * .01f;
            effect.alpha_end = float(integer(v,"alpha_end_percent",k,0,0,100)) * .01f;
            effect.additive = boolean(v,"additive",k,true);
            const auto read_curve = [&](const char* key, int lo, int hi, std::vector<int>& out) {
                const auto it = v.find(key);
                if (it == v.end()) return;
                const auto& arr = it->second;
                if (!arr.is_array() || arr.as_array().size() < 2 || arr.as_array().size() > 8)
                    fail_field(k + "." + key, "expected an array of 2..8 integers");
                for (const auto& x : arr.as_array()) {
                    if (!x.is_int() || x.as_int() < lo || x.as_int() > hi)
                        fail_field(k + "." + key, "curve value outside supported range");
                    out.push_back(int(x.as_int()));
                }
            };
            read_curve("scale_curve", 10, 300, effect.scale_curve);
            read_curve("alpha_curve", 0, 100, effect.alpha_curve);
            if (const auto it = v.find("velocity_cm"); it != v.end()) {
                if (!it->second.is_array() || it->second.as_array().size() != 3)
                    fail_field(k + ".velocity_cm", "expected [x,y,z] integers");
                for (size_t c = 0; c < 3; ++c) {
                    const auto& x = it->second.as_array()[c];
                    if (!x.is_int() || x.as_int() < -2000 || x.as_int() > 2000)
                        fail_field(k + ".velocity_cm", "velocity outside -2000..2000 cm/s");
                    effect.velocity_cm[c] = int(x.as_int());
                }
            }
            effect.stretch = boolean(v,"stretch",k,false);
            if (const auto it = v.find("layers"); it != v.end()) {
                if (!it->second.is_array() || it->second.as_array().empty() || it->second.as_array().size() > 5)
                    fail_field(k + ".layers", "expected an array of 1..5 effect layers");
                for (size_t li = 0; li < it->second.as_array().size(); ++li) {
                    const auto lk = k + ".layers[" + std::to_string(li) + "]";
                    const auto& lv = object(it->second.as_array()[li], lk);
                    fields(lv,lk,{"effect","delay_ticks","scale_percent","opacity_percent","offset_cm","yaw_degrees"});
                    EffectLayer layer;
                    layer.effect = string(required(lv,"effect",lk + "."), lk + ".effect");
                    if (!valid_id(layer.effect)) fail_field(lk + ".effect", "invalid effect reference");
                    layer.delay_ticks = integer(lv,"delay_ticks",lk,0,0,180);
                    layer.scale_percent = integer(lv,"scale_percent",lk,100,10,300);
                    layer.opacity_percent = integer(lv,"opacity_percent",lk,100,0,100);
                    layer.yaw_degrees = integer(lv,"yaw_degrees",lk,0,-360,360);
                    if (const auto o = lv.find("offset_cm"); o != lv.end()) {
                        if (!o->second.is_array() || o->second.as_array().size() != 3)
                            fail_field(lk + ".offset_cm", "expected [x,y,z] integers");
                        for (size_t c = 0; c < 3; ++c) {
                            const auto& x = o->second.as_array()[c];
                            if (!x.is_int() || x.as_int() < -500 || x.as_int() > 500)
                                fail_field(lk + ".offset_cm", "offset outside -500..500 cm");
                            layer.offset_cm[c] = int(x.as_int());
                        }
                    }
                    effect.layers.push_back(std::move(layer));
                }
            }
            if (effect.shape == EffectDefinition::Shape::sprite) {
                if (v.find("texture") == v.end()) fail_field(k + ".texture","sprite effects require a texture");
                effect.texture = asset(v.at("texture"),k + ".texture",".png");
            } else if (v.find("texture") != v.end()) {
                fail_field(k + ".texture","texture is only valid for shape sprite");
            }
            p.effects.emplace(id,effect);
        }
        // Resolve layer references after every effect exists and reject cycles / deep stacks.
        for (const auto& [id, effect] : p.effects) {
            for (const auto& layer : effect.layers) {
                if (!p.effects.contains(layer.effect))
                    fail_field("effects." + id + ".layers", "unknown effect reference");
                if (layer.effect == id)
                    fail_field("effects." + id + ".layers", "effect cannot layer itself");
            }
            const auto visit = [&](auto&& self, const std::string& current, int depth) -> void {
                if (depth > 3) fail_field("effects." + id + ".layers", "effect layer stack is too deep");
                for (const auto& layer : p.effects.at(current).layers) {
                    if (layer.effect == id)
                        fail_field("effects." + id + ".layers", "effect layer cycle");
                    self(self, layer.effect, depth + 1);
                }
            };
            visit(visit, id, 0);
        }
    }
    if (const auto markers = top.find("seat_marker_rgb"); markers != top.end()) {
        const auto& v = object(markers->second,"seat_marker_rgb");
        fields(v,"seat_marker_rgb",{"p1","p2"});
        p.seat_marker_rgb = std::array<uint32_t,2>{
            uint32_t(integer(v,"p1","seat_marker_rgb",0x42d8ff,0,0xffffff)),
            uint32_t(integer(v,"p2","seat_marker_rgb",0xffa758,0,0xffffff))
        };
    }
    for (const auto& [key, val] : collection("audio")) {
        if (!valid_id(key) || key.size() > 64) fail_field("audio." + key, "expected a cue ID");
        if (p.audio.size() >= 128) fail_field("audio", "at most 128 cues are allowed");
        p.audio.emplace(key, asset(val, "audio." + key, ".wav"));
    }
    if (const auto it=top.find("menu_bgm");it!=top.end()) {
        p.menu_bgm=string(it->second,"menu_bgm");
        if (!p.audio.contains(p.menu_bgm)) fail_field("menu_bgm","unknown audio cue");
    }
    if (const auto it=top.find("menu_bgm_intro");it!=top.end()) {
        p.menu_bgm_intro=string(it->second,"menu_bgm_intro");
        if (p.menu_bgm.empty() || !p.audio.contains(p.menu_bgm_intro))
            fail_field("menu_bgm_intro","requires a looping menu_bgm and a registered intro cue");
    }
    p.confirmed_contact_feedback=boolean(top,"confirmed_contact_feedback","presentation",false);
    if(const auto clash=top.find("melee_clash_feedback");clash!=top.end()) {
        constexpr auto key="melee_clash_feedback";
        const auto& v=object(clash->second,key);
        fields(v,key,{"audio","gain_percent","reduced_flash"});
        auto& profile=p.melee_clash_feedback.emplace();
        profile.gain_percent=integer(v,"gain_percent",key,70,0,100);
        profile.reduced_flash=boolean(v,"reduced_flash",key,false);
        if(const auto it=v.find("audio");it!=v.end()) {
            profile.audio=string(it->second,"melee_clash_feedback.audio");
            if(!p.audio.contains(profile.audio)) fail_field("melee_clash_feedback.audio","unregistered audio cue");
        }
    }
    if (const auto declaration=top.find("declaration_dim");declaration!=top.end()) {
        const auto& v=object(declaration->second,"declaration_dim");
        fields(v,"declaration_dim",{"enabled","percent","duration_ticks"});
        p.declaration_dim=Presentation::DeclarationDim{
            integer(v,"percent","declaration_dim",18,5,28),
            integer(v,"duration_ticks","declaration_dim",12,6,24),
            boolean(v,"enabled","declaration_dim",true)};
    }
    const auto read_feedback = [&](const auto& entries,const std::string& field,auto set) {
        for (const auto& [name,value]:object(entries,field)) {
            const auto key=field+"."+name;
            unsigned id=0;
            if (name=="hit") id=WE_PRESENT_EVENT_HIT;
            else if (name=="block") id=WE_PRESENT_EVENT_BLOCK;
            else if (name=="graze") id=WE_PRESENT_EVENT_GRAZE;
            else fail_field(key,"expected a hit, block, or graze mapping");
            const auto& v=object(value,key);
            fields(v,key,{"effect","audio","gain_percent","socket","socket_actor","strength",
                          "shake_amplitude_milli","shake_duration_ms","flash_rgb",
                          "flash_alpha_percent","flash_duration_ms","chromatic_shift_percent",
                          "lens_distortion_percent","post_duration_ms","hit_stop_extra_frames",
                          "impact_particle_speed_percent","impact_slow_ms"});
            waterengine::runner::CombatFeedback out;
            out.shake_amplitude_milli=integer(v,"shake_amplitude_milli",key,350,0,2000);
            out.shake_duration_ms=integer(v,"shake_duration_ms",key,120,0,800);
            out.flash_rgb=uint32_t(integer(v,"flash_rgb",key,0xffffff,0,0xffffff));
            out.flash_alpha_percent=integer(v,"flash_alpha_percent",key,14,0,100);
            out.flash_duration_ms=integer(v,"flash_duration_ms",key,80,0,800);
            out.chromatic_shift_percent=integer(v,"chromatic_shift_percent",key,55,0,100);
            out.lens_distortion_percent=integer(v,"lens_distortion_percent",key,-22,-100,100);
            out.post_duration_ms=integer(v,"post_duration_ms",key,120,0,800);
            out.hit_stop_extra_frames=integer(v,"hit_stop_extra_frames",key,0,0,12);
            out.impact_particle_speed_percent=integer(v,"impact_particle_speed_percent",key,12,10,300);
            out.impact_slow_ms=integer(v,"impact_slow_ms",key,80,0,800);
            if (const auto effect=v.find("effect");effect!=v.end()) {
                out.effect=string(effect->second,key+".effect");
                if (!p.effects.contains(out.effect)) fail_field(key+".effect","unregistered effect cue");
            }
            if (const auto audio=v.find("audio");audio!=v.end()) {
                out.audio=string(audio->second,key+".audio");
                if (!p.audio.contains(out.audio)) fail_field(key+".audio","unregistered audio cue");
            }
            if (const auto node=v.find("socket");node!=v.end()) {
                out.socket=string(node->second,key+".socket");
                if (out.effect.empty() || out.socket.empty() || out.socket.size()>128 ||
                    std::any_of(out.socket.begin(),out.socket.end(),[](unsigned char c){return c<32 || c==127;}))
                    fail_field(key+".socket","expected a nonempty GLB node name and registered effect");
            }
            if (const auto actor=v.find("socket_actor");actor!=v.end()) {
                const auto who=string(actor->second,key+".socket_actor");
                if (out.socket.empty() || (who!="source" && who!="target"))
                    fail_field(key+".socket_actor","requires socket and either source or target");
                out.source_socket=who=="source";
            }
            out.gain_percent=integer(v,"gain_percent",key,80,0,100);
            out.gain_authored=v.contains("gain_percent");
            if(const auto value=v.find("strength");value!=v.end()) {
                const auto& name=string(value->second,key+".strength");
                if(name=="light") out.strength=0;
                else if(name=="medium") out.strength=1;
                else if(name=="heavy") out.strength=2;
                else fail_field(key+".strength","expected light, medium or heavy");
            }
            set(id,std::move(out));
        }
    };
    if (const auto top_feedback=top.find("combat_feedback");top_feedback!=top.end()) {
        read_feedback(top_feedback->second,"combat_feedback",[&](unsigned id,auto entry) {
            p.combat_feedback[id]=std::move(entry);
        });
    }
    for (const auto& [key, val] : collection("levels")) {
        const auto k = "levels." + key;
        if (!valid_id(key) || key.size() > 64) fail_field(k, "expected level ID");
        const auto& v = object(val, k);
        auto& l = p.levels[key];
        model(v, k, l);
        if(const auto authored=v.find("plate_show");authored!=v.end()){
            const auto read_pack=[&](const fs::path& p,const std::string& key) {
                const auto text=read_project_file(root,p.lexically_relative(root),label+"."+key,8192);
                JsonValue parsed; std::string error,reason;
                if(!waterengine::config::parse_strict_json(text,parsed,error,reason))fail(label+"."+key+" "+error,reason);
                return parsed;
            };
            const auto sibling=[&](const fs::path& pack,const std::string& leaf,const std::string& key,std::string_view ext) {
                if(!valid_relative(leaf)||!leaf.ends_with(ext)||leaf.find_first_of("/\\")!=std::string::npos)
                    fail_field(key,"expected a compatible image basename next to the plate descriptor");
                const auto p=project_file(root,(pack.parent_path()/fs::u8path(leaf)).lexically_relative(root),label+"."+key);
                std::error_code er;
                const auto bytes=fs::file_size(p,er);
                if(er||bytes<33||bytes>64u*1024u*1024u)fail_field(key,"invalid plate PNG file size");
                return p;
            };
            l.plate_show=parse_plate_show(authored->second,k+".plate_show",object,fields,integer,string,
                fail_field,asset,read_pack,sibling);
        }
        if(const auto cards=v.find("world_cards");cards!=v.end()){
            if(l.plate_show||!v.contains("show_timeline"))
                fail_field(k+".world_cards","requires a 3D authored show timeline without plate_show");
            const auto read_cards=[&](const fs::path& p,const std::string& key){
                const auto input=read_project_file(root,p.lexically_relative(root),label+"."+key,512u*1024u);
                JsonValue parsed;std::string error,reason;
                if(!waterengine::config::parse_strict_json(input,parsed,error,reason))fail(label+"."+key+" "+error,reason);
                return parsed;
            };
            l.world_cards=parse_world_cards(cards->second,k+".world_cards",object,fields,integer,boolean,string,fail_field,asset,read_cards);
        }
        if(const auto clouds=v.find("cloud_sea");clouds!=v.end()){
            if(l.plate_show||!v.contains("show_timeline"))
                fail_field(k+".cloud_sea","requires a 3D authored show timeline without plate_show");
            const auto night_png=[&](const JsonValue& raw,const std::string& key)->fs::path {
                const auto& path=string(raw,key);
                if(!valid_relative(path)||!path.starts_with("assets/")||!path.ends_with(".png"))
                    fail_field(key,"expected a safe relative assets/ path to a PNG");
                std::error_code ec;
                const auto file=fs::weakly_canonical(root/fs::u8path(path),ec);
                if(ec)return {};
                const auto [a,b]=std::mismatch(root.begin(),root.end(),file.begin(),file.end());
                if(a!=root.end()||b==file.end())fail_field(key,"resolved path is outside the project");
                return file;
            };
            l.cloud_sea=parse_cloud_sea(clouds->second,k+".cloud_sea",object,fields,integer,boolean,string,fail_field,night_png);
        }
        if(const auto style=v.find("style_front");style!=v.end()){
            if(l.plate_show||!v.contains("show_timeline"))
                fail_field(k+".style_front","requires a 3D authored show timeline without plate_show");
            l.style_front=parse_style_front(style->second,k+".style_front",object,fields,integer,boolean,string,fail_field);
        }
        if(const auto authored=v.find("show_timeline");authored!=v.end())
            l.show_timeline=parse_cinema_show(authored->second,k+".show_timeline",object,fields,
                integer,boolean,string,fail_field,l.world_cards.has_value()||l.cloud_sea.has_value()||l.style_front.has_value());
        if(l.style_front&&l.show_timeline){
            const auto& style=*l.style_front;
            if(style.enabled){
                for(unsigned i=0;i<style.fronts;++i)if(style.f[i].key[style.f[i].count-1].tick>l.show_timeline->duration)
                    fail_field(k+".style_front.fronts","authored front key exceeds show duration");
            }
        }
        if(l.cloud_sea&&l.cloud_sea->enabled&&(l.cloud_sea->layer.opacity>0.0||!l.cloud_sea->fog.empty())&&
           l.show_timeline&&l.show_timeline->world_far_m<l.cloud_sea->layer.outer_radius_m)
            fail_field(k+".show_timeline.world_far_m","must reach cloud_sea.outer_radius_m when cloud sea is enabled");
        if(const auto authored=v.find("show_audio");authored!=v.end()){
            if(!l.show_timeline)fail_field(k+".show_audio","requires show_timeline");
            if(v.contains("show_audio_v2"))fail_field(k+".show_audio_v2","do not combine show_audio and show_audio_v2");
            l.show_audio=parse_story_audio(authored->second,k+".show_audio",l.show_timeline->duration,
                object,fields,integer,string,story_wav,fail_field);
        }else if(const auto authored_v2=v.find("show_audio_v2");authored_v2!=v.end()){
            if(!l.show_timeline)fail_field(k+".show_audio_v2","requires show_timeline");
            l.show_audio=parse_story_audio_v2(authored_v2->second,k+".show_audio_v2",l.show_timeline->duration,
                object,fields,integer,string,story_wav,fail_field);
        }
        if (const auto it=v.find("show_footsteps");it!=v.end()){
            namespace stepfx=waterengine::vfx::footsteps;
            const auto fkey=k+".show_footsteps";
            const auto& f=object(it->second,fkey);
            fields(f,fkey,{"enabled","dust","trample","stamps","events","dust_rgb","stamp_rgb","quality_percent","wind_follow_percent"});
            waterengine::runner::ShowFootsteps track;
            track.enabled=boolean(f,"enabled",fkey,true);
            track.dust=boolean(f,"dust",fkey,true);
            track.trample=boolean(f,"trample",fkey,true);
            track.stamps=boolean(f,"stamps",fkey,true);
            track.dust_rgb=integer(f,"dust_rgb",fkey,track.dust_rgb,0,0xffffff);
            track.stamp_rgb=integer(f,"stamp_rgb",fkey,track.stamp_rgb,0,0xffffff);
            track.quality_percent=integer(f,"quality_percent",fkey,100,10,100);
            track.wind_follow_percent=integer(f,"wind_follow_percent",fkey,65,0,200);
            if(track.enabled && !l.show_timeline)fail_field(fkey,"requires show_timeline");
            if(const auto evs=f.find("events");evs!=f.end()){
                const auto& list=evs->second;
                if(!list.is_array() || list.as_array().size()>stepfx::max_events)
                    fail_field(fkey+".events","expected array of at most 4096 events");
                for(const auto& row:list.as_array()){
                    const auto ek=fkey+".events["+std::to_string(track.events.size()+1)+"]";
                    const auto& v=object(row,ek);
                    fields(v,ek,{"id","tick","position_cm","yaw_deg","pitch_deg","roll_deg","strength_percent","shape","dust","trample","stamp"});
                    stepfx::Event e;
                    e.id=integer(v,"id",ek,0,1,65535);
                    e.tick=integer(v,"tick",ek,-1,0,l.show_timeline?int(l.show_timeline->duration):int(stepfx::max_tick));
                    const auto& p=required(v,"position_cm",ek+".");
                    if(!p.is_array()||p.as_array().size()!=3)fail_field(ek+".position_cm","expected [x,y,z] in centimeters");
                    for(size_t i=0;i<3;++i){
                        const auto& x=p.as_array()[i];
                        if(!x.is_int()||x.as_int()<-100000||x.as_int()>100000)
                            fail_field(ek+".position_cm","expected bounded integer centimeters");
                        e.cm[i]=static_cast<int32_t>(x.as_int());
                    }
                    e.yaw_deg=integer(v,"yaw_deg",ek,0,-360,360);
                    e.pitch_deg=int16_t(integer(v,"pitch_deg",ek,0,-45,45));
                    e.roll_deg=int16_t(integer(v,"roll_deg",ek,0,-45,45));
                    e.strength=uint16_t(integer(v,"strength_percent",ek,100,1,100));
                    if(const auto shape=v.find("shape");shape!=v.end()){
                        const auto& key=string(shape->second,ek+".shape");
                        if(key=="hoof")e.shape=stepfx::Shape::hoof;
                        else if(key!="shoe")fail_field(ek+".shape","expected shoe or hoof");
                    }
                    e.components=uint8_t((boolean(v,"dust",ek,true)?stepfx::dust:0)|
                        (boolean(v,"trample",ek,true)?stepfx::grass:0)|
                        (boolean(v,"stamp",ek,true)?stepfx::stamp:0));
                    if(!stepfx::valid(e))fail_field(ek,"event ID, tick or channels are outside the contract");
                    track.events.push_back(e);
                }
            }
            if(track.enabled && track.events.empty())fail_field(fkey+".events","enabled track needs at least one event");
            if(!stepfx::valid(track.events))fail_field(fkey+".events","must be strictly ordered by (tick,id)");
            l.show_footsteps=std::move(track);
        }
        if (const auto entry=v.find("projectile_surfaces");entry!=v.end()) {
            const auto key=k+".projectile_surfaces";
            const auto& config=object(entry->second,key);
            fields(config,key,{"enabled","faces"});
            l.projectile_surfaces_enabled=boolean(config,"enabled",key,true);
            const auto& faces=required(config,"faces",label+"."+key+".");
            if(!faces.is_array()||faces.as_array().empty()||faces.as_array().size()>projectile_surface_limit)
                fail_field(key+".faces","expected 1..8 bounded author surface faces");
            for(const auto& item:faces.as_array()) {
                const auto tag=key+".faces["+std::to_string(l.projectile_surfaces.size()+1)+"]";
                const auto& f=object(item,tag);
                fields(f,tag,{"axis","normal","min_cm","max_cm","material","cross_effect","skim_effect","audio","gain_percent"});
                ProjectileSurfaceVisual v;
                const auto name=string(required(f,"axis",tag+"."),tag+".axis");
                if(name!="x"&&name!="y"&&name!="z") fail_field(tag+".axis","expected x, y, or z");
                v.face.axis=uint8_t(name[0]-'x');
                v.face.normal=int8_t(integer(f,"normal",tag,1,-1,1));
                if(!v.face.normal) fail_field(tag+".normal","expected -1 or 1");
                const auto coords=[&](const char* field) {
                    const auto& value=required(f,field,tag+".");
                    if(!value.is_array()||value.as_array().size()!=3)
                        fail_field(tag+"."+field,"expected xyz integer centimetres");
                    SurfacePoint out{};
                    for(unsigned i=0;i<3;++i) {
                        const auto& n=value.as_array()[i];
                        if(!n.is_int()||n.as_int() < -40000||n.as_int()>40000)
                            fail_field(tag+"."+field,"centimetres must be integers in -40000..40000");
                        out[i]=int32_t(n.as_int())*60;
                    }
                    return out;
                };
                v.face.lo=coords("min_cm");v.face.hi=coords("max_cm");
                for(unsigned i=0;i<3;++i)
                    if(i==v.face.axis ? v.face.lo[i]!=v.face.hi[i] : v.face.lo[i]>=v.face.hi[i])
                        fail_field(tag,"expected a zero normal-axis extent and positive tangential extents");
                v.material=string(required(f,"material",tag+"."),tag+".material");
                if(!valid_id(v.material)||v.material.size()>32) fail_field(tag+".material","expected a short material ID");
                const auto cue=[&](const char* field,const auto& bank) {
                    if(const auto it=f.find(field);it!=f.end()) {
                        const auto& id=string(it->second,tag+"."+field);
                        if(!bank.contains(id)) fail_field(tag+"."+field,"unknown presentation cue");
                        return std::string(id);
                    }
                    return std::string{};
                };
                v.cross_effect=cue("cross_effect",p.effects);
                v.skim_effect=cue("skim_effect",p.effects);
                if(v.cross_effect.empty()&&v.skim_effect.empty()) fail_field(tag,"author at least one cue");
                if(!v.skim_effect.empty()&&(v.face.axis!=1||v.face.normal!=1))
                    fail_field(tag+".skim_effect","near-floor skim requires an upward horizontal face");
                v.audio=cue("audio",p.audio);
                v.gain_percent=integer(f,"gain_percent",tag,65,0,100);
                l.projectile_surfaces.push_back(std::move(v));
            }
        }
        if(const auto clip=v.find("ambient_animation");clip!=v.end())
            l.ambient_animation=string(clip->second,k+".ambient_animation");
        if (const auto it=v.find("preview_camera");it!=v.end()) {
            const auto key=k+".preview_camera";
            const auto& pc=object(it->second,key);
            fields(pc,key,{"eye_cm","target_cm","fov_degrees"});
            const auto xyz=[&](const char* name) {
                const auto path=key+"."+name;
                const auto& value=required(pc,name,label+"."+key+".");
                if (!value.is_array() || value.as_array().size()!=3)
                    fail_field(path,"expected three integer centimetre coordinates");
                std::array<int,3> result{};
                for (std::size_t i=0;i<result.size();++i) {
                    const auto& axis=value.as_array()[i];
                    if (!axis.is_int() || axis.as_int() < -40000 || axis.as_int() > 40000)
                        fail_field(path,"coordinates must be integers within -40000..40000 cm");
                    result[i]=static_cast<int>(axis.as_int());
                }
                return result;
            };
            LevelPreviewCamera shot{xyz("eye_cm"),xyz("target_cm"),integer(pc,"fov_degrees",key,50,20,85)};
            if (shot.eye_cm[0]==shot.target_cm[0] && shot.eye_cm[2]==shot.target_cm[2])
                fail_field(key,"eye and target require a horizontal separation");
            l.preview_camera=shot;
        }
        if (const auto it = v.find("camera"); it != v.end()) {
            const auto& c = object(it->second, k + ".camera");
            const auto lab = k + ".camera";
            fields(c,lab,{"fov_degrees","minimum_distance_cm","maximum_distance_cm","focus_height_cm","seat_follow",
                          "rise_percent","fit_actors","horizontal_margin_percent","vertical_margin_percent",
                          "motion_headroom_cm","extra_actor_radius_cm","follow_percent","wall_margin_cm","occlusion"});
            BattleCamera camera;
            camera.fov_degrees = integer(c,"fov_degrees",lab,58,25,90);
            camera.minimum_distance_cm = integer(c,"minimum_distance_cm",lab,580,150,8000);
            camera.maximum_distance_cm = integer(c,"maximum_distance_cm",lab,2600,camera.minimum_distance_cm,15000);
            if (camera.maximum_distance_cm < camera.minimum_distance_cm) fail_field(lab, "maximum distance below minimum");
            camera.focus_height_cm = integer(c,"focus_height_cm",lab,155,30,800);
            camera.rise_percent = integer(c,"rise_percent",lab,48,15,180);
            camera.fit_actors = boolean(c,"fit_actors",lab,false);
            camera.horizontal_margin_percent = integer(c,"horizontal_margin_percent",lab,9,0,30);
            camera.vertical_margin_percent = integer(c,"vertical_margin_percent",lab,12,0,30);
            camera.motion_headroom_cm = integer(c,"motion_headroom_cm",lab,35,0,500);
            camera.extra_actor_radius_cm = integer(c,"extra_actor_radius_cm",lab,30,0,500);
            camera.follow_percent = integer(c,"follow_percent",lab,22,1,100);
            camera.wall_margin_cm = integer(c,"wall_margin_cm",lab,65,0,400);
            if (const auto entry=c.find("seat_follow");entry!=c.end()) {
                const auto key=lab+".seat_follow";
                const auto& f=object(entry->second,key);
                fields(f,key,{"seat","anchor_height_mm","distance_cm","near_clip_cm","shoulder_cm","side_percent",
                    "arm_cm","free_shoulder_cm","free_side_percent","free_arm_cm","visual_yaw_deg","visual_pitch_deg",
                    "close_blend_cm","initial_pitch_deg","lock_freeze_cm","lock_ramp_end_cm","lock_speed_deg",
                    "lock_smooth_ms","transition_deg_per_second","look_millideg_per_px","zoom_step_cm","max_zoom_notches","zoom_smooth_ms",
                    "max_look_delta","manual_grace_ms","mode_blend_ms","pitch_min_deg","pitch_max_deg",
                    "free_pitch_min_deg","free_pitch_max_deg","auto_lock","hold_manual_until_activity","keep_observation_on_melee",
                    "zoom_enters_observation","invert_mouse_y","min_eye_y_cm","max_eye_y_cm",
                    "interpolate_position","surface_probe"});
                if (camera.fit_actors) fail_field(key,"seat_follow and fit_actors are mutually exclusive");
                waterengine::runner::SeatFollowConfig spec;
                const auto num=[&](const char* name,int defaults,int lo,int hi) {
                    return integer(f,name,key,defaults,lo,hi);
                };
                spec.seat=unsigned(num("seat",1,1,2));
                spec.height=num("anchor_height_mm",camera.focus_height_cm*10,0,8000)*.001;
                spec.min_distance=camera.minimum_distance_cm*.01;
                spec.max_distance=camera.maximum_distance_cm*.01;
                spec.distance=num("distance_cm",std::clamp(500,camera.minimum_distance_cm,camera.maximum_distance_cm),
                    camera.minimum_distance_cm,camera.maximum_distance_cm)*.01;
                spec.near_clip=num("near_clip_cm",10,2,100)*.01;
                spec.shoulder=num("shoulder_cm",100,0,600)*.01;
                spec.side=num("side_percent",65,0,100)*.01;
                spec.arm=num("arm_cm",0,-350,350)*.01;
                spec.free_shoulder=num("free_shoulder_cm",50,0,600)*.01;
                spec.free_side=num("free_side_percent",60,0,100)*.01;
                spec.free_arm=num("free_arm_cm",0,-350,350)*.01;
                spec.visual_yaw=num("visual_yaw_deg",0,-90,90);
                spec.visual_pitch=num("visual_pitch_deg",0,-45,45);
                spec.close_blend_distance=num("close_blend_cm",std::min(camera.maximum_distance_cm,camera.minimum_distance_cm+150),
                    camera.minimum_distance_cm,camera.maximum_distance_cm)*.01;
                spec.initial_pitch=num("initial_pitch_deg",0,-85,89);
                spec.lock_freeze=num("lock_freeze_cm",150,0,2500)*.01;
                spec.lock_ramp_end=num("lock_ramp_end_cm",std::max(300,int(spec.lock_freeze*100)+1),0,4000)*.01;
                if (spec.lock_ramp_end<=spec.lock_freeze) fail_field(key,"lock_ramp_end_cm must exceed lock_freeze_cm");
                spec.lock_speed=num("lock_speed_deg",360,1,1000);
                spec.lock_smooth=num("lock_smooth_ms",120,1,5000)*.001;
                spec.transition_speed=num("transition_deg_per_second",75,1,720);
                spec.sensitivity=num("look_millideg_per_px",200,1,4000)*.001;
                spec.zoom_step=num("zoom_step_cm",50,1,150)*.01;
                spec.zoom_smooth_seconds=num("zoom_smooth_ms",0,0,500)*.001;
                spec.max_notches=num("max_zoom_notches",3,1,10);
                spec.max_look_delta=num("max_look_delta",400,10,2000);
                spec.grace=num("manual_grace_ms",1200,0,6000)*.001;
                spec.mode_blend=num("mode_blend_ms",350,1,3000)*.001;
                spec.pitch_min=num("pitch_min_deg",-25,-89,89);
                spec.pitch_max=num("pitch_max_deg",45,-89,90);
                spec.free_pitch_min=num("free_pitch_min_deg",-55,-89,89);
                spec.free_pitch_max=num("free_pitch_max_deg",89,-89,90);
                if (spec.pitch_min>spec.pitch_max || spec.free_pitch_min>spec.free_pitch_max)
                    fail_field(key,"pitch minima must not exceed maxima");
                spec.auto_lock=boolean(f,"auto_lock",key,true);
                spec.hold_manual_until_activity=boolean(f,"hold_manual_until_activity",key,false);
                spec.keep_observation_on_melee=boolean(f,"keep_observation_on_melee",key,false);
                spec.zoom_enters_observation=boolean(f,"zoom_enters_observation",key,true);
                spec.invert_mouse_y=boolean(f,"invert_mouse_y",key,false);
                if (f.contains("min_eye_y_cm")) spec.min_eye_y=num("min_eye_y_cm",0,-100000,100000)*.01;
                if (f.contains("max_eye_y_cm")) spec.max_eye_y=num("max_eye_y_cm",0,-100000,100000)*.01;
                if (spec.min_eye_y && spec.max_eye_y && *spec.min_eye_y>=*spec.max_eye_y)
                    fail_field(key,"min_eye_y_cm must be less than max_eye_y_cm");
                camera.interpolate_position=boolean(f,"interpolate_position",key,false);
                if (const auto found=f.find("surface_probe");found!=f.end()) {
                    const auto section=key+".surface_probe";
                    const auto& probe=object(found->second,section);
                    fields(probe,section,{"level_manifest","units_per_metre","ground_mask","ceiling_mask"});
                    const auto path=probe.find("level_manifest");
                    if (path==probe.end()) fail_field(section+".level_manifest","required field");
                    const auto source=string(path->second,section+".level_manifest");
                    if (!valid_relative(source) || !source.ends_with(".json"))
                        fail_field(section+".level_manifest","expected project-root relative JSON");
                    if (spec.min_eye_y || spec.max_eye_y) fail_field(section,"cannot combine surface probe and eye planes");
                    SeatFollowSurface surface;
                    waterengine::level::ManifestError err;
                    if (!waterengine::level::parse_level_manifest(read_project_json(root,fs::u8path(source),
                            section+".level_manifest",1024*1024),surface.world,err))
                        fail(label+"."+section+".level_manifest",err.field+": "+err.reason);
                    if (k!="levels."+surface.world.id) fail_field(section+".level_manifest","level ID mismatch");
                    surface.units_per_metre=integer(probe,"units_per_metre",section,100,1,10000);
                    surface.ground_mask=std::uint32_t(integer(probe,"ground_mask",section,0,0,2147483647));
                    surface.ceiling_mask=std::uint32_t(integer(probe,"ceiling_mask",section,0,0,2147483647));
                    const auto known=[&](std::uint32_t mask) {
                        return !mask || std::any_of(surface.world.colliders.begin(),surface.world.colliders.end(),
                                                   [mask](const auto& item) {return (item.layer_mask&mask)!=0;});
                    };
                    if (!(surface.ground_mask || surface.ceiling_mask) ||
                            !known(surface.ground_mask) || !known(surface.ceiling_mask))
                        fail_field(section,"requires a nonzero mask matching static colliders");
                    camera.follow_surface=std::move(surface);
                }
                camera.seat_follow=spec;
            }
            if (const auto entry=c.find("occlusion");entry!=c.end()) {
                const auto key=lab+".occlusion";
                const auto& o=object(entry->second,key);
                fields(o,key,{"enabled","nodes","heights_cm","fade_percent","fade_ms","restore_ms","release_hold_ms","clearance_cm"});
                CameraOcclusionConfig spec;
                spec.enabled=boolean(o,"enabled",key,true);
                if (spec.enabled && (!camera.seat_follow || camera.seat_follow->seat!=1))
                    fail_field(key,"camera occlusion requires a local seat-1 follow camera");
                if (const auto nodes=o.find("nodes");nodes!=o.end()) {
                    if (!nodes->second.is_array() || nodes->second.as_array().size()>48)
                        fail_field(key+".nodes","expected zero to 48 unique GLB node names");
                    for (const auto& value:nodes->second.as_array()) {
                        auto name=string(value,key+".nodes");
                        if (name.empty() || name.size()>80 || contains_control(name) ||
                            std::find(spec.nodes.begin(),spec.nodes.end(),name)!=spec.nodes.end())
                            fail_field(key+".nodes","invalid or duplicate GLB node name");
                        spec.nodes.push_back(std::move(name));
                    }
                }
                if (spec.enabled && spec.nodes.empty()) fail_field(key+".nodes","must list at least one occluder node");
                if (const auto h=o.find("heights_cm");h!=o.end()) {
                    if (!h->second.is_array() || h->second.as_array().size()!=3)
                        fail_field(key+".heights_cm","expected three ordered integer heights 0..500cm");
                    for (size_t i=0;i<spec.heights_cm.size();++i) {
                        const auto& x=h->second.as_array()[i];
                        if (!x.is_int() || x.as_int()<0 || x.as_int()>500 ||
                            (i && x.as_int()<=spec.heights_cm[i-1]))
                            fail_field(key+".heights_cm","expected three ordered integer heights 0..500cm");
                        spec.heights_cm[i]=int(x.as_int());
                    }
                }
                spec.fade_percent=integer(o,"fade_percent",key,spec.fade_percent,10,100);
                spec.fade_ms=integer(o,"fade_ms",key,spec.fade_ms,50,1000);
                spec.restore_ms=integer(o,"restore_ms",key,spec.restore_ms,50,1000);
                spec.release_hold_ms=integer(o,"release_hold_ms",key,spec.release_hold_ms,0,500);
                spec.clearance_cm=integer(o,"clearance_cm",key,spec.clearance_cm,0,100);
                camera.occlusion=std::move(spec);
            }
            l.camera = std::move(camera);
        }
        if (const auto env=v.find("environment");env!=v.end()) {
            // Strict JSON is integer-only, so baked SH coefficients are stored as
            // fixed-point integers (value = coefficient * scale) with 6+ digits.
            const auto parse_irradiance=[&](std::string_view data,const std::string& context,
                                             std::array<std::array<float,3>,9>* out) {
                JsonValue value;
                std::string field,reason;
                if (!waterengine::config::parse_strict_json(data,value,field,reason) || !value.is_object())
                    fail(context,"invalid irradiance SH JSON");
                const auto& obj=value.as_object();
                for (const auto& [name,_]:obj)
                    if (name!="bands" && name!="scale" && name!="sh")
                        fail(context+"."+name,"unknown field");
                const auto get_int=[&](const char* key)->std::int64_t {
                    const auto it=obj.find(key);
                    if (it==obj.end() || !it->second.is_int()) fail(context+"."+key,"expected integer");
                    return it->second.as_int();
                };
                if (get_int("bands")!=3) fail(context+".bands","expected 3");
                const auto scale=get_int("scale");
                if (scale<1000 || scale>100000000) fail(context+".scale","expected integer 1000..100000000");
                const auto rows=obj.find("sh");
                if (rows==obj.end() || !rows->second.is_array() || rows->second.as_array().size()!=9)
                    fail(context+".sh","expected nine RGB coefficients");
                std::array<std::array<float,3>,9> result{};
                size_t i=0;
                for (const auto& row:rows->second.as_array()) {
                    if (!row.is_array() || row.as_array().size()!=3)
                        fail(context+".sh["+std::to_string(i)+"]","expected three integers");
                    for (size_t c=0;c<3;++c) {
                        const auto& x=row.as_array()[c];
                        if (!x.is_int() || std::abs(x.as_int())>32LL*scale)
                            fail(context+".sh["+std::to_string(i)+"]","coefficient outside range");
                        result[i][c]=float(double(x.as_int())/double(scale));
                    }
                    ++i;
                }
                const float lum=.2126f*result[0][0]+.7152f*result[0][1]+.0722f*result[0][2];
                if (!(lum>.001f && lum<16.f)) fail(context+".sh[0]","mean diffuse luminance outside range");
                if (out) *out=result;
            };
            l.environment=parse_scene_environment(env->second,k+".environment",object,fields,integer,fail_field,
                [&](const JsonValue& v,const std::string& key,bool reflection,bool optional_probe=false) {
                    const auto& rel=string(v,key);
                    if (key.ends_with(".irradiance")) {
                        if (!rel.starts_with("assets/") || !rel.ends_with(".json") || !valid_relative(rel))
                            fail_field(key,"expected project-relative assets/*.json");
                        const auto context=key+" ("+rel+")";
                        const auto path=project_file(root,fs::u8path(rel),context);
                        const auto data=read_project_file(root,fs::u8path(rel),context,4096);
                        parse_irradiance(data,context,nullptr);
                        return path;
                    }
                    if (key.ends_with(".deflection_lut")) {
                        if (!rel.starts_with("assets/") || !rel.ends_with(".welut") || !valid_relative(rel))
                            fail_field(key,"expected project-relative assets/*.welut");
                        return project_file(root,fs::u8path(rel),label+"."+key+" ("+rel+")");
                    }
                    if (key.ends_with(".lut")) {
                        if (!rel.starts_with("assets/") || !rel.ends_with(".wegclut") || !valid_relative(rel))
                            fail_field(key,"expected project-relative assets/*.wegclut");
                        const auto path=project_file(root,fs::u8path(rel),label+"."+key+" ("+rel+")");
                        std::error_code ec;
                        const auto size=fs::file_size(path,ec);
                        if (ec || size < 16 || size > 16u + 64u * 64u * 64u * 4u)
                            fail_field(key,"invalid grade LUT asset size");
                        return path;
                    }
                    if ((optional_probe && (rel.size()>256 || contains_control(rel))) ||
                        !rel.starts_with("assets/") || !rel.ends_with(".ktx") || !valid_relative(rel))
                        fail_field(key,"expected project-relative assets/*.ktx");
                    if (optional_probe) {
                        // Files are optional, but traversal and malformed author
                        // policy are not. Validate the canonical parent even
                        // when the final file is absent.
                        std::error_code error;
                        const auto candidate=fs::weakly_canonical(root/fs::u8path(rel),error);
                        const auto [parent,child]=std::mismatch(root.begin(),root.end(),candidate.begin(),candidate.end());
                        if (!error && (parent!=root.end() || child==candidate.end()))
                            fail_field(key,"resolved probe path is outside the project");
                        // The desktop uploader validates the KTX while reading
                        // it once on level entry. Headless reports a missing file.
                        if (error || !fs::is_regular_file(candidate,error)) {
                            std::cerr << "RUNNER_REFLECTION_PROBE_FALLBACK field=" << key << " reason=missing_asset\n";
                            return fs::path{};
                        }
                        return project_file(root,fs::u8path(rel),label+"."+key);
                    }
                    const auto context=label+"."+key+" ("+rel+")";
                    const auto data=read_project_file(root,fs::u8path(rel),context,radiance_asset_max);
                    RadianceLayout layout;
                    std::string error;
                    if (!parse_radiance_ktx(data,reflection,layout,error)) fail(context,error);
                    if(key.ends_with(".mobile_sky") && layout.mips[0].side>256)
                        fail(context,"mobile sky must have face side at most 256");
                    return project_file(root,fs::u8path(rel),context);
                });
            if (l.environment && l.environment->radiance && !l.environment->radiance->irradiance.empty()) {
                auto& radiance=*l.environment->radiance;
                const auto context=k+".environment.radiance.irradiance";
                const auto data=read_project_file(root,radiance.irradiance,context,4096);
                parse_irradiance(data,context,&radiance.irradiance_sh);
                radiance.has_irradiance_sh=true;
            }
            if (l.environment->pbr && !l.material_overrides.empty())
                fail_field(k+".material_overrides","Toon-only; author PBR parameters in the level GLB");
        }
        if (const auto it = v.find("bgm"); it != v.end()) {
            l.bgm = string(it->second, k + ".bgm");
            if (!p.audio.contains(l.bgm)) fail_field(k + ".bgm", "unknown audio cue");
        }
        if (const auto it = v.find("bgm_intro"); it != v.end()) {
            l.bgm_intro = string(it->second,k + ".bgm_intro");
            if (l.bgm.empty() || !p.audio.contains(l.bgm_intro))
                fail_field(k + ".bgm_intro","requires a looping bgm and a registered intro cue");
        }
    }
    for (const auto& [key, val] : collection("characters")) {
        const auto k = "characters." + key;
        uint32_t id{};
        const auto end = key.data() + key.size();
        const auto [ptr, ec] = std::from_chars(key.data(), end, id);
        if (ec != std::errc{} || ptr != end || id == 0 || key != std::to_string(id))
            fail_field(k, "expected positive canonical integer ID");
        const auto& v = object(val, k);
        auto& c = p.characters[id];
        model(v, k, c);
        if (const auto it = v.find("region"); it != v.end()) {
            if (!it->second.is_string()) fail_field(k + ".region", "expected string");
            const auto& region = it->second.as_string();
            const bool safe = !region.empty() && region.size() <= 64 &&
                std::all_of(region.begin(), region.end(), [](unsigned char ch) {
                    return ch < 128 && (std::isalnum(ch) || ch == '_' || ch == '-');
                });
            if (!safe) fail_field(k + ".region", "expected 1..64 ASCII region name (letters, digits, _ or -)");
            c.region = region;
        }
        c.effect_rgb = static_cast<uint32_t>(integer(v, "effect_rgb", k, 0, 0, 0xffffff));
        if (const auto it = v.find("attachment"); it != v.end()) {
            const auto label = k + ".attachment";
            const auto& a = object(it->second, label);
            AttachmentDefinition def;
            model(a, label, def);
            def.socket = string(required(a, "socket", label + "."), label + ".socket");
            def.pitch_degrees = integer(a,"pitch_degrees",label,0,-180,180);
            def.grip_percent = integer(a,"grip_percent",label,50,0,100);
            if (const auto pivot = a.find("use_asset_pivot"); pivot != a.end()) {
                if (!pivot->second.is_bool()) fail(label,"use_asset_pivot must be a boolean");
                def.use_asset_pivot = pivot->second.as_bool();
            }
            def.trace_pose=boolean(a,"trace_pose",label,false);
            if (const auto local=a.find("socket_local");local!=a.end()) {
                const auto path=label+".socket_local";
                const auto& pose=object(local->second,path);
                fields(pose,path,{"translation_mm","rotation_ppm","scale_ppm","grip_mm","palm_mm"});
                waterengine::runner::SocketAttachmentLocal exact;
                const auto vec=[&](const char* key,auto& out,double factor,int lo,int hi,bool optional) {
                    const auto v=pose.find(key);
                    if (v==pose.end() && optional) return;
                    if (v==pose.end() || !v->second.is_array() || v->second.as_array().size()!=out.size())
                        fail_field(path+"."+key,"wrong or missing fixed-length integer vector");
                    const auto& values=v->second.as_array();
                    for (size_t i=0;i<values.size();++i) {
                        if (!values[i].is_int() || values[i].as_int()<lo || values[i].as_int()>hi)
                            fail_field(path+"."+key,"component outside supported range");
                        out[i]=float(values[i].as_int()*factor);
                    }
                };
                vec("translation_mm",exact.translation,.001,-10000,10000,false);
                vec("rotation_ppm",exact.rotation,.000001,-1000000,1000000,false);
                const auto& q=exact.rotation;
                const auto norm=q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
                if (std::abs(norm-1)>0.002) fail_field(path+".rotation_ppm","requires normalized XYZW quaternion");
                vec("scale_ppm",exact.scale,.000001,1,10000000,true);
                if (pose.contains("grip_mm") != pose.contains("palm_mm"))
                    fail_field(path,"grip_mm and palm_mm must appear together");
                if (pose.contains("grip_mm")) {
                    exact.grip.emplace(); exact.palm.emplace();
                    vec("grip_mm",*exact.grip,.001,-10000,10000,false);
                    vec("palm_mm",*exact.palm,.001,-10000,10000,false);
                }
                if (def.yaw_degrees!=0 || def.pitch_degrees!=0 || def.offset_y_cm!=0 || def.scale_percent!=100 ||
                    def.use_asset_pivot || def.ground_to_bounds || def.grip_percent!=50)
                    fail_field(path,"remove legacy rotation, auto-grip, scale or pivot offsets when providing exact local TRS");
                def.socket_local=exact;
            }
            c.attachment = def;
        }
        if (v.contains("camera_radius_cm"))
            c.camera_radius_cm = integer(v,"camera_radius_cm",k,100,1,1000);
        if (const auto at=v.find("preview");at!=v.end()) {
            const auto lab=k+".preview";
            const auto& shot=object(at->second,lab);
            fields(shot,lab,{"yaw_degrees","spin_degrees_per_second","fov_degrees","target_height_percent",
                             "distance_percent","screen_anchor_percent","animation","loop","show_attachment"});
            CharacterPreview value;
            value.yaw_degrees=integer(shot,"yaw_degrees",lab,-14,-360,360);
            value.spin_degrees_per_second=integer(shot,"spin_degrees_per_second",lab,0,-90,90);
            value.fov_degrees=integer(shot,"fov_degrees",lab,42,25,75);
            value.target_height_percent=integer(shot,"target_height_percent",lab,50,25,85);
            value.distance_percent=integer(shot,"distance_percent",lab,100,70,180);
            if (shot.contains("screen_anchor_percent"))
                value.screen_anchor_percent=integer(shot,"screen_anchor_percent",lab,70,30,84);
            if (const auto anim=shot.find("animation");anim!=shot.end())
                value.animation=string(anim->second,lab+".animation");
            value.loop=boolean(shot,"loop",lab,true);
            value.show_attachment=boolean(shot,"show_attachment",lab,true);
            c.preview=std::move(value);
        }
        if (const auto mapped=v.find("skill_animations");mapped!=v.end()) {
            const auto field=k+".skill_animations";
            for (const auto& [number,value]:object(mapped->second,field)) {
                uint32_t slot=0;
                const auto end=number.data()+number.size();
                const auto [at,ec]=std::from_chars(number.data(),end,slot);
                if (ec!=std::errc{} || at!=end || slot<1 || slot>65535 ||
                    number!=std::to_string(slot) || c.skill_animations.size()>=64)
                    fail_field(field+"."+number,"expected one of up to 64 canonical skill IDs in 1..65535");
                c.skill_animations.emplace(slot,string(value,field+"."+number));
            }
        }
        if (const auto declared=v.find("declaration_skills");declared!=v.end()) {
            const auto key=k+".declaration_skills";
            if(!p.declaration_dim || !declared->second.is_array() || declared->second.as_array().size()>16)
                fail_field(key,"requires declaration_dim and at most 16 distinct cast slot IDs");
            for(const auto& value:declared->second.as_array()) {
                if(!value.is_int() || value.as_int()<1 || value.as_int()>65535)
                    fail_field(key,"cast slot IDs are integers 1..65535");
                const auto id=uint32_t(value.as_int());
                if(std::find(c.declaration_skills.begin(),c.declaration_skills.end(),id)!=c.declaration_skills.end())
                    fail_field(key,"duplicate cast slot ID");
                c.declaration_skills.push_back(id);
            }
        }
        if (const auto mapped=v.find("skill_feedback");mapped!=v.end()) {
            const auto field=k+".skill_feedback";
            for (const auto& [number,value]:object(mapped->second,field)) {
                uint32_t slot{};
                const auto end=number.data()+number.size();
                const auto [at,ec]=std::from_chars(number.data(),end,slot);
                if (ec!=std::errc{} || at!=end || slot<1 || slot>65535 ||
                    number!=std::to_string(slot) || c.skill_feedback.size()>=64)
                    fail_field(field+"."+number,"expected one of up to 64 canonical skill IDs in 1..65535");
                auto& slot_feedback=c.skill_feedback[slot];
                read_feedback(value,field+"."+number,[&](unsigned event,auto entry) {
                    slot_feedback[event]=std::move(entry);
                });
            }
        }
        if (const auto map=v.find("action_effects");map!=v.end()) {
            const auto field=k+".action_effects";
            for (const auto& [number,value]:object(map->second,field)) {
                uint32_t slot{};
                const auto end=number.data()+number.size();
                const auto [at,ec]=std::from_chars(number.data(),end,slot);
                const auto key=field+"."+number;
                if (ec!=std::errc{} || at!=end || slot<1 || slot>65535 ||
                        number!=std::to_string(slot) || c.action_effects.size()>=64)
                    fail_field(key,"expected one of up to 64 canonical skill IDs in 1..65535");
                if (!value.is_array() || value.as_array().empty() || value.as_array().size()>4)
                    fail_field(key,"requires 1..4 effect cues");
                auto& list=c.action_effects[slot];
                for (const auto& entry:value.as_array()) {
                    const auto path=key+"."+std::to_string(list.size());
                    const auto& cue=object(entry,path);
                    fields(cue,path,{"effect","start_tick","offset_cm","rotation_ppm","sweep_degrees","scale_percent","opacity_percent"});
                    ActionEffectCue a;
                    a.effect=string(required(cue,"effect",label+"."+path+"."),path+".effect");
                    if (!p.effects.contains(a.effect)) fail_field(path+".effect","unregistered effect cue");
                    a.start_tick=uint32_t(integer(cue,"start_tick",path,0,0,3600));
                    a.sweep_degrees=integer(cue,"sweep_degrees",path,0,-180,180);
                    a.scale_percent=integer(cue,"scale_percent",path,100,10,300);
                    if (cue.contains("opacity_percent"))
                        a.opacity_percent=integer(cue,"opacity_percent",path,0,0,100);
                    const auto vec=[&](const char* name,auto& out,int limit,double divisor) {
                        const auto it=cue.find(name);
                        if (it==cue.end()) return;
                        const auto section=path+"."+name;
                        if (!it->second.is_array() || it->second.as_array().size()!=out.size())
                            fail_field(section,"expected fixed-length integer vector");
                        const auto& values=it->second.as_array();
                        for (size_t i=0;i<out.size();++i) {
                            if (!values[i].is_int() || values[i].as_int() < -limit || values[i].as_int() > limit)
                                fail_field(section,"component outside supported range");
                            out[i]=static_cast<std::remove_reference_t<decltype(out[0])>>(values[i].as_int()/divisor);
                        }
                    };
                    vec("offset_cm",a.offset_cm,500,1);
                    vec("rotation_ppm",a.rotation,1000000,1000000);
                    const auto& q=a.rotation;
                    const auto norm=q[0]*q[0]+q[1]*q[1]+q[2]*q[2]+q[3]*q[3];
                    if (std::abs(norm-1)>0.002f) fail_field(path+".rotation_ppm","requires normalized XYZW quaternion");
                    list.push_back(std::move(a));
                }
            }
        }
        if (const auto map=v.find("projectile_effects");map!=v.end()) {
            const auto field=k+".projectile_effects";
            for (const auto& [number,value]:object(map->second,field)) {
                uint32_t slot{};
                const auto end=number.data()+number.size();
                const auto [at,ec]=std::from_chars(number.data(),end,slot);
                const auto tag=field+"."+number;
                if (ec!=std::errc{} || at!=end || slot<1 || slot>65535 ||
                        number!=std::to_string(slot) || c.projectile_effects.size()>=64)
                    fail_field(tag,"expected one of up to 64 canonical skill IDs in 1..65535");
                const auto& f=object(value,tag);
                fields(f,tag,{"atlas","width_cm","height_cm","pivot_y_cm","frames","ticks_per_frame",
                              "roll_per_second","align_velocity","surface_cross","surface_skim_cm","visual_row_columns","visual_row_step_y_cm"});
                ProjectileVisual sprite;
                sprite.width_cm=integer(f,"width_cm",tag,200,15,650);
                sprite.height_cm=integer(f,"height_cm",tag,140,15,650);
                sprite.pivot_y_cm=integer(f,"pivot_y_cm",tag,0,-250,250);
                sprite.frames=integer(f,"frames",tag,1,1,8);
                sprite.ticks_per_frame=integer(f,"ticks_per_frame",tag,3,1,120);
                sprite.roll_per_second=integer(f,"roll_per_second",tag,0,-720,720);
                sprite.align_velocity=boolean(f,"align_velocity",tag,false);
                sprite.surface_cross=boolean(f,"surface_cross",tag,false);
                sprite.surface_skim_cm=integer(f,"surface_skim_cm",tag,0,0,60);
                sprite.visual_row_columns=integer(f,"visual_row_columns",tag,0,0,8);
                sprite.visual_row_step_y_cm=integer(f,"visual_row_step_y_cm",tag,0,-100,100);
                if(sprite.visual_row_step_y_cm&&!sprite.visual_row_columns)
                    fail_field(tag+".visual_row_step_y_cm","requires visual_row_columns in 1..8");
                const auto& entry=required(f,"atlas",label+"."+tag+".");
                const auto& name=string(entry,tag+".atlas");
                if (!name.starts_with("assets/")) fail_field(tag+".atlas","expected a PNG in project assets/");
                const auto path=asset(entry,tag+".atlas",".png");
                const auto bytes=read_project_file(root,fs::u8path(name),label+"."+tag+".atlas",projectile_atlas_max_bytes);
                const auto size=projectile_atlas_size(bytes);
                if (!size.w || size.w%sprite.frames || size.w/sprite.frames<8 || size.w/sprite.frames>256)
                    fail_field(tag+".atlas","requires a bounded RGBA8 PNG with one horizontal row of whole frames");
                auto existing=p.projectile_atlases.find(path);
                if (existing==p.projectile_atlases.end()) {
                    if (p.projectile_atlases.size()>=projectile_atlas_max_slots)
                        fail_field(tag+".atlas","at most 15 different projectile atlases");
                    const auto id=uint16_t(p.projectile_atlases.size()+1);
                    existing=p.projectile_atlases.emplace(path,id).first;
                }
                sprite.texture=existing->second;
                sprite.atlas_width=uint16_t(size.w);
                c.projectile_effects.emplace(slot,sprite);
            }
        }
        c.action_effects_authority=boolean(v,"action_effects_authority",k,false);
        if (c.action_effects_authority && c.action_effects.empty())
            fail_field(k+".action_effects_authority","requires authored action_effects");
        if (const auto map=v.find("locomotion_animations");map!=v.end()) {
            const auto field=k+".locomotion_animations";
            for (const auto& [entry,value]:object(map->second,field)) {
                const auto found=std::find(std::next(locomotion_keys.begin()),locomotion_keys.end(),entry);
                if (found==locomotion_keys.end()) fail_field(field+"."+entry,"invalid locomotion state");
                const auto& clip=string(value,field+"."+entry);
                if (clip.empty() || clip.size()>128 || contains_control(clip))
                    fail_field(field+"."+entry,"expected a GLB clip name of 1..128 bytes");
                c.locomotion_animations[size_t(found-locomotion_keys.begin())]=clip;
            }
        }
        const auto& anims = object(required(v, "animations", label + "." + k + "."), k + ".animations");
        for (size_t i = 0; i < animation_keys.size(); ++i) {
            const auto* name = animation_keys[i];
            if (const auto it = anims.find(name); it != anims.end())
                c.animations[i] = string(it->second, k + ".animations." + name);
            else if (i <= WE_POSE_KO)
                fail_field(k + ".animations." + name, "required animation missing");
        }
        if (const auto right=anims.find("dodge_right");right!=anims.end()) {
            c.dodge_right_animation=string(right->second,k+".animations.dodge_right");
            if (c.dodge_right_animation.empty() || c.dodge_right_animation.size()>128 || contains_control(c.dodge_right_animation))
                fail_field(k+".animations.dodge_right","expected a GLB clip name of 1..128 bytes");
            if (c.animations[WE_POSE_DODGE].empty())
                fail_field(k+".animations.dodge_right","requires a default dodge clip");
        }
        if (const auto playback = v.find("animation_playback"); playback != v.end()) {
            const auto lab = k + ".animation_playback";
            for (const auto& [name, data] : object(playback->second,lab)) {
                const auto found = std::find(animation_keys.begin(),animation_keys.end(),name);
                if (found == animation_keys.end()) fail_field(lab + "." + name,"unknown pose slot");
                const auto slot = size_t(found - animation_keys.begin());
                if (c.animations[slot].empty()) fail_field(lab + "." + name,"pose slot has no mapped clip");
                const auto& s = object(data,lab + "." + name);
                const auto key = lab + "." + name;
                fields(s,key,{"start_percent","finish_percent","speed_percent","fade_ms","loop"});
                AnimationPlayback x;
                const auto start = integer(s,"start_percent",key,0,0,99);
                const auto finish = integer(s,"finish_percent",key,100,start+1,100);
                x.start = start * .01f; x.finish = finish * .01f;
                x.speed = integer(s,"speed_percent",key,100,10,400) * .01f;
                x.fade_ms = integer(s,"fade_ms",key,65,0,1000);
                x.loop = boolean(s,"loop",key,slot == WE_POSE_IDLE || slot == WE_POSE_WALK);
                c.animation_playback[slot] = x;
            }
        }
        if (const auto springs = v.find("spring_bones"); springs != v.end()) {
            const auto field = k + ".spring_bones";
            const auto& arr = springs->second;
            if (!arr.is_array() || arr.as_array().size() > 12)
                fail_field(field, "expected an array of at most 12 spring bone chains");
            for (size_t ci = 0; ci < arr.as_array().size(); ++ci) {
                const auto lk = field + "[" + std::to_string(ci) + "]";
                const auto& sv = object(arr.as_array()[ci], lk);
                fields(sv, lk, {"root","bones","stiffness_percent","drag_percent","gravity_percent",
                                "radius_cm","max_angle_deg"});
                SpringBoneVisual chain;
                chain.root = string(required(sv,"root",lk + "."), lk + ".root");
                const auto& b = required(sv,"bones",lk + ".");
                if (!b.is_array() || b.as_array().empty() || b.as_array().size() > 12)
                    fail_field(lk + ".bones", "expected 1..12 bone names");
                for (const auto& x : b.as_array())
                    chain.bones.push_back(string(x, lk + ".bones"));
                chain.stiffness_percent = integer(sv,"stiffness_percent",lk,25,0,100);
                chain.drag_percent = integer(sv,"drag_percent",lk,15,0,100);
                chain.gravity_percent = integer(sv,"gravity_percent",lk,100,0,200);
                chain.radius_cm = integer(sv,"radius_cm",lk,2,0,50);
                chain.max_angle_degrees = integer(sv,"max_angle_deg",lk,0,0,180);
                c.spring_bones.push_back(std::move(chain));
            }
        }
    }
    if (const auto packed=top.find("world_pack");packed!=top.end()) {
        namespace wp=waterengine::runner::world_pack;
        const std::string k="world_pack";
        const auto& def=object(packed->second,k);
        fields(def,k,{"enabled","read_mib","resident_mib","fallback_instances","chunks"});
        WorldPackVisual cfg;
        cfg.enabled=boolean(def,"enabled",k,true);
        cfg.limits={static_cast<uint32_t>(integer(def,"read_mib",k,24,1,64)),
                    static_cast<uint32_t>(integer(def,"resident_mib",k,96,1,256)),
                    static_cast<uint32_t>(integer(def,"fallback_instances",k,16,1,64))};
        if(!wp::valid(cfg.limits))fail_field(k,"read budget must fit within the resident source budget");
        const auto& raw=required(def,"chunks",label+"."+k+".");
        if(!raw.is_array()||raw.as_array().empty()||raw.as_array().size()>wp::max_chunks)
            fail_field(k+".chunks","expected 1..24 world chunks");
        std::set<std::string,std::less<>> unique_names;
        std::vector<wp::CatalogSlot> slots;
        for(const auto& row:raw.as_array()){
            const auto on=k+".chunks."+std::to_string(unique_names.size()+1);
            const auto& chunk=object(row,on);
            fields(chunk,on,{"id","models"});
            const auto& id=string(required(chunk,"id",label+"."+on+"."),on+".id");
            if(!wp::identifier(id,32)||!unique_names.insert(id).second)
                fail_field(on+".id","invalid or repeated chunk ID");
            const auto& entries=required(chunk,"models",label+"."+on+".");
            if(!entries.is_array()||entries.as_array().empty()||entries.as_array().size()>wp::max_models)
                fail_field(on+".models","expected 1..128 authored model IDs");
            for(const auto& entry:entries.as_array()){
                const auto option=on+".models."+std::to_string(slots.size()+1);
                const auto& e=object(entry,option);
                fields(e,option,{"model_id","model","scale_percent","yaw_degrees","offset_y_cm","ground_to_bounds","footstep_grass",
                    "lod1_distance_cm","lod2_distance_cm","region","lod1","lod2"});
                const uint32_t role=static_cast<uint32_t>(integer(e,"model_id",option,0,1,65535));
                const auto known=p.characters.find(role);
                if(!role || slots.size()>=wp::max_models || cfg.models.contains(role))
                    fail_field(option+".model_id","unknown/repeated model or total 128-model limit");
                const auto lo=e.find("lod1"), hi=e.find("lod2");
                if((lo==e.end())!=(hi==e.end()))
                    fail_field(option,"both baked LOD files are required when providing a pair");
                WorldPackedModel m;
                m.chunk=id;
                const bool standalone=e.contains("model");
                if(standalone){
                    if(known!=p.characters.end())fail_field(option+".model_id","scene-only IDs must not collide with a fighter model");
                    m.prop.emplace();
                    if(!string(e.at("model"),option+".model").starts_with("assets/"))
                        fail_field(option+".model","scene models must be under project assets");
                    model(e,option,*m.prop);
                    if(const auto region=e.find("region");region!=e.end()){
                        m.prop->region=string(region->second,option+".region");
                        if(!wp::identifier(m.prop->region,32))fail_field(option+".region","invalid scene region");
                    }
                } else if(known==p.characters.end()) {
                    fail_field(option+".model_id","bind a present fighter ID or provide an independent static GLB");
                } else {
                    fields(e,option,{"model_id","lod1","lod2"});
                }
                const fs::path& base=standalone?m.prop->model:known->second.model;
                const auto add_file=[&](const fs::path& file) {
                    std::error_code ec;
                    const auto bytes=fs::file_size(file,ec);
                    if(ec || bytes<20 || bytes>cfg.limits.read_mib*wp::mib)
                        fail_field(option,"GLB exceeds the configured source-read budget");
                    m.source_bytes+=bytes;
                };
                add_file(base);
                if(lo!=e.end()) {
                    size_t i=0;
                    for(const auto* spec : {&lo->second,&hi->second}){
                        const auto lowkey=option+".lod"+std::to_string(i+1);
                        if(!string(*spec,lowkey).starts_with("assets/"))
                            fail_field(lowkey,"LOD assets must be under the project assets directory");
                        m.low[i]=asset(*spec,lowkey,".glb");
                        add_file(m.low[i++]);
                    }
                    if(m.low[0]==m.low[1] || m.low[0]==base || m.low[1]==base)
                        fail_field(option,"choose distinct base and LOD GLBs");
                }
                if(m.source_bytes>cfg.limits.read_mib*wp::mib)
                    fail_field(option,"combined base and companion size exceeds source-read budget");
                slots.push_back({role,static_cast<uint16_t>(unique_names.size()-1),
                                 static_cast<uint16_t>(lo==e.end()?0:2)});
                cfg.models.emplace(role,std::move(m));
            }
        }
        if(wp::validate(cfg.limits,unique_names.size(),slots)!=wp::Failure::none)
            fail_field(k,"invalid catalog");
        p.world_pack=std::move(cfg);
    }
    if (native_assets && !initial_level.empty() && !p.levels.contains(initial_level))
        fail_field("levels." + initial_level, "default level missing");
    if (native_assets && !p.characters.contains(1)) fail_field("characters.1", "default character missing");
    return p;
}

// Runtimes are not allowed to traverse author paths from inside native plugins.
std::string cook_catalog(const fs::path& root, const Game& game) {
    if (game.catalog.empty()) return {};
    const auto text = read_project_json(root, fs::u8path(game.catalog), game.catalog, 32 * 1024);
    JsonValue value;
    std::string field, why;
    if (!waterengine::config::parse_strict_json(text, value, field, why) || !value.is_object())
        fail(game.catalog + " " + field, "invalid content index: " + why);
    const auto& o = value.as_object();
    const auto& schema = required(o, "schema", game.catalog + ".");
    const auto& chars = required(o, "characters", game.catalog + ".");
    if (o.size() != 2 || !schema.is_int() || schema.as_int() != 1 || !chars.is_array() ||
        chars.as_array().empty() || chars.as_array().size() > 16)
        fail(game.catalog, "expected schema 1 and 1..16 character JSON paths");
    std::string pack = "{\"schema\":1,\"characters\":[";
    for (const auto& v : chars.as_array()) {
        if (!v.is_string() || v.as_string().size() > 256 || contains_control(v.as_string()) ||
            !valid_relative(v.as_string()) || !v.as_string().ends_with(".json"))
            fail(game.catalog + ".characters", "invalid character JSON path");
        const auto& path = v.as_string();
        const auto role = read_project_json(root, fs::u8path(path), path, 16 * 1024);
        JsonValue role_json;
        if (!waterengine::config::parse_strict_json(role, role_json, field, why) || !role_json.is_object())
            fail(path + " " + field, "invalid character JSON: " + why);
        if (pack.back() != '[') pack += ',';
        pack += role;
        if (pack.size() > 65530) fail(game.catalog, "packed content exceeds 64 KiB");
    }
    return pack + "]}";
}

std::string cook(const fs::path& root, const Game& game) {
    if (game.recipe_script.empty()) return {};
    const auto text = read_project_json(root, fs::u8path(game.recipe_data), game.recipe_data, 1024 * 1024);
    JsonValue value;
    std::string field, reason;
    if (!waterengine::config::parse_strict_json(text, value, field, reason)) {
        fail(game.recipe_data + " " + field, reason);
    }
    const auto source = read_project_file(root, fs::u8path(game.recipe_script), game.recipe_script, 64 * 1024);
    return waterengine::runner::compile_content_recipe(game.recipe_script, source, value);
}

#ifdef WATERENGINE_RUNNER_DESKTOP
std::vector<desktop::RunnerReplayPointer> read_pointer_fixture(const fs::path& path,size_t steps) {
    std::error_code ec;
    const auto size=fs::file_size(path,ec);
    if (ec || size>64*1024) fail("--capture-ui-input","unreadable fixture or exceeds 64 KiB");
    std::ifstream input(path);
    std::string line;
    if (!std::getline(input,line) || (line!="WE_UI_POINTER_1" && line!="WE_UI_POINTER_1\r"))
        fail("--capture-ui-input","expected WE_UI_POINTER_1 header");
    std::vector<desktop::RunnerReplayPointer> result;
    while (std::getline(input,line)) {
        if (line.empty() || line=="\r") continue;
        std::istringstream row(line);
        desktop::RunnerReplayPointer point;
        std::string action, extra;
        if (!(row>>point.step>>action>>point.x>>point.y) || point.x>10000 || point.y>10000 ||
            point.step>=steps || result.size()>=512 || (!result.empty() && point.step<result.back().step))
            fail("--capture-ui-input","invalid or unsorted input row");
        using Kind=desktop::RunnerReplayPointer::Kind;
        if (action=="move") point.kind=Kind::move;
        else if (action=="down") point.kind=Kind::down;
        else if (action=="up") point.kind=Kind::up;
        else if (action=="touch_down") point.kind=Kind::touch_down;
        else if (action=="touch_move") point.kind=Kind::touch_move;
        else if (action=="touch_up") point.kind=Kind::touch_up;
        else if (action=="key_up") point.kind=Kind::key_up;
        else if (action=="key_down") point.kind=Kind::key_down;
        else if (action=="key_left") point.kind=Kind::key_left;
        else if (action=="key_right") point.kind=Kind::key_right;
        else if (action=="key_tab") point.kind=Kind::key_tab;
        else if (action=="key_confirm") point.kind=Kind::key_confirm;
        else if (action=="wheel") {
            point.kind=Kind::wheel;
            if (!(row>>point.wheel_y)) fail("--capture-ui-input","wheel needs vertical delta");
            row>>std::ws;
            if (!row.eof() && !(row>>point.wheel_x)) fail("--capture-ui-input","invalid horizontal wheel delta");
            if (!std::isfinite(point.wheel_y) || !std::isfinite(point.wheel_x) ||
                std::max(std::abs(point.wheel_y),std::abs(point.wheel_x))>100)
                fail("--capture-ui-input","wheel delta outside supported range");
        } else fail("--capture-ui-input","unknown pointer, wheel, touch, or key action");
        if(point.kind==Kind::touch_down || point.kind==Kind::touch_move || point.kind==Kind::touch_up){
            row>>std::ws;
            if(!row.eof() && (!(row>>point.finger) || point.finger<1 || point.finger>8))
                fail("--capture-ui-input","optional touch finger must be 1..8");
        }
        if (row>>extra) fail("--capture-ui-input","unexpected input fields");
        result.push_back(point);
    }
    return result;
}
std::vector<desktop::RunnerPhysicalEvent> read_physical_fixture(const fs::path& path,size_t steps) {
    std::error_code ec;
    if (fs::file_size(path,ec)>64*1024 || ec) fail("--capture-physical-input","unreadable fixture or exceeds 64 KiB");
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in,line) || (line!="WE_PHYSICAL_INPUT_1" && line!="WE_PHYSICAL_INPUT_1\r"))
        fail("--capture-physical-input","expected WE_PHYSICAL_INPUT_1 header");
    std::vector<desktop::RunnerPhysicalEvent> result;
    using Event=desktop::RunnerPhysicalEvent;
    while (std::getline(in,line)) {
        if (line.empty() || line=="\r") continue;
        std::istringstream row(line);
        row.imbue(std::locale::classic());
        Event item;
        std::string action,extra;
        if (!(row>>item.step>>action) || item.step>=steps || result.size()>=1024 ||
            (!result.empty() && result.back().step>item.step)) fail("--capture-physical-input","invalid or unsorted step");
        if (action=="down" || action=="up") {
            item.kind=action=="down" ? Event::Kind::press : Event::Kind::release;
            if (!(row>>std::quoted(item.key)) || item.key.empty() || item.key.size()>36 || contains_control(item.key))
                fail("--capture-physical-input","expected a valid physical key name");
            row>>std::ws;
            if (!row.eof() && (!(row>>item.x>>item.y) || !std::isfinite(item.x) || !std::isfinite(item.y) ||
                item.x<0 || item.y<0 || item.x>10000 || item.y>10000))
                fail("--capture-physical-input","optional mouse coordinates must be 0..10000");
        } else if (action=="look") {
            item.kind=Event::Kind::look;
            if (!(row>>item.x>>item.y) || !std::isfinite(item.x) || !std::isfinite(item.y) ||
                std::max(std::abs(item.x),std::abs(item.y))>2000) fail("--capture-physical-input","invalid look delta");
        } else if (action=="wheel") {
            item.kind=Event::Kind::wheel;
            if (!(row>>item.y) || !std::isfinite(item.y) || std::abs(item.y)>100)
                fail("--capture-physical-input","invalid wheel value");
            row>>std::ws;
            if (!row.eof() && (!(row>>item.wheel_pos[0]>>item.wheel_pos[1]) ||
                !std::isfinite(item.wheel_pos[0]) || !std::isfinite(item.wheel_pos[1]) ||
                std::min(item.wheel_pos[0],item.wheel_pos[1])<0 ||
                std::max(item.wheel_pos[0],item.wheel_pos[1])>10000))
                fail("--capture-physical-input","optional wheel coordinates must be 0..10000");
        } else fail("--capture-physical-input","expected down/up/look/wheel");
        if (row>>extra) fail("--capture-physical-input","unexpected input fields");
        result.push_back(std::move(item));
    }
    if (result.empty()) fail("--capture-physical-input","fixture contains no inputs");
    return result;
}
#endif

void usage() {
    std::cout << "Usage: waterengine_runner --game <directory> [--native] [--headless [--ticks N | --replay <file>] | --desktop-replay <file> [--replay-roster <p1> <p2>] | --desktop-flow-replay <file>] [--capture-replay <empty-dir> [--capture-from-step N] [--capture-count N] [--capture-stride 1..8] [--capture-audio] [--capture-ui-input <file>] [--capture-physical-input <file>]] [--frame-timing <new.csv> | --paced-fps-replay] [--mobile-touch-preview] [--no-declaration-dim] [--ui-preview [--ui-page ID] [--ui-state ID] [--ui-language ID] [--ui-output DIR] [--ui-build ID]] [--local-direct-ui | --direct-match host|join <port> <session-key> <p1> <p2> | --peer-relay host|join <identity> <build-tag-hex> <p1> <p2>]\n";
}

void trace(const we_match_frame_v1& frame) {
    std::cout << "MATCH_TRACE round=" << frame.round << " tick=" << frame.tick
              << " phase=" << frame.phase << " state=" << frame.state_digest
              << " events=" << frame.event_digest << '\n';
}

int run(const std::vector<fs::path>& args) {
    if (args.size() == 1 && args[0] == "--help") { usage(); return 0; }
    if (args.size() == 1 && args[0] == "--version") { std::cout << waterengine::version() << '\n'; return 0; }
    if (args.size() == 1 && args[0] == "--build-info") {
        std::cout << "WATERENGINE_RUNNER version=" << waterengine::version()
                  << " presentation=3d-fit-v1,environment-v1,playback-v1,effects-v1,canvas-image-v1,lua-flow-v1,replay-wav-v1,pointer-fixture-v1,preview-v1,round-reset-v1,audio-bus-v1,scroll-input-v1,confirmed-fx-v2,scroll-focus-guard-v1,cue-clock-v1,preview-vfx-v1,confirmed-position-v1,skill-feedback-v1,replay-frame-timing-v1,desktop-controls-v1,seat-follow-v1,socket-local-v1,desktop-ui-policy-v1,read-motion-v1,viewport-scrim-v1,direction-buttons-v1,action-age-v1,scene-atmosphere-v1,toon-slot-overrides-v1,scene-pbr-v1,level-preview-camera-v1,scene-radiance-ktx-v1,frame-rate-overlay-v1,level-ambient-animation-v1,local-direct-ui-v1,direct-startup-sample-v1,peer-relay-v1,mobile-touch-preview-v1,lua-authoritative-motion-v1,action-slash-bundle-v1,weather-presentation-v1,impact-burst-v1,spark-spray-v1,desktop-sky-512-v1,scene-models-v1,character-stage-v1,footstep-fx-v1,studio-render-profile-v1,scene-tonemap-v1,scene-view-effects-v1,scene-antialiasing-v1,scene-head-ui-v1,projectile-readback-v2,offline-duel-intro-v1,scene-irradiance-sh-v1,author-ui-preview-v1,author-ui-adapter-v1,author-ui-language-v1,steady-melee-camera-v1,desktop-world-scale-v1,desktop-world-gpu-budget-v1,confirmed-contact-cues-v1,stage-declaration-dim-v1,audio-bank-128-v1,plate-compositor-v1,water-surface-v2,fountain-jet-v1,plate-foreground-v1,cinematic-transition-v1,plate-sky-relight-v1,flat-layer-v1,fx2d-layer-v1,procedural-material-lib-v1,billboard-card-world-v1"
#ifdef WATERENGINE_RUNNER_DESKTOP
                  << ",cloud-sea-v1,style-front-bloom-v1"
#endif
#if defined(WATERENGINE_RUNNER_DESKTOP)
                  << ",desktop-reflection-probes-v1,projectile-surface-cues-v1,flow-ribbons-v1,flow-volume-v1,cinematic-vfx-p0-v1,replay-capture-stride-v1,hdr-post-v1,volume-fx-v1,volume-fx-v2,film-post-v2,lens-ray-v1,volume-fx-v3,lens-ray-v2,gpu-debris-instances-v1,object-shutter-v1,local-light-shadows-v1,stable-gtao-opengl-v1,desktop-probe-blend-v1,desktop-box-probe-coat-v1,character-contacts-v1,desktop-panorama-cycle-v1,stable-directional-pcf-v1,show-audio-v2"
#endif
                  << '\n';
        return 0;
    }
    if (args.size() < 2 || args[0] != "--game") { usage(); return 2; }
    bool headless = false, smoke = false, enable_native = false, explicit_ticks = false, visual_replay = false;
    bool verify_install = false, visual_flow_replay = false, paced_fps_replay=false, mobile_touch_preview=false;
    bool no_declaration_dim=false, reduce_clash_flash=false;
    bool author_ui=false;
    std::string author_page,author_state,author_locale,author_build;
    fs::path author_output;
    bool explicit_capture_start = false, explicit_capture_count = false, capture_audio = false;
    bool explicit_capture_stride = false;
    unsigned capture_start = 0, capture_count = 10000, capture_stride = 2;
    unsigned ticks = 1;
    bool duel_intro_replay=false;
    fs::path replay_path, flow_replay_path, save_dir, capture_path, pointer_path, timing_path, physical_path;
    std::optional<std::array<uint32_t, 2>> replay_roster, direct_roster;
    std::optional<we_match_direct_options_v1> direct;
    std::optional<we_match_peer_relay_options_v1> relay;
    std::optional<uint32_t> direct_delay, direct_hp;
    bool direct_no_startup=false, direct_ui=false;
    const auto direct_number=[](const fs::path& path,const char* field,uint32_t lo,uint32_t hi) {
        const auto s=path.string();
        uint32_t out{};
        const auto [last,ec]=std::from_chars(s.data(),s.data()+s.size(),out);
        if (ec!=std::errc{} || last!=s.data()+s.size() || out<lo || out>hi)
            fail(field,"invalid or out-of-range direct match number");
        return out;
    };
    const auto character_id = [](const fs::path& value) {
        const auto s = value.string();
        uint32_t out = 0;
        const auto [last, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
        if (ec != std::errc{} || last != s.data() + s.size() || out == 0)
            fail("--replay-roster", "expected two positive character IDs");
        return out;
    };
    const auto capture_number = [](const fs::path& value, std::string_view field, unsigned minimum) {
        const auto s = value.string();
        unsigned out = 0;
        const auto [last, ec] = std::from_chars(s.data(), s.data() + s.size(), out);
        if (ec != std::errc{} || last != s.data() + s.size() || out < minimum || out > 10000)
            fail(std::string(field), "capture value is outside the supported range");
        return out;
    };
    for (size_t i = 2; i < args.size(); ++i) {
        const auto& option = args[i];
        if (option == "--ui-preview" && !author_ui) author_ui=true;
        else if ((option == "--ui-page" || option == "--ui-state" || option == "--ui-language" || option == "--ui-build") && i+1<args.size()) {
            auto& item=option=="--ui-page"?author_page:option=="--ui-state"?author_state:option=="--ui-language"?author_locale:author_build;
            if (!item.empty()) fail("--ui-preview","duplicate option");
            item=args[++i].string();
            if (!valid_id(item) || item.size()>48) fail("--ui-preview","expected a short id: [a-z0-9_-]");
        } else if (option=="--ui-output" && author_output.empty() && i+1<args.size()) {
            author_output=args[++i];
            if(author_output.empty()) fail("--ui-output","expected an existing output folder");
        } else if (option == "--headless" && !headless) headless = true;
        else if (option == "--desktop-smoke" && !smoke) smoke = true;
        else if (option == "--native" && !enable_native) enable_native = true;
        else if (option == "--verify-install" && !verify_install) verify_install = true;
        else if (option == "--paced-fps-replay" && !paced_fps_replay) paced_fps_replay=true;
        else if (option == "--no-declaration-dim" && !no_declaration_dim) no_declaration_dim=true;
        else if (option == "--reduce-clash-flash" && !reduce_clash_flash) reduce_clash_flash=true;
        else if (option=="--local-direct-ui" && !direct_ui) direct_ui=true;
        else if (option=="--peer-relay" && !relay && i+5<args.size()) {
            const auto role=args[++i];
            const auto str64=[](const fs::path& raw,int base) {
                const auto value=raw.string(); uint64_t number{};
                const auto [end,err]=std::from_chars(value.data(),value.data()+value.size(),number,base);
                if (err!=std::errc{} || end!=value.data()+value.size() || !number || (base==16 && value.size()!=16))
                    fail("--peer-relay","invalid peer identity/build tag");
                return number;
            };
            if (role!="host" && role!="join") fail("--peer-relay","expected host or join");
            const auto who=str64(args[++i],10), build=str64(args[++i],16);
            const auto first=direct_number(args[++i],"relay P1",1,65535), second=direct_number(args[++i],"relay P2",1,65535);
            relay=we_match_peer_relay_options_v1{sizeof(we_match_peer_relay_options_v1),
                uint32_t(role=="host"?WE_DIRECT_HOST:WE_DIRECT_JOIN),7,0,who,build};
            direct_roster=std::array{first,second};
        }
        else if (option=="--direct-match" && !direct && i+5<args.size()) {
            const auto role=args[++i];
            if (role!="host" && role!="join") fail("--direct-match","expected host or join");
            const auto port=direct_number(args[++i],"direct port",1024,65535);
            const auto code=direct_number(args[++i],"direct room code",1,999999999);
            const auto first=direct_number(args[++i],"direct P1",1,65535);
            const auto second=direct_number(args[++i],"direct P2",1,65535);
            direct=we_match_direct_options_v1{sizeof(we_match_direct_options_v1),
                uint32_t(role=="host"?WE_DIRECT_HOST:WE_DIRECT_JOIN),port,code,0,0};
            direct_roster=std::array{first,second};
        } else if (option=="--direct-test-delay-ms" && !direct_delay && i+1<args.size()) {
            direct_delay=direct_number(args[++i],"direct test delay",0,250);
        } else if (option=="--direct-test-no-startup" && !direct_no_startup) {
            direct_no_startup=true;
        } else if (option=="--direct-test-start-hp" && !direct_hp && i+1<args.size()) {
            direct_hp=direct_number(args[++i],"direct test HP",100,100000);
        }
        else if (option == "--mobile-touch-preview" && !mobile_touch_preview) mobile_touch_preview = true;
        else if (option == "--capture-audio" && !capture_audio) capture_audio = true;
        else if (option == "--duel-intro-replay" && !duel_intro_replay) duel_intro_replay = true;
        else if (option == "--capture-physical-input" && physical_path.empty() && i+1<args.size()) {
            physical_path=args[++i];
            if (physical_path.empty()) fail("--capture-physical-input","expected an input file");
        }
        else if (option == "--capture-ui-input" && pointer_path.empty() && i+1<args.size()) {
            pointer_path=args[++i];
            if (pointer_path.empty()) fail("--capture-ui-input","expected an input file");
        }
        else if (option == "--capture-from-step" && !explicit_capture_start && i + 1 < args.size()) {
            explicit_capture_start = true;
            capture_start = capture_number(args[++i], "--capture-from-step", 0);
        } else if (option == "--capture-count" && !explicit_capture_count && i + 1 < args.size()) {
            explicit_capture_count = true;
            capture_count = capture_number(args[++i], "--capture-count", 1);
        } else if (option == "--capture-stride" && !explicit_capture_stride && i + 1 < args.size()) {
            explicit_capture_stride = true;
            capture_stride = capture_number(args[++i], "--capture-stride", 1);
            if (capture_stride > 8) fail("--capture-stride", "expected 1..8 replay steps per PNG");
        } else if (option == "--capture-replay" && capture_path.empty() && i + 1 < args.size()) {
            capture_path = args[++i];
            if (capture_path.empty()) fail("--capture-replay", "expected an empty existing output directory");
        } else if (option == "--frame-timing" && timing_path.empty() && i+1 < args.size()) {
            timing_path=args[++i];
            if (timing_path.empty()) fail("--frame-timing","expected a new CSV path");
        } else if (option == "--replay-roster" && !replay_roster && i + 2 < args.size()) {
            const auto a = character_id(args[++i]);
            const auto b = character_id(args[++i]);
            replay_roster = std::array{a, b};
        }
        else if ((option == "--flow-replay" || option == "--desktop-flow-replay") &&
                 flow_replay_path.empty() && i + 1 < args.size()) {
            visual_flow_replay = option == "--desktop-flow-replay";
            flow_replay_path = args[++i];
            if (flow_replay_path.empty()) fail("--flow-replay", "expected a replay path");
        } else if (option == "--save-dir" && save_dir.empty() && i + 1 < args.size()) {
            save_dir = args[++i];
            if (save_dir.empty()) fail("--save-dir", "expected a directory");
        } else if ((option == "--replay" || option == "--desktop-replay") &&
                 replay_path.empty() && i + 1 < args.size()) {
            visual_replay = option == "--desktop-replay";
            replay_path = args[++i];
            if (replay_path.empty()) fail("--replay", "expected an input file");
        } else if (option == "--ticks" && !explicit_ticks && i + 1 < args.size()) {
            explicit_ticks = true;
            const auto s = args[++i].u8string();
            const auto* first = reinterpret_cast<const char*>(s.data());
            const auto* last = first + s.size();
            const auto [end, error] = std::from_chars(first, last, ticks);
            if (error != std::errc{} || end != last || ticks < 1 || ticks > 10000) fail("--ticks", "expected 1..10000");
        } else {
            usage();
            return 2;
        }
    }
    if (!author_ui && (!author_page.empty() || !author_state.empty() || !author_locale.empty() || !author_build.empty() || !author_output.empty()))
        fail("--ui-preview","author UI options require --ui-preview");
    if (author_ui && (enable_native || direct || direct_ui || relay || !save_dir.empty() || !replay_path.empty() || verify_install ||
                     (!author_state.empty() && author_page.empty()) || (headless && !author_output.empty())))
        fail("--ui-preview","no native, network, save directory or battle replay allowed; a state requires its page");
#ifdef __ANDROID__
    if (author_ui) fail("--ui-preview","requires the desktop authoring host");
#endif
    if (direct_ui && (direct || relay || !enable_native || smoke || verify_install || !replay_path.empty() ||
                    (headless && flow_replay_path.empty()))) fail("--local-direct-ui","requires native flow on a standalone desktop or flow replay");
#ifndef _WIN32
    if (direct_ui || relay) fail("peer relay","requires Windows");
#endif
    if ((direct_delay || direct_hp || direct_no_startup) && ((!direct && !direct_ui) || flow_replay_path.empty()))
        fail("--direct-test","only available with a direct flow replay");
    if (direct) {
#ifndef _WIN32
        fail("--direct-match","requires the Windows loopback provider");
#endif
        if (!enable_native || save_dir.empty() || smoke || verify_install || !replay_path.empty() ||
            (headless && flow_replay_path.empty()))
            fail("--direct-match","requires --native and an isolated --save-dir; use flow replay for headless");
        direct->test_delay_ms=direct_delay.value_or(0);
    }
    if (relay && (direct || direct_ui || !enable_native || save_dir.empty() || smoke || verify_install || headless ||
                  !replay_path.empty() || !flow_replay_path.empty() || direct_delay || direct_hp || direct_no_startup))
        fail("--peer-relay","requires a standalone authorized Windows launch with a separate save directory; QA timings cannot be used");
    if (paced_fps_replay && (!visual_flow_replay || !capture_path.empty() || !timing_path.empty() || smoke || headless))
        fail("--paced-fps-replay","requires desktop flow replay without smoke, capture or frame-timing");
    if (explicit_capture_stride && capture_path.empty()) fail("--capture-stride", "requires --capture-replay");
    if ((headless && smoke) || (explicit_ticks && !headless) ||
        (!capture_path.empty() && !visual_replay && !visual_flow_replay) ||
        ((explicit_capture_start || explicit_capture_count || capture_audio) && capture_path.empty()) ||
        (!pointer_path.empty() && (!visual_flow_replay || capture_path.empty())) ||
        (!physical_path.empty() && (!visual_flow_replay || !enable_native || capture_path.empty())) ||
        (!timing_path.empty() && ((!visual_replay && !visual_flow_replay) || !capture_path.empty())) ||
        (replay_roster && replay_path.empty()) ||
        (!flow_replay_path.empty() && (visual_flow_replay == headless ||
            smoke || explicit_ticks || !replay_path.empty())) ||
        (!replay_path.empty() && (!enable_native || explicit_ticks || smoke || visual_replay == headless))) {
        usage();
        return 2;
    }

    std::error_code ec;
    if (!capture_path.empty()) std::cout << std::unitbuf;
    const auto root = fs::canonical(args[1], ec);
    if (ec || !fs::is_directory(root, ec)) fail("--game", "expected an existing project directory");
    const auto game = parse_game(read_project_json(root, "game.json", "game.json", 64 * 1024));
    std::unique_ptr<waterengine::runner::NativeMatch> match;
    std::string level, recipe;
    we_match_frame_v1 presented{};
    auto presentation = game.presentation.empty() ? std::nullopt :
        std::optional{read_presentation(root,game.presentation,game.level,enable_native)};
    if(no_declaration_dim && presentation && presentation->declaration_dim) presentation->declaration_dim->enabled=false;
    if(reduce_clash_flash && presentation && presentation->melee_clash_feedback)
        presentation->melee_clash_feedback->reduced_flash=true;
    if (game.render_profile != waterengine::runner::RenderProfile::legacy) {
        if (!presentation || presentation->levels.empty()) {
            fail("game.json.render_profile","a studio profile requires a presentation with a level");
        }
        const auto defaults=waterengine::runner::desktop_render_profile(game.render_profile);
        for (auto& [_,level]:presentation->levels) {
            // Explicit art direction, including Toon overrides, is never replaced.
            if (!level.environment && level.material_overrides.empty()) {
                waterengine::runner::SceneEnvironment e;
                e.key_rgb=0xfff1e3; e.fill_rgb=0xd4e2f4; e.background_rgb=0x40536c;
                e.key_yaw_degrees=-40; e.key_elevation_degrees=44;
                e.pbr=waterengine::runner::ScenePbr{42000,16000,defaults.shadow_map,{}};
                level.environment=std::move(e);
            }
            if (level.environment) {
                auto& e=*level.environment;
#ifdef __ANDROID__
                const auto cap=waterengine::runner::studio_android_budget();
                e.mobile.max_point_lights=std::min(e.mobile.max_point_lights,cap.lights);
                e.mobile.max_shadow_map_size=std::min(e.mobile.max_shadow_map_size,cap.shadow);
                e.mobile.sky_max_face=std::min(e.mobile.sky_max_face,cap.sky);
                e.mobile.reflection_max_face=std::min(e.mobile.reflection_max_face,cap.reflection);
#endif
                if (e.pbr) e.pbr->shadow_map_size=std::min(e.pbr->shadow_map_size,defaults.shadow_map);
            }
        }
    }
    waterengine::runner::VisualSelection visuals{game.level};
    if (duel_intro_replay && (!visual_flow_replay || !enable_native || direct || direct_ui || relay))
        fail("--duel-intro-replay", "requires a standalone --native --desktop-flow-replay");
    const bool use_flow = !verify_install && replay_path.empty() && (author_ui || !game.flow.empty());
    if (!flow_replay_path.empty() && !use_flow) fail("--flow-replay", "requires game.json.flow_script");
    if ((direct || direct_ui || relay) && (!use_flow || !presentation)) fail("direct match","requires authored flow and presentation");
    visuals.active = enable_native && !use_flow;
    const auto create = [&](std::string_view content, std::string_view arena,
                            const we_match_launch_v1* launch = nullptr) {
        const we_match_setup_v1 setup{42, 0, arena.data(), static_cast<uint32_t>(arena.size())};
        return std::make_unique<waterengine::runner::NativeMatch>(game.module, setup, content, launch);
    };
    const bool draw_melee=!headless && presentation &&
        std::any_of(presentation->characters.begin(),presentation->characters.end(),
                    [](const auto& it){return it.second.action_effects_authority;});
    const bool draw_projectiles=!headless && presentation && !presentation->projectile_atlases.empty();
    const auto refresh_presentation = [&] {
        if (match && (!headless || use_flow)) {
            visuals.pose = match->visual();
            visuals.clock = match->clock();
            visuals.confirmed = match->presentation();
            visuals.motion = match->motion();
            if (draw_melee) visuals.melee = match->melee();
            if (draw_projectiles) visuals.projectiles = match->projectiles();
        } else {
            visuals.pose.reset();
            visuals.clock.reset();
            visuals.confirmed.reset();
            visuals.motion.reset();
            visuals.melee.reset();
            visuals.projectiles.reset();
        }
    };
    if (enable_native) {
        if (game.module.empty() || game.level.empty()) fail("--native", "game.json must declare match_module and default_level");
        const auto relative = "data/levels/" + game.level + ".json";
        level = read_project_json(root, fs::u8path(relative), relative, 1024 * 1024);
        recipe = cook(root, game);
        if (!use_flow) {
            if (replay_roster) {
                visuals.roster = *replay_roster;
                if (visual_replay && presentation &&
                    (!presentation->characters.contains((*replay_roster)[0]) ||
                     !presentation->characters.contains((*replay_roster)[1])))
                    fail("--replay-roster", "character ID not present in manifest");
                const auto catalog = cook_catalog(root, game);
                const we_match_launch_v1 launch{sizeof(we_match_launch_v1), {(*replay_roster)[0], (*replay_roster)[1]},
                    1, 3, catalog.empty() ? nullptr : catalog.data(), static_cast<uint32_t>(catalog.size())};
                match = create(recipe, level, &launch);
            } else match = create(recipe, level);
            presented = match->frame();
            refresh_presentation();
            if (verify_install && !game.flow.empty()) {
                const auto catalog = cook_catalog(root, game);
                const we_match_launch_v1 launch{sizeof(we_match_launch_v1), {1, 1}, 1, 3,
                    catalog.empty() ? nullptr : catalog.data(), static_cast<uint32_t>(catalog.size())};
                const auto configured = create(recipe, level, &launch);
                std::cout << "WATERENGINE_CONFIGURED_MATCH_OK abi=1" << '\n';
            }
        }
        std::cout << "WATERENGINE_NATIVE_OK module=" << game.module << " level=" << game.level << '\n';
    }
    waterengine::script::LuaHost host;
    if(presentation)for(const auto& [id,_]:presentation->flow_ribbons)host.register_flow_ribbon(id);
#if defined(WATERENGINE_RUNNER_DESKTOP) && defined(_WIN32)
    if (!headless && !author_ui) host.configure_frame_rate_overlay();
#endif
    if (presentation) for (const auto& [id,_] : presentation->ui_images) host.register_ui_image(id);
    const auto root_utf8 = root.u8string();
    host.set_data_root(std::string(root_utf8.begin(), root_utf8.end()));
    if (use_flow && !author_ui) {
        if (save_dir.empty()) {
#ifdef _WIN32
            if (const auto* base = _wgetenv(L"LOCALAPPDATA"); base && *base) save_dir = fs::path(base);
#else
            if (const auto* base = std::getenv("XDG_DATA_HOME"); base && *base) save_dir = fs::path(base);
            else if (const auto* home = std::getenv("HOME"); home && *home) save_dir = fs::path(home) / ".local/share";
#endif
            if (!save_dir.empty()) save_dir /= fs::path("WaterEngine") / game.id;
        }
        if (!save_dir.empty()) {
            const auto save_utf8 = fs::absolute(save_dir).u8string();
            host.set_save_root(std::string(save_utf8.begin(), save_utf8.end()));
        }
    }
    // Author adapters can call the real page renderers, including private locals,
    // without loading any adapter code on a regular game or release verification.
    std::string review_adapter;
    if (author_ui) {
        const fs::path path="authoring/ui_preview.lua";
        std::error_code adapter_ec;
        const bool exists=fs::exists(root/path,adapter_ec);
        if (adapter_ec) fail("--ui-preview","cannot inspect optional authoring/ui_preview.lua");
        if (exists) review_adapter="\n\n-- authoring/ui_preview.lua\n"+
            read_project_file(root,path,"authoring/ui_preview.lua",128 * 1024);
    }
    auto source = read_project_file(root, fs::u8path(game.entry), "entry_script " + game.entry, 1024 * 1024);
    if (game.flow.empty()) source+=review_adapter;
    auto result = host.load_chunk(game.entry, source);
    if (!result.ok) fail(game.entry, result.error);
    if (!game.flow.empty() && (use_flow || verify_install)) {
        auto flow_source=read_project_file(root, fs::u8path(game.flow), game.flow, 1024 * 1024);
        flow_source+=review_adapter;
        result = host.load_chunk(game.flow,flow_source);
        if (!result.ok) fail(game.flow, result.error);
    }
    if (author_ui) {
        const auto boot="__we_ui_boot={page='"+author_page+"',state='"+author_state+"',locale='"+author_locale+"'}";
        result=host.load_chunk("author-ui-options",boot);
        if (!result.ok) fail("--ui-preview",result.error);
        result=host.load_chunk("author-ui-gallery",waterengine::runner::author_ui_shell);
        if (!result.ok) fail("--ui-preview",result.error);
    }
    waterengine::config::SimSummary summary{};
    summary.rules_version = 1;
    summary.p1_hp = summary.p1_max_hp = summary.p2_hp = summary.p2_max_hp = 100;
    const auto hud = [&] {
        if (match) {
            presented = match->frame();
            refresh_presentation();
            const auto& frame = presented;
            summary.rules_version = static_cast<uint16_t>(frame.rules_version);
            summary.tick = frame.tick;
            summary.p1_hp = frame.hp[0];
            summary.p1_max_hp = frame.max_hp[0];
            summary.p2_hp = frame.hp[1];
            summary.p2_max_hp = frame.max_hp[1];
            summary.p1_mana = frame.mana[0];
            result = host.eval_hud(summary, false, 0, false);
        } else {
            ++summary.tick;
            result = host.eval_summary(summary);
        }
        if (!result.ok) fail(game.entry + " at tick " + std::to_string(summary.tick), result.error);
        if (result.prompt) std::cout << *result.prompt << '\n';
        if (!host.pending_level_id().empty()) {
            const auto request = host.pending_level_id();
            host.clear_pending_level_id();
            if (!use_flow && !headless && presentation && match && request != visuals.level) {
                if (!valid_id(request) || !presentation->levels.contains(request))
                    fail("load_level " + request, "level is not registered in presentation");
                const auto relative = "data/levels/" + request + ".json";
                auto next = read_project_json(root, fs::u8path(relative), relative, 1024 * 1024);
                auto candidate = create(recipe, next);
                match = std::move(candidate);
                level = std::move(next);
                visuals.level = request;
                ++visuals.generation;
                presented = match->frame();
                refresh_presentation();
            }
            std::cout << "LEVEL_REQUEST " << request << '\n';
        }
        host.clear_emitted_hints();
        if (headless || !presentation) {
            host.clear_audio_cues();
            host.clear_anim_cues();
        }
        if (headless || !presentation) {
            host.clear_camera_cue();
            host.clear_vfx_spawns();
        }
    };
    const auto step = [&](const we_match_input_v1& player, bool restart) {
        if (match) {
            if (restart) {
                try {
                    auto candidate = cook(root, game);
                    if (candidate == recipe) match->restart();
                    else {
                        auto replacement = create(candidate, level);
                        ++visuals.generation;
                        match = std::move(replacement);
                        recipe = std::move(candidate);
                        std::cout << "MATCH_RECIPE_APPLIED new_session=1\n";
                    }
                } catch (const std::exception& e) {
                    std::cerr << "MATCH_RECIPE_RELOAD_REJECTED " << e.what() << '\n';
                }
            } else match->step(player);
        }
        hud();
    };
    using waterengine::script::RunnerInput;
    using waterengine::script::RunnerRequest;
    using waterengine::script::RunnerState;
#ifdef WATERENGINE_RUNNER_DESKTOP
    desktop::RunnerScreenPlayers screen;
#endif
    RunnerState flow_state;
    flow_state.level_id = game.level;
    flow_state.direct_available=direct_ui;
    uint32_t reported_direct_phase=0, reported_direct_tick=0;
    const auto direct_us=[] {
        return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
    };
    const auto begin_direct=[&](const we_match_direct_options_v1* options,std::array<uint32_t,2> seats,
                                  const std::string& level_id,std::string next_level,std::string next_recipe,
                                  const we_match_peer_relay_options_v1* external=nullptr) {
        if (!presentation || !presentation->levels.contains(level_id) ||
            !presentation->characters.contains(seats[0]) || !presentation->characters.contains(seats[1]))
            fail("direct match","character or stage missing from presentation");
        const auto catalog=cook_catalog(root,game);
        const we_match_launch_v1 launch{sizeof(we_match_launch_v1),{seats[0],seats[1]},1,3,
            catalog.empty()?nullptr:catalog.data(),static_cast<uint32_t>(catalog.size())};
        const we_match_setup_v1 setup{42,direct_hp.value_or(0),next_level.data(),static_cast<uint32_t>(next_level.size())};
        auto created=std::make_unique<waterengine::runner::NativeMatch>(game.module,setup,next_recipe,&launch,options,external);
        const auto status=created->direct();
        if (!status) fail("direct match","invalid provider state");
        match=std::move(created);
        level=std::move(next_level); recipe=std::move(next_recipe);
        flow_state.mode=external?"peer_relay":"direct";
        flow_state.level_id=level_id; flow_state.paused=false;
        visuals.level=level_id;
        visuals.direct_startup.reset();
        reported_direct_phase=reported_direct_tick=0;
        flow_state.p1=seats[0]; flow_state.p2=seats[1];
        visuals.roster=seats; visuals.direct_seat=status->local_seat; visuals.direct_rtt_us=0;
        visuals.active=true; ++visuals.generation;
        presented=match->frame(); refresh_presentation();
        std::cout << "RUNNER_DIRECT_OPEN seat=" << status->local_seat << " roster=" << seats[0] << '/' << seats[1]
                  << (external ? " provider=peer_relay virtual_port=" : " endpoint=127.0.0.1:")
                  << (external ? external->virtual_port : options->port) << '\n';
    };
    if (direct || relay) begin_direct(direct?&*direct:nullptr,*direct_roster,game.level,level,recipe,relay?&*relay:nullptr);
    waterengine::runner::DuelIntro duel_intro;
    const auto flow_step = [&](const we_match_input_v1& player, const RunnerInput& ui) {
        visuals.offline_duel_intro_locked=false;
        if (match) {
#ifdef WATERENGINE_RUNNER_DESKTOP
            const bool block_local=host.ui_frame().block_battle_controls;
            const bool physical_profile=!game.desktop_controls.empty();
#else
            const bool block_local=host.ui_frame().block_battle_controls,physical_profile=false;
#endif
            flow_state.duel_intro_step = duel_intro.cue();
            const bool intro_locked = duel_intro.locked();
            visuals.offline_duel_intro_locked=intro_locked && !visuals.direct_seat;
            const auto local = duel_intro.route(player);
            if (duel_intro_replay && flow_state.duel_intro_step)
                std::cout << "RUNNER_DUEL_INTRO step=" << *flow_state.duel_intro_step << " lock=" << intro_locked
                          << " match_tick=" << match->frame().tick << " held=" << local.held
                          << " pressed=" << local.pressed << " x=" << local.x << " z=" << local.z << '\n';
            if (!intro_locked && !flow_state.paused &&
                (visuals.direct_seat || !ui.back || physical_profile || block_local)) {
                // Opening a local modal does not imply pausing the simulation.
                // The legacy profile keeps its old Back-edge pause behaviour.
                const we_match_input_v1 neutral{};
                match->step(block_local || (physical_profile && ui.back) ? neutral : local);
            }
            hud();
            flow_state.tick = presented.tick;
            flow_state.combat_tick = visuals.clock ? std::optional{visuals.clock->combat_tick} : std::nullopt;
            flow_state.round = presented.round;
            flow_state.p1_mana = presented.mana[0];
            flow_state.p2_mana = presented.mana[1];
            const auto action = [&](size_t seat) -> std::optional<waterengine::script::RunnerAction> {
                if (!visuals.pose) return std::nullopt;
                const auto& visual=*visuals.pose;
                const auto pose=visual.pose[seat];
                if (pose >= waterengine::runner::animation_keys.size()) return std::nullopt;
                waterengine::script::RunnerAction a;
                a.pose=waterengine::runner::animation_keys[pose];
                a.serial=visual.action_serial[seat]; a.action_tick=visual.action_tick[seat];
                a.contact=(visual.flags[seat]&WE_VISUAL_CONTACT_ACTIVE) != 0;
                a.dodge=(pose==WE_POSE_DODGE);
                a.perfect_dodge=(visual.flags[seat]&WE_VISUAL_PERFECT_DODGE) != 0;
                if (visuals.confirmed && visuals.confirmed->action_slot[seat])
                    a.skill_slot=visuals.confirmed->action_slot[seat];
                switch (pose) {
                case WE_POSE_ATTACK: a.chain_stage=1; break;
                case WE_POSE_ATTACK_2: a.chain_stage=2; break;
                case WE_POSE_ATTACK_3: a.chain_stage=3; break;
                case WE_POSE_ATTACK_4: a.chain_stage=4; break;
                default: break;
                }
                return a;
            };
            flow_state.p1_action=action(0); flow_state.p2_action=action(1);
            for(size_t seat=0;seat<2;++seat){
                waterengine::script::RunnerActorMotion v;
                v.x=presented.x[seat];v.z=presented.z[seat];
                if(visuals.motion){
                    const auto& m=visuals.motion->actors[seat];
                    if(m.flags&WE_MOTION_HAS_HEIGHT)v.y=m.y;
                    if(m.flags&WE_MOTION_HAS_LOCOMOTION){
                        v.locomotion=m.locomotion;v.grounded=(m.flags&WE_MOTION_GROUNDED)!=0;
                    }
                }
                flow_state.actor_motion[seat]=v;
            }
#ifdef WATERENGINE_RUNNER_DESKTOP
            flow_state.p1_screen_x = screen.legacy[0]; flow_state.p1_screen_y = screen.legacy[1];
            flow_state.p2_screen_x = screen.legacy[2]; flow_state.p2_screen_y = screen.legacy[3];
            flow_state.head_ui_anchors=!headless;
            flow_state.screen_head=screen.head;
            flow_state.screen_body=screen.body;
#endif
            flow_state.received={};
            flow_state.local_seat.reset();
            if (const auto h=match->combat_hud()) {
                if (h->local_seat) flow_state.local_seat=h->local_seat;
                for (size_t i=0;i<2;++i) {
                    const auto& v=h->received[i];
                    if (!v.hits) continue;
                    flow_state.received[i]=waterengine::script::RunnerCombo{v.hit_tick,v.damage,v.hits,v.rate_bp,v.limit_percent,v.source,
                        (v.flags & WE_HUD_COUNTER)!=0, (v.flags & WE_HUD_LIMIT_BREAK)!=0};
                }
            }
            if (const auto& buttons = match->buttons()) {
                flow_state.p1_buttons = (*buttons)[0];
                flow_state.p2_buttons = (*buttons)[1];
            } else {
                flow_state.p1_buttons.reset();
                flow_state.p2_buttons.reset();
            }
            constexpr const char* phases[]{"fighting", "p1_win", "p2_win", "draw"};
            const auto phase = presented.phase < std::size(phases) ? phases[presented.phase] : "draw";
            if (flow_state.phase == "fighting" && presented.phase != WE_MATCH_FIGHTING)
                std::cout << "RUNNER_MATCH_RESULT phase=" << phase << " tick=" << presented.tick
                          << " round=" << presented.round << '\n';
            flow_state.phase = phase;
            if (visuals.direct_seat) {
                const auto status=match->direct();
                if (!status) fail("direct match","invalid runtime status");
                const auto& s=*status;
                visuals.direct_confirmed_tick = s.phase==WE_DIRECT_PLAYING ?
                    std::optional{s.confirmed_tick} : std::nullopt;
                flow_state.local_seat=s.local_seat;
                visuals.direct_rtt_us=s.phase==WE_DIRECT_PLAYING ? s.rtt_us : 0;
                visuals.direct_startup={};
                if (!direct_no_startup && !headless && s.phase==WE_DIRECT_PLAYING) {
                    const auto hint=match->direct_startup();
                    if (hint && hint->local_seat==s.local_seat) {
                        visuals.direct_startup=hint;
                        visuals.direct_startup_observed_us=direct_us();
                    }
                }
                if (s.phase==WE_DIRECT_WAITING) flow_state.phase="direct_waiting";
                if (s.phase==WE_DIRECT_PEER_LEFT) flow_state.phase="direct_peer_left";
                if (s.phase==WE_DIRECT_FAILED) {
                    flow_state.phase="direct_failed";
                    constexpr const char* reasons[]{"","direct_open_failed","direct_selection_mismatch",
                        "direct_timeout","direct_protocol_error","direct_remote_closed","direct_relay_unavailable"};
                    flow_state.error=reasons[s.error];
                }
                if (s.phase!=reported_direct_phase) {
                    std::cout << "RUNNER_DIRECT_STATE seat=" << s.local_seat << " phase=" << s.phase
                              << " error=" << s.error << " tick=" << presented.tick << " rtt_us=" << s.rtt_us
                              << " corrections=" << s.corrections << " longest=" << s.longest_correction
                              << " window_limit=" << s.window_limited_pulses << '\n';
                    reported_direct_phase=s.phase;
                }
                if (!flow_replay_path.empty() && reported_direct_tick!=presented.tick) {
                    std::cout << "RUNNER_DIRECT_FRAME seat=" << s.local_seat << " tick=" << presented.tick
                              << " hp=" << presented.hp[0] << '/' << presented.hp[1]
                              << " phase=" << presented.phase << " state=" << presented.state_digest
                              << " events=" << presented.event_digest << '\n';
                    reported_direct_tick=presented.tick;
                }
                if (s.last_input_confirm_us && (!visuals.direct_confirm_observed_us || visuals.direct_input_tick!=s.last_input_tick)) {
                    visuals.direct_input_tick=s.last_input_tick;
                    visuals.direct_input_confirm_us=s.last_input_confirm_us;
                    visuals.direct_confirm_observed_us=direct_us();
                }
            }
        }
        const auto update = host.eval_runner_update(flow_state, ui);
        if (!update.ok) fail(author_ui ? "--ui-preview" : game.flow, update.error);
        if (author_ui) {
            if (host.take_runner_request()) std::cout << "WATERENGINE_UI_PREVIEW_BLOCKED_RUNTIME_REQUEST\n";
            host.clear_pending_level_id();
            host.clear_audio_cues();
            host.clear_anim_cues();
            host.clear_vfx_spawns();
            if (headless) host.clear_camera_cue();
            return;
        }
        flow_state.error.clear();
        if (const auto request = host.take_runner_request()) {
            try {
                switch (request->kind) {
                case RunnerRequest::Kind::start: {
                    if (visuals.direct_seat) fail("start_match","leave direct match first");
                    if (!enable_native) fail("start_match","native match module is not enabled");
                    if (!valid_id(request->level)) fail("start_match.level", "invalid level ID");
                    if (presentation && (!presentation->levels.contains(request->level) ||
                        !presentation->characters.contains(request->p1) || !presentation->characters.contains(request->p2)))
                        fail("start_match", "missing the selected scene or role in presentation manifest");
                    const auto relative = "data/levels/" + request->level + ".json";
                    auto next_level = read_project_json(root, fs::u8path(relative), relative, 1024 * 1024);
                    auto next_recipe = cook(root, game);
                    const auto catalog = cook_catalog(root, game);
                    const we_match_launch_v1 launch{sizeof(we_match_launch_v1), {request->p1, request->p2},
                        request->mode == "practice" ? 2u : 1u, request->cpu,
                        catalog.empty() ? nullptr : catalog.data(), static_cast<uint32_t>(catalog.size())};
                    auto next = create(next_recipe, next_level, &launch);
                    match = std::move(next);
                    level = std::move(next_level);
                    recipe = std::move(next_recipe);
                    flow_state.mode = request->mode;
                    duel_intro.start(!headless && !smoke && (flow_replay_path.empty() || duel_intro_replay)
                        ? request->duel_intro_steps : 0);
                    flow_state.paused = false;
                    flow_state.level_id = request->level;
                    flow_state.p1 = request->p1;
                    flow_state.p2 = request->p2;
                    visuals.level = request->level;
                    visuals.roster = {request->p1, request->p2};
                    visuals.active = true;
                    ++visuals.generation;
                    presented = match->frame();
                    refresh_presentation();
                    std::cout << "RUNNER_MATCH_START mode=" << request->mode << " roster=" << request->p1 << '/'
                              << request->p2 << " level=" << request->level << " cpu=" << request->cpu << '\n';
                    break;
                }
                case RunnerRequest::Kind::direct: {
                    if (!direct_ui || match) fail("direct match","unavailable outside a Windows local-direct menu");
                    if (!valid_id(request->level) || request->direct_port<1024 || request->direct_port>65535)
                        fail("direct match","invalid IP direct selection");
                    const we_match_direct_options_v1 options{sizeof(we_match_direct_options_v1),
                        uint32_t(request->mode=="host"?WE_DIRECT_HOST:WE_DIRECT_JOIN),request->direct_port,request->direct_port,
                        direct_delay.value_or(0),0};
                    const auto relative="data/levels/"+request->level+".json";
                    begin_direct(&options,{request->p1,request->p2}, request->level,
                        read_project_json(root,fs::u8path(relative),relative,1024*1024),cook(root,game));
                    break;
                }
                case RunnerRequest::Kind::restart:
                    if (visuals.direct_seat) fail("restart_match","create a new direct match on both peers");
                    if (!match) fail("restart_match", "no active match");
                    match->restart();
                    flow_state.paused = false;
                    presented = match->frame();
                    refresh_presentation();
                    duel_intro.start(0);
                    std::cout << "RUNNER_MATCH_RESTART round=" << presented.round << '\n';
                    break;
                case RunnerRequest::Kind::menu:
                    match.reset();
                    presented = {};
                    flow_state = RunnerState{};
                    duel_intro.start(0);
                    flow_state.level_id = game.level;
                    flow_state.direct_available=direct_ui;
                    visuals.direct_seat=0; visuals.direct_rtt_us=0; visuals.direct_confirm_observed_us=0;
                    visuals.direct_confirmed_tick.reset();
                    visuals.direct_startup.reset();
                    visuals.active = false;
                    visuals.pose.reset();
                    visuals.clock.reset();
                    visuals.confirmed.reset();
                    visuals.motion.reset();
                    visuals.melee.reset();
                    visuals.projectiles.reset();
                    ++visuals.generation;
                    break;
                case RunnerRequest::Kind::pause:
                    if (visuals.direct_seat) fail("pause_match","direct matches do not pause");
                    if (!match || presented.phase != WE_MATCH_FIGHTING) fail("pause_match", "no active fight");
                    flow_state.paused = request->paused;
                    break;
                }
            } catch (const std::exception& e) {
                flow_state.error = e.what();
                std::cerr << "RUNNER_REQUEST_REJECTED " << e.what() << '\n';
            }
        }
        visuals.paused=flow_state.paused;
        if (headless || !visuals.active) host.clear_anim_cues();
        if (headless || !presentation) host.clear_audio_cues();
        if (headless) {
            // Pure flow projects have no match and never call hud(). With no
            // renderer, discard one update's presentation commands here.
            host.clear_camera_cue();
            host.clear_vfx_spawns();
        }
    };
    auto direct_next=std::chrono::steady_clock::now();
    const auto play_flow = [&](const waterengine::runner::MatchReplayStep& item,
                               const RunnerInput* routed=nullptr,const we_match_input_v1* physical=nullptr) {
        if (visuals.direct_seat) {
            const auto now=std::chrono::steady_clock::now();
            if (direct_next<now-std::chrono::milliseconds(40)) direct_next=now;
            std::this_thread::sleep_until(direct_next);
            direct_next+=std::chrono::microseconds(16667);
        }
        const auto keys = item.p[1].pressed;
        if (keys & ~127u) fail("--flow-replay", "unknown UI edge bit");
        RunnerInput next{bool(keys & 1),bool(keys & 2),bool(keys & 4),bool(keys & 8),
            bool(keys & 16),bool(keys & 32),item.restart || bool(keys & 64)};
        if (routed) {
            next.menu_item=routed->menu_item; next.ui_event=routed->ui_event;
            next.preview_pointer=routed->preview_pointer;
            next.preview_visible_fighter=routed->preview_visible_fighter;
            next.preview_failed_fighter=routed->preview_failed_fighter;
            next.desktop_window=routed->desktop_window;
            next.touch_preview=routed->touch_preview;
            if(routed->touch_preview)next.restart|=routed->restart;
            next.up|=routed->up; next.down|=routed->down; next.left|=routed->left; next.right|=routed->right;
            next.confirm|=routed->confirm; next.back|=routed->back;
        }
        flow_step(physical ? *physical : item.p[0],next);
    };
    if (!headless) {
#ifdef WATERENGINE_RUNNER_DESKTOP
        std::optional<desktop::ProjectDesktopControls> desktop_controls;
        if (!game.desktop_controls.empty()) {
            desktop_controls.emplace();
            const auto path=fs::u8path(game.desktop_controls);
            const auto text=read_project_json(root,path,"desktop_controls",16*1024);
            JsonValue data;
            std::string field,reason;
            const auto reject=[](std::string field,std::string reason) { fail("desktop_controls."+field,reason); };
            if (!waterengine::config::parse_strict_json(text,data,field,reason)) reject(field,reason);
            if (!data.is_object()) reject("","expected schema, move, buttons");
            const auto& config=data.as_object();
            if (config.size()!=(3u + unsigned(config.contains("direction_buttons")) + unsigned(config.contains("double_tap"))) ||
                !config.contains("schema") || !config.contains("move") || !config.contains("buttons") ||
                !config.at("schema").is_int() || config.at("schema").as_int()!=1 ||
                !config.at("move").is_object() || !config.at("buttons").is_object())
                reject("","expected schema 1 plus move and buttons objects");
            const auto device_name=[&](const JsonValue& v,std::string field) {
                if (!v.is_string() || v.as_string().empty() || v.as_string().size()>36 || contains_control(v.as_string()))
                    reject(field,"expected a short SDL physical key name or MouseLeft/Middle/Right/X1/X2");
                return v.as_string();
            };
            const auto& move=config.at("move").as_object();
            const std::array<const char*,4> directions{"left","right","forward","back"};
            if (move.size()!=directions.size()) reject("move","requires left/right/forward/back");
            for (size_t i=0;i<directions.size();++i) {
                const auto* d=directions[i];
                if (!move.contains(d)) reject("move","requires left/right/forward/back");
                desktop_controls->move[i]=device_name(move.at(d),std::string("move.")+d);
            }
            unsigned all_bits{};
            for (const auto& [key,names] : config.at("buttons").as_object()) {
                unsigned bit{};
                const auto end=key.data()+key.size();
                const auto [at,ec]=std::from_chars(key.data(),end,bit);
                if (at!=end || ec!=std::errc{} || !bit || bit>256 || (bit&(bit-1)) ||
                    std::to_string(bit)!=key || !names.is_array() || names.as_array().empty() || names.as_array().size()>8)
                    reject("buttons."+key,"expected one ABI bit (1..256) with 1..8 input aliases");
                all_bits|=bit;
                unsigned index=0;
                for (auto value=bit;value>1;value>>=1) ++index;
                for (const auto& name:names.as_array()) desktop_controls->buttons[index].push_back(device_name(name,"buttons."+key));
            }
            if (const auto item=config.find("direction_buttons");item!=config.end()) {
                if (!item->second.is_object()) reject("direction_buttons","expected local direction and ABI bit pairs");
                for (const auto& [dir,bit]:item->second.as_object()) {
                    const auto slot=std::find(directions.begin(),directions.end(),dir);
                    if (slot==directions.end() || !bit.is_int() || bit.as_int()<1 || bit.as_int()>256)
                        reject("direction_buttons."+dir,"expected direction and one ABI bit in 1..256");
                    const auto mask=unsigned(bit.as_int());
                    if ((mask&(mask-1)) || (all_bits&mask))
                        reject("direction_buttons."+dir,"expected a single bit not assigned to an action");
                    desktop_controls->direction_buttons[size_t(slot-directions.begin())]=uint16_t(mask);
                    // Directions may share a bit; the desktop ORs held directions before latching edges.
                }
            }
            if (const auto item=config.find("double_tap");item!=config.end()) {
                const auto key_path=std::string("double_tap");
                if (!item->second.is_object()) reject(key_path,"expected window and key list");
                const auto& g=item->second.as_object();
                if (g.size()!=2 || !g.contains("within_ticks") || !g.contains("keys") ||
                    !g.at("within_ticks").is_int() || g.at("within_ticks").as_int()<1 ||
                    g.at("within_ticks").as_int()>60 || !g.at("keys").is_array() ||
                    g.at("keys").as_array().empty() || g.at("keys").as_array().size()>8)
                    reject(key_path,"expected within_ticks (1..60) and 1..8 key bindings");
                desktop_controls->double_tap_window=uint8_t(g.at("within_ticks").as_int());
                unsigned pulses=0, edges=0;
                const auto pulse_bit=[&](const JsonValue& v) {
                    if (!v.is_int() || (v.as_int()!=512 && v.as_int()!=1024 && v.as_int()!=2048))
                        reject(key_path,"expected a pulse bit (512, 1024 or 2048)");
                    return uint16_t(v.as_int());
                };
                for (const auto& row:g.at("keys").as_array()) {
                    if (!row.is_object()) reject(key_path,"expected key and pulse");
                    const auto& v=row.as_object();
                    if (v.size()!=(v.contains("edge") ? 3u : 2u) || !v.contains("key") || !v.contains("pulse"))
                        reject(key_path,"expected key, pulse and optional edge");
                    const auto pulse=pulse_bit(v.at("pulse"));
                    const auto edge=v.contains("edge") ? pulse_bit(v.at("edge")) : uint16_t(0);
                    if ((pulses & pulse) || (edges & pulse) || (pulses & edge) || (edge && edge==pulse))
                        reject(key_path,"unique gesture bits may not alias any edge bit");
                    pulses|=pulse;
                    edges|=edge;
                    desktop_controls->double_tap.push_back({device_name(v.at("key"),key_path+".key"),pulse,edge});
                }
            }
        }
        if(paced_fps_replay && (!visual_flow_replay || !capture_path.empty() || !timing_path.empty() || smoke || headless))
            fail("--paced-fps-replay","requires desktop flow replay without smoke, capture or frame-timing");
        if (visual_replay && !presentation) fail("--desktop-replay", "requires a presentation manifest");
        const auto replay = visual_flow_replay ? waterengine::runner::load_match_replay(flow_replay_path)
                           : visual_replay ? waterengine::runner::load_match_replay(replay_path)
                                          : decltype(waterengine::runner::load_match_replay(replay_path)){};
        size_t cursor = 0;
        bool replay_done = false;
        if (!timing_path.empty() && (fs::exists(timing_path,ec) || ec ||
            (!timing_path.parent_path().empty() && (!fs::is_directory(timing_path.parent_path(),ec) || ec))))
            fail("--frame-timing","expected a new output file with an existing parent");
        if (visual_replay && timing_path.empty()) trace(match->frame());
        const auto window_tick = [&](we_match_input_v1& input, const RunnerInput& controls) {
            if (visual_flow_replay) {
                const auto& item = replay.at(cursor++);
                const bool routed_input=!physical_path.empty() || (mobile_touch_preview && !pointer_path.empty());
                if (!routed_input) input = item.p[0];
                play_flow(item,&controls,routed_input ? &input : nullptr);
                replay_done = cursor == replay.size();
                return;
            }
            if (use_flow) { flow_step(input, controls); return; }
            if (!visual_replay) { step(input, controls.restart); return; }
            const auto& item = replay.at(cursor++);
            input = item.p[0];
            if (item.restart) match->restart();
            else match->step(item.p[0], &item.p[1]);
            hud();
            if (timing_path.empty()) trace(match->frame());
            replay_done = cursor == replay.size();
        };
        std::optional<desktop::RunnerReplayCapture> capture;
        if (!capture_path.empty()) {
            const auto path = fs::canonical(capture_path, ec);
            if (ec || !fs::is_directory(path, ec) || !fs::is_empty(path, ec) || ec)
                fail("--capture-replay", "expected an empty existing output directory");
            if (capture_start >= replay.size()) fail("--capture-from-step", "step is outside replay");
            capture = desktop::RunnerReplayCapture{path,capture_stride,capture_start,capture_count,capture_audio};
            if (!pointer_path.empty()) capture->pointers=read_pointer_fixture(pointer_path,replay.size());
            if (!physical_path.empty()) {
                if (!desktop_controls) fail("--capture-physical-input","requires project desktop_controls");
                capture->physical=read_physical_fixture(physical_path,replay.size());
            }
        }
        const auto icon = game.window_icon.empty() ? fs::path{} :
            project_file(root, fs::u8path(game.window_icon), "game.json.window.icon");
        std::optional<waterengine::runner::touch_preview::Layout> phone;
        const auto touch_file=game.touch.empty()?"data/touch_layout.json":game.touch;
        std::error_code touch_ec;
        const bool available_touch=author_ui && game.width>=game.height &&
            fs::is_regular_file(root / fs::u8path(touch_file),touch_ec);
        if(mobile_touch_preview || available_touch){
            if(game.width<game.height)fail("--mobile-touch-preview","requires a landscape project window");
            phone=waterengine::runner::touch_preview::parse(
                read_project_json(root,fs::u8path(touch_file),touch_file,64*1024));
        }
        std::optional<desktop::AuthorUiDesktop> author_opts;
        if (author_ui) {
            if (!author_output.empty()) {
                author_output=fs::canonical(author_output,ec);
                if (ec || !fs::is_directory(author_output,ec) || ec)
                    fail("--ui-output","expected an existing output folder");
            }
            author_opts.emplace(desktop::AuthorUiDesktop{author_output,author_build,mobile_touch_preview});
        }
        host.set_screenshot_supported(true);
        const auto window = desktop::run_project_window(game.title, game.width, game.height,
            host, window_tick, enable_native ? &presented : nullptr, presentation ? &*presentation : nullptr,
            visuals, smoke, use_flow, (visual_replay || visual_flow_replay) ? &replay_done : nullptr,
            capture ? &*capture : nullptr, &screen, timing_path.empty() ? nullptr : &timing_path,
            desktop_controls ? &*desktop_controls : nullptr, icon,game.frame_rate_overlay && !author_ui,paced_fps_replay,
            phone ? &*phone:nullptr,phone ? &flow_state:nullptr,game.render_profile,
            author_opts ? &*author_opts : nullptr);
        if (!window.error.empty()) fail("desktop", window.error);
        std::cout << "WATERENGINE_GRAPHICS_OK id=" << game.id << " frames=" << window.frames << '\n';
        return 0;
#elif defined(__ANDROID__)
        if(mobile_touch_preview)fail("--mobile-touch-preview","only Windows desktop supports this preview");
        std::filesystem::path controls;
        const auto touch_file = game.touch.empty() ? "data/touch_layout.json" : game.touch;
        std::error_code te;
        if (!game.touch.empty() || fs::exists(root / fs::u8path(touch_file),te))
            controls = project_file(root,fs::u8path(touch_file),"touch layout");
        const auto android_tick = [&](const we_match_input_v1& input,const RunnerInput& controls_input) {
            if (use_flow) flow_step(input,controls_input);
            else step(input,controls_input.restart);
        };
        waterengine::runner::android::run(host,android_tick,[&]() -> const RunnerState& { return flow_state; },
            enable_native ? &presented : nullptr,presentation ? &*presentation : nullptr,visuals,controls,game.frame_rate_overlay);
        return 0;
#else
        fail("desktop", "build WaterEngine with WATERENGINE_DESKTOP=ON or use --headless");
#endif
    }
    if(mobile_touch_preview)fail("--mobile-touch-preview","requires a Windows graphical session");
    if (!replay_path.empty()) {
        const auto replay = waterengine::runner::load_match_replay(replay_path);
        trace(match->frame());
        for (const auto& item : replay) {
            if (item.restart) match->restart();
            else match->step(item.p[0], &item.p[1]);
            hud();
            trace(match->frame());
        }
        ticks = static_cast<unsigned>(replay.size());
    } else {
        if (!flow_replay_path.empty()) {
            const auto playback = waterengine::runner::load_match_replay(flow_replay_path);
            for (const auto& item : playback) play_flow(item);
            ticks = static_cast<unsigned>(playback.size());
        } else for (unsigned i = 0; i < ticks; ++i) {
            if (use_flow) flow_step({}, {});
            else step({}, false);
        }
    }
    if (match) {
        const auto& final = match->frame();
        std::cout << "MATCH_END p1_hp=" << final.hp[0] << " p2_hp=" << final.hp[1] << " p1_x="
                  << final.x[0] << " p2_x=" << final.x[1] << '\n';
    }
    std::cout << "WATERENGINE_GAME_OK id=" << game.id << " ticks=" << ticks
              << " resolution=" << game.width << 'x' << game.height;
    if (!game.level.empty()) std::cout << " default_level=" << game.level;
    std::cout << '\n';
    return 0;
}
} // namespace

#ifndef __ANDROID__
#ifdef _WIN32
int wmain(int argc, wchar_t** argv)
#else
int main(int argc, char** argv)
#endif
{
    try {
        std::vector<fs::path> args;
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
        return run(args);
    } catch (const std::exception& e) {
        std::cerr << "WATERENGINE_GAME_ERROR " << e.what() << '\n';
        return 1;
    }
}


#else
#include <jni.h>
#include <android/log.h>
#include <atomic>
#include <chrono>
#include <thread>

namespace {
std::atomic<bool> android_foreground{false};
fs::path private_path(JNIEnv* env, jstring path) {
    if (!path) throw std::runtime_error("missing app-private path");
    const char* raw = env->GetStringUTFChars(path, nullptr);
    if (!raw) throw std::runtime_error("cannot decode app-private path");
    const std::string copy(raw);
    env->ReleaseStringUTFChars(path, raw);
    return fs::u8path(copy);
}
}
extern "C" JNIEXPORT void JNICALL
Java_org_waterengine_project_MainActivity_nativeForeground(JNIEnv*, jclass, jboolean active) {
    android_foreground.store(active != JNI_FALSE);
}

extern "C" JNIEXPORT jstring JNICALL
Java_org_waterengine_project_MainActivity_nativeVerify(JNIEnv* env, jclass, jstring game,
                                                        jstring save) {
    std::string result;
    try {
        const auto root = private_path(env, game);
        const auto saves = private_path(env, save);
        const auto manifest = parse_game(read_project_json(root, "game.json", "game.json", 64 * 1024));
        std::vector<fs::path> args{"--game", root, "--headless", "--verify-install", "--save-dir", saves};
        if (!manifest.module.empty()) args.emplace_back("--native");
        for (unsigned i = 0; i < 75 && !android_foreground.load(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        if (!android_foreground.load()) throw std::runtime_error("application is not in the foreground");
        if (run(args) != 0) throw std::runtime_error("invalid game assets or required match module");
        fs::create_directories(saves);
        const auto probe = saves / "host-verify.sav";
        std::string bytes, body;
        if (!waterengine::config::write_file_atomic(probe, waterengine::config::seal_checksum_line("host-check")) ||
            !waterengine::config::read_file_text(probe, bytes) ||
            !waterengine::config::verify_checksum_line(bytes, body) || body != "host-check")
            throw std::runtime_error("private save probe failed");
        result = "ANDROID_PROJECT_CHECK_OK abi=arm64-v8a mode=diagnostic save=ok";
    } catch (const std::exception& e) {
        result = std::string("ANDROID_PROJECT_CHECK_ERROR ") + e.what();
    }
    __android_log_write(ANDROID_LOG_INFO, "WaterEngineProject", result.c_str());
    return env->NewStringUTF(result.c_str());
}
extern "C" JNIEXPORT jstring JNICALL
Java_org_waterengine_project_PlayerActivity_nativePlay(JNIEnv* env, jobject activity, jstring game,
                                                       jstring save, jlong ui_session) {
    std::string result;
    try {
        const auto root = private_path(env, game);
        const auto saves = private_path(env, save);
        const auto manifest = parse_game(read_project_json(root,"game.json","game.json",64*1024));
        std::vector<fs::path> args{"--game",root,"--save-dir",saves};
        if (!manifest.module.empty()) args.emplace_back("--native");
        waterengine::runner::android::ActivityBinding binding(env,activity,ui_session);
        if (run(args) != 0) throw std::runtime_error("Android Runner rejected this project");
        result = "ANDROID_PROJECT_PLAYER_STOPPED";
    } catch (const std::exception& e) {
        result = std::string("ANDROID_PROJECT_PLAYER_ERROR ") + e.what();
    }
    __android_log_write(ANDROID_LOG_INFO,"WaterEngineProject",result.c_str());
    return env->NewStringUTF(result.c_str());
}
#endif // !__ANDROID__
