// Windows platform file for shader effects: HLSL -> DXBC (shader model 5.1)
// with d3dcompiler_47.dll, which ships with Windows 10 and later. Loaded on
// first use through SDL; nothing to install or redistribute.

#include "effect_internal.h"

#include "nether/core/log.h"

#include <SDL3/SDL_loadso.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <d3dcompiler.h>

namespace nether::gfx::detail {
namespace {

using D3DCompileFn = HRESULT(WINAPI*)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO*, ID3DInclude*, LPCSTR, LPCSTR, UINT, UINT,
                                      ID3DBlob**, ID3DBlob**);

SDL_SharedObject* g_library = nullptr;
D3DCompileFn      g_compile = nullptr;
bool              g_tried   = false;

bool load() {
    if (g_tried) return g_compile != nullptr;
    g_tried   = true;
    g_library = SDL_LoadObject("d3dcompiler_47.dll");
    if (g_library) g_compile = reinterpret_cast<D3DCompileFn>(SDL_LoadFunction(g_library, "D3DCompile"));
    if (!g_compile) NETHER_WARN("effects: d3dcompiler_47.dll not available: %s", SDL_GetError());
    return g_compile != nullptr;
}

}  // namespace

bool dxbc_compiler_available() { return load(); }

bool compile_dxbc(const char* source, usize size, const char* name, const char* target, Array<u8>& out, char* error,
                  usize error_size) {
    if (!load()) {
        if (error && error_size) SDL_strlcpy(error, "d3dcompiler_47.dll is not available", error_size);
        return false;
    }
    ID3DBlob*              code     = nullptr;
    ID3DBlob*              messages = nullptr;
    const D3D_SHADER_MACRO defines[] = {{"NETHER_SPIRV", "0"}, {nullptr, nullptr}};
    const HRESULT hr = g_compile(source, size, name, defines, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &messages);
    bool ok = SUCCEEDED(hr) && code;
    if (ok) {
        out.resize(static_cast<u32>(code->GetBufferSize()));
        SDL_memcpy(out.data(), code->GetBufferPointer(), out.size());
    } else if (error && error_size) {
        if (messages) {
            SDL_snprintf(error, error_size, "%.*s", static_cast<int>(messages->GetBufferSize()),
                         static_cast<const char*>(messages->GetBufferPointer()));
            // trim the trailing newline(s)
            for (usize n = SDL_strlen(error); n > 0 && (error[n - 1] == '\n' || error[n - 1] == '\r' || error[n - 1] == '\0'); --n) {
                error[n - 1] = '\0';
            }
        } else {
            SDL_snprintf(error, error_size, "D3DCompile failed (0x%08lx)", static_cast<unsigned long>(hr));
        }
    }
    if (code) code->Release();
    if (messages) messages->Release();
    return ok;
}

}  // namespace nether::gfx::detail
