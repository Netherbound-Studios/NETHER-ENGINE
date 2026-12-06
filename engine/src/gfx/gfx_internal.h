#pragma once

// Engine-internal graphics lifecycle, driven by the app layer (and by tests).

#include "nether/core/math.h"
#include "nether/gfx/gfx.h"
#include "nether/gfx/texture.h"

#include <SDL3/SDL_gpu.h>

struct SDL_Window;

namespace nether::gfx::detail {

// window may be null for headless use (tests, tools): no swapchain then.
bool init(SDL_Window* window, bool vsync);
void shutdown();

// Acquires a command buffer and the swapchain texture. Returns false only on
// a hard failure; a minimized window yields a Frame with no target.
bool begin_frame(Frame& frame);
void end_frame(Frame& frame);

SDL_GPUTextureFormat swapchain_format();

// ---- textures (texture.cpp) ----
bool            textures_init();
void            textures_shutdown();
SDL_GPUTexture* texture_gpu(Texture texture);
SDL_GPUSampler* texture_sampler(Texture texture);
bool            texture_is_render_target(Texture texture);

constexpr SDL_GPUTextureFormat kTextureFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

// ---- fonts (font.cpp) ----
bool fonts_init();
void fonts_shutdown();

}  // namespace nether::gfx::detail

namespace nether::draw::detail {

// draw.cpp
bool init();
void shutdown();

// Adds one textured quad to the current pass (used by text rendering).
void push_textured_quad(gfx::Texture texture, const Vec2 p[4], const Vec2 uv[4], gfx::Color color);

}  // namespace nether::draw::detail
