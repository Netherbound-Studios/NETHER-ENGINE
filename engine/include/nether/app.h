#pragma once

// The application layer. The engine owns the main loop; a game describes
// itself with an AppConfig of plain callbacks, returned from nether_main().
//
//   nether::AppConfig nether_main(int argc, char** argv) {
//       nether::AppConfig cfg;
//       cfg.title  = "My Game";
//       cfg.update = my_update;
//       cfg.render = my_render;
//       return cfg;
//   }

#include "nether/core/math.h"
#include "nether/core/types.h"
#include "nether/gfx/gfx.h"

union SDL_Event;
struct SDL_Window;

namespace nether {

struct AppConfig {
    const char* title     = "NETHER";
    // Where save::write puts player data: %APPDATA%/<organization>/<identity>/ on Windows.
    const char* organization = "NETHER";
    const char* identity     = nullptr;  // null = title
    i32         width     = 1280;
    i32         height    = 720;
    bool        resizable = true;
    bool        vsync     = true;

    // Passed back to every callback. Point it at your game state.
    void* user = nullptr;

    // All callbacks are optional.
    bool (*init)(void* user)                         = nullptr;  // return false to abort startup
    void (*update)(void* user, f32 dt)               = nullptr;  // dt in seconds
    // Fixed-timestep simulation: called fixed_hz times per second of real time
    // (0..n times per frame), before render. Input "pressed" queries inside it
    // report presses since the previous tick.
    void (*fixed_update)(void* user)                 = nullptr;
    f32  fixed_hz                                    = 60.0f;
    void (*render)(void* user, gfx::Frame& frame)    = nullptr;
    void (*event)(void* user, const SDL_Event& e)    = nullptr;  // raw SDL events (prefer nether::input)
    void (*shutdown)(void* user)                     = nullptr;

    // For command-line tools (e.g. "nether new"): nether_main did all the work itself.
    // 0 or more = open no window, exit at once (0 = success, else failure).
    i32 exit_code = -1;
};

void        request_quit(bool failure = false);  // failure: the process exits with a nonzero code
SDL_Window* window();
f64         time_seconds();  // seconds since startup
u64         frame_index();
u64         tick_index();  // fixed_update calls so far
f32         tick_alpha();  // 0..1: how far real time is between the last tick and the next (for interpolation)

// Window
void set_fullscreen(bool on);  // borderless, desktop resolution
bool is_fullscreen();
void set_window_min_size(i32 width, i32 height);
void set_window_title(const char* title);
bool set_window_icon(const void* rgba, u32 width, u32 height);  // RGBA8, row 0 = top (taskbar, title bar)
Vec2 window_size();  // pixels

}  // namespace nether

// Implemented by each game.
nether::AppConfig nether_main(int argc, char** argv);
