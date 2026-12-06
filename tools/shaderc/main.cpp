// nether_shaderc: compiles one HLSL shader to SPIR-V, reflects its resource
// counts, and writes a C++ header embedding the SPIR-V plus (optionally) a
// DXIL blob compiled separately by dxc, and (--msl) Metal Shading Language
// translated from the SPIR-V by SPIRV-Cross (engine/src/gfx/msl_from_spirv.h).
//
//   nether_shaderc --stage vert|frag --name sprite_vert [--entry main]
//                [--dxil sprite.vert.dxil] [--msl] [--disasm] --out sprite_vert.h sprite.vert.hlsl
//
// SDL_GPU binding rules (see SDL_CreateGPUShader) for HLSL sources:
//   vertex:   t/s registers in space0, cbuffers (b) in space1
//   fragment: t/s registers in space2, cbuffers (b) in space3
// glslang maps register spaces to descriptor sets and merges each Texture/
// SamplerState pair into one combined image sampler, which is what SDL's Vulkan
// backend expects.

#include <glslang/Include/Types.h>
#include <glslang/Public/ResourceLimits.h>
#include <glslang/Public/ShaderLang.h>
#include <SPIRV/GlslangToSpv.h>
#include <SPIRV/disassemble.h>

#include "msl_from_spirv.h"

#include <cstdio>
#include <exception>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

struct Options {
    std::string stage;
    std::string name;
    std::string entry = "main";
    std::string input;
    std::string output;
    std::string dxil;
    bool        disasm = false;
    bool        msl    = false;
};

struct Counts {
    int samplers         = 0;
    int storage_textures = 0;
    int storage_buffers  = 0;
    int uniform_buffers  = 0;
};

int fail(const std::string& msg) {
    std::fprintf(stderr, "nether_shaderc: error: %s\n", msg.c_str());
    return 1;
}

bool read_file(const std::string& path, std::vector<unsigned char>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

bool parse_args(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a     = argv[i];
        auto              value = [&](std::string& dst) {
            if (i + 1 >= argc) return false;
            dst = argv[++i];
            return true;
        };
        if (a == "--stage") { if (!value(o.stage)) return false; }
        else if (a == "--name") { if (!value(o.name)) return false; }
        else if (a == "--entry") { if (!value(o.entry)) return false; }
        else if (a == "--out") { if (!value(o.output)) return false; }
        else if (a == "--dxil") { if (!value(o.dxil)) return false; }
        else if (a == "--disasm") { o.disasm = true; }
        else if (a == "--msl") { o.msl = true; }
        else if (!a.empty() && a[0] == '-') { return false; }
        else { o.input = a; }
    }
    return !o.stage.empty() && !o.name.empty() && !o.input.empty() && !o.output.empty();
}

Counts reflect(glslang::TProgram& program) {
    Counts c;
    c.uniform_buffers = program.getNumUniformBlocks();
    c.storage_buffers = program.getNumBufferBlocks();
    for (int i = 0; i < program.getNumUniformVariables(); ++i) {
        const glslang::TType* type = program.getUniform(i).getType();
        if (!type || type->getBasicType() != glslang::EbtSampler) continue;
        if (type->getSampler().isImage()) {
            ++c.storage_textures;
        } else {
            ++c.samplers;
        }
    }
    return c;
}

void write_bytes(std::ostream& out, const char* ident, const unsigned char* data, size_t size) {
    out << "inline constexpr unsigned char " << ident << "[] = {";
    for (size_t i = 0; i < size; ++i) {
        if (i % 16 == 0) out << "\n    ";
        out << static_cast<unsigned>(data[i]) << ",";
    }
    out << "\n};\n\n";
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse_args(argc, argv, o)) {
        return fail("usage: nether_shaderc --stage vert|frag --name <ident> [--entry main] "
                    "[--dxil file] [--msl] [--disasm] --out <header> <input.hlsl>");
    }

    EShLanguage stage;
    const char* stage_enum;
    if (o.stage == "vert") {
        stage      = EShLangVertex;
        stage_enum = "nether::gfx::ShaderStage::Vertex";
    } else if (o.stage == "frag") {
        stage      = EShLangFragment;
        stage_enum = "nether::gfx::ShaderStage::Fragment";
    } else {
        return fail("unknown stage '" + o.stage + "' (expected vert or frag)");
    }

    std::vector<unsigned char> source;
    if (!read_file(o.input, source)) return fail("cannot read " + o.input);
    source.push_back('\0');

    glslang::InitializeProcess();

    std::vector<unsigned int> spirv;
    Counts                    counts;
    {
        glslang::TShader shader(stage);
        const char*      text = reinterpret_cast<const char*>(source.data());
        const char*      name = o.input.c_str();
        shader.setStringsWithLengthsAndNames(&text, nullptr, &name, 1);
        shader.setEntryPoint(o.entry.c_str());
        shader.setSourceEntryPoint(o.entry.c_str());
        shader.setEnvInput(glslang::EShSourceHlsl, stage, glslang::EShClientVulkan, 100);
        shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_0);
        shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_0);
        shader.setTextureSamplerTransformMode(EShTexSampTransUpgradeTextureRemoveSampler);

        const auto messages = static_cast<EShMessages>(EShMsgSpvRules | EShMsgVulkanRules | EShMsgReadHlsl);
        if (!shader.parse(GetDefaultResources(), 100, false, messages)) {
            std::fprintf(stderr, "%s\n%s", shader.getInfoLog(), shader.getInfoDebugLog());
            return fail("failed to compile " + o.input);
        }

        glslang::TProgram program;
        program.addShader(&shader);
        if (!program.link(messages)) {
            std::fprintf(stderr, "%s\n%s", program.getInfoLog(), program.getInfoDebugLog());
            return fail("failed to link " + o.input);
        }
        program.buildReflection();
        counts = reflect(program);

        glslang::SpvOptions spv_options;
        spv_options.validate = true;
        glslang::GlslangToSpv(*program.getIntermediate(stage), spirv, &spv_options);

        if (o.disasm) {
            spv::Disassemble(std::cout, spirv);
        }
    }

    glslang::FinalizeProcess();

    nether_msl::Output msl;
    if (o.msl) {
        try {
            msl = nether_msl::spirv_to_msl(spirv.data(), spirv.size(), o.entry.c_str());
        } catch (const std::exception& e) {
            return fail("SPIR-V -> MSL failed for " + o.input + ": " + e.what());
        }
    }

    std::vector<unsigned char> dxil;
    if (!o.dxil.empty() && !read_file(o.dxil, dxil)) return fail("cannot read " + o.dxil);

    std::ostringstream h;
    h << "// Generated by nether_shaderc from " << o.input << ". Do not edit.\n"
      << "#pragma once\n\n"
      << "#include <nether/gfx/shader.h>\n\n"
      << "namespace nether_shaders {\n\n";

    const std::string spirv_ident = o.name + "_spirv";
    const std::string dxil_ident  = o.name + "_dxil";
    const std::string msl_ident   = o.name + "_msl";
    write_bytes(h, spirv_ident.c_str(), reinterpret_cast<const unsigned char*>(spirv.data()),
                spirv.size() * sizeof(unsigned int));
    if (!dxil.empty()) write_bytes(h, dxil_ident.c_str(), dxil.data(), dxil.size());
    if (o.msl) {  // text, NUL-terminated; the size excludes the NUL
        write_bytes(h, msl_ident.c_str(), reinterpret_cast<const unsigned char*>(msl.source.c_str()), msl.source.size() + 1);
    }

    h << "inline constexpr nether::gfx::ShaderCode " << o.name << " = {\n"
      << "    " << stage_enum << ",\n"
      << "    \"" << o.entry << "\",\n"
      << "    " << spirv_ident << ", sizeof(" << spirv_ident << "),\n";
    if (!dxil.empty()) {
        h << "    " << dxil_ident << ", sizeof(" << dxil_ident << "),\n";
    } else {
        h << "    nullptr, 0,\n";
    }
    if (o.msl) {
        h << "    " << msl_ident << ", sizeof(" << msl_ident << ") - 1, \"" << msl.entry << "\",\n";
    } else {
        h << "    nullptr, 0, nullptr,\n";
    }
    h << "    " << counts.samplers << ", " << counts.storage_textures << ", " << counts.storage_buffers
      << ", " << counts.uniform_buffers << ",\n"
      << "};\n\n"
      << "}  // namespace nether_shaders\n";

    std::ofstream out(o.output, std::ios::binary);
    if (!out) return fail("cannot write " + o.output);
    out << h.str();

    std::printf("nether_shaderc: %s (spirv %zu B, dxil %zu B, msl %zu B, samplers %d, uniform buffers %d)\n",
                o.name.c_str(), spirv.size() * sizeof(unsigned int), dxil.size(), msl.source.size(), counts.samplers,
                counts.uniform_buffers);
    return 0;
}
