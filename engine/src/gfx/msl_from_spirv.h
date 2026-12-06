#pragma once

// SPIR-V -> MSL (Metal Shading Language) with SPIRV-Cross, laid out for SDL_GPU's
// Metal backend. Shared by nether_shaderc (engine/game shaders at build time) and
// effect_msl.cpp (shader effects at runtime) so both bind resources the same way.
//
// SDL_CreateGPUShader's MSL rules:
//   [[texture(n)]]  sampled textures, then storage textures
//   [[sampler(n)]]  the sampler of sampled texture n
//   [[buffer(n)]]   uniform buffers, then storage buffers (vertex buffers start at
//                   14 and come in through [[stage_in]])
// Our HLSL puts each kind in its own register space (see nether_shaderc), so within
// a kind the order is the binding (register) number.
//
// SPIRV-Cross reports errors with exceptions; the engine builds it with
// SPIRV_CROSS_EXCEPTIONS_TO_ASSERTIONS, so only feed it SPIR-V that glslang made.

#include <spirv_msl.hpp>

#include <algorithm>
#include <cstdint>
#include <string>

namespace nether_msl {

struct Output {
    std::string source;
    std::string entry;  // SPIRV-Cross renames `main` (reserved in MSL), usually to main0
};

template <typename List>  // SPIRV-Cross's SmallVector<Resource>
void sort_by_binding(spirv_cross::Compiler& c, List& list) {
    std::sort(list.begin(), list.end(), [&](const spirv_cross::Resource& a, const spirv_cross::Resource& b) {
        const uint32_t sa = c.get_decoration(a.id, spv::DecorationDescriptorSet);
        const uint32_t sb = c.get_decoration(b.id, spv::DecorationDescriptorSet);
        if (sa != sb) return sa < sb;
        return c.get_decoration(a.id, spv::DecorationBinding) < c.get_decoration(b.id, spv::DecorationBinding);
    });
}

inline Output spirv_to_msl(const uint32_t* words, size_t word_count, const char* entry = "main") {
    spirv_cross::CompilerMSL msl(words, word_count);

    spirv_cross::CompilerMSL::Options options;
    options.set_msl_version(2, 1);  // macOS 10.14+ / iOS 12+, below SDL_GPU's own minimum
    msl.set_msl_options(options);

    const spv::ExecutionModel model = msl.get_execution_model();
    spirv_cross::ShaderResources res = msl.get_shader_resources();

    auto bind = [&](const spirv_cross::Resource& r, uint32_t buffer, uint32_t texture, uint32_t sampler) {
        spirv_cross::MSLResourceBinding b;
        b.stage       = model;
        b.desc_set    = msl.get_decoration(r.id, spv::DecorationDescriptorSet);
        b.binding     = msl.get_decoration(r.id, spv::DecorationBinding);
        b.count       = 1;
        b.msl_buffer  = buffer;
        b.msl_texture = texture;
        b.msl_sampler = sampler;
        msl.add_msl_resource_binding(b);
    };

    uint32_t texture = 0;
    sort_by_binding(msl, res.sampled_images);
    for (const auto& r : res.sampled_images) {
        bind(r, 0, texture, texture);
        ++texture;
    }
    sort_by_binding(msl, res.storage_images);
    for (const auto& r : res.storage_images) bind(r, 0, texture++, 0);

    uint32_t buffer = 0;
    sort_by_binding(msl, res.uniform_buffers);
    for (const auto& r : res.uniform_buffers) bind(r, buffer++, 0, 0);
    sort_by_binding(msl, res.storage_buffers);
    for (const auto& r : res.storage_buffers) bind(r, buffer++, 0, 0);

    Output out;
    out.source = msl.compile();
    out.entry  = msl.get_cleansed_entry_point_name(entry, model);
    return out;
}

}  // namespace nether_msl
