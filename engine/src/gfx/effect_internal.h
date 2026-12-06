#pragma once

// Engine-internal side of shader effects (effect.h).

#include "gfx_internal.h"
#include "nether/core/array.h"
#include "nether/gfx/effect.h"

namespace nether::gfx::detail {

// effect.cpp. vs is null when the engine's sprite vertex shader fits (SPIR-V).
bool effect_shaders(Effect effect, SDL_GPUShader*& vs, SDL_GPUShader*& fs);
void effects_shutdown();

// effect_dxbc_win32.cpp (Windows) or effect_dxbc_none.cpp: HLSL -> DXBC with
// the system's d3dcompiler_47.dll. target: "vs_5_1" / "ps_5_1". Entry: main.
bool dxbc_compiler_available();
bool compile_dxbc(const char* source, usize size, const char* name, const char* target, Array<u8>& out, char* error,
                  usize error_size);

// effect_spirv.cpp: HLSL fragment shader -> SPIR-V with glslang (when built
// with NETHER_SHADER_EFFECTS). Entry: main. Defines NETHER_SPIRV=1.
bool spirv_compiler_available();
bool compile_spirv(const char* source, usize size, const char* name, Array<u8>& out, char* error, usize error_size);
void spirv_compiler_shutdown();

// effect_msl.cpp: SPIR-V from compile_spirv -> MSL source for Metal, with
// SPIRV-Cross (when built with NETHER_SHADER_EFFECTS and NETHER_SHADERS_MSL).
// entry receives the MSL entry point name.
bool msl_compiler_available();
bool spirv_to_msl(const Array<u8>& spirv, Array<u8>& out, char* entry, usize entry_size);

}  // namespace nether::gfx::detail

namespace nether::draw::detail {

// draw.cpp: releases the pipelines built for an effect being destroyed.
void forget_effect(u32 effect_id);

}  // namespace nether::draw::detail
