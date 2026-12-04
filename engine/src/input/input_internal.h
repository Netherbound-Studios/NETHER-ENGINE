#pragma once

// Engine-internal input lifecycle, driven by the app layer.
//
// Per frame: events -> handle_event(), then begin_frame() (resolves actions),
// then game update/render, then end_frame() (clears this frame's edges).

#include "nova/input/input.h"

union SDL_Event;

namespace nova::input::detail {

void handle_event(const SDL_Event& event);
void begin_frame();
void end_frame();
void shutdown();

}  // namespace nova::input::detail
