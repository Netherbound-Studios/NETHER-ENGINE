#pragma once

// Graphics, built on SDL_GPU (Vulkan / D3D12 / Metal on PC and Apple; the
// console backends come from SDL's NDA ports). Games can use the SDL_GPU API
// directly through device() and Frame for anything the engine doesn't wrap yet.

#include "nova/core/types.h"

struct SDL_GPUDevice;
struct SDL_GPUCommandBuffer;
struct SDL_GPUTexture;

namespace nova::gfx {

struct Color {
    f32 r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

// One frame of rendering. target is null when there is nothing to draw into
// (e.g. the window is minimized); check has_target() before drawing.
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

}  // namespace nova::gfx
