#pragma once

// Bridge between SDL's main callbacks (src/entry/main.cpp, compiled into each
// game) and the engine's app layer.

#include "nether/app.h"

#include <SDL3/SDL_init.h>

namespace nether::detail {

void          early_init();  // before nether_main(): mounts data.pak and mods
SDL_AppResult app_init(const AppConfig& config);  // CONTINUE, or SUCCESS/FAILURE to exit
SDL_AppResult app_iterate();
SDL_AppResult app_event(const SDL_Event& event);
void          app_quit(SDL_AppResult result);

}  // namespace nether::detail
