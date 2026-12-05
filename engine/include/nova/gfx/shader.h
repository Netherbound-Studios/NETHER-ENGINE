#pragma once

// Precompiled shaders. HLSL sources are compiled at build time by
// nova_add_shaders() (cmake/NovaShaders.cmake) into generated headers that
// define a ShaderCode per shader:
//
//   #include "sprite_vert.h"     // generated from sprite.vert.hlsl
//   SDL_GPUShader* vs = gfx::create_shader(nova_shaders::sprite_vert);

#include "nova/core/types.h"

struct SDL_GPUShader;

namespace nova::gfx {

enum class ShaderStage : u8 { Vertex, Fragment };

struct ShaderCode {
    ShaderStage          stage;
    const char*          entry;
    const unsigned char* spirv;
    usize                spirv_size;
    const unsigned char* dxil;  // null when built without dxc
    usize                dxil_size;
    const unsigned char* msl;  // Metal: source text (NUL-terminated), null without NOVA_SHADERS_MSL
    usize                msl_size;
    const char*          msl_entry;  // SPIRV-Cross renames main (reserved in MSL)
    u32                  num_samplers;
    u32                  num_storage_textures;
    u32                  num_storage_buffers;
    u32                  num_uniform_buffers;
};

// Creates the shader in whichever format the GPU device uses. Returns null on
// failure (logged). Release with SDL_ReleaseGPUShader.
SDL_GPUShader* create_shader(const ShaderCode& code);

}  // namespace nova::gfx
