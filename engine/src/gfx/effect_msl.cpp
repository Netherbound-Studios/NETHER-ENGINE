// Shader effects for Metal: the effect's SPIR-V (effect_spirv.cpp) translated to
// MSL by SPIRV-Cross, bound like the build-time shaders (msl_from_spirv.h).
// SPIRV-Cross allocates with the C++ heap, outside nether::mem (like glslang).

#include "effect_internal.h"

#if NETHER_SHADER_EFFECTS && NETHER_SHADERS_MSL

#include "msl_from_spirv.h"

namespace nether::gfx::detail {

bool msl_compiler_available() { return true; }

bool spirv_to_msl(const Array<u8>& spirv, Array<u8>& out, char* entry, usize entry_size) {
    const nether_msl::Output msl =
        nether_msl::spirv_to_msl(reinterpret_cast<const uint32_t*>(spirv.data()), spirv.size() / sizeof(uint32_t));
    out.resize(static_cast<u32>(msl.source.size()));
    SDL_memcpy(out.data(), msl.source.data(), out.size());
    SDL_strlcpy(entry, msl.entry.c_str(), entry_size);
    return true;
}

}  // namespace nether::gfx::detail

#else

namespace nether::gfx::detail {

bool msl_compiler_available() { return false; }

bool spirv_to_msl(const Array<u8>&, Array<u8>&, char*, usize) { return false; }

}  // namespace nether::gfx::detail

#endif
