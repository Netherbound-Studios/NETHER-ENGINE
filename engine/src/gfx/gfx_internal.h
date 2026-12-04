#pragma once

// Engine-internal graphics lifecycle, driven by the app layer.

#include "nova/gfx/gfx.h"

struct SDL_Window;

namespace nova::gfx::detail {

bool init(SDL_Window* window, bool vsync);
void shutdown();

// Acquires a command buffer and the swapchain texture. Returns false only on
// a hard failure; a minimized window yields a Frame with no target.
bool begin_frame(Frame& frame);
void end_frame(Frame& frame);

}  // namespace nova::gfx::detail
