#pragma once

// Shared between the Lua module's source files.
//
// IMPORTANT: Luau reports script errors with longjmp (LUA_USE_LONGJMP=1), and
// the engine is built without C++ exceptions, so a longjmp out of a binding
// skips C++ destructors. In binding functions: read and validate every argument
// (luaL_check*) BEFORE creating any object with a destructor (e.g. Array), and
// never call luaL_error or lua_call while such an object is alive.

#include "nether/lua/lua.h"

#include <lua.h>
#include <lualib.h>

namespace nether::lua::detail {

// bindings
void open_core(lua_State* L);      // nether.*, print, require
void open_graphics(lua_State* L);  // nether.graphics
void open_input(lua_State* L);     // nether.input
void open_audio(lua_State* L);     // nether.audio
void open_system(lua_State* L);    // nether.window, nether.save, nether.dev, tick queries
void open_extensions(lua_State* L);  // nether.ext.<name> for each active extension
void open_physics(lua_State* L);     // nether.physics (physics.luau over lua_physics.cpp)
bool push_physics_step(lua_State* L);  // pushes physics.luau's step(dt); false: nothing to step
void release_physics();
void open_tilemap(lua_State* L);     // nether.tilemap (tilemap.luau over lua_tilemap.cpp)
void release_tilemap();
void open_animation(lua_State* L);   // nether.animation (animation.luau over lua_animation.cpp)
bool push_animation_advance(lua_State* L);  // pushes animation.luau's advance(dt); false if missing
void release_animation();
void release_graphics();  // frees textures and fonts scripts loaded, resets state
void release_audio();     // frees sounds scripts loaded, stops their voices
void release_system();

// Loads a chunk (source or bytecode) onto L's stack as a function.
// Returns 0 on success; otherwise pushes an error message and returns nonzero.
int load_chunk(lua_State* L, const u8* data, usize size, const char* chunk_name);

// Builds a table of functions, leaves it on the stack.
struct Function {
    const char*   name;
    lua_CFunction fn;
};
void push_library(lua_State* L, const Function* functions);

// Argument helpers.
inline f32 arg_f32(lua_State* L, int i) { return static_cast<f32>(luaL_checknumber(L, i)); }
inline f32 opt_f32(lua_State* L, int i, f64 def) { return static_cast<f32>(luaL_optnumber(L, i, def)); }
inline u32 arg_handle(lua_State* L, int i) {
    const f64 v = luaL_checknumber(L, i);  // handles are integers; anything else is an invalid handle
    return v >= 0.0 && v <= 4294967295.0 ? static_cast<u32>(v) : 0u;
}

// Colors: a number 0xRRGGBBAA, or a table {r, g, b, a} with 0..1 components (a optional).
gfx::Color arg_color(lua_State* L, int i, gfx::Color fallback);

// Optional table field readers (the table is at index t).
f32  field_f32(lua_State* L, int t, const char* key, f32 fallback);
bool field_bool(lua_State* L, int t, const char* key, bool fallback);

}  // namespace nether::lua::detail
