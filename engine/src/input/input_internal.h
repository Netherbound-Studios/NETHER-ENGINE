#pragma once

// Engine-internal input lifecycle, driven by the app layer.
//
// Per frame: events -> handle_event(), then begin_frame() (resolves actions),
// then game update/render, then end_frame() (clears this frame's edges).

#include "nether/input/input.h"

union SDL_Event;

namespace nether::input::detail {

void handle_event(const SDL_Event& event);
void begin_frame();
void end_frame();
void begin_tick();  // edge queries switch to tick-latched edges
void end_tick();    // clears them
void shutdown();

}  // namespace nether::input::detail
