#pragma once

// Graphics, built on SDL_GPU (D3D12 / Vulkan today; Metal and the console
// backends come from SDL). Games can use the SDL_GPU API directly through
// device() and Frame for anything the engine doesn't wrap yet.
//
// Most games draw with nether::draw (nether/gfx/draw.h) and load images with
// nether/gfx/texture.h.

#include "nether/core/types.h"

struct SDL_GPUDevice;
struct SDL_GPUCommandBuffer;
struct SDL_GPUTexture;

namespace nether::gfx {

struct Color {
    f32 r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

inline constexpr Color kWhite       = {1.0f, 1.0f, 1.0f, 1.0f};
inline constexpr Color kBlack       = {0.0f, 0.0f, 0.0f, 1.0f};
inline constexpr Color kTransparent = {0.0f, 0.0f, 0.0f, 0.0f};
inline constexpr Color kRed         = {1.0f, 0.0f, 0.0f, 1.0f};
inline constexpr Color kGreen       = {0.0f, 1.0f, 0.0f, 1.0f};
inline constexpr Color kBlue        = {0.0f, 0.0f, 1.0f, 1.0f};

// 0xRRGGBBAA, e.g. rgba(0xff8800ff).
constexpr Color rgba(u32 hex) {
    return {static_cast<f32>((hex >> 24) & 0xFF) / 255.0f, static_cast<f32>((hex >> 16) & 0xFF) / 255.0f,
            static_cast<f32>((hex >> 8) & 0xFF) / 255.0f, static_cast<f32>(hex & 0xFF) / 255.0f};
}

// One frame of rendering. target is null when there is nothing to draw into
// (e.g. the window is minimized); check has_target() before drawing to it.
struct Frame {
    SDL_GPUCommandBuffer* cmd    = nullptr;
    SDL_GPUTexture*       target = nullptr;
    u32                   width  = 0;
    u32                   height = 0;

    bool has_target() const { return target != nullptr; }
};

SDL_GPUDevice* device();
const char*    backend_name();  // "vulkan", "direct3d12", "metal", ...

// Clears the frame's target to a solid color.
void clear(Frame& frame, Color color);

// A command buffer outside the main loop, with no swapchain target: for
// rendering into textures from tools, tests or loading screens.
// end_offscreen_frame submits it; with wait = true it also blocks until the GPU
// has finished.
Frame begin_offscreen_frame();
void  end_offscreen_frame(Frame& frame, bool wait);

}  // namespace nether::gfx
