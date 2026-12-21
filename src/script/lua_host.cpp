#include "waterengine/bitmap_text.hpp"
#include "waterengine/camera_projection.hpp"
#include "waterengine/config/json_ref_resolver.hpp"
#include "waterengine/lua_host.hpp"
#include "waterengine/runner/duel_intro.hpp"
#include "waterengine/config/atomic_save.hpp"
#include "waterengine/config/strict_json.hpp"

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <sstream>

namespace waterengine::script {

void* LuaHost::guarded_alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    auto* st = static_cast<AllocState*>(ud);
    const size_t old_bytes = ptr ? osize : 0;
    if (nsize == 0) {
        if (ptr) {
            std::free(ptr);
            st->used = (st->used >= old_bytes) ? (st->used - old_bytes) : 0;
        }
        return nullptr;
    }
    if (nsize > old_bytes) {
        const size_t delta = nsize - old_bytes;
        if (delta > st->limit || st->used > st->limit - delta) {
            return nullptr; // Enforce hard memory cap.
        }
    }
    void* next = std::realloc(ptr, nsize);
    if (!next) return nullptr;
    st->used = st->used - old_bytes + nsize;
    return next;
}

void LuaHost::instruction_hook(lua_State* L, ::lua_Debug*) {
    luaL_error(L, "script instruction limit exceeded");
}

int LuaHost::traceback_handler(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    if (!msg) {
        if (luaL_callmeta(L, 1, "__tostring") && lua_type(L, -1) == LUA_TSTRING) {
            return 1;
        }
        msg = lua_pushfstring(L, "(error object is a %s value)", luaL_typename(L, 1));
    }
    luaL_traceback(L, L, msg, 1);
    return 1;
}

int LuaHost::readonly_newindex(lua_State* L) {
    return luaL_error(L, "attempt to mutate read-only table");
}

int LuaHost::l_emit_hint(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING || lua_type(L, 3) != LUA_TSTRING) {
        host->last_rejected_reason_ = "invalid_argument_type";
        return luaL_error(L, "engine.emit_hint expects (string, string, string)");
    }
    size_t l1 = 0, l2 = 0, l3 = 0;
    const char* s1 = lua_tolstring(L, 1, &l1);
    const char* s2 = lua_tolstring(L, 2, &l2);
    const char* s3 = lua_tolstring(L, 3, &l3);
    if (l1 == 0 || l2 == 0 || l3 == 0) {
        host->last_rejected_reason_ = "empty_argument";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "empty_argument");
        return 2;
    }

    const std::string res_id(s3, l3);
    if (host->valid_resources_.find(res_id) == host->valid_resources_.end()) {
        host->last_rejected_reason_ = "invalid_resource_id";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_resource_id");
        return 2;
    }

    host->emitted_hints_.push_back(EmittedHint{std::string(s1, l1), std::string(s2, l2), res_id});
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_get_entity_health(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (!lua_isinteger(L, 1) || !lua_isinteger(L, 2)) {
        host->last_rejected_reason_ = "invalid_argument_type";
        return luaL_error(L, "engine.get_entity_health expects (integer, integer)");
    }
    const lua_Integer id = lua_tointeger(L, 1);
    const lua_Integer gen = lua_tointeger(L, 2);
    if (id < 1 || size_t(id) > host->entities_.size() || gen <= 0) {
        host->last_rejected_reason_ = "stale_object_handle";
        lua_pushnil(L);
        lua_pushstring(L, "stale_object_handle");
        return 2;
    }
    const auto& slot = host->entities_[size_t(id - 1)];
    if (!slot.alive || slot.generation != uint32_t(gen)) {
        host->last_rejected_reason_ = "stale_object_handle";
        lua_pushnil(L);
        lua_pushstring(L, "stale_object_handle");
        return 2;
    }
    lua_pushinteger(L, slot.health);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_set_hud_state(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING ||
        lua_type(L, 2) != LUA_TSTRING ||
        lua_type(L, 3) != LUA_TNUMBER ||
        lua_type(L, 4) != LUA_TSTRING ||
        lua_type(L, 5) != LUA_TNUMBER ||
        lua_type(L, 6) != LUA_TSTRING ||
        lua_type(L, 7) != LUA_TSTRING ||
        lua_type(L, 8) != LUA_TSTRING ||
        lua_type(L, 9) != LUA_TBOOLEAN ||
        (!lua_isnoneornil(L, 10) && lua_type(L, 10) != LUA_TBOOLEAN)) {
        host->last_rejected_reason_ = "invalid_hud_argument_type";
        return luaL_error(L, "engine.set_hud_state expects (string, string, number, string, number, string, string, string, boolean[, boolean])");
    }

    auto readStr = [&](int idx) -> std::string {
        size_t len = 0;
        const char* p = lua_tolstring(L, idx, &len);
        return p ? std::string(p, len) : std::string();
    };

    const double rawHp = lua_tonumber(L, 3);
    const double rawMana = lua_tonumber(L, 5);
    if (!std::isfinite(rawHp) || !std::isfinite(rawMana)) {
        host->last_rejected_reason_ = "non_finite_hud_ratio";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "non_finite_hud_ratio");
        return 2;
    }

    HudViewState next;
    next.title = readStr(1);
    next.hp_text = readStr(2);
    next.hp_ratio = std::clamp(static_cast<float>(rawHp), 0.0f, 1.0f);
    next.mana_text = readStr(4);
    next.mana_ratio = std::clamp(static_cast<float>(rawMana), 0.0f, 1.0f);
    next.lock_badge = readStr(6);
    next.alert_text = readStr(7);
    next.disabled_text = readStr(8);
    next.alert_active = (lua_toboolean(L, 9) != 0);
    next.disabled_badge_visible = lua_isnoneornil(L, 10) || lua_toboolean(L, 10) != 0;
    next.valid = !next.title.empty() && !next.hp_text.empty();

    if (!next.valid) {
        host->last_rejected_reason_ = "empty_hud_title_or_hp";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "empty_hud_title_or_hp");
        return 2;
    }

    host->hud_state_ = std::move(next);
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_play_audio_cue(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TNUMBER) {
        host->last_rejected_reason_ = "invalid_audio_cue_argument_type";
        return luaL_error(L, "engine.play_audio_cue expects (string, number)");
    }

    size_t len = 0;
    const char* raw_id = lua_tolstring(L, 1, &len);
    const std::string cue_id = raw_id ? std::string(raw_id, len) : std::string();
    const double raw_vol = lua_tonumber(L, 2);
    if (cue_id.empty()) {
        host->last_rejected_reason_ = "empty_audio_cue_id";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "empty_audio_cue_id");
        return 2;
    }
    if (!std::isfinite(raw_vol)) {
        host->last_rejected_reason_ = "non_finite_audio_volume";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "non_finite_audio_volume");
        return 2;
    }

    host->audio_cues_.push_back(AudioCueCommand{
        cue_id,
        std::clamp(static_cast<float>(raw_vol), 0.0f, 1.0f),
    });
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

namespace {

class LuaFields {
public:
    LuaFields(lua_State* L, int table) : l_(L), table_(lua_absindex(L, table)) {}
    bool only(std::initializer_list<std::string_view> names) const {
        lua_pushnil(l_);
        while (lua_next(l_, table_) != 0) {
            lua_pop(l_, 1);
            size_t size = 0;
            const char* key = lua_type(l_, -1) == LUA_TSTRING ? lua_tolstring(l_, -1, &size) : nullptr;
            if (!key || std::find(names.begin(), names.end(), std::string_view(key, size)) == names.end()) {
                lua_pop(l_, 1);
                return false;
            }
        }
        return true;
    }
    void push(const char* name) const { lua_pushstring(l_, name); lua_rawget(l_, table_); }
    bool num(const char* name, float& out, double low, double high, bool optional = true) const {
        push(name);
        bool ok = optional && lua_isnil(l_, -1);
        if (lua_type(l_, -1) == LUA_TNUMBER) {
            const auto n = lua_tonumber(l_, -1);
            ok = std::isfinite(n) && n >= low && n <= high;
            if (ok) out = static_cast<float>(n);
        }
        lua_pop(l_, 1);
        return ok;
    }
    bool uint_field(const char* name, uint32_t& out, uint32_t low, uint32_t high, bool optional = true) const {
        push(name);
        const auto value = lua_tointeger(l_, -1);
        const bool set = lua_isinteger(l_, -1) && value >= low && value <= high;
        if (set) out = static_cast<uint32_t>(value);
        const bool ok = set || (optional && lua_isnil(l_, -1));
        lua_pop(l_, 1);
        return ok;
    }
    bool has(const char* name) const {
        push(name);
        const bool set = !lua_isnil(l_, -1);
        lua_pop(l_, 1);
        return set;
    }
    bool ticks(const char* name, uint32_t& out) const {
        push(name);
        const auto value = lua_tointeger(l_, -1);
        const bool set = lua_isinteger(l_, -1) && value >= 0 && value <= 3600;
        if (set) out = static_cast<uint32_t>(value);
        const bool ok = set || lua_isnil(l_, -1);
        lua_pop(l_, 1);
        return ok;
    }
    bool flag(const char* name, bool& out) const {
        push(name);
        const bool set = lua_isboolean(l_, -1);
        if (set) out = lua_toboolean(l_, -1) != 0;
        const bool ok = set || lua_isnil(l_, -1);
        lua_pop(l_, 1);
        return ok;
    }
    template<class E>
    bool choice(const char* name, E& out, std::initializer_list<std::pair<std::string_view,E>> choices) const {
        push(name);
        bool ok = lua_isnil(l_, -1);
        if (lua_type(l_, -1) == LUA_TSTRING) {
            size_t size = 0;
            const char* value = lua_tolstring(l_, -1, &size);
            const std::string_view s(value, size);
            for (auto [label, code] : choices) {
                if (s == label) { out = code; ok = true; break; }
            }
        }
        lua_pop(l_, 1);
        return ok;
    }
    template<class F>
    bool table(const char* name, F&& parse) const {
        push(name);
        const bool ok = lua_isnil(l_, -1) || (lua_istable(l_, -1) && parse(LuaFields(l_, -1)));
        lua_pop(l_, 1);
        return ok;
    }
private:
    lua_State* l_;
    int table_;
};

int request_result(lua_State* L, const char* error);

struct LuaCameraLens {
    camera_projection::Basis basis{};
    double aspect = 0.0;
    bool has_aspect = false;
};

// Strict camera table parser shared by world_to_view/screen_ray/view_to_plane:
// { eye = {x,y,z}, target = {x,y,z}, fov = number, near = number?, aspect = number? }
bool parse_lua_camera_lens(lua_State* L, int index, LuaCameraLens& out, const char*& error) {
    error = "invalid_camera";
    if (!lua_istable(L, index)) return false;
    const LuaFields f(L, index);
    if (!f.only({"eye", "target", "fov", "near", "aspect"})) return false;
    const auto read_vec3 = [&](const char* name, camera_projection::Vec3& out_vec) {
        f.push(name);
        if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
        const int table = lua_absindex(L, -1);
        const size_t count = lua_rawlen(L, table);
        bool ok = count == 3;
        double values[3]{};
        if (ok) {
            lua_pushnil(L);
            while (lua_next(L, table) != 0) {
                lua_pop(L, 1);
                const auto key = lua_tointegerx(L, -1, nullptr);
                if (!lua_isinteger(L, -1) || key < 1 || key > 3) { ok = false; break; }
            }
            for (int i = 0; i < 3 && ok; ++i) {
                lua_rawgeti(L, table, i + 1);
                ok = lua_type(L, -1) == LUA_TNUMBER;
                if (ok) {
                    values[i] = lua_tonumber(L, -1);
                    ok = std::isfinite(values[i]);
                }
                lua_pop(L, 1);
            }
        }
        lua_pop(L, 1);
        if (ok) out_vec = {values[0], values[1], values[2]};
        return ok;
    };
    camera_projection::Vec3 eye, target;
    if (!read_vec3("eye", eye) || !read_vec3("target", target)) return false;
    float fov = 0.0f;
    if (!f.num("fov", fov, 0.0, 360.0, false) || fov <= 1.0f || fov >= 179.0f) return false;
    float near = static_cast<float>(camera_projection::kDefaultNear);
    if (!f.num("near", near, 0.0, 10000.0, true) || near <= 0.0f) return false;
    if (f.has("aspect")) {
        float aspect = 0.0f;
        if (!f.num("aspect", aspect, 0.0, 1000.0, false) || !std::isfinite(aspect) || aspect <= 0.0f)
            return false;
        out.aspect = static_cast<double>(aspect);
        out.has_aspect = true;
    }
    const auto built = camera_projection::make_basis(eye, target, fov, near);
    if (!built.basis) {
        error = camera_projection::error_code(built.error);
        return false;
    }
    out.basis = *built.basis;
    error = "";
    return true;
}

void push_walker_state(lua_State* L, const waterengine::WalkerState& s) {
    lua_createtable(L, 0, 10);
    lua_pushnumber(L, s.x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, s.y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, s.z); lua_setfield(L, -2, "z");
    lua_pushnumber(L, s.yaw_deg); lua_setfield(L, -2, "yaw_deg");
    lua_pushnumber(L, s.pitch_deg); lua_setfield(L, -2, "pitch_deg");
    lua_pushnumber(L, s.eye_x); lua_setfield(L, -2, "eye_x");
    lua_pushnumber(L, s.eye_y); lua_setfield(L, -2, "eye_y");
    lua_pushnumber(L, s.eye_z); lua_setfield(L, -2, "eye_z");
    lua_pushnumber(L, s.vy); lua_setfield(L, -2, "vy");
    lua_pushboolean(L, s.grounded); lua_setfield(L, -2, "grounded");
}

} // namespace

bool valid_ui_image_id(std::string_view id) noexcept {
    if (id.empty() || id.size() > 128 || id.front() == '/' || id.back() == '/') return false;
    char prev = '\0';
    for (char c : id) {
        if (c == '/' && prev == '/') return false;
        if (!(c == '/' || c == '-' || c == '_' || (c >= 'A' && c <= 'Z') ||
              (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'))) return false;
        prev = c;
    }
    return true;
}


int LuaHost::l_set_frame_rate_overlay(lua_State* L) {
    auto* host=static_cast<LuaHost*>(lua_touserdata(L,lua_upvalueindex(1)));
    if (!host) return luaL_error(L,"missing host upvalue");
    if (lua_gettop(L)!=1 || lua_type(L,1)!=LUA_TBOOLEAN)
        return request_result(L,"invalid_frame_rate_overlay_type");
    if (!host->frame_rate_available_) return request_result(L,"frame_rate_overlay_unavailable");
    host->frame_rate_visible_=lua_toboolean(L,1)!=0;
    return request_result(L,nullptr);
}

int LuaHost::l_set_camera_look_scale(lua_State* L) {
    auto* host=static_cast<LuaHost*>(lua_touserdata(L,lua_upvalueindex(1)));
    if (!host) return luaL_error(L,"missing host upvalue");
    if (lua_gettop(L)!=1 || lua_type(L,1)!=LUA_TNUMBER)
        return request_result(L,"invalid_camera_look_scale_type");
    const auto value=lua_tonumber(L,1);
    if (!std::isfinite(value) || value<.25 || value>4.)
        return request_result(L,"invalid_camera_look_scale_range");
    host->camera_look_scale_=value;
    return request_result(L,nullptr);
}

int LuaHost::l_set_audio_mix(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");
    if (lua_gettop(L) > 3 || lua_type(L, 1) != LUA_TNUMBER || lua_type(L, 2) != LUA_TNUMBER ||
        (!lua_isnoneornil(L, 3) && !lua_isboolean(L, 3))) {
        host->last_rejected_reason_ = "invalid_audio_mix_argument_type";
        return request_result(L, "invalid_audio_mix_argument_type");
    }
    const auto bgm = lua_tonumber(L, 1), sfx = lua_tonumber(L, 2);
    if (!std::isfinite(bgm) || !std::isfinite(sfx) || bgm < 0 || bgm > 1 || sfx < 0 || sfx > 1) {
        host->last_rejected_reason_ = "invalid_audio_mix_range";
        return request_result(L, "invalid_audio_mix_range");
    }
    auto& mix = host->audio_mix_;
    mix.bgm = static_cast<float>(bgm);
    mix.sfx = static_cast<float>(sfx);
    if (!lua_isnoneornil(L, 3)) mix.muted = lua_toboolean(L, 3) != 0;
    return request_result(L, nullptr);
}

int LuaHost::l_set_camera_cue(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TNUMBER ||
        lua_type(L, 2) != LUA_TNUMBER ||
        !lua_isinteger(L, 3)) {
        host->last_rejected_reason_ = "invalid_camera_cue_argument_type";
        return luaL_error(L, "engine.set_camera_cue expects (number, number, integer)");
    }

    const double raw_shake = lua_tonumber(L, 1);
    const double raw_fov = lua_tonumber(L, 2);
    const lua_Integer raw_dur = lua_tointeger(L, 3);
    if (!std::isfinite(raw_shake) || !std::isfinite(raw_fov) || raw_dur < 0 || raw_dur > 60000) {
        host->last_rejected_reason_ = "invalid_camera_cue_range";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_camera_cue_range");
        return 2;
    }

    std::optional<CameraCueOptions> options;
    if (!lua_isnoneornil(L, 4)) {
        CameraCueOptions o;
        using Mode = CameraCueOptions::Mode;
        using Easing = CameraCueOptions::Easing;
        const LuaFields fields(L, 4);
        const auto point = [&](const char* name, std::optional<CameraPoint>& out) {
            return fields.table(name, [&](const LuaFields& f) {
                CameraPoint p;
                if (!f.only({"x", "y", "z"}) || !f.num("x", p.x, -10000, 10000, false) ||
                    !f.num("y", p.y, -10000, 10000, false) ||
                    !f.num("z", p.z, -10000, 10000, false)) return false;
                out = p;
                return true;
            });
        };
        float fov = 0, focal_length_mm = 0, fstop = 0, focus_distance_m = 0, shutter_degrees = 0;
        if (!lua_istable(L, 4) ||
            !fields.only({"mode", "eye", "target", "fov_deg", "focal_length_mm", "fstop",
                          "focus_distance_m", "shutter_degrees",
                          "duration_ticks", "hold_ticks", "easing"}) ||
            !point("eye", o.eye) || !point("target", o.target) ||
            !fields.num("fov_deg", fov, 1, 179) ||
            !fields.num("focal_length_mm", focal_length_mm, 1, 300) ||
            !fields.num("fstop", fstop, 0.8, 32) ||
            !fields.num("focus_distance_m", focus_distance_m, 0.05, 1000) ||
            !fields.num("shutter_degrees", shutter_degrees, 1, 360) ||
            !fields.ticks("duration_ticks", o.duration_ticks) || !fields.ticks("hold_ticks", o.hold_ticks) ||
            !fields.choice<Mode>("mode", o.mode, {{"offset", Mode::offset}, {"absolute", Mode::absolute}}) ||
            !fields.choice<Easing>("easing", o.easing, {{"linear", Easing::linear}, {"smoothstep", Easing::smoothstep}}) ||
            (!o.eye && !o.target && fov == 0 && focal_length_mm == 0 && fstop == 0 &&
             focus_distance_m == 0 && shutter_degrees == 0)) {
            host->last_rejected_reason_ = "invalid_camera_cue_options";
            return request_result(L, "invalid_camera_cue_options");
        }
        if (focal_length_mm > 0 && fstop == 0) {
            host->last_rejected_reason_ = "invalid_camera_cue_options";
            return request_result(L, "invalid_camera_cue_options");
        }
        if (fov != 0) o.fov_deg = fov;
        if (focal_length_mm > 0) o.focal_length_mm = focal_length_mm;
        if (fstop > 0) o.fstop = fstop;
        if (focus_distance_m > 0) o.focus_distance_m = focus_distance_m;
        if (shutter_degrees > 0) o.shutter_degrees = shutter_degrees;
        options = o;
    }
    host->camera_cue_ = CameraCueCommand{
        std::clamp(static_cast<float>(raw_shake), 0.0f, 2.0f),
        std::clamp(static_cast<float>(raw_fov), -30.0f, 30.0f),
        static_cast<int32_t>(raw_dur),
        raw_dur > 0 || options.has_value(),
        options,
    };
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_set_camera_overlay(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");
    if (lua_isnoneornil(L, 1)) {
        host->camera_overlay_ = {};
        return request_result(L, nullptr);
    }
    const LuaFields fields(L, 1);
    CameraOverlayCommand o;
    uint32_t shake_ms = 0, fov_ms = 0;
    if (!lua_istable(L, 1) ||
        !fields.only({"shake_intensity", "shake_ms", "fov_delta_deg", "fov_ms", "easing"}) ||
        !fields.num("shake_intensity", o.shake_intensity, 0, 2, true) ||
        !fields.num("fov_delta_deg", o.fov_delta_deg, -30, 30, true) ||
        !fields.uint_field("shake_ms", shake_ms, 0, 5000) ||
        !fields.uint_field("fov_ms", fov_ms, 0, 5000) ||
        !fields.choice("easing", o.smoothstep, {{"linear", false}, {"smoothstep", true}})) {
        host->last_rejected_reason_ = "invalid_camera_overlay";
        return request_result(L, "invalid_camera_overlay");
    }
    o.shake_ms = shake_ms;
    o.fov_ms = fov_ms;
    o.active = shake_ms > 0 || fov_ms > 0 || o.shake_intensity > 0 || o.fov_delta_deg != 0;
    host->camera_overlay_ = o;
    return request_result(L, nullptr);
}

int LuaHost::l_set_screen_fx(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");
    if (lua_isnoneornil(L, 1)) {
        host->screen_fx_ = {};
        return request_result(L, nullptr);
    }
    const LuaFields fields(L, 1);
    ScreenFxState s;
    if (!lua_istable(L, 1) ||
        !fields.only({"exposure", "contrast", "saturation", "filter_r", "filter_g", "filter_b",
                      "vignette", "chromatic", "lens_distortion", "grain",
                      "flash_rgb", "flash_alpha", "weight"}) ||
        !fields.num("exposure", s.exposure, -4, 4) ||
        !fields.num("contrast", s.contrast, 0, 4) ||
        !fields.num("saturation", s.saturation, 0, 4) ||
        !fields.num("filter_r", s.filter_r, 0, 4) ||
        !fields.num("filter_g", s.filter_g, 0, 4) ||
        !fields.num("filter_b", s.filter_b, 0, 4) ||
        !fields.num("vignette", s.vignette, 0, 1) ||
        !fields.num("chromatic", s.chromatic, 0, 1) ||
        !fields.num("lens_distortion", s.lens_distortion, -1, 1) ||
        !fields.num("grain", s.grain, 0, 1) ||
        !fields.num("flash_alpha", s.flash_alpha, 0, 1) ||
        !fields.num("weight", s.weight, 0, 1) ||
        !fields.uint_field("flash_rgb", s.flash_rgb, 0, 0xffffff)) {
        host->last_rejected_reason_ = "invalid_screen_fx";
        return request_result(L, "invalid_screen_fx");
    }
    if (!fields.has("weight")) s.weight = 1.0f;
    s.active = true;
    host->screen_fx_ = s;
    return request_result(L, nullptr);
}

int LuaHost::l_set_audio_filter(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");
    if (lua_isnoneornil(L, 1)) {
        host->audio_filter_ = {};
        return request_result(L, nullptr);
    }
    const LuaFields fields(L, 1);
    AudioFilterCommand f;
    float gain_percent = 100.0f;
    uint32_t attack_ms = 0, release_ms = 0;
    if (!lua_istable(L, 1) ||
        !fields.only({"lowpass_hz", "gain_percent", "attack_ms", "release_ms"}) ||
        !fields.num("lowpass_hz", f.lowpass_hz, 20, 24000) ||
        !fields.num("gain_percent", gain_percent, 0, 100) ||
        !fields.uint_field("attack_ms", attack_ms, 0, 5000) ||
        !fields.uint_field("release_ms", release_ms, 0, 5000)) {
        host->last_rejected_reason_ = "invalid_audio_filter";
        return request_result(L, "invalid_audio_filter");
    }
    f.gain = gain_percent * 0.01f;
    f.attack_ms = attack_ms;
    f.release_ms = release_ms;
    f.active = true;
    host->audio_filter_ = f;
    return request_result(L, nullptr);
}

namespace {

bool is_safe_rel_json_path(std::string_view rel) {
    if (rel.empty() || rel.size() > 256) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find('\\') != std::string_view::npos) return false;
    if (rel.find(':') != std::string_view::npos) return false;
    if (rel.find("..") != std::string_view::npos) return false;
    return rel.size() >= 5 && rel.substr(rel.size() - 5) == ".json";
}
bool is_safe_rel_bdf_path(std::string_view rel) {
    if (rel.empty() || rel.size() > 256) return false;
    if (rel.front() == '/' || rel.front() == '\\') return false;
    if (rel.find('\\') != std::string_view::npos) return false;
    if (rel.find(':') != std::string_view::npos) return false;
    if (rel.find("..") != std::string_view::npos) return false;
    return rel.size() >= 4 && rel.substr(rel.size() - 4) == ".bdf";
}

bool is_ui_locale(std::string_view language) {
    if (language.size() < 2 || language.size() > 35) return false;
    size_t size = 0;
    bool first = true;
    for (const char c : language) {
        if (c == '-') {
            if (size < (first ? 2u : 1u)) return false;
            size = 0;
            first = false;
            continue;
        }
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if ((!alpha && (first || c < '0' || c > '9')) || ++size > 8) return false;
    }
    return size >= (first ? 2u : 1u);
}

bool is_safe_slot_name(std::string_view slot) {
    if (slot.empty() || slot.size() > 64) return false;
    for (unsigned char c : slot) {
        if (!std::isalnum(c) && c != '_' && c != '-') return false;
    }
    return true;
}

} // namespace

int LuaHost::l_spawn_vfx(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING ||
        lua_type(L, 2) != LUA_TNUMBER ||
        lua_type(L, 3) != LUA_TNUMBER ||
        lua_type(L, 4) != LUA_TNUMBER ||
        lua_type(L, 5) != LUA_TNUMBER) {
        host->last_rejected_reason_ = "invalid_spawn_vfx_argument_type";
        return luaL_error(L, "engine.spawn_vfx expects (string, number, number, number, number)");
    }

    size_t len = 0;
    const char* raw_id = lua_tolstring(L, 1, &len);
    const std::string vfx_id = raw_id ? std::string(raw_id, len) : std::string();
    const double x = lua_tonumber(L, 2);
    const double y = lua_tonumber(L, 3);
    const double z = lua_tonumber(L, 4);
    const double yaw = lua_tonumber(L, 5);
    if (vfx_id.empty() || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) || !std::isfinite(yaw)) {
        host->last_rejected_reason_ = "invalid_spawn_vfx_value";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_spawn_vfx_value");
        return 2;
    }

    // Bound the Lua queue separately from the renderer's smaller live particle pool.
    if (host->vfx_spawns_.size() >= 128) {
        host->last_rejected_reason_ = "vfx_queue_limit";
        lua_pushboolean(L, 0);
        lua_pushliteral(L, "vfx_queue_limit");
        return 2;
    }
    host->vfx_spawns_.push_back(VfxSpawnCommand{
        vfx_id,
        static_cast<float>(x),
        static_cast<float>(y),
        static_cast<float>(z),
        static_cast<float>(yaw),
    });
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_load_level(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING) {
        host->last_rejected_reason_ = "invalid_load_level_argument_type";
        return luaL_error(L, "engine.load_level expects (string)");
    }

    size_t len = 0;
    const char* raw_id = lua_tolstring(L, 1, &len);
    const std::string level_id = raw_id ? std::string(raw_id, len) : std::string();
    if (!is_safe_slot_name(level_id)) {
        host->last_rejected_reason_ = "invalid_level_id";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_level_id");
        return 2;
    }

    host->pending_level_id_ = level_id;
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_play_anim(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (!lua_isinteger(L, 1) || lua_type(L, 2) != LUA_TSTRING || !lua_isinteger(L, 3)) {
        host->last_rejected_reason_ = "invalid_play_anim_argument_type";
        return luaL_error(L, "engine.play_anim expects (integer, string, integer)");
    }

    const lua_Integer actor_id = lua_tointeger(L, 1);
    size_t len = 0;
    const char* raw_clip = lua_tolstring(L, 2, &len);
    const std::string clip_name = raw_clip ? std::string(raw_clip, len) : std::string();
    const lua_Integer fade_ms = lua_tointeger(L, 3);
    if (actor_id < 0 || actor_id > std::numeric_limits<int32_t>::max() || clip_name.empty() ||
        clip_name.size() > 256 || std::any_of(clip_name.begin(), clip_name.end(),
            [](unsigned char c) { return c < 32 || c == 127; }) || fade_ms < 0 || fade_ms > 5000) {
        host->last_rejected_reason_ = "invalid_play_anim_range";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_play_anim_range");
        return 2;
    }

    std::optional<AnimCueOptions> options;
    if (!lua_isnoneornil(L, 4)) {
        AnimCueOptions o;
        const LuaFields fields(L, 4);
        if (!lua_istable(L, 4) || !fields.only({"start", "finish", "speed", "loop"}) ||
            !fields.num("start", o.start, 0, 1) ||
            !fields.num("finish", o.finish, 0, 1) || o.start >= o.finish ||
            !fields.num("speed", o.speed, 0.01, 8) || !fields.flag("loop", o.loop)) {
            host->last_rejected_reason_ = "invalid_play_anim_options";
            return request_result(L, "invalid_play_anim_options");
        }
        options = o;
    }
    host->anim_cues_.push_back(AnimCueCommand{
        static_cast<int32_t>(actor_id),
        clip_name,
        static_cast<int32_t>(fade_ms),
        options,
    });
    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_read_json(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING) {
        host->last_rejected_reason_ = "invalid_read_json_argument_type";
        return luaL_error(L, "engine.read_json expects (string)");
    }

    size_t len = 0;
    const char* raw_rel = lua_tolstring(L, 1, &len);
    const std::string rel = raw_rel ? std::string(raw_rel, len) : std::string();
    if (host->data_root_.empty() || !is_safe_rel_json_path(rel)) {
        host->last_rejected_reason_ = "unsafe_or_unconfigured_json_path";
        lua_pushnil(L);
        lua_pushstring(L, "unsafe_or_unconfigured_json_path");
        return 2;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    const auto root = fs::canonical(fs::u8path(host->data_root_), ec);
    if (ec) {
        lua_pushnil(L);
        lua_pushstring(L, "json_root_unavailable");
        return 2;
    }
    const auto full = fs::canonical(root / fs::u8path(rel), ec);
    const auto [r, f] = std::mismatch(root.begin(), root.end(), full.begin(), full.end());
    if (ec || r != root.end() || f == full.end() || !fs::is_regular_file(full, ec)) {
        lua_pushnil(L);
        lua_pushstring(L, "unsafe_or_missing_json_path");
        return 2;
    }
    std::ifstream in(full, std::ios::binary | std::ios::ate);
    const auto limit = std::streampos(1024u * 1024u);
    const auto size = in ? in.tellg() : std::streampos(-1);
    std::string content;
    if (size >= 0 && size <= limit) {
        content.resize(static_cast<size_t>(size));
        in.seekg(0);
        in.read(content.data(), static_cast<std::streamsize>(content.size()));
    }
    if (size < 0 || size > limit || !in) {
        host->last_rejected_reason_ = "json_read_failed";
        lua_pushnil(L);
        lua_pushstring(L, "json_read_failed");
        return 2;
    }

    lua_pushlstring(L, content.data(), content.size());
    lua_pushnil(L);
    return 2;
}

namespace {
void push_json(lua_State* L, const config::JsonValue& value) {
    if (value.is_object()) {
        lua_createtable(L, 0, int(value.as_object().size()));
        for (const auto& [key, child] : value.as_object()) {
            lua_pushlstring(L, key.data(), key.size());
            push_json(L, child);
            lua_rawset(L, -3);
        }
    } else if (value.is_array()) {
        lua_createtable(L, int(value.as_array().size()), 0);
        int index = 1;
        for (const auto& child : value.as_array()) {
            push_json(L, child);
            lua_rawseti(L, -2, index++);
        }
    } else if (value.is_int()) lua_pushinteger(L, value.as_int());
    else if (value.is_bool()) lua_pushboolean(L, value.as_bool());
    else if (value.is_string()) {
        const auto& s = value.as_string();
        lua_pushlstring(L, s.data(), s.size());
    } else lua_pushnil(L);
}
int request_result(lua_State* L, const char* error = nullptr) {
    lua_pushboolean(L, error == nullptr);
    if (error) lua_pushstring(L, error); else lua_pushnil(L);
    return 2;
}
}

int LuaHost::l_read_json_table(lua_State* L) {
    auto* host=static_cast<LuaHost*>(lua_touserdata(L,lua_upvalueindex(1)));
    l_read_json(L);
    if (lua_isnil(L, -2)) return 2;
    size_t size = 0;
    const auto* text = lua_tolstring(L, -2, &size);
    config::JsonValue v;
    std::string field, message;
    if (!config::parse_strict_json(std::string_view(text, size), v, field, message) ||
        (!v.is_array() && !v.is_object())) {
        lua_pop(L, 2);
        lua_pushnil(L);
        const auto diagnostic = "invalid_json " + field + ": " + message;
        lua_pushlstring(L, diagnostic.data(), diagnostic.size());
        return 2;
    }
    const auto root=std::filesystem::u8path(host->data_root_);
    const auto source=std::filesystem::u8path(lua_tostring(L,1));
    if(!config::resolve_json_refs(root,source,v,message) || (!v.is_array() && !v.is_object())) {
        lua_pop(L,2);
        lua_pushnil(L);
        const auto diagnostic="invalid_json_ref: "+(message.empty()?std::string("expected a table"):message);
        lua_pushlstring(L,diagnostic.data(),diagnostic.size());
        return 2;
    }
    lua_pop(L, 2);
    push_json(L, v);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_set_menu_state(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING ||
        !lua_istable(L, 3) || !lua_isinteger(L, 4) || lua_type(L, 5) != LUA_TSTRING ||
        (!lua_isnoneornil(L, 6) && !lua_isboolean(L, 6)))
        return request_result(L, "invalid_menu_argument_type");
    const auto read = [&](int index, std::string& out) {
        size_t bytes = 0;
        const auto* text = lua_tolstring(L, index, &bytes);
        if (bytes > 240 || !text) return false;
        out.assign(text, bytes);
        return std::none_of(out.begin(), out.end(), [](unsigned char c) { return c < 0x20 || c == 0x7f; });
    };
    RunnerMenuView menu;
    if (!read(1, menu.title) || !read(2, menu.subtitle) || !read(5, menu.footer) || menu.title.empty())
        return request_result(L, "invalid_menu_header");
    const size_t count = lua_rawlen(L, 3);
    const auto selected = lua_tointeger(L, 4);
    if (count < 1 || count > 8 || selected < 0 || selected > lua_Integer(count))
        return request_result(L, "invalid_menu_rows_or_selection");
    menu.selected = uint32_t(selected);
    menu.show_hud = lua_toboolean(L, 6) != 0;
    for (size_t i = 1; i <= count; ++i) {
        lua_rawgeti(L, 3, lua_Integer(i));
        std::string label;
        const bool ok = lua_type(L, -1) == LUA_TSTRING && read(-1, label) && !label.empty();
        lua_pop(L, 1);
        if (!ok) return request_result(L, "invalid_menu_row");
        menu.rows.push_back(std::move(label));
    }
    host.runner_menu_ = std::move(menu);
    return request_result(L);
}


int LuaHost::l_material_fabric_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_scene_models_version(lua_State* L) {
    lua_pushinteger(L,1);
    return 1;
}

int LuaHost::l_flow_ribbons_version(lua_State* L) {
    lua_pushinteger(L,1);
    return 1;
}

int LuaHost::l_preview_stream_version(lua_State* L) {
#ifdef _WIN32
    lua_pushinteger(L, 2);
#else
    lua_pushinteger(L, 1);
#endif
    return 1;
}

int LuaHost::l_preview_pointer_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_view_projection_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_world_to_view(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L);
        lua_pushstring(L, code);
        return 2;
    };
    if (lua_gettop(L) != 4) return fail("invalid_argument_count");
    LuaCameraLens lens;
    const char* camera_error = nullptr;
    if (!parse_lua_camera_lens(L, 1, lens, camera_error)) return fail(camera_error);
    if (lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER)
        return fail("invalid_point");
    const camera_projection::Vec3 point{lua_tonumber(L, 2), lua_tonumber(L, 3), lua_tonumber(L, 4)};
    camera_projection::Error error = camera_projection::Error::none;
    const auto projection = camera_projection::world_to_view(lens.basis, point, &error);
    if (!projection) return fail(camera_projection::error_code(error));
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, projection->x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, projection->y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, projection->depth); lua_setfield(L, -2, "depth");
    lua_pushboolean(L, projection->visible); lua_setfield(L, -2, "visible");
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_screen_ray(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L);
        lua_pushstring(L, code);
        return 2;
    };
    const int argc = lua_gettop(L);
    if (argc != 3 && argc != 4) return fail("invalid_argument_count");
    LuaCameraLens lens;
    const char* camera_error = nullptr;
    if (!parse_lua_camera_lens(L, 1, lens, camera_error)) return fail(camera_error);
    if (lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER) return fail("invalid_view_point");
    double aspect = lens.aspect;
    if (argc == 4) {
        if (lua_type(L, 4) != LUA_TNUMBER) return fail("invalid_aspect");
        aspect = lua_tonumber(L, 4);
    } else if (!lens.has_aspect) {
        return fail("invalid_aspect");
    }
    camera_projection::Error error = camera_projection::Error::none;
    const auto ray = camera_projection::screen_ray(lens.basis, lua_tonumber(L, 2), lua_tonumber(L, 3), aspect, &error);
    if (!ray) return fail(camera_projection::error_code(error));
    lua_createtable(L, 0, 6);
    lua_pushnumber(L, ray->origin.x); lua_setfield(L, -2, "ox");
    lua_pushnumber(L, ray->origin.y); lua_setfield(L, -2, "oy");
    lua_pushnumber(L, ray->origin.z); lua_setfield(L, -2, "oz");
    lua_pushnumber(L, ray->direction.x); lua_setfield(L, -2, "dx");
    lua_pushnumber(L, ray->direction.y); lua_setfield(L, -2, "dy");
    lua_pushnumber(L, ray->direction.z); lua_setfield(L, -2, "dz");
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_view_to_plane(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L);
        lua_pushstring(L, code);
        return 2;
    };
    const int argc = lua_gettop(L);
    if (argc != 4 && argc != 5) return fail("invalid_argument_count");
    LuaCameraLens lens;
    const char* camera_error = nullptr;
    if (!parse_lua_camera_lens(L, 1, lens, camera_error)) return fail(camera_error);
    if (lua_type(L, 2) != LUA_TNUMBER || lua_type(L, 3) != LUA_TNUMBER || lua_type(L, 4) != LUA_TNUMBER)
        return fail("invalid_plane");
    double aspect = lens.aspect;
    if (argc == 5) {
        if (lua_type(L, 5) != LUA_TNUMBER) return fail("invalid_aspect");
        aspect = lua_tonumber(L, 5);
    } else if (!lens.has_aspect) {
        return fail("invalid_aspect");
    }
    camera_projection::Error error = camera_projection::Error::none;
    const auto hit = camera_projection::view_to_plane(
        lens.basis, lua_tonumber(L, 2), lua_tonumber(L, 3), aspect, lua_tonumber(L, 4), &error);
    if (!hit) return fail(camera_projection::error_code(error));
    lua_createtable(L, 0, 4);
    lua_pushnumber(L, hit->x); lua_setfield(L, -2, "x");
    lua_pushnumber(L, hit->y); lua_setfield(L, -2, "y");
    lua_pushnumber(L, hit->z); lua_setfield(L, -2, "z");
    lua_pushnumber(L, hit->depth); lua_setfield(L, -2, "depth");
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_ui_primitives_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_screenshot_export_version(lua_State* L) {
    const auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    lua_pushinteger(L, host && host->screenshot_supported_ ? 1 : 0);
    return 1;
}

int LuaHost::l_request_screenshot(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (!host->screenshot_supported_) return fail("screenshot_unsupported");
    if (host->screenshot_request_) return fail("screenshot_busy");
    const int argc = lua_gettop(L);
    if (argc > 2 || (argc >= 1 && !lua_isnoneornil(L, 1) && lua_type(L, 1) != LUA_TSTRING))
        return fail("invalid_screenshot_name");
    std::string name = "postcard.png";
    if (argc >= 1 && lua_type(L, 1) == LUA_TSTRING) {
        size_t size = 0;
        const auto* raw = lua_tolstring(L, 1, &size);
        if (size == 0 || size > 64) return fail("invalid_screenshot_name");
        name.assign(raw, size);
        if (name.size() < 4 || name.substr(name.size() - 4) != ".png") name += ".png";
    }
    if (name.size() > 64 || name.find("..") != std::string::npos || name[0] == '.' ||
        !std::all_of(name.begin(), name.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        }))
        return fail("invalid_screenshot_name");
    ScreenshotStyle style;
    if (argc == 2 && !lua_isnoneornil(L, 2)) {
        if (!lua_istable(L, 2)) return fail("invalid_screenshot_style");
        const LuaFields f(L, 2);
        if (!f.only({"caption", "border_percent", "band_percent", "border_rgb",
                     "band_rgb", "caption_rgb", "caption_size_px"}))
            return fail("invalid_screenshot_style");
        style.framed = true;
        if (f.has("caption")) {
            f.push("caption");
            size_t size = 0;
            const auto* raw = lua_type(L, -1) == LUA_TSTRING ? lua_tolstring(L, -1, &size) : nullptr;
            lua_pop(L, 1);
            if (!raw || size > 120) return fail("invalid_screenshot_style");
            style.caption.assign(raw, size);
        }
        uint32_t border_percent = 0, band_percent = 0, caption_size = 0;
        if (!f.uint_field("border_percent", border_percent, 0, 10) ||
            !f.uint_field("band_percent", band_percent, 0, 30) ||
            !f.uint_field("border_rgb", style.border_rgb, 0, 0xffffff) ||
            !f.uint_field("band_rgb", style.band_rgb, 0, 0xffffff) ||
            !f.uint_field("caption_rgb", style.caption_rgb, 0, 0xffffff) ||
            !f.uint_field("caption_size_px", caption_size, 0, 120))
            return fail("invalid_screenshot_style");
        style.border_percent = int(border_percent);
        style.band_percent = int(band_percent);
        style.caption_size_px = int(caption_size);
        if (!f.has("border_percent")) style.border_percent = 3;
        if (!f.has("band_percent") && !style.caption.empty()) style.band_percent = 14;
        if (!style.caption.empty() && style.band_percent == 0) return fail("invalid_screenshot_style");
    }
    host->screenshot_style_ = std::move(style);
    host->screenshot_request_ = std::move(name);
    return request_result(L);
}

int LuaHost::l_set_audio_layers(lua_State* L) {
    auto* real = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (real) real->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!real || !real->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) < 1 || lua_gettop(L) > 2 || !lua_istable(L, 1))
        return fail("invalid_audio_layers");
    AudioLayerState next;
    next.active = true;
    if (lua_gettop(L) == 2 && !lua_isnil(L, 2)) {
        if (!lua_isinteger(L, 2)) return fail("invalid_audio_layers");
        const auto fade = lua_tointeger(L, 2);
        if (fade < 0 || fade > 5000) return fail("invalid_audio_layers");
        next.fade_ms = int(fade);
    }
    lua_pushnil(L);
    size_t count = 0;
    while (lua_next(L, 1) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING || lua_type(L, -1) != LUA_TNUMBER) {
            lua_pop(L, 2); return fail("invalid_audio_layers");
        }
        size_t size = 0;
        const char* raw = lua_tolstring(L, -2, &size);
        const double volume = lua_tonumber(L, -1);
        const std::string_view id(raw, size);
        if (size == 0 || size > 64 || !std::all_of(id.begin(), id.end(), [](unsigned char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                       (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
            }) || !std::isfinite(volume) || volume < 0.0 || volume > 1.0 ||
            ++count > 16) {
            lua_pop(L, 2); return fail("invalid_audio_layers");
        }
        if (std::any_of(next.layers.begin(), next.layers.end(), [&](const AudioLayer& l) { return l.id == id; })) {
            lua_pop(L, 2); return fail("invalid_audio_layers");
        }
        next.layers.push_back({std::string(id), float(volume)});
        lua_pop(L, 1);
    }
    if (count == 0) return fail("invalid_audio_layers");
    real->audio_layers_ = std::move(next);
    return request_result(L);
}

int LuaHost::l_music_beat_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_music_beat_configure(lua_State* L) {
    auto* real = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (real) real->last_rejected_reason_ = code;
        lua_pushboolean(L, 0); lua_pushstring(L, code); return 2;
    };
    if (!real || !real->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) < 1 || lua_gettop(L) > 2 || lua_type(L, 1) != LUA_TNUMBER)
        return fail("invalid_music_beat_config");
    const double bpm = lua_tonumber(L, 1);
    int beats_per_bar = 4;
    if (lua_gettop(L) == 2 && !lua_isnil(L, 2)) {
        if (!lua_isinteger(L, 2)) return fail("invalid_music_beat_config");
        const auto b = lua_tointeger(L, 2);
        if (b < 1 || b > 16) return fail("invalid_music_beat_config");
        beats_per_bar = int(b);
    }
    if (!std::isfinite(bpm) || bpm < 20.0 || bpm > 400.0) return fail("invalid_music_beat_config");
    if (real->music_beat_commands_.size() >= 64) return fail("music_beat_queue_full");
    MusicBeatCommand cmd;
    cmd.kind = MusicBeatCommand::Kind::Configure;
    cmd.bpm = bpm;
    cmd.beats_per_bar = beats_per_bar;
    real->music_beat_commands_.push_back(std::move(cmd));
    return request_result(L);
}

int LuaHost::l_music_beat_define_state(lua_State* L) {
    auto* real = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (real) real->last_rejected_reason_ = code;
        lua_pushboolean(L, 0); lua_pushstring(L, code); return 2;
    };
    if (!real || !real->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) < 2 || lua_gettop(L) > 3 || lua_type(L, 1) != LUA_TSTRING || !lua_istable(L, 2))
        return fail("invalid_music_beat_state");
    size_t id_size = 0;
    const char* id_raw = lua_tolstring(L, 1, &id_size);
    const std::string_view id(id_raw, id_size);
    const auto valid_id = [](std::string_view s) {
        if (s.empty() || s.size() > 64) return false;
        return std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        });
    };
    if (!valid_id(id)) return fail("invalid_music_beat_state");
    MusicBeatStateDef state;
    state.id = std::string(id);
    if (lua_gettop(L) == 3 && !lua_isnil(L, 3)) {
        if (!lua_isinteger(L, 3)) return fail("invalid_music_beat_state");
        const auto fade = lua_tointeger(L, 3);
        if (fade < 0 || fade > 5000) return fail("invalid_music_beat_state");
        state.fade_ms = int(fade);
    }
    lua_pushnil(L);
    size_t count = 0;
    while (lua_next(L, 2) != 0) {
        if (lua_type(L, -2) != LUA_TSTRING || !lua_isnumber(L, -1)) {
            lua_pop(L, 2); return fail("invalid_music_beat_state");
        }
        const char* raw = nullptr; size_t size = 0;
        raw = lua_tolstring(L, -2, &size);
        const std::string_view layer(raw, size);
        const double volume = lua_tonumber(L, -1);
        if (!valid_id(layer) || !std::isfinite(volume) || volume < 0.0 || volume > 1.0 || ++count > 16 ||
            std::any_of(state.layers.begin(), state.layers.end(),
                        [&](const AudioLayer& l) { return l.id == layer; })) {
            lua_pop(L, 2); return fail("invalid_music_beat_state");
        }
        state.layers.push_back({std::string(layer), float(volume)});
        lua_pop(L, 1);
    }
    if (count == 0) return fail("invalid_music_beat_state");
    if (real->music_beat_commands_.size() >= 64) return fail("music_beat_queue_full");
    MusicBeatCommand cmd;
    cmd.kind = MusicBeatCommand::Kind::DefineState;
    cmd.state = std::move(state);
    real->music_beat_commands_.push_back(std::move(cmd));
    return request_result(L);
}

int LuaHost::l_music_beat_set_state(lua_State* L) {
    auto* real = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (real) real->last_rejected_reason_ = code;
        lua_pushboolean(L, 0); lua_pushstring(L, code); return 2;
    };
    if (!real || !real->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) < 1 || lua_gettop(L) > 2 || lua_type(L, 1) != LUA_TSTRING)
        return fail("invalid_music_beat_request");
    size_t id_size = 0;
    const char* id_raw = lua_tolstring(L, 1, &id_size);
    const std::string_view id(id_raw, id_size);
    if (id.empty() || id.size() > 64) return fail("invalid_music_beat_request");
    int quantize = 2; // bar by default
    if (lua_gettop(L) == 2 && !lua_isnil(L, 2)) {
        if (lua_type(L, 2) != LUA_TSTRING) return fail("invalid_music_beat_request");
        size_t qn = 0; const char* q = lua_tolstring(L, 2, &qn);
        const std::string_view qs(q, qn);
        if (qs == "immediate") quantize = 0;
        else if (qs == "beat") quantize = 1;
        else if (qs == "bar") quantize = 2;
        else return fail("invalid_music_beat_request");
    }
    if (real->music_beat_commands_.size() >= 64) return fail("music_beat_queue_full");
    MusicBeatCommand cmd;
    cmd.kind = MusicBeatCommand::Kind::SetState;
    cmd.state.id = std::string(id);
    cmd.quantize = quantize;
    real->music_beat_commands_.push_back(std::move(cmd));
    return request_result(L);
}

int LuaHost::l_music_beat_stinger(lua_State* L) {
    auto* real = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (real) real->last_rejected_reason_ = code;
        lua_pushboolean(L, 0); lua_pushstring(L, code); return 2;
    };
    if (!real || !real->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) < 1 || lua_gettop(L) > 2 || lua_type(L, 1) != LUA_TSTRING)
        return fail("invalid_music_beat_request");
    size_t id_size = 0;
    const char* id_raw = lua_tolstring(L, 1, &id_size);
    const std::string_view id(id_raw, id_size);
    if (id.empty() || id.size() > 64) return fail("invalid_music_beat_request");
    float duck_gain = 0.72f;
    int duck_ms = 260;
    int quantize = 0; // immediate by default
    if (lua_gettop(L) == 2 && !lua_isnil(L, 2)) {
        if (!lua_istable(L, 2)) return fail("invalid_music_beat_request");
        lua_pushnil(L);
        while (lua_next(L, 2) != 0) {
            if (lua_type(L, -2) != LUA_TSTRING) { lua_pop(L, 2); return fail("invalid_music_beat_request"); }
            size_t kn = 0; const char* kraw = lua_tolstring(L, -2, &kn);
            const std::string_view key(kraw, kn);
            bool ok = true;
            if (key == "duck_gain") {
                ok = lua_type(L, -1) == LUA_TNUMBER;
                if (ok) {
                    const double v = lua_tonumber(L, -1);
                    ok = std::isfinite(v) && v >= 0.0 && v <= 1.0;
                    if (ok) duck_gain = float(v);
                }
            } else if (key == "duck_ms") {
                ok = lua_isinteger(L, -1);
                if (ok) {
                    const auto v = lua_tointeger(L, -1);
                    ok = v >= 0 && v <= 5000;
                    if (ok) duck_ms = int(v);
                }
            } else if (key == "quantize") {
                ok = lua_type(L, -1) == LUA_TSTRING;
                if (ok) {
                    size_t qn = 0; const char* q = lua_tolstring(L, -1, &qn);
                    const std::string_view qs(q, qn);
                    if (qs == "immediate") quantize = 0;
                    else if (qs == "beat") quantize = 1;
                    else if (qs == "bar") quantize = 2;
                    else ok = false;
                }
            } else ok = false;
            if (!ok) { lua_pop(L, 2); return fail("invalid_music_beat_request"); }
            lua_pop(L, 1);
        }
    }
    if (real->music_beat_commands_.size() >= 64) return fail("music_beat_queue_full");
    MusicBeatCommand cmd;
    cmd.kind = MusicBeatCommand::Kind::Stinger;
    cmd.state.id = std::string(id);
    cmd.duck_gain = duck_gain;
    cmd.duck_ms = duck_ms;
    cmd.quantize = quantize;
    real->music_beat_commands_.push_back(std::move(cmd));
    return request_result(L);
}

int LuaHost::l_text_texture_version(lua_State* L) {
    lua_pushinteger(L, 2);
    return 1;
}

int LuaHost::l_text_font_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_load_text_font(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        return request_result(L, code);
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING)
        return fail("invalid_text_font");
    size_t idn = 0, reln = 0;
    const char* idr = lua_tolstring(L, 1, &idn);
    const char* relr = lua_tolstring(L, 2, &reln);
    const std::string_view id(idr, idn);
    const std::string_view rel(relr, reln);
    const auto valid_id = [](std::string_view s) {
        if (s.empty() || s.size() > 64) return false;
        return std::all_of(s.begin(), s.end(), [](unsigned char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                   (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
        });
    };
    if (!valid_id(id)) return fail("invalid_text_font");
    if (host->data_root_.empty() || !is_safe_rel_bdf_path(rel))
        return fail("unsafe_or_unconfigured_font_path");
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto root = fs::canonical(fs::u8path(host->data_root_), ec);
    if (ec) return fail("font_root_unavailable");
    const auto full = fs::canonical(root / fs::u8path(std::string(rel)), ec);
    if (ec) return fail("text_font_not_found");
    const auto [r, f] = std::mismatch(root.begin(), root.end(), full.begin(), full.end());
    if (r != root.end() || f == full.end() || !fs::is_regular_file(full, ec))
        return fail("text_font_not_found");
    if (fs::file_size(full, ec) > 8u * 1024u * 1024u || ec) return fail("text_font_too_large");
    std::ifstream in(full, std::ios::binary);
    if (!in) return fail("text_font_not_found");
    std::ostringstream ss;
    ss << in.rdbuf();
    auto parsed = std::make_shared<waterengine::BitmapGlyphSet>();
    std::string why;
    if (!waterengine::parse_bdf_font(ss.str(), *parsed, &why))
        return fail("invalid_text_font_bdf");
    const bool existing = host->text_fonts_.find(id) != host->text_fonts_.end();
    if (!existing && host->text_fonts_.size() >= 4) {
        auto victim = host->text_fonts_.begin();
        for (auto it = host->text_fonts_.begin(); it != host->text_fonts_.end(); ++it)
            if (it->second.last_used < victim->second.last_used) victim = it;
        host->text_fonts_.erase(victim);
    }
    host->text_fonts_[std::string(id)] = LuaHost::TextFontSlot{std::move(parsed), ++host->text_font_clock_};
    return request_result(L);
}

int LuaHost::l_text_card_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_create_text_texture(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 1 || !lua_istable(L, 1)) return fail("invalid_text_texture");
    if (host->text_textures_.size() >= 16 || host->text_texture_pixels_ >= 1048576)
        return fail("text_texture_limit");
    const LuaFields f(L, 1);
    if (!f.only({"text", "font_size", "color", "background", "padding", "center",
                 "max_width", "align", "line_height_percent", "outline", "outline_color",
                 "outline_px", "font_id"}))
        return fail("invalid_text_texture");
    auto string_field = [&](const char* name, std::string& out, bool optional) {
        f.push(name);
        const bool nil = lua_isnil(L, -1);
        const bool ok = (optional && nil) ||
            (lua_type(L, -1) == LUA_TSTRING && [&] {
                size_t n = 0; const auto* s = lua_tolstring(L, -1, &n);
                out.assign(s, n); return true;
            }());
        lua_pop(L, 1);
        return ok;
    };
    auto color_field = [&](const char* name, uint32_t& out, uint32_t fallback, bool optional) {
        f.push(name);
        if (optional && lua_isnil(L, -1)) { lua_pop(L, 1); out = fallback; return true; }
        if (lua_type(L, -1) != LUA_TSTRING) { lua_pop(L, 1); return false; }
        size_t n = 0; const auto* s = lua_tolstring(L, -1, &n);
        const std::string_view text(s, n);
        lua_pop(L, 1);
        if (n != 7 && n != 9) return false;
        if (text[0] != '#') return false;
        uint32_t value = 0;
        for (size_t i = 1; i < n; ++i) {
            const char c = text[i];
            const uint32_t d = c >= '0' && c <= '9' ? uint32_t(c - '0')
                : c >= 'a' && c <= 'f' ? uint32_t(c - 'a' + 10)
                : c >= 'A' && c <= 'F' ? uint32_t(c - 'A' + 10) : 99u;
            if (d > 15) return false;
            value = (value << 4) | d;
        }
        if (n == 7) value = (value << 8) | 0xffu;
        out = value;
        return true;
    };
    std::string text, color, background, align, font_id;
    if (!string_field("text", text, false) || text.empty() || text.size() > 512 ||
        !waterengine::valid_bitmap_text_utf8(text))
        return fail("invalid_text_texture");
    uint32_t color_rgba = 0xffffffffu, background_rgba = 0u, font_size = 16, padding = 4;
    uint32_t max_width = 0, line_height_percent = 120, outline_px = 1;
    uint32_t outline_rgba = 0x000000ffu;
    if (!color_field("color", color_rgba, 0xffffffffu, true) ||
        !color_field("background", background_rgba, 0u, true) ||
        !color_field("outline_color", outline_rgba, 0x000000ffu, true) ||
        !f.uint_field("font_size", font_size, 8, 64) ||
        !f.uint_field("padding", padding, 0, 32) ||
        !f.uint_field("max_width", max_width, 0, 2048) ||
        !f.uint_field("line_height_percent", line_height_percent, 100, 300) ||
        !f.uint_field("outline_px", outline_px, 1, 8) ||
        !string_field("align", align, true) || !string_field("font_id", font_id, true))
        return fail("invalid_text_texture");
    if (!align.empty() && align != "left" && align != "center" && align != "right")
        return fail("invalid_text_texture");
    bool center = false, outline = false;
    if (!f.flag("center", center) || !f.flag("outline", outline)) return fail("invalid_text_texture");
    waterengine::BitmapTextOptions options;
    options.font_size = int(font_size);
    options.color_rgba = color_rgba;
    options.background_rgba = background_rgba;
    options.padding = f.has("padding") ? int(padding) : -1;
    options.center = center;
    options.max_width = int(max_width);
    options.align = align;
    options.line_height_percent = int(line_height_percent);
    options.outline = outline;
    options.outline_px = int(outline_px);
    options.outline_rgba = outline_rgba;
    if (!font_id.empty()) {
        const auto ft = host->text_fonts_.find(font_id);
        if (ft == host->text_fonts_.end()) return fail("text_font_not_found");
        options.font = ft->second.glyphs.get();
        ft->second.last_used = ++host->text_font_clock_;
    }
    auto image = waterengine::render_bitmap_text(text, options);
    const size_t pixels = size_t(image.width) * size_t(image.height);
    if (pixels == 0 || pixels > 262144 || host->text_texture_pixels_ + pixels > 1048576)
        return fail("text_texture_limit");
    uint32_t checksum = 2166136261u;
    for (const uint8_t byte : image.rgba) { checksum ^= byte; checksum *= 16777619u; }
    const uint32_t handle = host->next_text_texture_++;
    host->text_texture_pixels_ += pixels;
    host->text_textures_.emplace(handle, TextTextureSlot{image.width, image.height, 1, checksum,
        std::move(text), std::move(image.rgba)});
    lua_pushinteger(L, handle);
    lua_pushinteger(L, image.width);
    lua_pushinteger(L, image.height);
    return 3;
}

int LuaHost::l_update_text_texture(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_text_texture");
    const auto handle = uint32_t(lua_tointeger(L, 1));
    auto it = host->text_textures_.find(handle);
    if (it == host->text_textures_.end()) return fail("text_texture_not_found");
    // Same field contract as create_text_texture.
    const LuaFields f(L, 2);
    if (!f.only({"text", "font_size", "color", "background", "padding", "center",
                 "max_width", "align", "line_height_percent", "outline", "outline_color",
                 "outline_px", "font_id"}))
        return fail("invalid_text_texture");
    // Stage the update in Lua stack 2 by invoking the same fields manually.
    const auto parse_string = [&](const char* name, std::string& out, bool optional) {
        f.push(name);
        const bool ok = (optional && lua_isnil(L, -1)) ||
            (lua_type(L, -1) == LUA_TSTRING && [&] {
                size_t n = 0; const auto* s = lua_tolstring(L, -1, &n);
                out.assign(s, n); return true;
            }());
        lua_pop(L, 1); return ok;
    };
    std::string text, align, font_id;
    if (!parse_string("text", text, false) || text.empty() || text.size() > 512 ||
        !waterengine::valid_bitmap_text_utf8(text))
        return fail("invalid_text_texture");
    auto parse_color = [&](const char* name, uint32_t& out) {
        f.push(name);
        if (lua_isnil(L, -1)) { lua_pop(L, 1); return true; }
        if (lua_type(L, -1) != LUA_TSTRING) { lua_pop(L, 1); return false; }
        size_t n = 0; const auto* s = lua_tolstring(L, -1, &n);
        const std::string_view sv(s, n); lua_pop(L, 1);
        if ((n != 7 && n != 9) || sv[0] != '#') return false;
        uint32_t v = 0;
        for (size_t i = 1; i < n; ++i) {
            const char c = sv[i];
            const uint32_t d = c >= '0' && c <= '9' ? uint32_t(c - '0')
                : c >= 'a' && c <= 'f' ? uint32_t(c - 'a' + 10)
                : c >= 'A' && c <= 'F' ? uint32_t(c - 'A' + 10) : 99u;
            if (d > 15) return false;
            v = (v << 4) | d;
        }
        if (n == 7) v = (v << 8) | 0xffu;
        out = v; return true;
    };
    uint32_t color = 0xffffffffu, background = 0u, font_size = 16, padding = 4;
    uint32_t max_width = 0, line_height_percent = 120, outline_px = 1;
    uint32_t outline_color = 0x000000ffu;
    if (!parse_color("color", color) || !parse_color("background", background) ||
        !parse_color("outline_color", outline_color) ||
        !f.uint_field("font_size", font_size, 8, 64) ||
        !f.uint_field("padding", padding, 0, 32) ||
        !f.uint_field("max_width", max_width, 0, 2048) ||
        !f.uint_field("line_height_percent", line_height_percent, 100, 300) ||
        !f.uint_field("outline_px", outline_px, 1, 8) ||
        !parse_string("align", align, true) || !parse_string("font_id", font_id, true))
        return fail("invalid_text_texture");
    if (!align.empty() && align != "left" && align != "center" && align != "right")
        return fail("invalid_text_texture");
    bool center = false, outline = false;
    if (!f.flag("center", center) || !f.flag("outline", outline)) return fail("invalid_text_texture");
    waterengine::BitmapTextOptions options;
    options.font_size = int(font_size);
    options.color_rgba = color;
    options.background_rgba = background;
    options.padding = f.has("padding") ? int(padding) : -1;
    options.center = center;
    options.max_width = int(max_width);
    options.align = align;
    options.line_height_percent = int(line_height_percent);
    options.outline = outline;
    options.outline_px = int(outline_px);
    options.outline_rgba = outline_color;
    if (!font_id.empty()) {
        const auto ft = host->text_fonts_.find(font_id);
        if (ft == host->text_fonts_.end()) return fail("text_font_not_found");
        options.font = ft->second.glyphs.get();
        ft->second.last_used = ++host->text_font_clock_;
    }
    auto image = waterengine::render_bitmap_text(text, options);
    const size_t pixels = size_t(image.width) * size_t(image.height);
    if (pixels == 0 || pixels > 262144 ||
        host->text_texture_pixels_ - size_t(it->second.width) * size_t(it->second.height) + pixels > 1048576)
        return fail("text_texture_limit");
    host->text_texture_pixels_ -= size_t(it->second.width) * size_t(it->second.height);
    host->text_texture_pixels_ += pixels;
    it->second.width = image.width;
    it->second.height = image.height;
    it->second.text = std::move(text);
    it->second.rgba = std::move(image.rgba);
    ++it->second.version;
    uint32_t checksum = 2166136261u;
    for (const uint8_t byte : it->second.rgba) { checksum ^= byte; checksum *= 16777619u; }
    it->second.checksum = checksum;
    lua_pushboolean(L, true); lua_pushnil(L); return 2;
}

int LuaHost::l_release_text_texture(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 1 || !lua_isinteger(L, 1)) return fail("invalid_text_texture");
    const auto handle = uint32_t(lua_tointeger(L, 1));
    const auto it = host->text_textures_.find(handle);
    if (it == host->text_textures_.end()) return fail("text_texture_not_found");
    host->text_texture_pixels_ -= size_t(it->second.width) * size_t(it->second.height);
    host->text_textures_.erase(it);
    lua_pushboolean(L, true); lua_pushnil(L); return 2;
}

int LuaHost::l_text_texture_info(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 1 || !lua_isinteger(L, 1)) return fail("invalid_text_texture");
    const auto it = host->text_textures_.find(uint32_t(lua_tointeger(L, 1)));
    if (it == host->text_textures_.end()) return fail("text_texture_not_found");
    lua_newtable(L);
    lua_pushinteger(L, it->second.width); lua_setfield(L, -2, "width");
    lua_pushinteger(L, it->second.height); lua_setfield(L, -2, "height");
    lua_pushinteger(L, it->second.version); lua_setfield(L, -2, "version");
    lua_pushinteger(L, it->second.checksum); lua_setfield(L, -2, "checksum");
    return 1;
}

int LuaHost::l_walker_version(lua_State* L) {
    lua_pushinteger(L, 2);
    return 1;
}

int LuaHost::l_walker_create(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || !host->flow_running_) return fail("runner_request_unavailable");
    if (lua_gettop(L) != 1 || !lua_istable(L, 1)) return fail("invalid_walker_options");
    if (host->walkers_.size() >= 8) return fail("walker_limit");
    const LuaFields f(L, 1);
    waterengine::WalkerConfig cfg;
    waterengine::WalkerState initial;
    if (!f.only({"x","y","z","yaw_deg","pitch_deg","radius","height","eye_height",
                 "speed","gravity","jump_speed","max_step","max_slope_deg","ground_snap","base_ground"}))
        return fail("invalid_walker_options");
    const auto num = [&](const char* name, double& out, double low, double high) {
        float value = static_cast<float>(out);
        if (!f.num(name, value, low, high, true)) return false;
        out = static_cast<double>(value);
        return true;
    };
    const bool ok = num("x", initial.x, -10000, 10000) && num("y", initial.y, -1000, 10000) &&
        num("z", initial.z, -10000, 10000) && num("yaw_deg", initial.yaw_deg, -3600, 3600) &&
        num("pitch_deg", initial.pitch_deg, -85, 85) &&
        num("radius", cfg.radius, 0.05, 2.0) && num("height", cfg.height, 0.5, 4.0) &&
        num("eye_height", cfg.eye_height, 0.1, 4.0) && num("speed", cfg.speed, 0.0, 50.0) &&
        num("gravity", cfg.gravity, 0.0, 200.0) && num("jump_speed", cfg.jump_speed, 0.0, 50.0) &&
        num("max_step", cfg.max_step, 0.0, 2.0) && num("max_slope_deg", cfg.max_slope_deg, 0.0, 85.0) &&
        num("ground_snap", cfg.ground_snap, 0.0, 2.0) && num("base_ground", cfg.base_ground, -1000, 10000) &&
        cfg.eye_height <= cfg.height;
    if (!ok) return fail("invalid_walker_options");
    uint32_t id = host->next_walker_id_++;
    if (id == 0) id = host->next_walker_id_++;
    host->walkers_.emplace(id, waterengine::Walker(cfg, initial));
    lua_pushinteger(L, static_cast<lua_Integer>(id));
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_walker_destroy(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 1 || !lua_isinteger(L, 1)) return fail("invalid_walker_id");
    const auto id = static_cast<uint32_t>(lua_tointeger(L, 1));
    if (!host->walkers_.erase(id)) return fail("walker_not_found");
    return request_result(L);
}

int LuaHost::l_walker_add_box(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_collider");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const LuaFields f(L, 2);
    float min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
    if (!f.only({"min_x","min_y","min_z","max_x","max_y","max_z"}) ||
        !f.num("min_x", min_x, -10000, 10000, false) ||
        !f.num("min_y", min_y, -1000, 10000, false) ||
        !f.num("min_z", min_z, -10000, 10000, false) ||
        !f.num("max_x", max_x, -10000, 10000, false) ||
        !f.num("max_y", max_y, -1000, 10000, false) ||
        !f.num("max_z", max_z, -10000, 10000, false))
        return fail("invalid_walker_collider");
    if (!(max_x > min_x && max_y > min_y && max_z > min_z)) return fail("invalid_walker_collider");
    if (it->second.box_count() >= waterengine::Walker::kMaxBoxes) return fail("walker_box_limit");
    if (!it->second.add_box({min_x, min_y, min_z, max_x, max_y, max_z}))
        return fail("invalid_walker_collider");
    return request_result(L);
}

int LuaHost::l_walker_add_ramp(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_collider");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const LuaFields f(L, 2);
    float min_x = 0, min_z = 0, max_x = 0, max_z = 0, y_min = 0, y_max = 0;
    if (!f.only({"min_x","min_z","max_x","max_z","y_min","y_max","axis"}) ||
        !f.num("min_x", min_x, -10000, 10000, false) ||
        !f.num("min_z", min_z, -10000, 10000, false) ||
        !f.num("max_x", max_x, -10000, 10000, false) ||
        !f.num("max_z", max_z, -10000, 10000, false) ||
        !f.num("y_min", y_min, -1000, 10000, false) ||
        !f.num("y_max", y_max, -1000, 10000, false))
        return fail("invalid_walker_collider");
    bool along_z = false;
    f.push("axis");
    if (lua_type(L, -1) == LUA_TSTRING) {
        size_t size = 0;
        const auto* axis = lua_tolstring(L, -1, &size);
        const std::string_view value(axis, size);
        if (value == "z") along_z = true;
        else if (value != "x") { lua_pop(L, 1); return fail("invalid_walker_collider"); }
    } else if (!lua_isnil(L, -1)) {
        lua_pop(L, 1);
        return fail("invalid_walker_collider");
    }
    lua_pop(L, 1);
    if (!(max_x > min_x && max_z > min_z)) return fail("invalid_walker_collider");
    if (it->second.ramp_count() >= waterengine::Walker::kMaxRamps) return fail("walker_ramp_limit");
    if (!it->second.add_ramp({min_x, min_z, max_x, max_z, y_min, y_max, along_z}))
        return fail("invalid_walker_collider");
    return request_result(L);
}

int LuaHost::l_walker_add_heightfield(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_heightfield");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    if (it->second.heightfield_count() >= waterengine::Walker::kMaxHeightfields)
        return fail("walker_heightfield_limit");
    const LuaFields f(L, 2);
    waterengine::WalkerHeightfield field;
    float origin_x = 0, origin_z = 0, cell_size = 0;
    if (!f.only({"origin_x","origin_z","cell_size","width","height","heights"}) ||
        !f.num("origin_x", origin_x, -10000, 10000, false) ||
        !f.num("origin_z", origin_z, -10000, 10000, false) ||
        !f.num("cell_size", cell_size, 0.05, 1000, false) ||
        !f.uint_field("width", field.width, 2, 257, false) ||
        !f.uint_field("height", field.height, 2, 257, false))
        return fail("invalid_walker_heightfield");
    const std::size_t count = static_cast<std::size_t>(field.width) * field.height;
    if (count > waterengine::Walker::kMaxHeightfieldSamples)
        return fail("invalid_walker_heightfield");
    f.push("heights");
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return fail("invalid_walker_heightfield"); }
    const int heights = lua_absindex(L, -1);
    if (lua_rawlen(L, heights) != count) { lua_pop(L, 1); return fail("invalid_walker_heightfield"); }
    lua_pushnil(L);
    while (lua_next(L, heights) != 0) {
        lua_pop(L, 1);
        const lua_Integer index = lua_tointegerx(L, -1, nullptr);
        if (!lua_isinteger(L, -1) || index < 1 || index > lua_Integer(count)) {
            lua_pop(L, 2);
            return fail("invalid_walker_heightfield");
        }
    }
    field.heights.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        lua_rawgeti(L, heights, lua_Integer(i + 1));
        if (lua_type(L, -1) != LUA_TNUMBER) { lua_pop(L, 2); return fail("invalid_walker_heightfield"); }
        const double value = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (!std::isfinite(value) || value < -10000.0 || value > 10000.0) {
            lua_pop(L, 1);
            return fail("invalid_walker_heightfield");
        }
        field.heights[i] = value;
    }
    lua_pop(L, 1);
    field.origin_x = origin_x;
    field.origin_z = origin_z;
    field.cell_size = cell_size;
    if (!it->second.add_heightfield(std::move(field))) return fail("invalid_walker_heightfield");
    return request_result(L);
}

int LuaHost::l_walker_add_mesh(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_mesh");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    if (it->second.mesh_count() >= waterengine::Walker::kMaxMeshes) return fail("walker_mesh_limit");
    const LuaFields f(L, 2);
    if (!f.only({"vertices","indices"})) return fail("invalid_walker_mesh");
    f.push("vertices");
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return fail("invalid_walker_mesh"); }
    const int vertices_index = lua_absindex(L, -1);
    const lua_Unsigned vertex_values = lua_rawlen(L, vertices_index);
    if (vertex_values == 0 || vertex_values % 3 != 0 ||
        vertex_values > waterengine::Walker::kMaxMeshTriangles * 9) {
        lua_pop(L, 1);
        return fail("invalid_walker_mesh");
    }
    waterengine::WalkerMesh mesh;
    mesh.vertices.resize(vertex_values);
    for (lua_Unsigned i = 0; i < vertex_values; ++i) {
        lua_rawgeti(L, vertices_index, static_cast<lua_Integer>(i + 1));
        if (lua_type(L, -1) != LUA_TNUMBER) { lua_pop(L, 2); return fail("invalid_walker_mesh"); }
        const double value = lua_tonumber(L, -1);
        lua_pop(L, 1);
        if (!std::isfinite(value) || value < -100000.0 || value > 100000.0) {
            lua_pop(L, 1);
            return fail("invalid_walker_mesh");
        }
        mesh.vertices[i] = value;
    }
    lua_pop(L, 1);
    f.push("indices");
    if (!lua_istable(L, -1)) { lua_pop(L, 1); return fail("invalid_walker_mesh"); }
    const int indices_index = lua_absindex(L, -1);
    const lua_Unsigned index_values = lua_rawlen(L, indices_index);
    if (index_values == 0 || index_values % 3 != 0 ||
        index_values > waterengine::Walker::kMaxMeshTriangles * 3) {
        lua_pop(L, 1);
        return fail("invalid_walker_mesh");
    }
    if (it->second.triangle_count() + index_values / 3 > waterengine::Walker::kMaxMeshTriangles) {
        lua_pop(L, 1);
        return fail("walker_mesh_triangle_limit");
    }
    const lua_Unsigned vertex_count = vertex_values / 3;
    mesh.indices.resize(index_values);
    for (lua_Unsigned i = 0; i < index_values; ++i) {
        lua_rawgeti(L, indices_index, static_cast<lua_Integer>(i + 1));
        const lua_Integer index = lua_tointegerx(L, -1, nullptr);
        const bool valid = lua_isinteger(L, -1) && index >= 0 &&
            static_cast<lua_Unsigned>(index) < vertex_count;
        lua_pop(L, 1);
        if (!valid) { lua_pop(L, 1); return fail("invalid_walker_mesh"); }
        mesh.indices[i] = static_cast<uint32_t>(index);
    }
    lua_pop(L, 1);
    if (!it->second.add_mesh(std::move(mesh))) return fail("invalid_walker_mesh");
    return request_result(L);
}

int LuaHost::l_walker_add_dynamic_box(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    const int argc = lua_gettop(L);
    if (!host || (argc != 2 && argc != 3) || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_collider");
    if (argc == 3 && !lua_isboolean(L, 3)) return fail("invalid_walker_collider");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const LuaFields f(L, 2);
    float min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
    if (!f.only({"min_x","min_y","min_z","max_x","max_y","max_z"}) ||
        !f.num("min_x", min_x, -10000, 10000, false) ||
        !f.num("min_y", min_y, -1000, 10000, false) ||
        !f.num("min_z", min_z, -10000, 10000, false) ||
        !f.num("max_x", max_x, -10000, 10000, false) ||
        !f.num("max_y", max_y, -1000, 10000, false) ||
        !f.num("max_z", max_z, -10000, 10000, false))
        return fail("invalid_walker_collider");
    if (!(max_x > min_x && max_y > min_y && max_z > min_z)) return fail("invalid_walker_collider");
    if (it->second.dynamic_box_count() >= waterengine::Walker::kMaxDynamicBoxes)
        return fail("walker_dynamic_box_limit");
    const bool enabled = argc == 3 ? lua_toboolean(L, 3) != 0 : true;
    const uint32_t handle = it->second.add_dynamic_box(
        {min_x, min_y, min_z, max_x, max_y, max_z}, enabled);
    if (handle == 0) return fail("invalid_walker_collider");
    lua_pushinteger(L, static_cast<lua_Integer>(handle));
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_walker_update_dynamic_box(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    const int argc = lua_gettop(L);
    if (!host || (argc != 3 && argc != 4) || !lua_isinteger(L, 1) ||
        !lua_isinteger(L, 2) || !lua_istable(L, 3))
        return fail("invalid_walker_collider");
    if (argc == 4 && !lua_isboolean(L, 4)) return fail("invalid_walker_collider");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const LuaFields f(L, 3);
    float min_x = 0, min_y = 0, min_z = 0, max_x = 0, max_y = 0, max_z = 0;
    if (!f.only({"min_x","min_y","min_z","max_x","max_y","max_z"}) ||
        !f.num("min_x", min_x, -10000, 10000, false) ||
        !f.num("min_y", min_y, -1000, 10000, false) ||
        !f.num("min_z", min_z, -10000, 10000, false) ||
        !f.num("max_x", max_x, -10000, 10000, false) ||
        !f.num("max_y", max_y, -1000, 10000, false) ||
        !f.num("max_z", max_z, -10000, 10000, false))
        return fail("invalid_walker_collider");
    if (!(max_x > min_x && max_y > min_y && max_z > min_z)) return fail("invalid_walker_collider");
    const lua_Integer handle = lua_tointeger(L, 2);
    if (handle <= 0) return fail("walker_dynamic_box_not_found");
    const bool enabled = argc == 4 ? lua_toboolean(L, 4) != 0 : true;
    if (!it->second.update_dynamic_box(static_cast<uint32_t>(handle),
        {min_x, min_y, min_z, max_x, max_y, max_z}, enabled))
        return fail("walker_dynamic_box_not_found");
    return request_result(L);
}

int LuaHost::l_walker_remove_dynamic_box(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_isinteger(L, 2))
        return fail("invalid_walker_id");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const lua_Integer handle = lua_tointeger(L, 2);
    if (handle <= 0 || !it->second.remove_dynamic_box(static_cast<uint32_t>(handle)))
        return fail("walker_dynamic_box_not_found");
    return request_result(L);
}

int LuaHost::l_walker_set_input(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || !lua_isinteger(L, 1) || !lua_istable(L, 2))
        return fail("invalid_walker_input");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    const LuaFields f(L, 2);
    float forward = 0, strafe = 0, look_dx = 0, look_dy = 0;
    bool jump = false;
    if (!f.only({"forward","strafe","jump","look_dx","look_dy"}) ||
        !f.num("forward", forward, -1, 1, true) || !f.num("strafe", strafe, -1, 1, true) ||
        !f.num("look_dx", look_dx, -360, 360, true) || !f.num("look_dy", look_dy, -360, 360, true) ||
        !f.flag("jump", jump))
        return fail("invalid_walker_input");
    waterengine::WalkerInput input;
    input.forward = forward; input.strafe = strafe;
    input.look_dx_deg = look_dx; input.look_dy_deg = look_dy;
    input.jump = jump;
    it->second.set_input(input);
    return request_result(L);
}

int LuaHost::l_walker_step(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    const int argc = lua_gettop(L);
    if (!host || (argc != 1 && argc != 2) || !lua_isinteger(L, 1)) return fail("invalid_walker_id");
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) return fail("walker_not_found");
    uint32_t ticks = 1;
    if (argc == 2) {
        if (!lua_isinteger(L, 2) || lua_tointeger(L, 2) < 1 || lua_tointeger(L, 2) > 600)
            return fail("invalid_walker_ticks");
        ticks = static_cast<uint32_t>(lua_tointeger(L, 2));
    }
    const auto state = it->second.step(ticks);
    push_walker_state(L, state);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_walker_state(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host || lua_gettop(L) != 1 || !lua_isinteger(L, 1)) {
        lua_pushnil(L); lua_pushstring(L, "invalid_walker_id"); return 2;
    }
    const auto it = host->walkers_.find(static_cast<uint32_t>(lua_tointeger(L, 1)));
    if (it == host->walkers_.end()) {
        lua_pushnil(L); lua_pushstring(L, "walker_not_found"); return 2;
    }
    push_walker_state(L, it->second.state());
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_level_objects_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_level_objects_load(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const std::string& code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L);
        lua_pushlstring(L, code.data(), code.size());
        return 2;
    };
    if (!host || lua_gettop(L) != 1 || lua_type(L, 1) != LUA_TSTRING)
        return fail("unsafe_or_unconfigured_json_path");
    size_t size = 0;
    const char* raw = lua_tolstring(L, 1, &size);
    const std::string rel = raw ? std::string(raw, size) : std::string();
    if (host->data_root_.empty() || !is_safe_rel_json_path(rel))
        return fail("unsafe_or_unconfigured_json_path");
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto root = fs::canonical(fs::u8path(host->data_root_), ec);
    if (ec) return fail("json_root_unavailable");
    const auto full = fs::canonical(root / fs::u8path(rel), ec);
    if (ec) return fail("level_manifest_not_found");
    const auto [r, f] = std::mismatch(root.begin(), root.end(), full.begin(), full.end());
    if (r != root.end() || f == full.end() || !fs::is_regular_file(full, ec))
        return fail("level_manifest_not_found");
    std::ifstream in(full, std::ios::binary);
    if (!in) return fail("level_manifest_not_found");
    std::ostringstream ss;
    ss << in.rdbuf();
    waterengine::level::LevelManifest parsed;
    waterengine::level::ManifestError err;
    if (!waterengine::level::parse_level_manifest(ss.str(), parsed, err)) {
        return fail("invalid_level_manifest " + err.field + ": " + err.reason);
    }
    host->level_objects_ = std::move(parsed);
    host->level_objects_loaded_ = true;
    lua_pushinteger(L, static_cast<lua_Integer>(host->level_objects_.objects.size()));
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_level_objects_info(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 0) return fail("invalid_level_objects_arguments");
    if (!host->level_objects_loaded_) return fail("level_objects_not_loaded");
    const auto& objects = host->level_objects_.objects;
    lua_createtable(L, static_cast<int>(objects.size()), 0);
    for (std::size_t i = 0; i < objects.size(); ++i) {
        const auto& object = objects[i];
        lua_createtable(L, 0, 22);
        lua_pushlstring(L, object.id.data(), object.id.size());
        lua_setfield(L, -2, "id");
        lua_pushlstring(L, object.model_path.data(), object.model_path.size());
        lua_setfield(L, -2, "model");
        lua_pushinteger(L, object.position.x); lua_setfield(L, -2, "x");
        lua_pushinteger(L, object.position.y); lua_setfield(L, -2, "y");
        lua_pushinteger(L, object.position.z); lua_setfield(L, -2, "z");
        lua_pushinteger(L, object.yaw_deg); lua_setfield(L, -2, "yaw_deg");
        lua_pushinteger(L, object.pitch_deg); lua_setfield(L, -2, "pitch_deg");
        lua_pushinteger(L, object.roll_deg); lua_setfield(L, -2, "roll_deg");
        lua_pushinteger(L, object.scale_percent); lua_setfield(L, -2, "scale_percent");
        lua_pushboolean(L, object.visible); lua_setfield(L, -2, "visible");
        lua_pushboolean(L, object.loop); lua_setfield(L, -2, "loop");
        if (!object.clip.empty()) {
            lua_pushlstring(L, object.clip.data(), object.clip.size());
            lua_setfield(L, -2, "clip");
        }
        lua_pushboolean(L, object.collider_enabled); lua_setfield(L, -2, "collider_enabled");
        const char* shape = "none";
        if (object.collider.shape == waterengine::level::ObjectColliderShape::Box) shape = "box";
        else if (object.collider.shape == waterengine::level::ObjectColliderShape::Sphere) shape = "sphere";
        else if (object.collider.shape == waterengine::level::ObjectColliderShape::Capsule) shape = "capsule";
        lua_pushstring(L, shape); lua_setfield(L, -2, "collider_shape");
        waterengine::geometry::Aabb box{};
        if (!waterengine::level::object_world_box(object, box)) {
            box = {{0, 0, 0}, {0, 0, 0}};
        }
        lua_pushinteger(L, box.min.x); lua_setfield(L, -2, "min_x");
        lua_pushinteger(L, box.min.y); lua_setfield(L, -2, "min_y");
        lua_pushinteger(L, box.min.z); lua_setfield(L, -2, "min_z");
        lua_pushinteger(L, box.max.x); lua_setfield(L, -2, "max_x");
        lua_pushinteger(L, box.max.y); lua_setfield(L, -2, "max_y");
        lua_pushinteger(L, box.max.z); lua_setfield(L, -2, "max_z");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_level_objects_set_transform(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 4 || lua_type(L, 1) != LUA_TSTRING ||
        !lua_isinteger(L, 2) || !lua_isinteger(L, 3) || !lua_isinteger(L, 4))
        return fail("invalid_level_objects_arguments");
    if (!host->level_objects_loaded_) return fail("level_objects_not_loaded");
    size_t size = 0;
    const char* raw = lua_tolstring(L, 1, &size);
    const std::string id = raw ? std::string(raw, size) : std::string();
    const lua_Integer x = lua_tointeger(L, 2);
    const lua_Integer y = lua_tointeger(L, 3);
    const lua_Integer z = lua_tointeger(L, 4);
    constexpr lua_Integer lim = waterengine::level::kLevelMaxCoord;
    if (x < -lim || x > lim || y < -lim || y > lim || z < -lim || z > lim)
        return fail("invalid_level_object_transform");
    for (auto& object : host->level_objects_.objects) {
        if (object.id != id) continue;
        object.position = {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y),
                           static_cast<std::int32_t>(z)};
        return request_result(L);
    }
    return fail("level_object_not_found");
}

int LuaHost::l_level_objects_set_collider_enabled(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    if (!host || lua_gettop(L) != 2 || lua_type(L, 1) != LUA_TSTRING || !lua_isboolean(L, 2))
        return fail("invalid_level_objects_arguments");
    if (!host->level_objects_loaded_) return fail("level_objects_not_loaded");
    size_t size = 0;
    const char* raw = lua_tolstring(L, 1, &size);
    const std::string id = raw ? std::string(raw, size) : std::string();
    for (auto& object : host->level_objects_.objects) {
        if (object.id != id) continue;
        object.collider_enabled = lua_toboolean(L, 2) != 0;
        return request_result(L);
    }
    return fail("level_object_not_found");
}

int LuaHost::l_level_objects_query_sphere(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    const int argc = lua_gettop(L);
    if (!host || (argc != 4 && argc != 5) ||
        !lua_isinteger(L, 1) || !lua_isinteger(L, 2) || !lua_isinteger(L, 3) ||
        !lua_isinteger(L, 4) || (argc == 5 && !lua_isinteger(L, 5)))
        return fail("invalid_level_objects_query");
    if (!host->level_objects_loaded_) return fail("level_objects_not_loaded");
    const lua_Integer x = lua_tointeger(L, 1), y = lua_tointeger(L, 2), z = lua_tointeger(L, 3);
    const lua_Integer radius = lua_tointeger(L, 4);
    const lua_Integer mask = argc == 5 ? lua_tointeger(L, 5) : 0;
    constexpr lua_Integer coord_lim = waterengine::geometry::kCapsuleMaxCoord;
    if (x < -coord_lim || x > coord_lim || y < -coord_lim || y > coord_lim ||
        z < -coord_lim || z > coord_lim || radius < 0 || radius > INT32_MAX ||
        mask < 0 || mask > 0xFFFFFFFFLL)
        return fail("invalid_level_objects_query");
    const waterengine::geometry::Sphere sphere{
        {static_cast<std::int32_t>(x), static_cast<std::int32_t>(y), static_cast<std::int32_t>(z)},
        static_cast<std::int32_t>(radius)
    };
    const auto& objects = host->level_objects_.objects;
    std::vector<std::size_t> hits(objects.size());
    std::size_t count = 0;
    if (!waterengine::level::query_sphere_objects(host->level_objects_, sphere,
            static_cast<std::uint32_t>(mask), hits, count))
        return fail("invalid_level_objects_query");
    lua_createtable(L, static_cast<int>(count), 0);
    for (std::size_t i = 0; i < count; ++i) {
        const auto& id = objects[hits[i]].id;
        lua_pushlstring(L, id.data(), id.size());
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_level_objects_cast_segment(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    const auto fail = [&](const char* code) {
        if (host) host->last_rejected_reason_ = code;
        lua_pushnil(L); lua_pushstring(L, code); return 2;
    };
    const int argc = lua_gettop(L);
    if (!host || (argc != 6 && argc != 7)) return fail("invalid_level_objects_query");
    for (int i = 1; i <= argc; ++i) if (!lua_isinteger(L, i)) return fail("invalid_level_objects_query");
    if (!host->level_objects_loaded_) return fail("level_objects_not_loaded");
    const lua_Integer v[6] = {lua_tointeger(L, 1), lua_tointeger(L, 2), lua_tointeger(L, 3),
                              lua_tointeger(L, 4), lua_tointeger(L, 5), lua_tointeger(L, 6)};
    const lua_Integer mask = argc == 7 ? lua_tointeger(L, 7) : 0;
    constexpr lua_Integer coord_lim = waterengine::geometry::kCapsuleMaxCoord;
    for (lua_Integer value : v) if (value < -coord_lim || value > coord_lim)
        return fail("invalid_level_objects_query");
    if (mask < 0 || mask > 0xFFFFFFFFLL) return fail("invalid_level_objects_query");
    const waterengine::geometry::Segment segment{
        {static_cast<std::int32_t>(v[0]), static_cast<std::int32_t>(v[1]),
         static_cast<std::int32_t>(v[2])},
        {static_cast<std::int32_t>(v[3]), static_cast<std::int32_t>(v[4]),
         static_cast<std::int32_t>(v[5])}
    };
    std::size_t hit_index = 0;
    waterengine::geometry::SegmentHit hit{};
    if (!waterengine::level::cast_segment_objects(host->level_objects_, segment,
            static_cast<std::uint32_t>(mask), hit_index, hit)) {
        lua_pushnil(L); lua_pushnil(L); return 2;
    }
    lua_createtable(L, 0, 3);
    const auto& id = host->level_objects_.objects[hit_index].id;
    lua_pushlstring(L, id.data(), id.size()); lua_setfield(L, -2, "id");
    lua_pushinteger(L, static_cast<lua_Integer>(hit.t_num)); lua_setfield(L, -2, "t_num");
    lua_pushinteger(L, static_cast<lua_Integer>(hit.t_den)); lua_setfield(L, -2, "t_den");
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_ui_layout_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_set_ui_frame(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || !lua_istable(L, 1) ||
        (!lua_isnoneornil(L, 2) && !lua_isboolean(L, 2)) ||
        (!lua_isnoneornil(L, 3) && !lua_istable(L, 3)))
        return request_result(L, "invalid_ui_frame_arguments");
    const auto count = lua_rawlen(L, 1);
    if (!count || count > 128) return request_result(L, "invalid_ui_command_count");
    UiFrame result;
    result.hide_legacy = lua_isnoneornil(L, 2) || lua_toboolean(L, 2) != 0;
    const auto field = [&](int table, const char* key) {
        table = lua_absindex(L, table);
        lua_pushstring(L, key);
        lua_rawget(L, table);
    };
    const auto str = [&](int table, const char* key, std::string& value, size_t max, bool optional, bool allow_eol=false) {
        field(table, key);
        bool ok = optional && lua_isnil(L, -1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            size_t size = 0;
            const auto* p = lua_tolstring(L, -1, &size);
            ok = size <= max && std::none_of(p, p + size, [allow_eol](unsigned char c) { return (c < 32 || c == 127) && !(allow_eol && (c == 10 || c == 13)); });
            if (ok) value.assign(p, size);
        }
        lua_pop(L, 1);
        return ok;
    };
    const auto number = [&](int table, const char* key, float& value, float low, float high, bool optional) {
        field(table, key);
        bool ok = optional && lua_isnil(L, -1);
        if (lua_type(L, -1) == LUA_TNUMBER) {
            const auto n = lua_tonumber(L, -1);
            ok = std::isfinite(n) && n >= low && n <= high;
            if (ok) value = float(n);
        }
        lua_pop(L, 1);
        return ok;
    };
    const auto integer = [&](int table, const char* key, uint32_t& value, uint32_t high) {
        field(table, key);
        const auto n = lua_tointeger(L, -1);
        const bool ok = lua_isnil(L, -1) || (lua_isinteger(L, -1) && n > 0 && n <= high);
        if (ok && n > 0) value = uint32_t(n);
        lua_pop(L, 1);
        return ok;
    };
    const auto color = [&](int table, const char* key, std::optional<uint32_t>& out, bool optional) {
        std::string s;
        if (!str(table, key, s, 9, optional)) return false;
        if (s.empty()) return optional;
        if (s.size() != 9 || s[0] != '#') return false;
        uint32_t rgba = 0;
        for (size_t j = 1; j < 9; ++j) {
            const char c = s[j];
            int v = c >= '0' && c <= '9' ? c - '0' :
                    c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                    c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (v < 0) return false;
            rgba = (rgba << 4) | uint32_t(v);
        }
        out = rgba;
        return true;
    };
    using Space = UiCommand::Space;
    std::array<uint8_t, 256> region_depth{};
    const auto parse_regions = [&](int table) {
        table = lua_absindex(L, table);
        if (!lua_istable(L, table)) return false;
        const auto count = lua_rawlen(L, table);
        if (count > 16 || (count > 0 && result.layout_id.empty())) return false;
        // Reject sparse or multi-key region maps rather than silently ignoring entries.
        lua_pushnil(L);
        while (lua_next(L, table) != 0) {
            lua_pop(L, 1);
            const auto key = lua_tointeger(L, -1);
            if (!lua_isinteger(L, -1) || key < 1 || key > static_cast<lua_Integer>(count)) {
                lua_pop(L, 1);
                return false;
            }
        }
        result.regions.reserve(count);
        for (size_t i = 1; i <= count; ++i) {
            lua_rawgeti(L, table, static_cast<lua_Integer>(i));
            if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
            const LuaFields f(L, -1);
            UiRegion r;
            const auto point = [&](const char* name, UiPoint& out) {
                return f.table(name, [&](const LuaFields& p) {
                    return p.only({"x","y"}) && p.num("x", out.x, 0, 1, false) &&
                        p.num("y", out.y, 0, 1, false);
                });
            };
            bool ok = f.only({"id","parent","x","y","w","h","content_w","content_h","anchor","pivot","space"}) &&
                f.uint_field("id", r.id, 1, 255, false) && f.uint_field("parent", r.parent, 0, 255) &&
                region_depth[r.id] == 0 && (!r.parent || (region_depth[r.parent] > 0 && region_depth[r.parent] < 8)) &&
                f.num("x", r.x, -8192, 8192, false) && f.num("y", r.y, -8192, 8192, false) &&
                f.num("w", r.w, 1, 1280, false) && f.num("h", r.h, 1, 720, false) &&
                point("anchor", r.anchor) && point("pivot", r.pivot) &&
                (!r.parent || !f.has("space")) &&
                f.choice<Space>("space", r.space, {{"design", Space::design}, {"safe", Space::safe}});
            r.content_w = r.w;
            r.content_h = r.h;
            ok = ok && f.num("content_w", r.content_w, r.w, 8192) && f.num("content_h", r.content_h, r.h, 8192);
            lua_pop(L, 1);
            if (!ok) return false;
            region_depth[r.id] = 1 + region_depth[r.parent];
            result.regions.push_back(r);
        }
        return true;
    };
    if (lua_istable(L, 3)) {
        uint32_t id = 0;
        if (!integer(3, "preview_fighter", id, 65535) ||
            !str(3, "preview_arena", result.preview_arena, 64, true) ||
            (!result.preview_arena.empty() && !is_safe_slot_name(result.preview_arena)))
            return request_result(L, "invalid_ui_preview");
        if (id) result.preview_fighter = id;
        const LuaFields opt(L, 3);
        if (!opt.uint_field("preview_epoch", result.preview_epoch, 0, UINT32_MAX))
            return request_result(L, "invalid_ui_preview");
        if (opt.has("cinema_tick") || opt.has("cinema_focus_model") || opt.has("cinema_audio") || opt.has("cinema_look")) {
            uint32_t tick=0, model=0;
            if (result.preview_fighter || result.preview_arena.empty() || opt.has("first_person") ||
                !opt.uint_field("cinema_tick",tick,0,216000,false) ||
                !opt.flag("cinema_audio",result.cinema_audio) ||
                !opt.uint_field("cinema_focus_model",model,1,65535))
                return request_result(L,"invalid_cinema_preview");
            result.cinema_tick=tick;
            if(model)result.cinema_focus_model=model;
            if(opt.has("cinema_look")){
                CinemaLookOption look;
                if(!opt.table("cinema_look",[&](const LuaFields& f){
                    return f.only({"yaw_deg","pitch_deg","pan_m","zoom"}) &&
                        f.num("yaw_deg",look.yaw_deg,-50,50) && f.num("pitch_deg",look.pitch_deg,-30,30) &&
                        f.num("pan_m",look.pan_m,-2,2) && f.num("zoom",look.zoom,1,2.5f);
                }))return request_result(L,"invalid_cinema_look");
                result.cinema_look=look;
            }
        }
        opt.push("preview_paused");
        const auto pause_type = lua_type(L, -1);
        result.preview_paused = lua_toboolean(L, -1);
        lua_pop(L, 1);
        if (pause_type != LUA_TNIL && pause_type != LUA_TBOOLEAN)
            return request_result(L, "invalid_ui_preview");
        if (!opt.flag("preview_deferred",result.preview_deferred) || (result.preview_deferred && !result.preview_fighter))
            return request_result(L,"invalid_preview_deferred");
        using Scale=UiFrame::ScaleMode;
        if (!opt.choice<Scale>("scale_mode",result.scale_mode,{{"fit",Scale::fit},{"balanced",Scale::balanced}}))
            return request_result(L,"invalid_ui_scale_mode");
        opt.push("block_battle_controls");
        const auto gate_type=lua_type(L,-1);
        result.block_battle_controls=lua_toboolean(L,-1);
        lua_pop(L,1);
        if (gate_type!=LUA_TNIL && gate_type!=LUA_TBOOLEAN)
            return request_result(L,"invalid_ui_battle_control_gate");
        if (!str(3, "layout_id", result.layout_id, 64, true) ||
            (opt.has("layout_id") && (!is_safe_slot_name(result.layout_id) ||
                !std::all_of(result.layout_id.begin(), result.layout_id.end(),
                    [](unsigned char c) { return c < 128; })))) {
            return request_result(L, "invalid_ui_layout_id");
        }
        if (!str(3, "locale", result.locale, 35, true) ||
            (opt.has("locale") && !is_ui_locale(result.locale))) {
            return request_result(L, "invalid_ui_locale");
        }
        if (!str(3, "scene_region", result.scene_region, 64, true) ||
            (opt.has("scene_region") && !result.scene_region.empty() &&
                (!is_safe_slot_name(result.scene_region) ||
                 !std::all_of(result.scene_region.begin(), result.scene_region.end(),
                     [](unsigned char c) { return c < 128; })))) {
            return request_result(L, "invalid_ui_preview");
        }
        if (opt.has("scene_models")) {
            const auto parse_models=[&](int table) {
                if (!lua_istable(L,table) || result.preview_fighter || result.preview_arena.empty()) return false;
                const auto count=lua_rawlen(L,table);
                // W1-b: a large level preview can author more than 256 shared-asset instances.
                // Desktop caps new FilamentInstance creation at 512/frame and frustum-culls draws.
                if (count>4096) return false;
                lua_pushnil(L);
                while (lua_next(L,table)!=0) {
                    lua_pop(L,1);
                    if (!lua_isinteger(L,-1) || lua_tointeger(L,-1)<1 ||
                            lua_tointeger(L,-1)>lua_Integer(count)) {
                        lua_pop(L,1); return false;
                    }
                }
                result.scene_models.reserve(count);
                for (size_t i=1;i<=count;++i) {
                    lua_rawgeti(L,table,lua_Integer(i));
                    if (!lua_istable(L,-1)) { lua_pop(L,1); return false; }
                    const LuaFields f(L,-1);
                    SceneModelCue q;
                    const bool ok=f.only({"id","model","x","y","z","yaw_deg","pitch_deg","roll_deg","scale",
                                             "tint_rgb","clip","tick","loop","pbr","visible","stage_pose","stage_socket","stage_links"}) &&
                        f.uint_field("id",q.id,1,65535,false) && f.uint_field("model",q.model,1,65535,false) &&
                        f.num("x",q.x,-200,200,false) && f.num("y",q.y,-80,100,false) && f.num("z",q.z,-200,200,false) &&
                        f.num("yaw_deg",q.yaw_deg,-360,360) && f.num("pitch_deg",q.pitch_deg,-180,180) &&
                        f.num("roll_deg",q.roll_deg,-180,180) && f.num("scale",q.scale,.05,8) &&
                        f.uint_field("tint_rgb",q.tint_rgb,0,0xffffff) &&
                        f.uint_field("tick",q.tick,0,216000) && str(-1,"clip",q.clip,96,true) &&
                        f.flag("loop",q.loop) && f.flag("pbr",q.pbr) && f.flag("visible",q.visible);
                    f.push("stage_pose");
                    const auto stage=[&] {
                        if (lua_isnil(L,-1)) return true;
                        if (!lua_istable(L,-1) || q.clip.empty()) return false;
                        StagePoseCue p;
                        const int table=lua_absindex(L,-1);
                        const LuaFields pose(L,table);
                        if (!pose.only({"layer_clip","weights","phase_ticks","speed_percent",
                                        "blend_percent","far_distance_cm","far_stride","phase_lock","contacts"}) ||
                            !str(table,"layer_clip",p.layer_clip,96,true) ||
                            !pose.uint_field("speed_percent",p.speed_percent,25,250) ||
                            !pose.uint_field("blend_percent",p.blend_percent,0,100) ||
                            !pose.uint_field("far_distance_cm",p.far_distance_cm,0,10000) ||
                            !pose.uint_field("far_stride",p.far_stride,1,8) ||
                            !pose.flag("phase_lock",p.phase_lock) ||
                            !(p.far_stride==1 || p.far_stride==2 || p.far_stride==4 || p.far_stride==8) ||
                            (p.far_stride>1 && p.far_distance_cm==0) ||
                            (p.blend_percent>0 && p.layer_clip.empty())) return false;
                        pose.push("phase_ticks");
                        const auto phase=lua_tointeger(L,-1);
                        const bool phase_ok=lua_isnil(L,-1) ||
                            (lua_isinteger(L,-1) && phase>=-36000 && phase<=36000);
                        lua_pop(L,1);
                        if (!phase_ok) return false;
                        p.phase_ticks=static_cast<int32_t>(phase);
                        pose.push("weights");
                        const auto weights=[&] {
                            if (lua_isnil(L,-1)) return true;
                            if (!lua_istable(L,-1) || p.layer_clip.empty()) return false;
                            const int list=lua_absindex(L,-1);
                            const auto count=lua_rawlen(L,list);
                            if (!count || count>32) return false;
                            lua_pushnil(L);
                            while (lua_next(L,list)!=0) {
                                lua_pop(L,1);
                                const auto key=lua_tointeger(L,-1);
                                if (!lua_isinteger(L,-1) || key<1 || key>lua_Integer(count)) {
                                    lua_pop(L,1); return false;
                                }
                            }
                            p.weights.reserve(count);
                            for (size_t j=1;j<=count;++j) {
                                lua_rawgeti(L,list,lua_Integer(j));
                                if (!lua_istable(L,-1)) { lua_pop(L,1); return false; }
                                StageBoneWeight weight;
                                const LuaFields rule(L,-1);
                                const bool pass=rule.only({"bone","percent"}) &&
                                    str(-1,"bone",weight.bone,96,false) && !weight.bone.empty() &&
                                    rule.uint_field("percent",weight.percent,0,100,false);
                                lua_pop(L,1);
                                if (!pass || std::any_of(p.weights.begin(),p.weights.end(),
                                     [&](const auto& prior){return prior.bone==weight.bone;})) return false;
                                p.weights.push_back(std::move(weight));
                            }
                            return true;
                        };
                        const bool weights_ok=weights();
                        lua_pop(L,1);
                        if (!weights_ok) return false;
                        const auto contact_vector=[&](int owner,const char* key,StageContactVector& out,
                                                      bool axis) {
                            const LuaFields parent(L,owner);
                            parent.push(key);
                            const LuaFields fields(L,-1);
                            const double bound=axis?4.0:20.0;
                            const bool ok=lua_istable(L,-1)&&fields.only({"x","y","z"})&&
                                fields.num("x",out.x,-bound,bound,false)&&fields.num("y",out.y,-bound,bound,false)&&
                                fields.num("z",out.z,-bound,bound,false)&&
                                (!axis||out.x*out.x+out.y*out.y+out.z*out.z>1.0e-10f);
                            lua_pop(L,1);
                            return ok;
                        };
                        const auto target=[&](int owner,StageContactTarget& out) {
                            const LuaFields parent(L,owner);
                            parent.push("target");
                            const LuaFields fields(L,-1);
                            const bool ok=lua_istable(L,-1)&&fields.only({"point","bone"})&&
                                str(-1,"bone",out.bone,96,true)&&contact_vector(-1,"point",out.point,false);
                            lua_pop(L,1);
                            return ok;
                        };
                        const auto parse_contacts=[&]() {
                            pose.push("contacts");
                            if(lua_isnil(L,-1)){lua_pop(L,1);return true;}
                            const auto parse=[&](){
                                if(!lua_istable(L,-1))return false;
                                const LuaFields fields(L,-1);
                                if(!fields.only({"limbs","aim"}))return false;
                                StagePoseContacts out;
                                fields.push("limbs");
                                const auto limbs=[&](){
                                    if(lua_isnil(L,-1))return true;
                                    if(!lua_istable(L,-1))return false;
                                    const int list=lua_absindex(L,-1);
                                    const size_t count=lua_rawlen(L,list);
                                    if(!count||count>4)return false;
                                    lua_pushnil(L);
                                    while(lua_next(L,list)!=0){
                                        lua_pop(L,1);
                                        const auto k=lua_tointeger(L,-1);
                                        if(!lua_isinteger(L,-1)||k<1||k>lua_Integer(count)){
                                            lua_pop(L,1);return false;
                                        }
                                    }
                                    out.limbs.reserve(count);
                                    for(size_t j=1;j<=count;++j){
                                        lua_rawgeti(L,list,lua_Integer(j));
                                        const LuaFields rule(L,-1);
                                        StageLimbContact c;
                                        bool ok=lua_istable(L,-1)&&rule.only({"upper","lower","tip","target","pole","tip_axis","goal_axis","weight_percent"})&&
                                            str(-1,"upper",c.upper,96,false)&&str(-1,"lower",c.lower,96,false)&&
                                            str(-1,"tip",c.tip,96,false)&&!c.upper.empty()&&!c.lower.empty()&&!c.tip.empty()&&
                                            c.upper!=c.lower&&c.upper!=c.tip&&c.lower!=c.tip&&
                                            target(-1,c.target)&&contact_vector(-1,"pole",c.pole,true)&&
                                            rule.uint_field("weight_percent",c.weight_percent,0,100)&&
                                            rule.has("tip_axis")==rule.has("goal_axis");
                                        if(ok&&rule.has("tip_axis")){
                                            c.tip_axis.emplace();c.goal_axis.emplace();
                                            ok=contact_vector(-1,"tip_axis",*c.tip_axis,true)&&contact_vector(-1,"goal_axis",*c.goal_axis,true);
                                        }
                                        lua_pop(L,1);
                                        if(!ok||std::any_of(out.limbs.begin(),out.limbs.end(),[&](const auto& p){return p.upper==c.upper;}))return false;
                                        out.limbs.push_back(std::move(c));
                                    }
                                    return true;
                                }();
                                lua_pop(L,1);
                                if(!limbs)return false;
                                fields.push("aim");
                                const auto aims=[&](){
                                    if(lua_isnil(L,-1))return true;
                                    const LuaFields rule(L,-1);
                                    StageAimContact a;
                                    if(!lua_istable(L,-1)||!rule.only({"bone","target","forward","weight_percent","max_degrees"})||
                                        !str(-1,"bone",a.bone,96,false)||a.bone.empty()||
                                        !target(-1,a.target)||!contact_vector(-1,"forward",a.forward,true)||
                                        !rule.uint_field("weight_percent",a.weight_percent,0,100)||
                                        !rule.uint_field("max_degrees",a.max_degrees,0,180))return false;
                                    out.aim=std::move(a);
                                    return true;
                                }();
                                lua_pop(L,1);
                                if(!aims||(out.limbs.empty()&&!out.aim))return false;
                                p.contacts=std::move(out);
                                return true;
                            }();
                            lua_pop(L,1);
                            return parse;
                        };
                        if(!parse_contacts())return false;
                        q.stage_pose=std::move(p);
                        return true;
                    };
                    const bool stage_ok=ok && stage();
                    lua_pop(L,1); // stage pose only; still in the model table
                    f.push("stage_socket");
                    const auto socket=[&]{
                        if(lua_isnil(L,-1))return true;
                        if(!lua_istable(L,-1))return false;
                        StageSocketCue s;
                        const LuaFields a(L,-1);
                        if(!a.only({"parent","bone","inherit_rotation"}) ||
                           !a.uint_field("parent",s.parent,1,65535,false) || s.parent==q.id ||
                           !str(-1,"bone",s.bone,96,false) || s.bone.empty() ||
                           !a.flag("inherit_rotation",s.inherit_rotation))return false;
                        q.stage_socket=std::move(s);
                        return true;
                    };
                    const bool socket_ok=stage_ok && socket();
                    lua_pop(L,1);
                    f.push("stage_links");
                    const auto links=[&]{
                        if(lua_isnil(L,-1))return true;
                        if(!lua_istable(L,-1) || !q.stage_pose)return false;
                        const int list=lua_absindex(L,-1);
                        const auto count=lua_rawlen(L,list);
                        if(!count || count>2)return false;
                        lua_pushnil(L);
                        while(lua_next(L,list)!=0){
                            lua_pop(L,1);
                            const auto key=lua_tointeger(L,-1);
                            if(!lua_isinteger(L,-1) || key<1 || key>lua_Integer(count)){
                                lua_pop(L,1);return false;
                            }
                        }
                        for(size_t j=1;j<=count;++j){
                            lua_rawgeti(L,list,lua_Integer(j));
                            if(!lua_istable(L,-1)){lua_pop(L,1);return false;}
                            const LuaFields a(L,-1);
                            StageLinkCue ql;
                            const bool ok=a.only({"bone","other","other_bone","preset","sag_cm","width_cm","samples"}) &&
                                str(-1,"bone",ql.bone,96,false) && !ql.bone.empty() &&
                                str(-1,"other_bone",ql.other_bone,96,false) && !ql.other_bone.empty() &&
                                str(-1,"preset",ql.preset,48,false) &&
                                a.uint_field("other",ql.other,1,65535,false) && ql.other!=q.id &&
                                a.uint_field("sag_cm",ql.sag_cm,0,200) &&
                                a.uint_field("width_cm",ql.width_cm,1,20) &&
                                a.uint_field("samples",ql.samples,2,24);
                            lua_pop(L,1);
                            if(!ok ||
                               std::find(host.flow_ribbon_ids_.begin(),host.flow_ribbon_ids_.end(),ql.preset)==host.flow_ribbon_ids_.end() ||
                               std::any_of(q.stage_links.begin(),q.stage_links.end(),[&](const auto& l){return l.preset==ql.preset;}))
                                return false;
                            q.stage_links.push_back(std::move(ql));
                        }
                        return true;
                    };
                    const bool all_ok=socket_ok && links();
                    lua_pop(L,2); // stage links and model
                    if (!all_ok || std::any_of(result.scene_models.begin(),result.scene_models.end(),
                                [&](const auto& prior){return prior.id==q.id;})) return false;
                    result.scene_models.push_back(std::move(q));
                }
                return true;
            };
            opt.push("scene_models");
            const bool ok=parse_models(lua_absindex(L,-1));
            lua_pop(L,1);
            if (!ok) return request_result(L,"invalid_scene_models");
        }
        if (opt.has("text_cards")) {
            const char* parse_error = "invalid_text_cards";
            const auto parse_cards = [&](int table) {
                if (!lua_istable(L, table)) return false;
                const auto count = lua_rawlen(L, table);
                if (count > 64) return false;
                lua_pushnil(L);
                while (lua_next(L, table) != 0) {
                    lua_pop(L, 1);
                    if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 ||
                        lua_tointeger(L, -1) > lua_Integer(count)) {
                        lua_pop(L, 1); return false;
                    }
                }
                result.text_cards.reserve(count);
                for (size_t i = 1; i <= count; ++i) {
                    lua_rawgeti(L, table, lua_Integer(i));
                    if (!lua_istable(L, -1)) { lua_pop(L, 1); return false; }
                    const LuaFields f(L, -1);
                    TextCardCue q;
                    uint32_t opacity = 100;
                    const bool ok = f.only({"id", "texture", "x", "y", "z", "width_cm", "height_cm",
                                                "yaw_deg", "pitch_deg", "roll_deg", "opacity_percent",
                                                "billboard", "visible"}) &&
                        f.uint_field("id", q.id, 1, 65535, false) &&
                        f.uint_field("texture", q.texture, 1, UINT32_MAX, false) &&
                        f.num("x", q.x, -200, 200, false) && f.num("y", q.y, -80, 100, false) &&
                        f.num("z", q.z, -200, 200, false) &&
                        f.num("width_cm", q.width_cm, 1, 5000) && f.num("height_cm", q.height_cm, 1, 5000) &&
                        f.num("yaw_deg", q.yaw_deg, -360, 360) &&
                        f.num("pitch_deg", q.pitch_deg, -180, 180) &&
                        f.num("roll_deg", q.roll_deg, -180, 180) &&
                        f.uint_field("opacity_percent", opacity, 0, 100) &&
                        f.flag("billboard", q.billboard) && f.flag("visible", q.visible);
                    lua_pop(L, 1);
                    if (!ok || !host.text_textures_.contains(q.texture) ||
                        std::any_of(result.text_cards.begin(), result.text_cards.end(),
                            [&](const auto& prior) { return prior.id == q.id; })) {
                        if (ok && !host.text_textures_.contains(q.texture))
                            parse_error = "text_texture_not_found";
                        return false;
                    }
                    q.opacity = float(opacity) * 0.01f;
                    result.text_cards.push_back(q);
                }
                return true;
            };
            opt.push("text_cards");
            const bool ok = parse_cards(lua_absindex(L, -1));
            lua_pop(L, 1);
            if (!ok) return request_result(L, parse_error);
        }
        if (opt.has("vfx_timeline")) {
            const auto parse_track=[&](int table) {
                if (!lua_istable(L,table) || result.preview_fighter || result.preview_arena.empty()) return false;
                const LuaFields opts(L,table);
                waterengine::vfx::EffectTrack track;
                if (!opts.only({"tick","reduced_flash","cues"}) ||
                    !opts.uint_field("tick",track.tick,0,216000,false) ||
                    !opts.flag("reduced_flash",track.reduced_flash)) return false;
                opts.push("cues");
                const int array=lua_absindex(L,-1);
                const auto parse_cues=[&]() {
                    if (!lua_istable(L,array)) return false;
                    const auto count=lua_rawlen(L,array);
                    if (count>track.max_cues) return false;
                    lua_pushnil(L);
                    while (lua_next(L,array)!=0) {
                        lua_pop(L,1);
                        if (!lua_isinteger(L,-1) || lua_tointeger(L,-1)<1 ||
                            lua_tointeger(L,-1)>lua_Integer(count)) {
                            lua_pop(L,1); return false;
                        }
                    }
                    for (size_t i=1;i<=count;++i) {
                        lua_rawgeti(L,array,lua_Integer(i));
                        if (!lua_istable(L,-1)) {lua_pop(L,1);return false;}
                        const LuaFields f(L,-1);
                        auto& c=track.cues[track.count];
                        const bool ok=f.only({"id","at","effect","x","y","z","yaw_deg","gain"}) &&
                            f.uint_field("id",c.id,1,UINT32_MAX,false) &&
                            f.uint_field("at",c.at,0,216000,false) &&
                            str(-1,"effect",c.effect,64,false) && is_safe_slot_name(c.effect) &&
                            f.num("x",c.position.x,-200,200,false) && f.num("y",c.position.y,-80,100,false) &&
                            f.num("z",c.position.z,-200,200,false) && f.num("yaw_deg",c.yaw_deg,-360,360) &&
                            f.num("gain",c.gain,0,2);
                        lua_pop(L,1);
                        if (!ok) return false;
                        ++track.count;
                    }
                    return track.valid();
                };
                const bool valid=parse_cues();
                lua_pop(L,1);
                if (valid) result.vfx_timeline=std::move(track);
                return valid;
            };
            opt.push("vfx_timeline");
            const bool valid=parse_track(lua_absindex(L,-1));
            lua_pop(L,1);
            if (!valid) return request_result(L,"invalid_vfx_timeline");
        }
        if (opt.has("flow_ribbons")) {
            const auto parse_flow=[&](int table) {
                if(!lua_istable(L,table))return false;
                const auto count=lua_rawlen(L,table);
                if(count>waterengine::vfx::flow_max_active)return false;
                lua_pushnil(L);
                while(lua_next(L,table)!=0){
                    lua_pop(L,1);
                    if(!lua_isinteger(L,-1)||lua_tointeger(L,-1)<1 ||
                        lua_tointeger(L,-1)>lua_Integer(count)){
                        lua_pop(L,1);return false;
                    }
                }
                const auto read_points=[&](int t,std::vector<waterengine::vfx::FlowPoint>& points) {
                    if(lua_isnil(L,t))return true;
                    if(!lua_istable(L,t))return false;
                    const auto n=lua_rawlen(L,t);
                    if(n<2||n>waterengine::vfx::flow_max_dynamic_points)return false;
                    lua_pushnil(L);
                    while(lua_next(L,t)!=0){
                        lua_pop(L,1);
                        const auto k=lua_tointeger(L,-1);
                        if(!lua_isinteger(L,-1)||k<1||k>lua_Integer(n)){lua_pop(L,1);return false;}
                    }
                    points.reserve(n);
                    for(size_t j=1;j<=n;++j){
                        lua_rawgeti(L,t,lua_Integer(j));
                        if(!lua_istable(L,-1)){lua_pop(L,1);return false;}
                        const LuaFields q(L,-1);
                        float x{},y{},z{},width=.32f,opacity=1.f;
                        const bool ok=q.only({"x","y","z","width","opacity"}) &&
                            q.num("x",x,-1000,1000,false) && q.num("y",y,-1000,1000,false) &&
                            q.num("z",z,-1000,1000,false) && q.num("width",width,.01f,10.f) &&
                            q.num("opacity",opacity,0,1);
                        lua_pop(L,1);
                        if(!ok)return false;
                        const auto cm=[](float v){return int(std::lround(v*100.f));};
                        points.push_back({{cm(x),cm(y),cm(z)},cm(width),cm(opacity)});
                    }
                    return waterengine::vfx::validate_flow_path(points).empty();
                };
                result.flow_ribbons.reserve(count);
                for(size_t i=1;i<=count;++i){
                    lua_rawgeti(L,table,lua_Integer(i));
                    if(!lua_istable(L,-1)){lua_pop(L,1);return false;}
                    const LuaFields f(L,-1);
                    waterengine::vfx::FlowRibbonCue cue;
                    float speed{},phase{};
                    const bool has_speed=f.has("speed"),has_phase=f.has("phase");
                    bool ok=f.only({"preset","tick","tail","head","gain","points","speed","phase"}) &&
                        !(has_speed&&has_phase) && f.num("speed",speed,-200,200) &&
                        f.num("phase",phase,0,1) &&
                        str(-1,"preset",cue.preset,48,false) && waterengine::vfx::valid_flow_id(cue.preset) &&
                        f.uint_field("tick",cue.tick,0,216000,false) &&
                        f.num("tail",cue.tail,0,1) && f.num("head",cue.head,0,1) && cue.tail<=cue.head &&
                        f.num("gain",cue.gain,0,4);
                    if(ok){
                        if(has_speed)cue.speed_m_sec=speed;
                        if(has_phase)cue.phase=phase;
                        f.push("points");
                        ok=read_points(lua_absindex(L,-1),cue.points);
                        lua_pop(L,1);
                    }
                    lua_pop(L,1);
                    if(!ok || std::find(host.flow_ribbon_ids_.begin(),host.flow_ribbon_ids_.end(),cue.preset)==
                                host.flow_ribbon_ids_.end() ||
                        std::any_of(result.flow_ribbons.begin(),result.flow_ribbons.end(),
                            [&](const auto& old){return old.preset==cue.preset;}))return false;
                    result.flow_ribbons.push_back(std::move(cue));
                }
                return true;
            };
            opt.push("flow_ribbons");
            const bool ok=parse_flow(lua_absindex(L,-1));
            lua_pop(L,1);
            if(!ok)return request_result(L,"invalid_flow_ribbons");
        }
        if (opt.has("material_fabric")) {
            opt.push("material_fabric");
            const auto parse_fabric=[&](int table) {
                if (!lua_istable(L,table)) return false;
                const auto count=lua_rawlen(L,table);
                if (count>8) return false;
                lua_pushnil(L);
                while (lua_next(L,table)!=0) {
                    lua_pop(L,1);
                    const auto key=lua_tointeger(L,-1);
                    if (!lua_isinteger(L,-1) || key<1 || key>lua_Integer(count)) {
                        lua_pop(L,1); return false;
                    }
                }
                for (size_t i=1;i<=count;++i) {
                    lua_rawgeti(L,table,lua_Integer(i));
                    if (!lua_istable(L,-1)) { lua_pop(L,1); return false; }
                    const LuaFields g(L,-1);
                    MaterialFabric a;
                    bool ok=g.only({"seat","slot","optical_depth","edge","sheen","roughness","cap",
                                    "min_nv","lining_rgb","mask_from_base_alpha","alpha_scale"}) &&
                        g.uint_field("seat",a.seat,1,2) && str(-1,"slot",a.slot,96,false) &&
                        !a.slot.empty() &&
                        g.num("optical_depth",a.optical_depth,0,12,false) && g.num("edge",a.edge,0,1) &&
                        g.num("sheen",a.sheen,0,1) && g.num("roughness",a.roughness,0,1) &&
                        g.num("cap",a.cap,0,1) && g.num("min_nv",a.min_nv,.05,1) &&
                        g.uint_field("lining_rgb",a.lining_rgb,0,0xffffffu) &&
                        g.flag("mask_from_base_alpha",a.mask_from_base_alpha) &&
                        g.num("alpha_scale",a.alpha_scale,0,1);
                    lua_pop(L,1);
                    if (!ok || std::any_of(result.material_fabric.begin(),result.material_fabric.end(),
                        [&](const auto& prior){return prior.seat==a.seat && prior.slot==a.slot;})) return false;
                    result.material_fabric.push_back(std::move(a));
                }
                return true;
            };
            const bool ok=parse_fabric(lua_absindex(L,-1));
            lua_pop(L,1);
            if (!ok) return request_result(L,"invalid_material_fabric");
        }
        if (opt.has("preview_rotation")) {
            PreviewRotation r;
            if (!result.preview_fighter || !opt.table("preview_rotation", [&](const LuaFields& g) {
                return g.only({"yaw_deg","pitch_deg","pivot_y"}) && g.num("yaw_deg",r.yaw_deg,-360,360) &&
                    g.num("pitch_deg",r.pitch_deg,-90,90) && g.num("pivot_y",r.pivot_y,-50,50);
            })) return request_result(L,"invalid_preview_rotation");
            result.preview_rotation=r;
        }
        if (opt.has("first_person")) {
            FirstPersonCamera cam;
            if (!opt.table("first_person", [&](const LuaFields& g) {
                const auto point = [&](const char* name, CameraPoint& out) {
                    return g.has(name) && g.table(name, [&](const LuaFields& p) {
                        return p.only({"x","y","z"}) &&
                            p.num("x", out.x, -10000, 10000, false) &&
                            p.num("y", out.y, -10000, 10000, false) &&
                            p.num("z", out.z, -10000, 10000, false);
                    });
                };
                return g.only({"eye","target","fov_deg","capture_mouse","capture_keys"}) &&
                    point("eye", cam.eye) && point("target", cam.target) &&
                    g.num("fov_deg", cam.fov_deg, 1.0f, 179.0f) &&
                    g.flag("capture_mouse", cam.capture_mouse) &&
                    g.flag("capture_keys", cam.capture_keys);
            })) return request_result(L, "invalid_first_person_camera");
            result.first_person = cam;
        }
        if (opt.has("preview_pointer")) {
            PreviewPointerRegion area;
            if (result.layout_id.empty() || (!result.preview_fighter && result.preview_arena.empty()) ||
                !opt.table("preview_pointer", [&](const LuaFields& g) {
                    return g.only({"x","y","w","h"}) && g.num("x", area.x, 0, 1279, false) &&
                        g.num("y", area.y, 0, 719, false) && g.num("w", area.w, 1, 1280, false) &&
                        g.num("h", area.h, 1, 720, false) && area.x+area.w<=1280 && area.y+area.h<=720;
                })) return request_result(L, "invalid_preview_pointer_region");
            result.preview_pointer=area;
        }
        if (opt.has("desktop_window")) {
            DesktopWindowRequest req;
            if (!opt.table("desktop_window",[&](const LuaFields& f) {
                if (!f.only({"serial","width","height","fullscreen"}) ||
                    !f.uint_field("serial",req.serial,1,UINT32_MAX,false) ||
                    (!f.has("fullscreen") || !f.flag("fullscreen",req.fullscreen))) return false;
                if (req.fullscreen) return !f.has("width") && !f.has("height");
                return f.uint_field("width",req.width,640,7680,false) &&
                       f.uint_field("height",req.height,360,4320,false);
            })) return request_result(L,"invalid_desktop_window");
            result.desktop_window=req;
        }
        if (opt.has("regions")) {
            opt.push("regions");
            const bool ok = parse_regions(-1);
            lua_pop(L, 1);
            if (!ok) return request_result(L, "invalid_ui_regions");
        }
    }
    result.commands.reserve(count);
    std::size_t primitive_points = 0;
    for (size_t i = 1; i <= count; ++i) {
        lua_rawgeti(L, 1, lua_Integer(i));
        if (!lua_istable(L, -1)) { lua_pop(L, 1); return request_result(L, "invalid_ui_command"); }
        UiCommand cmd;
        using Kind = UiCommand::Kind;
        using Fit = UiCommand::Fit;
        using Overflow = UiCommand::Overflow;
        std::string kind, align;
        std::optional<uint32_t> rgba;
        const int t = lua_gettop(L);
        const LuaFields fields(L, t);
        bool relative = false;
        const auto point = [&](const char* name, UiPoint& out) {
            return fields.table(name, [&](const LuaFields& f) {
                relative = true;
                return f.only({"x", "y"}) && f.num("x", out.x, 0, 1, false) && f.num("y", out.y, 0, 1, false);
            });
        };
        bool ok = fields.uint_field("region", cmd.region, 1, 255) &&
            (!cmd.region || (region_depth[cmd.region] != 0 && !fields.has("space"))) &&
            fields.uint_field("head_seat", cmd.head_seat, 1, 2) &&
            str(t, "kind", kind, 8, false) &&
            point("anchor", cmd.anchor) && point("pivot", cmd.pivot) &&
            fields.choice<Space>("space",cmd.space,{{"design",Space::design},{"safe",Space::safe},{"viewport",Space::viewport}}) &&
            (cmd.space!=Space::viewport || (kind=="rect" && !cmd.region && !relative)) &&
            (!cmd.head_seat || (!cmd.region && !relative && cmd.space == Space::design &&
                kind != "button" && !fields.has("id"))) &&
            number(t, "x", cmd.x, cmd.region ? -8192 : ((relative || cmd.head_seat) ? -1280 : 0), cmd.region ? 8192 : 1280, false) &&
            number(t, "y", cmd.y, cmd.region ? -8192 : ((relative || cmd.head_seat) ? -720 : 0), cmd.region ? 8192 : 720, false) &&
            number(t, "w", cmd.w, 1, 1280, false) && number(t, "h", cmd.h, 1, 720, false) &&
            (cmd.region || relative || cmd.head_seat || (cmd.x + cmd.w <= 1280.01f && cmd.y + cmd.h <= 720.01f)) &&
            color(t, "color", rgba, kind == "image");
        const char* reason = "invalid_ui_command";
        if (ok && (kind == "rect" || kind == "button")) {
            cmd.kind = kind == "rect" ? Kind::rect : Kind::button;
            ok = number(t, "radius", cmd.radius, 0, 100, true) &&
                color(t, "to", cmd.to, true) && color(t, "stroke", cmd.stroke, true) &&
                integer(t, "id", cmd.id, 255);
            if (cmd.kind == Kind::button) {
                ok = ok && cmd.id != 0 && fields.flag("disabled", cmd.disabled) &&
                    fields.flag("focus", cmd.focus) && fields.flag("slider",cmd.slider) &&
                    (!cmd.slider || (!result.layout_id.empty() && number(t,"value",cmd.value,0,1,false))) &&
                    color(t, "hover_color", cmd.hover_color, true) &&
                    color(t, "press_color", cmd.press_color, true) &&
                    color(t, "focus_color", cmd.focus_color, true) &&
                    color(t, "disabled_color", cmd.disabled_color, true);
            }
        } else if (ok && kind == "text") {
            cmd.kind = Kind::text;
            const bool narration = fields.has("vertical_text") || fields.has("font_asset") ||
                fields.has("highlight_count") || fields.has("highlight_color");
            ok = str(t, "text", cmd.text, 1024, false, narration) &&
                number(t, "size", cmd.size, 12, 108, false) &&
                str(t, "align", align, 6, true) && (align.empty() || align == "left" ||
                    align == "center" || align == "right");
            ok = ok && fields.flag("bold", cmd.bold) &&
                fields.choice<Overflow>("overflow", cmd.overflow, {{"clip", Overflow::clip},
                    {"ellipsis", Overflow::ellipsis}, {"wrap", Overflow::wrap}}) &&
                str(t, "font_family", cmd.font_family, 6, true) &&
                (cmd.font_family == "system" || cmd.font_family == "sans" ||
                    cmd.font_family == "serif" || cmd.font_family == "mono");
            ok=ok && str(t,"font_asset",cmd.font_asset,40,true) &&
                (!fields.has("font_asset") || (!cmd.font_asset.empty() &&
                    std::all_of(cmd.font_asset.begin(),cmd.font_asset.end(),[](unsigned char c){
                        return (c>='a'&&c<='z') || (c>='0'&&c<='9') || c=='_' || c=='-';
                    }))) &&
                fields.flag("vertical_text",cmd.vertical_text) &&
                fields.uint_field("highlight_count",cmd.highlight_count,0,256) &&
                color(t,"highlight_color",cmd.highlight_color,true);
            if (align == "center") cmd.align = UiCommand::Align::center;
            else if (align == "right") cmd.align = UiCommand::Align::right;
        } else if (ok && kind == "progress") {
            cmd.kind = Kind::progress;
            ok = number(t, "value", cmd.value, 0, 1, false) &&
                fields.flag("reverse", cmd.reverse) && color(t, "fill_to", cmd.fill_to, true) &&
                number(t, "radius", cmd.radius, 0, 100, true) &&
                color(t, "to", cmd.to, true) && color(t, "stroke", cmd.stroke, true);
        } else if (ok && (kind == "polyline" || kind == "circle" || kind == "polygon")) {
            cmd.kind = kind == "polyline" ? Kind::polyline :
                kind == "circle" ? Kind::circle : Kind::polygon;
            if (cmd.kind != Kind::circle) {
                fields.push("points");
                const int points_table = lua_absindex(L, -1);
                ok = lua_istable(L, points_table);
                const auto point_count = ok ? lua_rawlen(L, points_table) : 0;
                const std::size_t minimum = cmd.kind == Kind::polyline ? 2 : 3;
                if (!ok || point_count < minimum || point_count > 256) ok = false;
                if (ok) {
                    lua_pushnil(L);
                    while (lua_next(L, points_table) != 0) {
                        lua_pop(L, 1);
                        if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 ||
                            lua_tointeger(L, -1) > static_cast<lua_Integer>(point_count)) {
                            ok = false;
                            lua_pop(L, 1);
                            break;
                        }
                    }
                }
                if (ok) {
                    cmd.points.reserve(point_count);
                    for (size_t j = 1; j <= point_count && ok; ++j) {
                        lua_rawgeti(L, points_table, lua_Integer(j));
                        UiPoint point;
                        if (!lua_istable(L, -1)) ok = false;
                        else {
                            const LuaFields f(L, -1);
                            ok = f.only({"u", "v"}) && f.num("u", point.x, 0, 1, false) &&
                                f.num("v", point.y, 0, 1, false);
                        }
                        lua_pop(L, 1);
                        if (ok) cmd.points.push_back(point);
                    }
                }
                lua_pop(L, 1);
                if (ok) {
                    primitive_points += cmd.points.size();
                    if (primitive_points > 2048) {
                        reason = "ui_primitive_budget_exceeded";
                        ok = false;
                    }
                }
            }
            ok = ok && number(t, "line_width", cmd.line_width, 0.5f, 64.0f, true) &&
                fields.flag("closed", cmd.closed) && color(t, "stroke", cmd.stroke, true) &&
                color(t, "fill_color", cmd.fill_color, true);
            if (cmd.kind == Kind::circle) {
                ok = ok && number(t, "start_deg", cmd.start_deg, -360, 360, true) &&
                    number(t, "end_deg", cmd.end_deg, -360, 360, true) &&
                    cmd.end_deg > cmd.start_deg && cmd.end_deg - cmd.start_deg <= 360.0001f;
            } else if (fields.has("start_deg") || fields.has("end_deg")) {
                ok = false;
            }
        } else if (ok && kind == "image") {
            cmd.kind = Kind::image;
            ok = str(t, "asset", cmd.asset, 128, false);
            const auto text_handle = ok ? ui_text_texture_handle(cmd.asset) : std::nullopt;
            if (ok) ok = text_handle.has_value() || valid_ui_image_id(cmd.asset);
            if (!ok) reason = "invalid_ui_image_id";
            if (ok && text_handle) {
                if (!host.text_textures_.contains(*text_handle)) {
                    ok = false;
                    reason = "text_texture_not_found";
                }
            } else if (ok && !host.ui_images_.contains(cmd.asset)) {
                ok = false;
                reason = "unknown_ui_image";
            }
            ok = ok &&
                number(t, "radius", cmd.radius, 0, 100, true) &&
                fields.choice<Fit>("fit", cmd.fit, {{"contain", Fit::contain}, {"cover", Fit::cover},
                    {"stretch", Fit::stretch}}) &&
                fields.table("crop", [&](const LuaFields& f) {
                    UiCrop crop;
                    if (!f.only({"x", "y", "w", "h"}) || !f.num("x", crop.x, 0, 1, false) || !f.num("y", crop.y, 0, 1, false) ||
                        !f.num("w", crop.w, 0, 1, false) || !f.num("h", crop.h, 0, 1, false) ||
                        crop.w <= 0 || crop.h <= 0 || crop.x + crop.w > 1 || crop.y + crop.h > 1) return false;
                    cmd.crop = crop;
                    return true;
                });
        } else ok = false;
        lua_pop(L, 1);
        if (!ok) return request_result(L, reason);
        cmd.color = rgba.value_or(0xffffffffu);
        result.commands.push_back(std::move(cmd));
    }
    if (lua_istable(L, 3) && (!integer(3, "preview_standin", result.preview_standin, uint32_t(count)) ||
        (result.preview_standin && (!result.preview_deferred ||
        result.commands[result.preview_standin - 1].kind != UiCommand::Kind::image))))
        return request_result(L, "invalid_preview_standin");
    host.ui_frame_ = std::move(result);
    return request_result(L);
}
int LuaHost::l_start_match(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    if (!lua_isinteger(L, 1) || !lua_isinteger(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
        lua_type(L, 4) != LUA_TSTRING || (!lua_isnoneornil(L, 5) && !lua_isinteger(L, 5)) ||
        (!lua_isnoneornil(L, 6) && !lua_isinteger(L, 6)))
        return request_result(L, "invalid_start_match_arguments");
    const auto p1 = lua_tointeger(L, 1), p2 = lua_tointeger(L, 2);
    size_t level_size = 0, mode_size = 0;
    const auto* level_raw = lua_tolstring(L, 3, &level_size);
    const auto* mode_raw = lua_tolstring(L, 4, &mode_size);
    if (level_size > 64 || mode_size > 8) return request_result(L, "invalid_match_selection");
    std::string level(level_raw, level_size), mode(mode_raw, mode_size);
    const auto cpu = lua_isnoneornil(L, 5) ? (mode == "practice" ? 1 : 3) : lua_tointeger(L, 5);
    if (p1 < 1 || p2 < 1 || p1 > UINT32_MAX || p2 > UINT32_MAX || cpu < 1 || cpu > 5 ||
        !is_safe_slot_name(level) || (mode != "versus" && mode != "practice"))
        return request_result(L, "invalid_match_selection");
    const auto intro = lua_isnoneornil(L, 6) ? 0 : lua_tointeger(L, 6);
    if (intro < 0 || intro > waterengine::runner::DuelIntro::max_steps || (intro && mode != "versus"))
        return request_result(L, "invalid_duel_intro");
    host.runner_request_ = RunnerRequest{RunnerRequest::Kind::start, std::move(level), std::move(mode),
        uint32_t(p1), uint32_t(p2), uint32_t(cpu)};
    host.runner_request_->duel_intro_steps = uint32_t(intro);
    return request_result(L);
}

int LuaHost::l_start_direct_match(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    if (lua_gettop(L)!=6 || lua_type(L,1)!=LUA_TSTRING || lua_type(L,2)!=LUA_TSTRING ||
        !lua_isinteger(L,3) || !lua_isinteger(L,4) || !lua_isinteger(L,5) || lua_type(L,6)!=LUA_TSTRING)
        return request_result(L,"invalid_direct_arguments");
    size_t role_size{},address_size{},level_size{};
    const auto* role=lua_tolstring(L,1,&role_size); const auto* address=lua_tolstring(L,2,&address_size);
    const auto* level=lua_tolstring(L,6,&level_size);
    const std::string_view mode(role,role_size), endpoint(address,address_size), selected(level,level_size);
    if (endpoint!="127.0.0.1") return request_result(L,"direct_loopback_required");
    const auto port=lua_tointeger(L,3), p1=lua_tointeger(L,4),p2=lua_tointeger(L,5);
    if ((mode!="host" && mode!="join") || port<1024 || port>65535 || p1<1 || p2<1 || p1>65535 || p2>65535 ||
        level_size>64 || !is_safe_slot_name(selected)) return request_result(L,"invalid_direct_selection");
    host.runner_request_=RunnerRequest{RunnerRequest::Kind::direct,std::string(selected),std::string(mode),
        uint32_t(p1),uint32_t(p2),3,false,uint32_t(port)};
    return request_result(L);
}

int LuaHost::l_restart_match(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    host.runner_request_ = RunnerRequest{RunnerRequest::Kind::restart, {}, {}};
    return request_result(L);
}

int LuaHost::l_return_to_menu(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    host.runner_request_ = RunnerRequest{RunnerRequest::Kind::menu, {}, {}};
    return request_result(L);
}

int LuaHost::l_pause_match(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    if (!lua_isboolean(L, 1)) return request_result(L, "invalid_pause_flag");
    host.runner_request_ = RunnerRequest{RunnerRequest::Kind::pause, {}, {}};
    host.runner_request_->paused = lua_toboolean(L, 1) != 0;
    return request_result(L);
}

int LuaHost::l_save_kv(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING || lua_type(L, 2) != LUA_TSTRING) {
        host->last_rejected_reason_ = "invalid_save_kv_argument_type";
        return luaL_error(L, "engine.save_kv expects (string, string)");
    }

    size_t slen = 0, plen = 0;
    const char* raw_slot = lua_tolstring(L, 1, &slen);
    const char* raw_payload = lua_tolstring(L, 2, &plen);
    const std::string slot = raw_slot ? std::string(raw_slot, slen) : std::string();
    const std::string payload = raw_payload ? std::string(raw_payload, plen) : std::string();

    if (host->save_root_.empty() || !is_safe_slot_name(slot) || payload.size() > 64 * 1024 ||
        payload.find('\n') != std::string::npos || payload.find('\r') != std::string::npos) {
        host->last_rejected_reason_ = "invalid_save_kv_input";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "invalid_save_kv_input");
        return 2;
    }

    std::error_code ec;
    const auto root = std::filesystem::u8path(host->save_root_);
    std::filesystem::create_directories(root, ec);
    const auto target = root / (slot + ".sav");
    const std::string sealed = config::seal_checksum_line(payload);
    if (ec || !config::write_file_atomic(target, sealed)) {
        host->last_rejected_reason_ = "save_kv_write_failed";
        lua_pushboolean(L, 0);
        lua_pushstring(L, "save_kv_write_failed");
        return 2;
    }

    lua_pushboolean(L, 1);
    lua_pushnil(L);
    return 2;
}

int LuaHost::l_load_kv(lua_State* L) {
    auto* host = static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host) return luaL_error(L, "missing host upvalue");

    if (lua_type(L, 1) != LUA_TSTRING) {
        host->last_rejected_reason_ = "invalid_load_kv_argument_type";
        return luaL_error(L, "engine.load_kv expects (string)");
    }

    size_t slen = 0;
    const char* raw_slot = lua_tolstring(L, 1, &slen);
    const std::string slot = raw_slot ? std::string(raw_slot, slen) : std::string();
    if (host->save_root_.empty() || !is_safe_slot_name(slot)) {
        host->last_rejected_reason_ = "invalid_load_kv_slot";
        lua_pushnil(L);
        lua_pushstring(L, "invalid_load_kv_slot");
        return 2;
    }

    const auto target = std::filesystem::u8path(host->save_root_) / (slot + ".sav");
    std::error_code ec;
    const auto fs_size = std::filesystem::file_size(target, ec);
    std::string raw;
    std::string body;
    if (ec || fs_size > 64 * 1024 + 32 || !config::read_file_text(target, raw) ||
        !config::verify_checksum_line(raw, body)) {
        host->last_rejected_reason_ = "save_kv_corrupt_or_missing";
        lua_pushnil(L);
        lua_pushstring(L, "save_kv_corrupt_or_missing");
        return 2;
    }

    lua_pushlstring(L, body.data(), body.size());
    lua_pushnil(L);
    return 2;
}

LuaHost::LuaHost(HostLimits limits) : limits_(limits) {
    alloc_state_.used = 0;
    alloc_state_.limit = limits_.max_memory_bytes;
    L_ = lua_newstate(&LuaHost::guarded_alloc, &alloc_state_);
    if (!L_) return;

    // Open strictly whitelisted libraries only (no io, os, package, debug).
    luaL_requiref(L_, "_G", luaopen_base, 1);
    lua_pop(L_, 1);
    luaL_requiref(L_, LUA_TABLIBNAME, luaopen_table, 1);
    lua_pop(L_, 1);
    luaL_requiref(L_, LUA_STRLIBNAME, luaopen_string, 1);
    lua_pop(L_, 1);
    luaL_requiref(L_, LUA_MATHLIBNAME, luaopen_math, 1);
    lua_pop(L_, 1);
    luaL_requiref(L_, LUA_UTF8LIBNAME, luaopen_utf8, 1);
    lua_pop(L_, 1);

    // Strip file/dynamic-code loaders from base library.
    const char* blocked[] = {"dofile", "loadfile", "load", "collectgarbage"};
    for (const char* name : blocked) {
        lua_pushnil(L_);
        lua_setglobal(L_, name);
    }

    // Register read-only global `engine` table matching src/script/api_manifest.json.
    lua_newtable(L_); // proxy
    lua_newtable(L_); // metatable
    lua_newtable(L_); // backing table
#define BIND_ENGINE_FUNCTION(name) \
    lua_pushlightuserdata(L_, this); \
    lua_pushcclosure(L_, &LuaHost::l_##name, 1); \
    lua_setfield(L_, -2, #name);
    WATERENGINE_LUA_BINDINGS(BIND_ENGINE_FUNCTION)
#undef BIND_ENGINE_FUNCTION
    lua_setfield(L_, -2, "__index");
    lua_pushcfunction(L_, &LuaHost::readonly_newindex);
    lua_setfield(L_, -2, "__newindex");
    lua_pushboolean(L_, 0);
    lua_setfield(L_, -2, "__metatable");
    lua_setmetatable(L_, -2);
    lua_setglobal(L_, "engine");
}

LuaHost::~LuaHost() {
    if (L_) {
        lua_close(L_);
        L_ = nullptr;
    }
}

void LuaHost::register_ui_image(std::string resource_id) {
    if (valid_ui_image_id(resource_id)) ui_images_.insert(std::move(resource_id));
}

void LuaHost::register_resource(std::string resource_id) {
    valid_resources_.insert(std::move(resource_id));
}

EntityHandle LuaHost::create_entity(int32_t health) {
    for (size_t i = 0; i < entities_.size(); ++i) {
        if (!entities_[i].alive) {
            entities_[i].alive = true;
            entities_[i].health = health;
            return EntityHandle{uint32_t(i + 1), entities_[i].generation};
        }
    }
    entities_.push_back(EntitySlot{1u, true, health});
    return EntityHandle{uint32_t(entities_.size()), 1u};
}

bool LuaHost::destroy_entity(EntityHandle handle) {
    if (handle.id == 0 || handle.id > entities_.size()) return false;
    auto& slot = entities_[handle.id - 1];
    if (!slot.alive || slot.generation != handle.generation) return false;
    slot.alive = false;
    slot.health = 0;
    ++slot.generation; // Invalidate all previous handles to this slot.
    return true;
}

std::string LuaHost::lua_runtime_version() const {
    return std::string(LUA_VERSION_MAJOR) + "." + LUA_VERSION_MINOR + "." + LUA_VERSION_RELEASE;
}

void LuaHost::arm_hook() {
    if (L_ && limits_.max_instructions > 0) {
        lua_sethook(L_, &LuaHost::instruction_hook, LUA_MASKCOUNT, limits_.max_instructions);
    }
}

void LuaHost::disarm_hook() {
    if (L_) {
        lua_sethook(L_, nullptr, 0, 0);
    }
}

CallResult LuaHost::load_chunk(std::string_view module_name, std::string_view source) {
    if (!L_) return {false, std::nullopt, "lua_state_not_initialized"};

    const std::string chunk_name = "@" + std::string(module_name);
    const int load_status = luaL_loadbufferx(L_, source.data(), source.size(), chunk_name.c_str(), "t");
    if (load_status != LUA_OK) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "load_failed";
        lua_pop(L_, 1);
        return {false, std::nullopt, std::move(err)};
    }

    lua_pushcfunction(L_, &LuaHost::traceback_handler);
    lua_insert(L_, -2);
    const int handler_idx = lua_gettop(L_) - 1;

    arm_hook();
    const int call_status = lua_pcall(L_, 0, 0, handler_idx);
    disarm_hook();

    if (call_status != LUA_OK) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "runtime_error";
        lua_pop(L_, 2);
        return {false, std::nullopt, std::move(err)};
    }
    lua_pop(L_, 1);
    return {true, std::nullopt, ""};
}

CallResult LuaHost::load_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {false, std::nullopt, "cannot_open_script: " + path};
    std::ostringstream oss;
    oss << in.rdbuf();
    return load_chunk(path, oss.str());
}

CallResult LuaHost::eval_summary(const config::SimSummary& summary) {
    if (!L_) return {false, std::nullopt, "lua_state_not_initialized"};

    lua_pushcfunction(L_, &LuaHost::traceback_handler);
    const int handler_idx = lua_gettop(L_);

    lua_getglobal(L_, "on_sim_summary");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        return {false, std::nullopt, "missing global function on_sim_summary"};
    }

    // Backing data table hidden behind read-only proxy; field set matches api_manifest.json.
    lua_newtable(L_); // proxy
    lua_newtable(L_); // metatable
    lua_newtable(L_); // backing data
    lua_pushinteger(L_, summary.rules_version); lua_setfield(L_, -2, "rules_version");
    lua_pushinteger(L_, summary.tick);          lua_setfield(L_, -2, "tick");
    lua_pushinteger(L_, summary.p1_hp);         lua_setfield(L_, -2, "p1_hp");
    lua_pushinteger(L_, summary.p1_max_hp);     lua_setfield(L_, -2, "p1_max_hp");
    lua_pushinteger(L_, summary.p2_hp);         lua_setfield(L_, -2, "p2_hp");
    lua_pushinteger(L_, summary.p2_max_hp);     lua_setfield(L_, -2, "p2_max_hp");
    lua_pushinteger(L_, summary.p1_mana);       lua_setfield(L_, -2, "p1_mana");
    lua_pushinteger(L_, summary.p1_hp);         lua_setfield(L_, -2, "health");
    lua_setfield(L_, -2, "__index");
    lua_pushcfunction(L_, &LuaHost::readonly_newindex);
    lua_setfield(L_, -2, "__newindex");
    lua_pushboolean(L_, 0);
    lua_setfield(L_, -2, "__metatable");
    lua_setmetatable(L_, -2);

    arm_hook();
    const int status = lua_pcall(L_, 1, 1, handler_idx);
    disarm_hook();

    if (status != LUA_OK) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "runtime_error";
        lua_pop(L_, 2);
        return {false, std::nullopt, std::move(err)};
    }

    CallResult result;
    if (lua_isnil(L_, -1)) {
        result.ok = true;
    } else if (lua_type(L_, -1) == LUA_TSTRING) {
        size_t len = 0;
        const char* str = lua_tolstring(L_, -1, &len);
        result.ok = true;
        result.prompt = std::string(str, len);
    } else {
        result.ok = false;
        result.error = std::string("invalid return type from on_sim_summary: ") + luaL_typename(L_, -1);
    }

    lua_pop(L_, 2);
    return result;
}

CallResult LuaHost::eval_hud(const config::SimSummary& summary,
                             bool locked,
                             int32_t distance_cm,
                             bool in_manual_grace) {
    if (!L_) return {false, std::nullopt, "lua_state_not_initialized"};

    lua_pushcfunction(L_, &LuaHost::traceback_handler);
    const int handler_idx = lua_gettop(L_);

    lua_getglobal(L_, "on_hud_update");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        return {false, std::nullopt, "missing global function on_hud_update"};
    }

    // Arg 1: read-only SimSummary proxy.
    lua_newtable(L_);
    lua_newtable(L_);
    lua_newtable(L_);
    lua_pushinteger(L_, summary.rules_version); lua_setfield(L_, -2, "rules_version");
    lua_pushinteger(L_, summary.tick);          lua_setfield(L_, -2, "tick");
    lua_pushinteger(L_, summary.p1_hp);         lua_setfield(L_, -2, "p1_hp");
    lua_pushinteger(L_, summary.p1_max_hp);     lua_setfield(L_, -2, "p1_max_hp");
    lua_pushinteger(L_, summary.p2_hp);         lua_setfield(L_, -2, "p2_hp");
    lua_pushinteger(L_, summary.p2_max_hp);     lua_setfield(L_, -2, "p2_max_hp");
    lua_pushinteger(L_, summary.p1_mana);       lua_setfield(L_, -2, "p1_mana");
    lua_pushinteger(L_, summary.p1_hp);         lua_setfield(L_, -2, "health");
    lua_setfield(L_, -2, "__index");
    lua_pushcfunction(L_, &LuaHost::readonly_newindex);
    lua_setfield(L_, -2, "__newindex");
    lua_pushboolean(L_, 0);
    lua_setfield(L_, -2, "__metatable");
    lua_setmetatable(L_, -2);

    // Arg 2: read-only CameraHudInput proxy.
    lua_newtable(L_);
    lua_newtable(L_);
    lua_newtable(L_);
    lua_pushboolean(L_, locked ? 1 : 0);          lua_setfield(L_, -2, "locked");
    lua_pushinteger(L_, distance_cm);             lua_setfield(L_, -2, "distance_cm");
    lua_pushboolean(L_, in_manual_grace ? 1 : 0); lua_setfield(L_, -2, "in_manual_grace");
    lua_setfield(L_, -2, "__index");
    lua_pushcfunction(L_, &LuaHost::readonly_newindex);
    lua_setfield(L_, -2, "__newindex");
    lua_pushboolean(L_, 0);
    lua_setfield(L_, -2, "__metatable");
    lua_setmetatable(L_, -2);

    arm_hook();
    const int status = lua_pcall(L_, 2, 0, handler_idx);
    disarm_hook();

    if (status != LUA_OK) {
        std::string err = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "runtime_error";
        lua_pop(L_, 2);
        return {false, std::nullopt, std::move(err)};
    }

    lua_pop(L_, 1);
    return {true, std::nullopt, ""};
}

unsigned LuaHost::author_ui_touch_mode() const {
    if (!L_) return 0u;
    lua_getglobal(L_, "__we_author_ui_touch_mode");
    const auto value=lua_isinteger(L_,-1)?lua_tointeger(L_,-1):0;
    lua_pop(L_,1);
    return value>=1 && value<=3 ? static_cast<unsigned>(value) : 0u;
}

std::string LuaHost::author_ui_label() const {
    if (!L_) return {};
    lua_getglobal(L_, "__we_ui_preview_label");
    size_t size{};
    const auto* data=lua_type(L_,-1)==LUA_TSTRING?lua_tolstring(L_,-1,&size):nullptr;
    std::string tag;
    if (data && size<=170) tag.assign(data,size);
    lua_pop(L_,1);
    for (char& c:tag) if (static_cast<unsigned char>(c)<32 || c==127) c=' ';
    return tag;
}

CallResult LuaHost::eval_runner_update(const RunnerState& state, const RunnerInput& input) {
    if (!L_) return {false, std::nullopt, "lua_state_not_initialized"};
    lua_pushcfunction(L_, &LuaHost::traceback_handler);
    const int handler = lua_gettop(L_);
    lua_getglobal(L_, "on_runner_update");
    if (!lua_isfunction(L_, -1)) {
        lua_pop(L_, 2);
        return {false, std::nullopt, "missing global function on_runner_update"};
    }
    const auto str = [&](const char* key, const std::string& value) {
        lua_pushlstring(L_, value.data(), value.size()); lua_setfield(L_, -2, key);
    };
    const auto num = [&](const char* key, uint32_t value) {
        lua_pushinteger(L_, value); lua_setfield(L_, -2, key);
    };
    const auto flag = [&](const char* key, bool value) {
        lua_pushboolean(L_, value); lua_setfield(L_, -2, key);
    };
    lua_createtable(L_, 0, 9);
    str("mode", state.mode); str("phase", state.phase); str("level_id", state.level_id); str("error", state.error);
    num("tick", state.tick); num("round", state.round); num("p1", state.p1); num("p2", state.p2);
    if (state.combat_tick) num("combat_tick", *state.combat_tick);
    flag("paused", state.paused);
    flag("direct_available", state.direct_available);
    if (state.head_ui_anchors) flag("head_ui_anchors", true);
    if (state.duel_intro_step) num("duel_intro_step", *state.duel_intro_step);
    if (state.p1_buttons) num("p1_buttons", *state.p1_buttons);
    if (state.p2_buttons) num("p2_buttons", *state.p2_buttons);
    if (state.p1_mana) num("p1_mana", *state.p1_mana);
    if (state.p2_mana) num("p2_mana", *state.p2_mana);
    const auto coord = [&](const char* name, std::optional<float> value) {
        if (value && std::isfinite(*value)) { lua_pushnumber(L_, *value); lua_setfield(L_, -2, name); }
    };
    coord("p1_screen_x", state.p1_screen_x); coord("p1_screen_y", state.p1_screen_y);
    coord("p2_screen_x", state.p2_screen_x); coord("p2_screen_y", state.p2_screen_y);
    if (state.local_seat) num("local_seat", *state.local_seat);
    const auto hud_point = [&](const char* name, const std::optional<RunnerHudPoint>& value) {
        if (!value) return;
        lua_createtable(L_,0,2);
        coord("x",value->x); coord("y",value->y);
        lua_setfield(L_,-2,name);
    };
    const auto hud_box = [&](const char* name, const std::optional<RunnerHudBox>& value) {
        if (!value) return;
        lua_createtable(L_,0,4);
        coord("left",value->left); coord("top",value->top);
        coord("right",value->right); coord("bottom",value->bottom);
        lua_setfield(L_,-2,name);
    };
    const auto combo = [&](const char* name, const std::optional<RunnerCombo>& value) {
        if (!value) return;
        lua_createtable(L_,0,8);
        num("tick",value->tick); num("damage",value->damage); num("hits",value->hits);
        num("rate_bp",value->rate_bp); num("limit_percent",value->limit_percent); num("source",value->source);
        flag("counter",value->counter); flag("limit_break",value->limit_break);
        lua_setfield(L_,-2,name);
    };
    hud_point("p1_head",state.screen_head[0]); hud_point("p2_head",state.screen_head[1]);
    hud_box("p1_body",state.screen_body[0]); hud_box("p2_body",state.screen_body[1]);
    combo("p1_received",state.received[0]); combo("p2_received",state.received[1]);
    const auto action = [&](const char* name, const std::optional<RunnerAction>& value) {
        if (!value) return;
        lua_createtable(L_, 0, 7);
        str("pose", value->pose);
        num("serial", value->serial);
        num("action_tick", value->action_tick);
        flag("contact", value->contact);
        flag("dodge", value->dodge);
        flag("perfect_dodge", value->perfect_dodge);
        if (value->chain_stage) num("chain_stage", *value->chain_stage);
        if (value->skill_slot && *value->skill_slot != 0) num("skill_slot", *value->skill_slot);
        lua_setfield(L_, -2, name);
    };
    action("p1_action", state.p1_action);
    action("p2_action", state.p2_action);
    const auto motion=[&](const char* name,const std::optional<RunnerActorMotion>& v){
        if(!v)return;
        lua_createtable(L_,0,5);
        const auto integer=[&](const char* k,int32_t value){lua_pushinteger(L_,value);lua_setfield(L_,-2,k);};
        integer("x",v->x);integer("z",v->z);
        if(v->y)integer("y",*v->y);
        if(v->locomotion)num("locomotion",*v->locomotion);
        if(v->grounded)flag("grounded",*v->grounded);
        lua_setfield(L_,-2,name);
    };
    motion("p1_motion",state.actor_motion[0]);motion("p2_motion",state.actor_motion[1]);
    lua_createtable(L_, 0, 9);
    flag("up", input.up); flag("down", input.down); flag("left", input.left); flag("right", input.right);
    flag("confirm", input.confirm); flag("back", input.back); flag("restart", input.restart);
    if (input.look_dx != 0.0f) { lua_pushnumber(L_, input.look_dx); lua_setfield(L_, -2, "look_dx"); }
    if (input.look_dy != 0.0f) { lua_pushnumber(L_, input.look_dy); lua_setfield(L_, -2, "look_dy"); }
    flag("move_forward", input.move_forward); flag("move_back", input.move_back);
    flag("move_left", input.move_left); flag("move_right", input.move_right);
    flag("jump", input.jump);
    if(input.touch_preview)flag("touch_preview",true);
    if (input.menu_item) num("menu_item", *input.menu_item);
    else if (input.ui_event && input.ui_event->kind == UiInputEvent::Kind::activate) {
        num("menu_item", input.ui_event->id);
    }
    if (input.ui_event) {
        lua_createtable(L_, 0, 2);
        lua_pushinteger(L_, input.ui_event->id); lua_setfield(L_, -2, "id");
        lua_pushinteger(L_, static_cast<uint32_t>(input.ui_event->kind)); lua_setfield(L_, -2, "kind");
        if (input.ui_event->kind==UiInputEvent::Kind::change) {
            lua_pushnumber(L_,input.ui_event->value); lua_setfield(L_,-2,"value");
        }
        lua_setfield(L_, -2, "ui_event");
    }
    if (input.desktop_window) {
        const auto& d=*input.desktop_window;
        lua_createtable(L_,0,9);
        num("serial",d.serial); num("width",d.width); num("height",d.height);
        num("pixel_width",d.pixel_width); num("pixel_height",d.pixel_height);
        num("max_width",d.max_width); num("max_height",d.max_height);
        flag("fullscreen",d.fullscreen);
        if (!d.error.empty()) str("error",d.error);
        lua_setfield(L_,-2,"desktop_window");
    }
    if (input.preview_visible_fighter) num("preview_visible_fighter",*input.preview_visible_fighter);
    if (input.preview_failed_fighter) num("preview_failed_fighter",*input.preview_failed_fighter);
    if (!input.preview_pointer.empty()) {
        constexpr const char* kinds[]={"down","move","up","cancel","wheel"};
        lua_createtable(L_, int(input.preview_pointer.size()), 0);
        lua_Integer at=1;
        for (const auto& p:input.preview_pointer) {
            lua_createtable(L_,0,10);
            lua_pushstring(L_,kinds[static_cast<size_t>(p.kind)]); lua_setfield(L_,-2,"kind");
            flag("touch",p.touch);
            const auto value=[&](const char* key,float v) { lua_pushnumber(L_,v); lua_setfield(L_,-2,key); };
            value("x",p.x); value("y",p.y); value("dx",p.dx); value("dy",p.dy); value("wheel",p.wheel);
            value("view_x",p.view_x); value("view_y",p.view_y); value("aspect",p.aspect);
            lua_rawseti(L_,-2,at++);
        }
        lua_setfield(L_,-2,"preview_pointer");
    }
    runner_menu_ = {};
    ui_frame_ = {};
    flow_running_ = true;
    arm_hook();
    const int status = lua_pcall(L_, 2, 0, handler);
    disarm_hook();
    flow_running_ = false;
    if (status != LUA_OK) {
        const std::string detail = lua_tostring(L_, -1) ? lua_tostring(L_, -1) : "runtime_error";
        runner_request_.reset();
        lua_pop(L_, 2);
        return {false, std::nullopt, detail};
    }
    lua_pop(L_, 1);
    return {true, std::nullopt, ""};
}

} // namespace waterengine::script
