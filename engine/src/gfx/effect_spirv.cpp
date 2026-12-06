// Shader effects for SPIR-V backends (Vulkan): HLSL -> SPIR-V with glslang,
// set up like the build-time compiler (tools/shaderc). glslang is built without
// exceptions or RTTI; it allocates with the C++ heap, outside nether::mem.

#include "effect_internal.h"

#if NETHER_SHADER_EFFECTS

#include <SPIRV/GlslangToSpv.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>

namespace nether::gfx::detail {
namespace {
bool g_initialized = false;
}

bool spirv_compiler_available() { return true; }

bool compile_spirv(const char* source, usize size, const char* name, Array<u8>& out, char* error, usize error_size) {
    if (!g_initialized) {
        glslang::InitializeProcess();
        g_initialized = true;
    }
    const EShLanguage stage    = EShLangFragment;
    const auto        messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl);

    glslang::TShader shader(stage);
    const char*      text   = source;
    const int        length = static_cast<int>(size);
    shader.setStringsWithLengthsAndNames(&text, &length, &name, 1);
    shader.setPreamble("#define NETHER_SPIRV 1\n");
    shader.setEntryPoint("main");
    shader.setSourceEntryPoint("main");
    shader.setEnvInput(glslang::EShSourceHlsl, stage, glslang::EShClientVulkan, 100);
    shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
    shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
    shader.setTextureSamplerTransformMode(EShTexSampTransUpgradeTextureRemoveSampler);

    if (!shader.parse(GetDefaultResources(), 100, false, messages)) {
        if (error && error_size) SDL_strlcpy(error, shader.getInfoLog(), error_size);
        return false;
    }
    glslang::TProgram program;
    program.addShader(&shader);
    if (!program.link(messages)) {
        if (error && error_size) SDL_strlcpy(error, program.getInfoLog(), error_size);
        return false;
    }
    std::vector<unsigned int> spirv;
    glslang::SpvOptions       options;
    glslang::GlslangToSpv(*program.getIntermediate(stage), spirv, &options);
    out.resize(static_cast<u32>(spirv.size() * sizeof(unsigned int)));
    SDL_memcpy(out.data(), spirv.data(), out.size());
    return true;
}

void spirv_compiler_shutdown() {
    if (g_initialized) glslang::FinalizeProcess();
    g_initialized = false;
}

}  // namespace nether::gfx::detail

#else  // built without glslang

namespace nether::gfx::detail {

bool spirv_compiler_available() { return false; }

bool compile_spirv(const char*, usize, const char*, Array<u8>&, char* error, usize error_size) {
    if (error && error_size) SDL_strlcpy(error, "built without NETHER_SHADER_EFFECTS", error_size);
    return false;
}

void spirv_compiler_shutdown() {}

}  // namespace nether::gfx::detail

#endif
