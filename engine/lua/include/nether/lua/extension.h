#pragma once

// Extensions: native code a game adds to the engine without changing it (platform
// SDKs like Discord or Steam, analytics, custom native systems). An extension is
// compiled into the game's executable (never loaded at runtime: consoles forbid
// that), and scripts reach it as the table nether.ext.<name>.
//
// In CMake:
//   nether_add_extension(discord SOURCES discord.cpp PLATFORMS Windows Linux Darwin)
//   nether_add_lua_game(my_game FOLDER assets EXTENSIONS discord)
//
// In the extension's source, define the entry point named after the extension:
//
//   #include "nether/lua/extension.h"
//
//   static int l_hello(lua_State* L) { lua_pushstring(L, "hi"); return 1; }
//   static const nether::lua::ExtFunction kFunctions[] = {{"hello", l_hello}, {nullptr, nullptr}};
//
//   NETHER_EXTENSION(discord) {
//       nether::lua::Extension ext;
//       ext.functions = kFunctions;
//       ext.init      = my_init;      // optional hooks, see below
//       return ext;
//   }
//
// Scripts must cope with the extension being absent: on a platform it doesn't list,
// or when its init() fails (e.g. Discord isn't running), nether.ext.<name> is nil.
//
//   local discord = nether.ext.discord
//   if discord then discord.set_status("In the menus") end
//
// Bindings follow the engine's rule: Luau errors longjmp, so check every argument
// (luaL_check*) before creating anything with a destructor.

#include "nether/core/types.h"

#include <lua.h>
#include <lualib.h>

namespace nether::lua {

struct ExtFunction {
    const char*   name;
    lua_CFunction fn;
};

struct Extension {
    const char* name = nullptr;  // set by NETHER_EXTENSION: the table is nether.ext.<name>

    // Functions in nether.ext.<name>; terminated by {nullptr, nullptr}. May be null.
    const ExtFunction* functions = nullptr;

    // All hooks are optional.
    // Once at startup, before the scripts run. Return false to disable the
    // extension for this session (its table is then absent).
    bool (*init)() = nullptr;
    // Every time the script VM starts (startup and each F5 reload), with the
    // extension's table on top of the stack: add constants or fields here.
    void (*open)(lua_State* L) = nullptr;
    // Once per frame, before nether.update.
    void (*update)(f32 dt) = nullptr;
    // Once at exit, after the scripts' nether.shutdown.
    void (*shutdown)() = nullptr;
};

// Adds an extension. Call before init(); the generated registration code does it
// for extensions listed in nether_add_lua_game(... EXTENSIONS ...). At most 32.
void register_extension(const Extension& ext);

// Lifecycle, driven by the runtime (a C++ + Lua game calls these itself):
void extensions_init();               // runs each init(); failures disable that extension
void extensions_update(f32 dt);
void extensions_shutdown();           // runs each shutdown(), in reverse order
bool extension_active(const char* name);

}  // namespace nether::lua

// Defines the entry point for extension `id` (an identifier: the table is nether.ext.id).
#define NETHER_EXTENSION(id)                              \
    static nether::lua::Extension nether_ext_make_##id();   \
    nether::lua::Extension        nether_extension_##id() { \
        nether::lua::Extension e = nether_ext_make_##id();  \
        e.name                 = #id;                   \
        return e;                                       \
    }                                                   \
    static nether::lua::Extension nether_ext_make_##id()
