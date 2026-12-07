#pragma once

// nether::lua: Luau scripting with the engine API bound as the `nether` table.
//
// Three ways to use it:
//  - Pure Lua games: the `nether` runtime executable (runtime/) runs a folder
//    containing conf.luau + main.luau. No C++ needed.
//  - C++ + Lua (the Hades model): a C++ game links nether::lua, calls init(),
//    run_file("scripts/main.luau"), and call("update", dt) from its own loop.
//    It can add its own bindings to state().
//  - Pure C++: just don't link this library.
//
// Scripts define callbacks on the nether table:
//   function nether.init() end
//   function nether.update(dt) end
//   function nether.draw() end
//   function nether.shutdown() end
//
// Script code runs sandboxed: built-in libraries are read-only, and the
// script's globals live in their own table.

#include "nether/core/array.h"
#include "nether/core/types.h"
#include "nether/gfx/gfx.h"

struct lua_State;

namespace nether::lua {

// Creates the VM with the standard libraries and the nether API.
bool init();
// Destroys the VM and frees every texture, font and sound scripts loaded.
void shutdown();
bool initialized();

// The game's script thread. Push your own bindings here (lua_setglobal, or
// fields on the nether table).
lua_State* state();

// Runs a script file from the assets (Luau source or precompiled bytecode).
bool run_file(const char* asset_path);
bool run_string(const char* source, const char* chunk_name = "string");
// Source or precompiled bytecode (from compile()) in memory.
bool run_buffer(const void* data, usize size, const char* chunk_name);

// Calls nether.<name>(...) if the script defined it. Returns false only on a
// script error (see last_error); a missing callback is not an error.
bool call(const char* name);
bool call(const char* name, f64 arg);

// One frame's update: animations (nether.animation players) advance, then
// nether.update(dt). False on a script error.
bool update(f32 dt);

// One fixed tick: nether.tick(), then the physics step (nether.physics) with its
// on_hit/on_leave callbacks. dt: seconds per tick. False on a script error.
bool tick(f32 dt);
bool has_callback(const char* name);

// The last script error: message plus stack traceback, or "" if none.
const char* last_error();
void        clear_error();

// Compiles Luau source to bytecode (for packaging): ESC "Luau" + Luau bytecode,
// the format paks store and run_file/run_buffer/require accept. On failure
// returns false and writes the message to error.
bool compile(const char* source, usize size, const char* chunk_name, Array<u8>& out_bytecode, char* error,
             usize error_size);

// Window settings from a game's conf.luau, which returns a table:
//   return { title = "My Game", width = 1280, height = 720, resizable = true, vsync = true,
//            min_width = 640, min_height = 360, tick_rate = 60,
//            organization = "My Studio", identity = "MyGame" }
// Runs in a throwaway VM before the engine starts (no nether API available).
struct GameConfig {
    char title[128]       = "NETHER";
    char organization[64] = "NETHER";  // save data goes under organization/identity
    char identity[128]    = "";      // "" = title
    i32  width            = 1280;
    i32  height           = 720;
    i32  min_width        = 0;
    i32  min_height       = 0;
    bool resizable        = true;
    bool vsync            = true;
    f32  tick_rate        = 60.0f;   // nether.tick() calls per second
    char icon[256]        = "";      // PNG in the game folder: window icon; `nether package` makes it the exe icon
    char version[32]      = "";      // "1.2.3": the packaged exe's version info ("" = 1.0.0)
    char company[128]     = "";      // packaged exe's version info
    char copyright[128]   = "";
};
bool load_config(const char* asset_path, GameConfig& out);

// Draws one frame: opens a pass on the window (cleared to background_color()),
// calls nether.draw(), and closes whatever pass is open after it. Scripts switch
// targets with nether.graphics.set_target. Returns false on a script error.
bool draw_frame(gfx::Frame& frame);

// Enables nether.dev.write_file into this folder (the game's source folder,
// ending in a slash). The runtime sets it only when run on a folder. nullptr disables.
void set_dev_root(const char* folder);

// Background color scripts chose with nether.graphics.set_background (used by the runtime).
gfx::Color background_color();

}  // namespace nether::lua
