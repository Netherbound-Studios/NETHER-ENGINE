// Shader effects on platforms without Direct3D: no DXBC compiler.

#include "effect_internal.h"

namespace nether::gfx::detail {

bool dxbc_compiler_available() { return false; }

bool compile_dxbc(const char*, usize, const char*, const char*, Array<u8>&, char* error, usize error_size) {
    if (error && error_size) SDL_strlcpy(error, "no DXBC compiler on this platform", error_size);
    return false;
}

}  // namespace nether::gfx::detail
