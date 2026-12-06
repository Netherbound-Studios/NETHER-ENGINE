// 2D shader effects (effect.h): wraps the game's effect() function in NETHER's
// fragment shader and compiles it for the device's backend.

#include "effect_internal.h"

#include "nether/core/array.h"
#include "nether/core/log.h"
#include "nether/gfx/effect.h"
#include "nether/gfx/shader.h"

namespace nether::gfx {
namespace {

// Handle layout like textures: low 16 bits = slot index + 1, high 16 = generation.
struct Slot {
    SDL_GPUShader* fs         = nullptr;
    u16            generation = 1;
    bool           used       = false;
};

struct State {
    Array<Slot>    slots;
    Array<u32>     free;
    SDL_GPUShader* dxbc_vs = nullptr;  // D3D12: the sprite vertex shader as DXBC (pipelines can't mix DXIL and DXBC)
    bool           dxbc_vs_tried = false;
};
State g;

// Everything around the game's code. NETHER_LOC is the SPIR-V input location
// (fxc rejects [[vk::...]] attributes). The cbuffer layout matches EffectUniforms.
constexpr const char* kPrelude = R"HLSL(
#if NETHER_SPIRV
#define NETHER_LOC(n) [[vk::location(n)]]
#else
#define NETHER_LOC(n)
#endif
Texture2D<float4> nether_texture : register(t0, space2);
SamplerState      nether_sampler : register(s0, space2);
cbuffer NetherEffect : register(b0, space3) {
    float4 params[4];
    float  time;
    float3 nether_pad0;
    float2 resolution;
    float2 nether_pad1;
};
float4 tex(float2 uv) { return nether_texture.Sample(nether_sampler, uv); }
#line 1
)HLSL";

constexpr const char* kEpilogue = R"HLSL(
struct NetherFragmentInput {
    NETHER_LOC(0) float2 uv    : TEXCOORD0;
    NETHER_LOC(1) float4 color : TEXCOORD1;
    float4 position          : SV_Position;
};
float4 main(NetherFragmentInput i) : SV_Target0 {
    return effect(i.uv, i.color, i.position.xy);
}
)HLSL";

// engine/shaders/sprite.vert.hlsl without the SPIR-V attributes, for DXBC.
constexpr const char* kSpriteVertexDxbc = R"HLSL(
cbuffer Uniforms : register(b0, space1) {
    column_major float4x4 view_proj;
};
struct Input {
    float2 position : TEXCOORD0;
    float2 uv       : TEXCOORD1;
    float4 color    : TEXCOORD2;
};
struct Output {
    float2 uv       : TEXCOORD0;
    float4 color    : TEXCOORD1;
    float4 position : SV_Position;
};
Output main(Input input) {
    Output output;
    output.position = mul(view_proj, float4(input.position, 0.0, 1.0));
    output.uv       = input.uv;
    output.color    = input.color;
    return output;
}
)HLSL";

enum class Backend { None, Dxbc, Spirv, Msl };

Backend backend() {
    SDL_GPUDevice* dev = device();
    if (!dev) return Backend::None;
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(dev);
    if ((formats & SDL_GPU_SHADERFORMAT_DXBC) && detail::dxbc_compiler_available()) return Backend::Dxbc;
    if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) && detail::spirv_compiler_available()) return Backend::Spirv;
    if ((formats & SDL_GPU_SHADERFORMAT_MSL) && detail::spirv_compiler_available() && detail::msl_compiler_available()) {
        return Backend::Msl;  // HLSL -> SPIR-V -> MSL
    }
    return Backend::None;
}

void write_error(char* error, usize size, const char* text) {
    if (error && size) SDL_strlcpy(error, text, size);
}

// Compiler messages as the game sees its file: drops what precedes the file
// name on each line (d3dcompiler prefixes the working directory), blank lines
// and trailing whitespace.
void tidy_error(char* error, usize size, const char* name) {
    if (!error || !size) return;
    const usize name_len = SDL_strlen(name);
    usize       out      = 0;
    for (char* line = error; *line;) {
        char*       end  = SDL_strchr(line, '\n');
        const usize len  = end ? static_cast<usize>(end - line) : SDL_strlen(line);
        char*       from = line;
        for (char* p = line; name_len && p + name_len <= line + len; ++p) {
            if (SDL_strncmp(p, name, name_len) == 0 && p > line && (p[-1] == '\\' || p[-1] == '/')) {
                from = p;
                break;
            }
        }
        usize keep = len - static_cast<usize>(from - line);
        while (keep > 0 && (from[keep - 1] == ' ' || from[keep - 1] == '\r' || from[keep - 1] == '\t')) --keep;
        if (keep > 0) {
            if (out > 0) error[out++] = '\n';
            SDL_memmove(error + out, from, keep);  // out never passes from: lines only shrink
            out += keep;
        }
        line += len + (end ? 1 : 0);
    }
    error[out < size ? out : size - 1] = '\0';
}

SDL_GPUShader* create(SDL_GPUShaderFormat format, SDL_GPUShaderStage stage, const Array<u8>& code, u32 samplers, u32 uniforms,
                      const char* entry = "main") {
    SDL_GPUShaderCreateInfo info = {};
    info.format                  = format;
    info.code                    = code.data();
    info.code_size               = code.size();
    info.entrypoint              = entry;
    info.stage                   = stage;
    info.num_samplers            = samplers;
    info.num_uniform_buffers     = uniforms;
    SDL_GPUShader* shader        = SDL_CreateGPUShader(device(), &info);
    if (!shader) NETHER_ERROR("SDL_CreateGPUShader (effect) failed: %s", SDL_GetError());
    return shader;
}

Slot* slot_of(Effect effect) {
    const u32 index = effect.id & 0xFFFF;
    if (index == 0 || index > g.slots.size()) return nullptr;
    Slot& s = g.slots[index - 1];
    if (!s.used || s.generation != (effect.id >> 16)) return nullptr;
    return &s;
}

}  // namespace

bool effects_supported() { return backend() != Backend::None; }

Effect create_effect(const char* source, usize size, const char* name, char* error, usize error_size) {
    write_error(error, error_size, "");
    const Backend b = backend();
    if (b == Backend::None) {
        write_error(error, error_size, "shader effects are not supported on this GPU backend");
        return {};
    }
    if (!source) size = 0;
    if (!name) name = "effect";

    Array<char> text;
    const usize prelude = SDL_strlen(kPrelude), epilogue = SDL_strlen(kEpilogue);
    text.resize(static_cast<u32>(prelude + size + epilogue + 1));
    SDL_memcpy(text.data(), kPrelude, prelude);
    if (size) SDL_memcpy(text.data() + prelude, source, size);
    SDL_memcpy(text.data() + prelude + size, kEpilogue, epilogue);
    text[text.size() - 1] = '\0';
    const usize length    = text.size() - 1;

    Array<u8>      code;
    SDL_GPUShader* fs = nullptr;
    if (b == Backend::Dxbc) {
        if (!g.dxbc_vs_tried) {  // once: shared by every effect
            g.dxbc_vs_tried = true;
            char      vs_error[512];
            Array<u8> vs_code;
            if (detail::compile_dxbc(kSpriteVertexDxbc, SDL_strlen(kSpriteVertexDxbc), "nether_sprite_vs", "vs_5_1", vs_code, vs_error,
                                     sizeof(vs_error))) {
                g.dxbc_vs = create(SDL_GPU_SHADERFORMAT_DXBC, SDL_GPU_SHADERSTAGE_VERTEX, vs_code, 0, 1);
            } else {
                NETHER_ERROR("effects: sprite vertex shader: %s", vs_error);
            }
        }
        if (!g.dxbc_vs) {
            write_error(error, error_size, "shader effects: cannot build the vertex shader (see the log)");
            return {};
        }
        if (!detail::compile_dxbc(text.data(), length, name, "ps_5_1", code, error, error_size)) {
            tidy_error(error, error_size, name);
            return {};
        }
        fs = create(SDL_GPU_SHADERFORMAT_DXBC, SDL_GPU_SHADERSTAGE_FRAGMENT, code, 1, 1);
    } else {
        if (!detail::compile_spirv(text.data(), length, name, code, error, error_size)) {
            tidy_error(error, error_size, name);
            return {};
        }
        if (b == Backend::Msl) {
            Array<u8> msl;
            char      entry[64];
            if (!detail::spirv_to_msl(code, msl, entry, sizeof(entry))) {
                write_error(error, error_size, "SPIR-V -> MSL translation failed");
                return {};
            }
            fs = create(SDL_GPU_SHADERFORMAT_MSL, SDL_GPU_SHADERSTAGE_FRAGMENT, msl, 1, 1, entry);
        } else {
            fs = create(SDL_GPU_SHADERFORMAT_SPIRV, SDL_GPU_SHADERSTAGE_FRAGMENT, code, 1, 1);
        }
    }
    if (!fs) {
        write_error(error, error_size, "the GPU rejected the compiled shader (see the log)");
        return {};
    }

    u32 index;
    if (!g.free.empty()) {
        index = g.free.back();
        g.free.pop();
    } else {
        if (g.slots.size() >= 0xFFFF) {
            SDL_ReleaseGPUShader(device(), fs);
            write_error(error, error_size, "too many shader effects");
            return {};
        }
        index = g.slots.size();
        g.slots.push({});
    }
    Slot& s = g.slots[index];
    s.fs    = fs;
    s.used  = true;
    return {(static_cast<u32>(s.generation) << 16) | (index + 1)};
}

void destroy_effect(Effect effect) {
    Slot* s = slot_of(effect);
    if (!s) return;
    draw::detail::forget_effect(effect.id);  // its pipelines
    SDL_ReleaseGPUShader(device(), s->fs);
    s->fs         = nullptr;
    s->used       = false;
    s->generation = static_cast<u16>(s->generation == 0xFFFF ? 1 : s->generation + 1);
    g.free.push((effect.id & 0xFFFF) - 1);
}

bool effect_valid(Effect effect) { return slot_of(effect) != nullptr; }

namespace detail {

bool effect_shaders(Effect effect, SDL_GPUShader*& vs, SDL_GPUShader*& fs) {
    const Slot* s = slot_of(effect);
    if (!s) return false;
    vs = g.dxbc_vs;  // null on SPIR-V/MSL: the engine's sprite vertex shader fits as is
    fs = s->fs;
    return true;
}

void effects_shutdown() {
    SDL_GPUDevice* dev = device();
    for (Slot& s : g.slots) {
        if (s.used && s.fs) SDL_ReleaseGPUShader(dev, s.fs);
    }
    if (g.dxbc_vs) SDL_ReleaseGPUShader(dev, g.dxbc_vs);
    g.slots.reset();
    g.free.reset();
    g             = State();
    spirv_compiler_shutdown();
}

}  // namespace detail
}  // namespace nether::gfx
