// Program entry point. This file is compiled into each game executable (see
// cmake/NovaGame.cmake), not into the engine library, because SDL's main
// callbacks must live in the executable.
//
// Using SDL's callback model rather than our own while(running) loop lets SDL
// drive the frame on platforms that need it (consoles, mobile, web).

#define SDL_MAIN_USE_CALLBACKS 1
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#include "../app_internal.h"

SDL_AppResult SDL_AppInit(void** appstate, int argc, char* argv[]) {
    *appstate = nullptr;
    nova::detail::early_init();
    return nova::detail::app_init(nova_main(argc, argv)) ? SDL_APP_CONTINUE : SDL_APP_FAILURE;
}

SDL_AppResult SDL_AppIterate(void*) { return nova::detail::app_iterate(); }

SDL_AppResult SDL_AppEvent(void*, SDL_Event* event) { return nova::detail::app_event(*event); }

void SDL_AppQuit(void*, SDL_AppResult result) { nova::detail::app_quit(result); }
