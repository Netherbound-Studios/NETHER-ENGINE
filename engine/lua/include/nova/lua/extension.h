#pragma once

// Extensions: native code a game adds to the engine without changing it (platform
// SDKs like Discord or Steam, analytics, custom native systems). An extension is
// compiled into the game's executable (never loaded at runtime: consoles forbid
// that), and scripts reach it as the table nova.ext.<name>.
//
// In CMake:
//   nova_add_extension(discord SOURCES discord.cpp PLATFORMS Windows Linux Darwin)
//   nova_add_lua_game(my_game FOLDER assets EXTENSIONS discord)
//
// In the extension's source, define the entry point named after the extension:
//
//   #include "nova/lua/extension.h"
//
//   static int l_hello(lua_State* L) { lua_pushstring(L, "hi"); return 1; }
//   static const nova::lua::ExtFunction kFunctions[] = {{"hello", l_hello}, {nullptr, nullptr}};
//
//   NOVA_EXTENSION(discord) {
//       nova::lua::Extension ext;
//       ext.functions = kFunctions;
//       ext.init      = my_init;      // optional hooks, see below
//       return ext;
//   }
//
// Scripts must cope with the extension being absent: on a platform it doesn't list,
// or when its init() fails (e.g. Discord isn't running), nova.ext.<name> is nil.
//
//   local discord = nova.ext.discord
//   if discord then discord.set_status("In the menus") end
//
// Bindings follow the engine's rule: Luau errors longjmp, so check every argument
// (luaL_check*) before creating anything with a destructor.

#include "nova/core/types.h"

#include <lua.h>
#include <lualib.h>

namespace nova::lua {

struct ExtFunction {
    const char*   name;
    lua_CFunction fn;
};

struct Extension {
    const char* name = nullptr;  // set by NOVA_EXTENSION: the table is nova.ext.<name>

    // Functions in nova.ext.<name>; terminated by {nullptr, nullptr}. May be null.
    const ExtFunction* functions = nullptr;

    // All hooks are optional.
    // Once at startup, before the scripts run. Return false to disable the
    // extension for this session (its table is then absent).
    bool (*init)() = nullptr;
    // Every time the script VM starts (startup and each F5 reload), with the
    // extension's table on top of the stack: add constants or fields here.
    void (*open)(lua_State* L) = nullptr;
    // Once per frame, before nova.update.
    void (*update)(f32 dt) = nullptr;
    // Once at exit, after the scripts' nova.shutdown.
    void (*shutdown)() = nullptr;
};

// Adds an extension. Call before init(); the generated registration code does it
// for extensions listed in nova_add_lua_game(... EXTENSIONS ...). At most 32.
void register_extension(const Extension& ext);

// Lifecycle, driven by the runtime (a C++ + Lua game calls these itself):
void extensions_init();               // runs each init(); failures disable that extension
void extensions_update(f32 dt);
void extensions_shutdown();           // runs each shutdown(), in reverse order
bool extension_active(const char* name);

}  // namespace nova::lua

// Defines the entry point for extension `id` (an identifier: the table is nova.ext.id).
#define NOVA_EXTENSION(id)                              \
    static nova::lua::Extension nova_ext_make_##id();   \
    nova::lua::Extension        nova_extension_##id() { \
        nova::lua::Extension e = nova_ext_make_##id();  \
        e.name                 = #id;                   \
        return e;                                       \
    }                                                   \
    static nova::lua::Extension nova_ext_make_##id()
