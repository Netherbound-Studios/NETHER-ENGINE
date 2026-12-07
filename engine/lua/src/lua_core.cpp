// nether.* basics, print and require.

#include "lua_internal.h"

#include "nether/app.h"
#include "nether/core/fs.h"
#include "nether/core/log.h"

namespace nether::lua::detail {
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
    NETHER_INFO("%s", line);
    return 0;
}

// Joins the calling script's folder (dir, "" or ending in '/') with a relative
// module path ("./x", "../ui/x"). False if it climbs out of the game folder.
bool resolve_relative(const char* dir, const char* rel, char* out, usize size) {
    char  buf[400];
    usize n = SDL_strlcpy(buf, dir, sizeof(buf));
    if (n >= sizeof(buf)) return false;
    const char* p = rel;
    while (*p) {
        const char* end = SDL_strchr(p, '/');
        const usize len = end ? static_cast<usize>(end - p) : SDL_strlen(p);
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            if (n == 0) return false;
            n -= 1;  // drop the trailing '/' and the last folder
            while (n > 0 && buf[n - 1] != '/') --n;
        } else if (!(len == 1 && p[0] == '.') && len > 0) {
            if (n + len + 1 >= sizeof(buf)) return false;
            SDL_memcpy(buf + n, p, len);
            n += len;
            buf[n++] = '/';
        }
        p += len + (end ? 1 : 0);
    }
    if (n == 0) return false;
    buf[n - 1] = '\0';  // no trailing '/'
    return SDL_strlcpy(out, buf, size) < size;
}

// require(name) loads a module once and returns what it returned. Names:
//   "ui.button" or "ui/button"   ui/button.luau from the game's top folder
//   "./button", "../ui/button"   relative to the calling script's folder
// ".luau" may be included; a folder loads its init.luau.
int l_require(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);

    char       base[400];
    const bool relative = name[0] == '.' && (name[1] == '/' || (name[1] == '.' && name[2] == '/'));
    if (relative) {
        char      dir[400] = "";
        lua_Debug ar;
        if (lua_getinfo(L, 1, "s", &ar) && ar.source && ar.source[0] == '@') {
            SDL_strlcpy(dir, ar.source + 1, sizeof(dir));
            char* slash = SDL_strrchr(dir, '/');
            if (slash) slash[1] = '\0';
            else dir[0] = '\0';
        }
        if (!resolve_relative(dir, name, base, sizeof(base))) {
            luaL_error(L, "require('%s'): the path leaves the game folder", name);
        }
    } else {
        SDL_strlcpy(base, name, sizeof(base));
        if (!SDL_strchr(base, '/')) {  // dotted module name
            for (char* c = base; *c; ++c) {
                if (*c == '.') *c = '/';
            }
        }
    }
    const usize base_len = SDL_strlen(base);
    if (base_len > 5 && SDL_strcmp(base + base_len - 5, ".luau") == 0) base[base_len - 5] = '\0';

    lua_getfield(L, LUA_REGISTRYINDEX, "nether_modules");
    lua_getfield(L, -1, base);  // keyed by file, so "ui.button" and "./button" share one module
    if (!lua_isnil(L, -1)) return 1;  // cached
    lua_pop(L, 1);
    const int cache = lua_gettop(L);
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
    lua_setfield(L, cache, base);
    return 1;
}

int l_time(lua_State* L) {
    lua_pushnumber(L, nether::time_seconds());
    return 1;
}

int l_frame(lua_State* L) {
    lua_pushnumber(L, static_cast<f64>(nether::frame_index()));
    return 1;
}

int l_quit(lua_State*) {
    nether::request_quit();
    return 0;
}

int l_log(lua_State* L) {
    static const char* const kLevels[] = {"info", "warn", "error", "trace", nullptr};
    const int                level     = luaL_checkoption(L, 1, nullptr, kLevels);
    const char*              msg       = luaL_checkstring(L, 2);
    switch (level) {
        case 0: NETHER_INFO("%s", msg); break;
        case 1: NETHER_WARN("%s", msg); break;
        case 2: NETHER_ERROR("%s", msg); break;
        default: NETHER_TRACE("%s", msg); break;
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
    lua_pushstring(L, NETHER_VERSION);  // project(VERSION), from engine/lua/CMakeLists.txt
    lua_setfield(L, -2, "version");
    lua_setglobal(L, "nether");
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

}  // namespace nether::lua::detail
