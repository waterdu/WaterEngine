#include "waterengine/runner/content_recipe.hpp"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>

namespace waterengine::runner {
namespace {
struct Budget {
    size_t used = 0;
    int instruction_blocks = 100;
};
constexpr size_t memory_limit = 1024 * 1024;
constexpr auto fields_limit = 32;

void* allocate(void* ud, void* old, size_t old_size, size_t new_size) {
    auto& b = *static_cast<Budget*>(ud);
    if (!old) old_size = 0;
    if (new_size == 0) {
        std::free(old);
        b.used -= old_size;
        return nullptr;
    }
    const size_t base = b.used - old_size;
    if (new_size > memory_limit - base) return nullptr;
    auto* p = std::realloc(old, new_size);
    if (p) b.used = base + new_size;
    return p;
}

void budget_hook(lua_State* L, lua_Debug*) {
    void* user = nullptr;
    lua_getallocf(L, &user);
    if (--static_cast<Budget*>(user)->instruction_blocks <= 0) {
        luaL_error(L, "content recipe instruction limit exceeded");
    }
}

void push_data(lua_State* L, const config::JsonValue& v) {
    luaL_checkstack(L, 4, "content recipe data nesting");
    if (v.is_null()) lua_pushnil(L);
    else if (v.is_bool()) lua_pushboolean(L, v.as_bool());
    else if (v.is_int()) lua_pushinteger(L, v.as_int());
    else if (v.is_string()) lua_pushlstring(L, v.as_string().data(), v.as_string().size());
    else if (v.is_array()) {
        lua_newtable(L);
        lua_Integer index = 1;
        for (const auto& item : v.as_array()) {
            push_data(L, item);
            lua_rawseti(L, -2, index++);
        }
    } else {
        lua_newtable(L);
        for (const auto& [key, item] : v.as_object()) {
            lua_pushlstring(L, key.data(), key.size());
            push_data(L, item);
            lua_rawset(L, -3);
        }
    }
}

struct Request {
    const char* name;
    std::string_view source;
    const config::JsonValue* data;
};

int cook(lua_State* L) {
    const auto* request = static_cast<const Request*>(lua_touserdata(L, 1));
    luaL_requiref(L, "_G", luaopen_base, 0);
    const int base = lua_gettop(L);
    lua_newtable(L);
    const int env = lua_gettop(L);
    for (const char* name : {"ipairs", "type", "assert", "error"}) {
        lua_getfield(L, base, name);
        lua_setfield(L, env, name);
    }
    if (luaL_loadbufferx(L, request->source.data(), request->source.size(), request->name, "t") != LUA_OK)
        return lua_error(L);
    lua_pushvalue(L, env);
    lua_setupvalue(L, -2, 1);
    lua_call(L, 0, 0);
    lua_getfield(L, env, "compile_match_recipe");
    if (!lua_isfunction(L, -1)) return luaL_error(L, "missing compile_match_recipe(data)");
    push_data(L, *request->data);
    lua_call(L, 1, 1);
    return 1;
}

bool token(std::string_view s) {
    return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
               (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

std::string_view at_string(lua_State* L, int index) {
    size_t size = 0;
    const auto* value = lua_tolstring(L, index, &size);
    return {value, size};
}
} // namespace

std::string compile_content_recipe(std::string_view name, std::string_view source,
                                   const config::JsonValue& data) {
    Budget budget;
    std::unique_ptr<lua_State, decltype(&lua_close)> vm(lua_newstate(allocate, &budget), lua_close);
    if (!vm) throw std::runtime_error("cannot initialize content recipe compiler");
    auto* L = vm.get();
    const auto filename = "@" + std::string(name);
    Request req{filename.c_str(), source, &data};
    lua_sethook(L, budget_hook, LUA_MASKCOUNT, 1000);
    lua_pushcfunction(L, cook);
    lua_pushlightuserdata(L, &req);
    if (lua_pcall(L, 1, 1, 0) != LUA_OK) {
        const auto* message = lua_tostring(L, -1);
        throw std::runtime_error(message ? message : "content recipe failed");
    }
    if (lua_type(L, -1) != LUA_TTABLE) throw std::runtime_error("recipe must return a table");
    std::map<std::string, std::string> fields;
    lua_pushnil(L);
    while (lua_next(L, -2) != 0) {
        if (fields.size() >= fields_limit || lua_type(L, -2) != LUA_TSTRING || !token(at_string(L, -2)))
            throw std::runtime_error("recipe has invalid field names or too many fields");
        const auto key = std::string(at_string(L, -2));
        std::string value;
        if (lua_isinteger(L, -1)) {
            const auto n = lua_tointeger(L, -1);
            if (n < std::numeric_limits<int32_t>::min() || n > std::numeric_limits<int32_t>::max())
                throw std::runtime_error("recipe integer out of range: " + key);
            value = std::to_string(n);
        } else if (lua_type(L, -1) == LUA_TBOOLEAN) {
            value = lua_toboolean(L, -1) ? "true" : "false";
        } else if (lua_type(L, -1) == LUA_TSTRING && token(at_string(L, -1))) {
            value = "\"" + std::string(at_string(L, -1)) + "\"";
        } else {
            throw std::runtime_error("recipe field must be an integer, boolean, or string token: " + key);
        }
        fields.emplace(key, std::move(value));
        lua_pop(L, 1);
    }
    if (fields.empty()) throw std::runtime_error("empty content recipe");
    std::string output = "{";
    for (const auto& [key, value] : fields) {
        if (output.size() != 1) output += ',';
        output += "\"" + key + "\":" + value;
    }
    return output + "}";
}
} // namespace waterengine::runner
