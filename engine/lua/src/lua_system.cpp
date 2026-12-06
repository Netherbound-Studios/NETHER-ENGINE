// nether.window, nether.save, nether.fs, nether.dev, and the fixed-tick queries on nether.*

#include "lua_internal.h"

#include "nether/app.h"
#include "nether/core/fs.h"
#include "nether/core/log.h"
#include "nether/core/save.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

namespace nether::lua {
namespace {

// Bindings can longjmp: buffers with destructors live here, not on their stacks.
Array<u8> g_scratch;
Array<char> g_list;
char      g_dev_root[1024] = {};

// Accepts a string or a buffer; returns its bytes.
const void* arg_bytes(lua_State* L, int i, size_t& len) {
    if (lua_isbuffer(L, i)) return lua_tobuffer(L, i, &len);
    return luaL_checklstring(L, i, &len);
}

// ---- nether.* ticks ----

int l_tick_count(lua_State* L) {
    lua_pushnumber(L, static_cast<f64>(nether::tick_index()));
    return 1;
}

int l_tick_alpha(lua_State* L) {
    lua_pushnumber(L, nether::tick_alpha());
    return 1;
}

// ---- nether.window ----

int l_set_fullscreen(lua_State* L) {
    nether::set_fullscreen(lua_toboolean(L, 1) != 0);
    return 0;
}

int l_is_fullscreen(lua_State* L) {
    lua_pushboolean(L, nether::is_fullscreen());
    return 1;
}

int l_set_title(lua_State* L) {
    nether::set_window_title(luaL_checkstring(L, 1));
    return 0;
}

int l_set_min_size(lua_State* L) {
    nether::set_window_min_size(luaL_checkinteger(L, 1), luaL_checkinteger(L, 2));
    return 0;
}

int l_window_size(lua_State* L) {
    const Vec2 s = nether::window_size();
    lua_pushnumber(L, s.x);
    lua_pushnumber(L, s.y);
    return 2;
}

// ---- nether.save ----

// write(name, string | buffer) -> ok
int l_save_write(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    size_t      len  = 0;
    const void* data = arg_bytes(L, 2, len);
    lua_pushboolean(L, save::write(name, data, len));
    return 1;
}

// read(name) -> string, or nil if missing
int l_save_read(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (!save::read(name, g_scratch)) {
        g_scratch.reset();
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, reinterpret_cast<const char*>(g_scratch.data()), g_scratch.size());
    g_scratch.reset();
    return 1;
}

int l_save_exists(lua_State* L) {
    lua_pushboolean(L, save::exists(luaL_checkstring(L, 1)));
    return 1;
}

int l_save_remove(lua_State* L) {
    lua_pushboolean(L, save::remove(luaL_checkstring(L, 1)));
    return 1;
}

int l_save_folder(lua_State* L) {
    lua_pushstring(L, save::folder());
    return 1;
}

// ---- nether.dev ----

int l_dev_enabled(lua_State* L) {
    lua_pushboolean(L, g_dev_root[0] != '\0');
    return 1;
}

// write_file(path, string | buffer) -> ok. Writes into the game's source folder
// (creating folders in the path),
// for dev tools (tuning panels, level editors). Only when the runtime was given
// a folder; always false in shipped games.
int l_dev_write_file(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    size_t      len  = 0;
    const void* data = arg_bytes(L, 2, len);
    if (!g_dev_root[0] || !*path || path[0] == '/' || path[0] == '\\' || SDL_strchr(path, ':') ||
        SDL_strstr(path, "..")) {
        lua_pushboolean(L, false);
        return 1;
    }
    char full[1280];
    SDL_snprintf(full, sizeof(full), "%s%s", g_dev_root, path);
    // create the parent folders ("shots/a.bmp" -> "shots")
    const size_t root_len = SDL_strlen(g_dev_root);
    for (char* c = full + root_len; *c; ++c) {
        if (*c != '/' && *c != '\\') continue;
        const char saved = *c;
        *c               = '\0';
        SDL_CreateDirectory(full);
        *c = saved;
    }
    SDL_IOStream* io = SDL_IOFromFile(full, "wb");
    bool          ok = io != nullptr;
    if (io) {
        ok = SDL_WriteIO(io, data, len) == len;
        ok = SDL_CloseIO(io) && ok;
    }
    if (!ok) NETHER_ERROR("nether.dev.write_file '%s': %s", full, SDL_GetError());
    lua_pushboolean(L, ok);
    return 1;
}

// ---- nether.fs (read-only game files: data.pak, mods, the game folder) ----

int l_fs_exists(lua_State* L) {
    lua_pushboolean(L, fs::asset_exists(luaL_checkstring(L, 1)));
    return 1;
}

// read(path) -> string, or nil if missing
int l_fs_read(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    if (!fs::asset_exists(path) || !fs::read_asset(path, g_scratch)) {
        g_scratch.reset();
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, reinterpret_cast<const char*>(g_scratch.data()), g_scratch.size());
    g_scratch.reset();
    return 1;
}

// list(folder?) -> { names }: sorted, subfolders end with "/"
int l_fs_list(lua_State* L) {
    const char* folder = luaL_optstring(L, 1, "");
    g_list.clear();
    const u32 n = fs::list_assets(folder, g_list);
    lua_createtable(L, static_cast<int>(n), 0);
    const char* p = g_list.data();
    for (u32 i = 0; i < n; ++i) {
        lua_pushstring(L, p);
        lua_rawseti(L, -2, static_cast<int>(i + 1));
        p += SDL_strlen(p) + 1;
    }
    return 1;
}

// getenv(name) -> string or nil. Dev only (always nil in shipped games): for
// switches like "start in this scene" or "fixed seed" while developing.
int l_dev_getenv(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const char* v    = g_dev_root[0] ? SDL_getenv(name) : nullptr;
    if (v) lua_pushstring(L, v);
    else lua_pushnil(L);
    return 1;
}

void add_table(lua_State* L, const char* name, const detail::Function* fns) {
    detail::push_library(L, fns);
    lua_setfield(L, -2, name);
}

}  // namespace

void set_dev_root(const char* folder) {
    if (folder) {
        SDL_strlcpy(g_dev_root, folder, sizeof(g_dev_root));
    } else {
        g_dev_root[0] = '\0';
    }
}

namespace detail {

void open_system(lua_State* L) {
    lua_getglobal(L, "nether");

    lua_pushcfunction(L, l_tick_count, "tick_count");
    lua_setfield(L, -2, "tick_count");
    lua_pushcfunction(L, l_tick_alpha, "tick_alpha");
    lua_setfield(L, -2, "tick_alpha");

    static const Function kWindow[] = {
        {"set_fullscreen", l_set_fullscreen},
        {"is_fullscreen", l_is_fullscreen},
        {"set_title", l_set_title},
        {"set_min_size", l_set_min_size},
        {"size", l_window_size},
        {nullptr, nullptr},
    };
    add_table(L, "window", kWindow);

    static const Function kSave[] = {
        {"write", l_save_write},
        {"read", l_save_read},
        {"exists", l_save_exists},
        {"remove", l_save_remove},
        {"folder", l_save_folder},
        {nullptr, nullptr},
    };
    add_table(L, "save", kSave);

    static const Function kDev[] = {
        {"enabled", l_dev_enabled},
        {"write_file", l_dev_write_file},
        {"getenv", l_dev_getenv},
        {nullptr, nullptr},
    };
    add_table(L, "dev", kDev);

    static const Function kFs[] = {
        {"exists", l_fs_exists},
        {"read", l_fs_read},
        {"list", l_fs_list},
        {nullptr, nullptr},
    };
    add_table(L, "fs", kFs);

    lua_pop(L, 1);
}

void release_system() {
    g_scratch.reset();
    g_list.reset();
}

}  // namespace detail
}  // namespace nether::lua
