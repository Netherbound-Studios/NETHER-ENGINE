// nova.* basics, print and require.

#include "lua_internal.h"

#include "nova/app.h"
#include "nova/core/fs.h"
#include "nova/core/log.h"

namespace nova::lua::detail {
namespace {

// print(...) -> engine log
int l_print(lua_State* L) {
    char      line[2048];
    usize     used = 0;
    const int n    = lua_gettop(L);
    line[0]        = '\0';
    for (int i = 1; i <= n; ++i) {
        size_t      len = 0;
        const char* s   = luaL_tolstring(L, i, &len);  // pushes the string
        if (i > 1 && used + 1 < sizeof(line)) line[used++] = '\t';
        const usize room = sizeof(line) - 1 - used;
        const usize copy = len < room ? len : room;
        SDL_memcpy(line + used, s, copy);
        used += copy;
        lua_pop(L, 1);
    }
    line[used] = '\0';
    NOVA_INFO("%s", line);
    return 0;
}

// require("ui.button") loads ui/button.luau (or ui/button/init.luau) from the
// assets once and returns what it returned.
int l_require(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);

    lua_getfield(L, LUA_REGISTRYINDEX, "nova_modules");
    lua_getfield(L, -1, name);
    if (!lua_isnil(L, -1)) return 1;  // cached
    lua_pop(L, 1);
    const int cache = lua_gettop(L);

    char base[400];
    SDL_strlcpy(base, name, sizeof(base));
    for (char* c = base; *c; ++c) {
        if (*c == '.') *c = '/';
    }
    char path[512];
    SDL_snprintf(path, sizeof(path), "%s.luau", base);
    if (!fs::asset_exists(path)) SDL_snprintf(path, sizeof(path), "%s/init.luau", base);
    if (!fs::asset_exists(path)) SDL_snprintf(path, sizeof(path), "%s.lua", base);
    if (!fs::asset_exists(path)) luaL_error(L, "module '%s' not found (looked for %s.luau, %s/init.luau)", name, base, base);

    int status = 0;
    {
        Array<u8> bytes;  // scoped: freed before anything below can longjmp
        if (fs::read_asset(path, bytes)) {
            status = load_chunk(L, bytes.data(), bytes.size(), path);
        } else {
            status = -1;
        }
    }
    if (status == -1) luaL_error(L, "cannot read module '%s'", path);
    if (status != 0) lua_error(L);  // message is on the stack

    lua_call(L, 0, 1);
    if (lua_isnil(L, -1)) {
        lua_pop(L, 1);
        lua_pushboolean(L, 1);
    }
    lua_pushvalue(L, -1);
    lua_setfield(L, cache, name);
    return 1;
}

int l_time(lua_State* L) {
    lua_pushnumber(L, nova::time_seconds());
    return 1;
}

int l_frame(lua_State* L) {
    lua_pushnumber(L, static_cast<f64>(nova::frame_index()));
    return 1;
}

int l_quit(lua_State*) {
    nova::request_quit();
    return 0;
}

int l_log(lua_State* L) {
    static const char* const kLevels[] = {"info", "warn", "error", "trace", nullptr};
    const int                level     = luaL_checkoption(L, 1, nullptr, kLevels);
    const char*              msg       = luaL_checkstring(L, 2);
    switch (level) {
        case 0: NOVA_INFO("%s", msg); break;
        case 1: NOVA_WARN("%s", msg); break;
        case 2: NOVA_ERROR("%s", msg); break;
        default: NOVA_TRACE("%s", msg); break;
    }
    return 0;
}

}  // namespace

void open_core(lua_State* L) {
    lua_pushcfunction(L, l_print, "print");
    lua_setglobal(L, "print");
    lua_pushcfunction(L, l_require, "require");
    lua_setglobal(L, "require");

    static const Function kFunctions[] = {
        {"time", l_time},
        {"frame", l_frame},
        {"quit", l_quit},
        {"log", l_log},
        {nullptr, nullptr},
    };
    push_library(L, kFunctions);
    lua_pushstring(L, "0.1.0");
    lua_setfield(L, -2, "version");
    lua_setglobal(L, "nova");
}

f32 field_f32(lua_State* L, int t, const char* key, f32 fallback) {
    lua_getfield(L, t, key);
    const f32 v = lua_isnumber(L, -1) ? static_cast<f32>(lua_tonumber(L, -1)) : fallback;
    lua_pop(L, 1);
    return v;
}

bool field_bool(lua_State* L, int t, const char* key, bool fallback) {
    lua_getfield(L, t, key);
    const bool v = lua_isnil(L, -1) ? fallback : lua_toboolean(L, -1) != 0;
    lua_pop(L, 1);
    return v;
}

}  // namespace nova::lua::detail
