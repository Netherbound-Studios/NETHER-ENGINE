#pragma once

// The application layer. The engine owns the main loop; a game describes
// itself with an AppConfig of plain callbacks, returned from nova_main().
//
//   nova::AppConfig nova_main(int argc, char** argv) {
//       nova::AppConfig cfg;
//       cfg.title  = "My Game";
//       cfg.update = my_update;
//       cfg.render = my_render;
//       return cfg;
//   }

#include "nova/core/types.h"
#include "nova/gfx/gfx.h"

union SDL_Event;
struct SDL_Window;

namespace nova {

struct AppConfig {
    const char* title     = "NOVA";
    i32         width     = 1280;
    i32         height    = 720;
    bool        resizable = true;
    bool        vsync     = true;

    // Passed back to every callback. Point it at your game state.
    void* user = nullptr;

    // All callbacks are optional.
    bool (*init)(void* user)                         = nullptr;  // return false to abort startup
    void (*update)(void* user, f32 dt)               = nullptr;  // dt in seconds
    void (*render)(void* user, gfx::Frame& frame)    = nullptr;
    void (*event)(void* user, const SDL_Event& e)    = nullptr;  // raw SDL events (prefer nova::input)
    void (*shutdown)(void* user)                     = nullptr;
};

void        request_quit(bool failure = false);  // failure: the process exits with a nonzero code
SDL_Window* window();
f64         time_seconds();  // seconds since startup
u64         frame_index();

}  // namespace nova

// Implemented by each game.
nova::AppConfig nova_main(int argc, char** argv);
