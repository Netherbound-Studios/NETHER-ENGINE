#include "effect_internal.h"
#include "gfx_internal.h"

#include "nether/core/log.h"
#include "nether/gfx/shader.h"

namespace nether::gfx {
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

// Shader formats this build can supply (see cmake/NetherShaders.cmake).
SDL_GPUShaderFormat supported_shader_formats() {
    SDL_GPUShaderFormat formats = SDL_GPU_SHADERFORMAT_SPIRV;
#if NETHER_SHADERS_MSL
    formats |= SDL_GPU_SHADERFORMAT_MSL;  // Metal (MSL translated from the SPIR-V)
#endif
#if NETHER_SHADERS_DXIL
    formats |= SDL_GPU_SHADERFORMAT_DXIL;
#ifdef _WIN32
    // shader effects, compiled at runtime (effect_dxbc_win32.cpp). Only with
    // DXIL: the engine's own shaders have no DXBC build.
    formats |= SDL_GPU_SHADERFORMAT_DXBC;
#endif
#endif
    return formats;
}

}  // namespace

SDL_GPUDevice* device() { return g_device; }

const char* backend_name() { return g_device ? SDL_GetGPUDeviceDriver(g_device) : "none"; }

void clear(Frame& frame, Color color) {
    if (!frame.has_target()) {
        return;
    }
    SDL_GPUColorTargetInfo target = {};
    target.texture                = frame.target;
    target.clear_color            = {color.r, color.g, color.b, color.a};
    target.load_op                = SDL_GPU_LOADOP_CLEAR;
    target.store_op               = SDL_GPU_STOREOP_STORE;

    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(frame.cmd, &target, 1, nullptr);
    SDL_EndGPURenderPass(pass);
}

Frame begin_offscreen_frame() {
    Frame frame;
    frame.cmd = SDL_AcquireGPUCommandBuffer(g_device);
    if (!frame.cmd) {
        NETHER_ERROR("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
    }
    return frame;
}

void end_offscreen_frame(Frame& frame, bool wait) {
    if (!frame.cmd) {
        return;
    }
    if (wait) {
        SDL_GPUFence* fence = SDL_SubmitGPUCommandBufferAndAcquireFence(frame.cmd);
        if (fence) {
            SDL_WaitForGPUFences(g_device, true, &fence, 1);
            SDL_ReleaseGPUFence(g_device, fence);
        }
    } else {
        SDL_SubmitGPUCommandBuffer(frame.cmd);
    }
    frame = {};
}

SDL_GPUShader* create_shader(const ShaderCode& code) {
    const SDL_GPUShaderFormat available = SDL_GetGPUShaderFormats(g_device);

    SDL_GPUShaderCreateInfo info = {};
    if ((available & SDL_GPU_SHADERFORMAT_DXIL) && code.dxil) {
        info.format    = SDL_GPU_SHADERFORMAT_DXIL;
        info.code      = code.dxil;
        info.code_size = code.dxil_size;
    } else if ((available & SDL_GPU_SHADERFORMAT_SPIRV) && code.spirv) {
        info.format    = SDL_GPU_SHADERFORMAT_SPIRV;
        info.code      = code.spirv;
        info.code_size = code.spirv_size;
    } else if ((available & SDL_GPU_SHADERFORMAT_MSL) && code.msl) {
        info.format    = SDL_GPU_SHADERFORMAT_MSL;
        info.code      = code.msl;
        info.code_size = code.msl_size;
    } else {
        NETHER_ERROR("create_shader: no shader code for backend %s", backend_name());
        return nullptr;
    }
    info.entrypoint           = info.format == SDL_GPU_SHADERFORMAT_MSL ? code.msl_entry : code.entry;
    info.stage                = code.stage == ShaderStage::Vertex ? SDL_GPU_SHADERSTAGE_VERTEX : SDL_GPU_SHADERSTAGE_FRAGMENT;
    info.num_samplers         = code.num_samplers;
    info.num_storage_textures = code.num_storage_textures;
    info.num_storage_buffers  = code.num_storage_buffers;
    info.num_uniform_buffers  = code.num_uniform_buffers;

    SDL_GPUShader* shader = SDL_CreateGPUShader(g_device, &info);
    if (!shader) {
        NETHER_ERROR("SDL_CreateGPUShader failed: %s", SDL_GetError());
    }
    return shader;
}

namespace detail {

bool init(SDL_Window* window, bool vsync) {
#if NETHER_DEBUG
    const bool debug_mode = true;
#else
    const bool debug_mode = false;
#endif
    g_device = SDL_CreateGPUDevice(supported_shader_formats(), debug_mode, nullptr);
    if (!g_device) {
        NETHER_ERROR("SDL_CreateGPUDevice failed: %s", SDL_GetError());
        return false;
    }

    if (window) {
        if (!SDL_ClaimWindowForGPUDevice(g_device, window)) {
            NETHER_ERROR("SDL_ClaimWindowForGPUDevice failed: %s", SDL_GetError());
            SDL_DestroyGPUDevice(g_device);
            g_device = nullptr;
            return false;
        }
        g_window = window;
        if (!SDL_SetGPUSwapchainParameters(g_device, g_window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR,
                                           pick_present_mode(vsync))) {
            NETHER_WARN("SDL_SetGPUSwapchainParameters failed: %s", SDL_GetError());
        }
    }

    NETHER_INFO("GPU backend: %s%s", backend_name(), debug_mode ? " (debug)" : "");

    if (!textures_init() || !draw::detail::init() || !fonts_init()) {
        shutdown();
        return false;
    }
    return true;
}

void shutdown() {
    if (!g_device) {
        return;
    }
    SDL_WaitForGPUIdle(g_device);
    fonts_shutdown();
    draw::detail::shutdown();
    effects_shutdown();  // after draw: its pipelines use the effect shaders
    textures_shutdown();
    if (g_window) {
        SDL_ReleaseWindowFromGPUDevice(g_device, g_window);
        g_window = nullptr;
    }
    SDL_DestroyGPUDevice(g_device);
    g_device = nullptr;
}

bool begin_frame(Frame& frame) {
    frame     = {};
    frame.cmd = SDL_AcquireGPUCommandBuffer(g_device);
    if (!frame.cmd) {
        NETHER_ERROR("SDL_AcquireGPUCommandBuffer failed: %s", SDL_GetError());
        return false;
    }
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(frame.cmd, g_window, &frame.target, &frame.width,
                                               &frame.height)) {
        NETHER_ERROR("SDL_WaitAndAcquireGPUSwapchainTexture failed: %s", SDL_GetError());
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

SDL_GPUTextureFormat swapchain_format() {
    return g_window ? SDL_GetGPUSwapchainTextureFormat(g_device, g_window) : SDL_GPU_TEXTUREFORMAT_INVALID;
}

}  // namespace detail
}  // namespace nether::gfx
