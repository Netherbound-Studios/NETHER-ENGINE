#include "gfx_internal.h"

#include "nova/core/log.h"

#include <SDL3/SDL_gpu.h>

namespace nova::gfx {
namespace {

SDL_GPUDevice* g_device = nullptr;
SDL_Window*    g_window = nullptr;

SDL_GPUPresentMode pick_present_mode(bool vsync) {
    if (vsync) {
        return SDL_GPU_PRESENTMODE_VSYNC;  // always supported
    }
    if (SDL_WindowSupportsGPUPresentMode(g_device, g_window, SDL_GPU_PRESENTMODE_MAILBOX)) {
        return SDL_GPU_PRESENTMODE_MAILBOX;
    }
    if (SDL_WindowSupportsGPUPresentMode(g_device, g_window, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
        return SDL_GPU_PRESENTMODE_IMMEDIATE;
    }
    return SDL_GPU_PRESENTMODE_VSYNC;
}

}  // namespace

SDL_GPUDevice* device() { return g_device; }

const char* backend_name() { return g_device ? SDL_GetGPUDeviceDriver(g_device) : "none"; }

void clear(Frame& frame, Color color) {
    if (!frame.has_target()) {
        return;
    }
    SDL_GPUColorTargetInfo target = {};
    target.texture     = frame.target;
    target.clear_color = {color.r, color.g, color.b, color.a};
    target.load_op     = SDL_GPU_LOADOP_CLEAR;
    target.store_op    = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(frame.cmd, &target, 1, nullptr);
    SDL_EndGPURenderPass(pass);
}

namespace detail {

bool init(SDL_Window* window, bool vsync) {
#if NOVA_DEBUG
    const bool debug_mode = true;
#else
    const bool debug_mode = false;
#endif
    // Shader formats we will ship: SPIR-V (Vulkan), DXIL (D3D12), MSL (Metal).
    const SDL_GPUShaderFormat formats =
        SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_DXIL | SDL_GPU_SHADERFORMAT_MSL;

    g_device = SDL_CreateGPUDevice(formats, debug_mode, nullptr);
    if (!g_device) {
        NOVA_ERROR("SDL_CreateGPUDevice failed: %s", SDL_GetError());
        return false;
    }
    if (!SDL_ClaimWindowForGPUDevice(g_device, window)) {
        NOVA_ERROR("SDL_ClaimWindowForGPUDevice failed: %s", SDL_GetError());
        SDL_DestroyGPUDevice(g_device);
        g_device = nullptr;
        return false;
    }
    g_window = window;

    if (!SDL_SetGPUSwapchainParameters(g_device, g_window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                       pick_present_mode(vsync))) {
        NOVA_WARN("SDL_SetGPUSwapchainParameters failed: %s", SDL_GetError());
    }

    NOVA_INFO("GPU backend: %s%s", backend_name(), debug_mode ? " (debug)" : "");
    return true;
}

void shutdown() {
    if (!g_device) {
        return;
    }
    SDL_WaitForGPUIdle(g_device);
    if (g_window) {
        SDL_ReleaseWindowFromGPUDevice(g_device, g_window);
        g_window = nullptr;
    }
    SDL_DestroyGPUDevice(g_device);
    g_device = nullptr;
}

bool begin_frame(Frame& frame) {
    frame = {};
    frame.cmd = SDL_AcquireGPUCommandBuffer(g_device);
    if (!frame.cmd) {
        NOVA_ERROR("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
        return false;
    }
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(frame.cmd, g_window, &frame.target, &frame.width,
                                               &frame.height)) {
        NOVA_ERROR("SDL_WaitAndAcquireGPUSwapchainTexture failed: %s", SDL_GetError());
        SDL_CancelGPUCommandBuffer(frame.cmd);
        frame = {};
        return false;
    }
    return true;
}

void end_frame(Frame& frame) {
    if (frame.cmd) {
        SDL_SubmitGPUCommandBuffer(frame.cmd);
    }
    frame = {};
}

}  // namespace detail
}  // namespace nova::gfx
