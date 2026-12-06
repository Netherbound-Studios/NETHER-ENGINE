#pragma once

// 2D shader effects: custom pixel shaders for the batch renderer, written in
// HLSL and compiled at runtime (so Lua games can ship them as plain files).
//
// An effect's source defines one function; NETHER supplies the rest:
//
//   float4 effect(float2 uv, float4 color, float2 pixel) {
//       float4 c = tex(uv) * color;          // what the default shader does
//       c.rgb = lerp(c.rgb, 1 - c.rgb, params[0].x);
//       return c;
//   }
//
//   uv          texture coordinate (0..1) of this pixel
//   color       the vertex color (sprite tint, shape color)
//   pixel       this pixel's position in the target, in pixels (0,0 = top-left)
//   tex(uv)     samples the texture being drawn (white for shapes)
//   params[4]   float4 x 4: the 16 numbers given to draw::set_effect
//   time        seconds since startup
//   resolution  the target's size in pixels
//
// Backends: Direct3D 12 compiles with the system's d3dcompiler_47.dll (shader
// model 5.1), Vulkan with glslang (built in when NETHER_SHADER_EFFECTS is on).
// Other backends (Metal, consoles) report effects as unsupported for now.

#include "nether/core/types.h"

namespace nether::gfx {

struct Effect {
    u32 id = 0;  // 0 = none (the default sprite shader)
    bool operator==(const Effect&) const = default;
};

// Whether create_effect can work on this device and build.
bool effects_supported();

// Compiles an effect from HLSL source (size bytes, need not be null-terminated).
// name labels error messages ("glow.hlsl"); line numbers count from the first
// line of source. On failure returns {} and writes the compiler's message into
// error (when given).
Effect create_effect(const char* source, usize size, const char* name, char* error = nullptr, usize error_size = 0);

// Invalid or already destroyed handles are ignored.
void destroy_effect(Effect effect);
bool effect_valid(Effect effect);

}  // namespace nether::gfx
