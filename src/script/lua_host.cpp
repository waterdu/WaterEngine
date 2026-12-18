#include "waterengine/config/json_ref_resolver.hpp"
#include "waterengine/lua_host.hpp"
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
        float fov = 0;
        if (!lua_istable(L, 4) ||
            !fields.only({"mode", "eye", "target", "fov_deg", "duration_ticks", "hold_ticks", "easing"}) ||
            !point("eye", o.eye) || !point("target", o.target) ||
            !fields.num("fov_deg", fov, 1, 179) ||
            !fields.ticks("duration_ticks", o.duration_ticks) || !fields.ticks("hold_ticks", o.hold_ticks) ||
            !fields.choice<Mode>("mode", o.mode, {{"offset", Mode::offset}, {"absolute", Mode::absolute}}) ||
            !fields.choice<Easing>("easing", o.easing, {{"linear", Easing::linear}, {"smoothstep", Easing::smoothstep}}) ||
            (!o.eye && !o.target && fov == 0)) {
            host->last_rejected_reason_ = "invalid_camera_cue_options";
            return request_result(L, "invalid_camera_cue_options");
        }
        if (fov != 0) o.fov_deg = fov;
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

int LuaHost::l_preview_stream_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
}

int LuaHost::l_preview_pointer_version(lua_State* L) {
    lua_pushinteger(L, 1);
    return 1;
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
    const auto str = [&](int table, const char* key, std::string& value, size_t max, bool optional) {
        field(table, key);
        bool ok = optional && lua_isnil(L, -1);
        if (lua_type(L, -1) == LUA_TSTRING) {
            size_t size = 0;
            const auto* p = lua_tolstring(L, -1, &size);
            ok = size <= max && std::none_of(p, p + size, [](unsigned char c) { return c < 32 || c == 127; });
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
        if (opt.has("scene_models")) {
            const auto parse_models=[&](int table) {
                if (!lua_istable(L,table) || result.preview_fighter || result.preview_arena.empty()) return false;
                const auto count=lua_rawlen(L,table);
                if (count>16) return false;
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
                    const bool ok=f.only({"id","model","x","y","z","yaw_deg","scale","clip","tick","loop","pbr"}) &&
                        f.uint_field("id",q.id,1,65535,false) && f.uint_field("model",q.model,1,65535,false) &&
                        f.num("x",q.x,-200,200,false) && f.num("y",q.y,-80,100,false) && f.num("z",q.z,-200,200,false) &&
                        f.num("yaw_deg",q.yaw_deg,-360,360) && f.num("scale",q.scale,.05,8) &&
                        f.uint_field("tick",q.tick,0,216000) && str(-1,"clip",q.clip,96,true) &&
                        f.flag("loop",q.loop) && f.flag("pbr",q.pbr);
                    lua_pop(L,1);
                    if (!ok || std::any_of(result.scene_models.begin(),result.scene_models.end(),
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
            str(t, "kind", kind, 8, false) &&
            point("anchor", cmd.anchor) && point("pivot", cmd.pivot) &&
            fields.choice<Space>("space",cmd.space,{{"design",Space::design},{"safe",Space::safe},{"viewport",Space::viewport}}) &&
            (cmd.space!=Space::viewport || (kind=="rect" && !cmd.region && !relative)) &&
            number(t, "x", cmd.x, cmd.region ? -8192 : (relative ? -1280 : 0), cmd.region ? 8192 : 1280, false) &&
            number(t, "y", cmd.y, cmd.region ? -8192 : (relative ? -720 : 0), cmd.region ? 8192 : 720, false) &&
            number(t, "w", cmd.w, 1, 1280, false) && number(t, "h", cmd.h, 1, 720, false) &&
            (cmd.region || relative || (cmd.x + cmd.w <= 1280.01f && cmd.y + cmd.h <= 720.01f)) &&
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
            ok = str(t, "text", cmd.text, 1024, false) &&
                number(t, "size", cmd.size, 12, 108, false) &&
                str(t, "align", align, 6, true) && (align.empty() || align == "left" ||
                    align == "center" || align == "right");
            ok = ok && fields.flag("bold", cmd.bold) &&
                fields.choice<Overflow>("overflow", cmd.overflow, {{"clip", Overflow::clip},
                    {"ellipsis", Overflow::ellipsis}, {"wrap", Overflow::wrap}}) &&
                str(t, "font_family", cmd.font_family, 6, true) &&
                (cmd.font_family == "system" || cmd.font_family == "sans" ||
                    cmd.font_family == "serif" || cmd.font_family == "mono");
            if (align == "center") cmd.align = UiCommand::Align::center;
            else if (align == "right") cmd.align = UiCommand::Align::right;
        } else if (ok && kind == "progress") {
            cmd.kind = Kind::progress;
            ok = number(t, "value", cmd.value, 0, 1, false) &&
                fields.flag("reverse", cmd.reverse) && color(t, "fill_to", cmd.fill_to, true) &&
                number(t, "radius", cmd.radius, 0, 100, true) &&
                color(t, "to", cmd.to, true) && color(t, "stroke", cmd.stroke, true);
        } else if (ok && kind == "image") {
            cmd.kind = Kind::image;
            ok = str(t, "asset", cmd.asset, 128, false) && valid_ui_image_id(cmd.asset);
            if (!ok) reason = "invalid_ui_image_id";
            if (ok && !host.ui_images_.contains(cmd.asset)) {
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
    host.ui_frame_ = std::move(result);
    return request_result(L);
}
int LuaHost::l_start_match(lua_State* L) {
    auto& host = *static_cast<LuaHost*>(lua_touserdata(L, lua_upvalueindex(1)));
    if (!host.flow_running_ || host.runner_request_) return request_result(L, "runner_request_unavailable");
    if (!lua_isinteger(L, 1) || !lua_isinteger(L, 2) || lua_type(L, 3) != LUA_TSTRING ||
        lua_type(L, 4) != LUA_TSTRING || (!lua_isnoneornil(L, 5) && !lua_isinteger(L, 5)))
        return request_result(L, "invalid_start_match_arguments");
    const auto p1 = lua_tointeger(L, 1), p2 = lua_tointeger(L, 2);
    size_t level_size = 0, mode_size = 0;
    const auto* level_raw = lua_tolstring(L, 3, &level_size);
    const auto* mode_raw = lua_tolstring(L, 4, &mode_size);
    if (level_size > 64 || mode_size > 8) return request_result(L, "invalid_match_selection");
    std::string level(level_raw, level_size), mode(mode_raw, mode_size);
    const auto cpu = lua_isnoneornil(L, 5) ? (mode == "practice" ? 1 : 3) : lua_tointeger(L, 5);
    if (p1 < 1 || p2 < 1 || p1 > UINT32_MAX || p2 > UINT32_MAX || cpu < 1 || cpu > 4 ||
        !is_safe_slot_name(level) || (mode != "versus" && mode != "practice"))
        return request_result(L, "invalid_match_selection");
    host.runner_request_ = RunnerRequest{RunnerRequest::Kind::start, std::move(level), std::move(mode),
        uint32_t(p1), uint32_t(p2), uint32_t(cpu)};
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
    flag("paused", state.paused);
    flag("direct_available", state.direct_available);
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
