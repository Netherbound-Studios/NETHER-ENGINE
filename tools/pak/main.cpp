// nether_pak: packs a folder into a .pak archive (format: engine/src/core/pak_format.h).
//
//   nether_pak <input folder> <output.pak> [--compile-luau] [--exclude <glob suffix>]...
//
// --compile-luau  stores .luau/.lua files as Luau bytecode (same name), so a
//                 shipped game loads faster and doesn't ship its source.
//                 A script that fails to compile fails the pack.
// --exclude       skips files whose path ends with the given text (e.g. ".psd").
//
// Output is deterministic (sorted paths, no timestamps), so unchanged input
// gives a byte-identical pak.

#include "pak_format.h"

#include <luacode.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct File {
    std::string          name;  // pak path, '/' separators
    std::vector<uint8_t> data;
};

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool read_all(const fs::path& path, std::vector<uint8_t>& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    in.seekg(0, std::ios::end);
    out.resize(static_cast<size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(in) || out.empty();
}

// Returns false with a message on a compile error.
bool compile_luau(File& f, std::string& error) {
    size_t                 offset = 0;
    const std::vector<uint8_t>& src = f.data;
    if (src.size() >= 3 && src[0] == 0xEF && src[1] == 0xBB && src[2] == 0xBF) offset = 3;  // UTF-8 BOM

    lua_CompileOptions options = {};
    options.optimizationLevel  = 1;
    options.debugLevel         = 1;  // line info for error tracebacks
    size_t size                = 0;
    char*  bytecode = luau_compile(reinterpret_cast<const char*>(src.data() + offset), src.size() - offset, &options, &size);
    if (!bytecode) {
        error = "out of memory";
        return false;
    }
    if (size == 0 || bytecode[0] == 0) {
        error.assign(bytecode + (size > 0 ? 1 : 0), size > 0 ? size - 1 : 0);
        std::free(bytecode);
        return false;
    }
    // Same format as nether::lua::compile(): ESC "Luau" signature, then Luau bytecode.
    static const char kSignature[] = "\x1b" "Luau";
    f.data.assign(kSignature, kSignature + sizeof(kSignature) - 1);
    f.data.insert(f.data.end(), bytecode, bytecode + size);
    std::free(bytecode);
    return true;
}

int usage() {
    std::fprintf(stderr, "usage: nether_pak <input folder> <output.pak> [--compile-luau] [--exclude <suffix>]...\n");
    return 2;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) return usage();
    const fs::path           input  = argv[1];
    const fs::path           output = argv[2];
    bool                     compile = false;
    std::vector<std::string> excludes;
    for (int i = 3; i < argc; ++i) {
        if (std::strcmp(argv[i], "--compile-luau") == 0) {
            compile = true;
        } else if (std::strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
            excludes.emplace_back(argv[++i]);
        } else {
            return usage();
        }
    }

    std::error_code ec;
    if (!fs::is_directory(input, ec)) {
        std::fprintf(stderr, "nether_pak: '%s' is not a folder\n", input.string().c_str());
        return 1;
    }

    std::vector<File> files;
    for (auto it = fs::recursive_directory_iterator(input, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file()) continue;
        File        f;
        const std::u8string rel = fs::relative(it->path(), input).generic_u8string();
        f.name.assign(reinterpret_cast<const char*>(rel.data()), rel.size());  // UTF-8 bytes
        bool skip = f.name.empty() || f.name[0] == '.';  // .git, .DS_Store, editor files
        for (const std::string& e : excludes) skip = skip || ends_with(f.name, e);
        if (skip) continue;
        if (!read_all(it->path(), f.data)) {
            std::fprintf(stderr, "nether_pak: cannot read '%s'\n", it->path().string().c_str());
            return 1;
        }
        files.push_back(std::move(f));
    }
    if (ec) {
        std::fprintf(stderr, "nether_pak: %s\n", ec.message().c_str());
        return 1;
    }
    std::sort(files.begin(), files.end(), [](const File& a, const File& b) { return a.name < b.name; });

    size_t compiled = 0;
    if (compile) {
        for (File& f : files) {
            if (!ends_with(f.name, ".luau") && !ends_with(f.name, ".lua")) continue;
            std::string error;
            if (!compile_luau(f, error)) {
                std::fprintf(stderr, "%s/%s%s\n", input.generic_string().c_str(), f.name.c_str(), error.c_str());
                return 1;
            }
            ++compiled;
        }
    }

    // Layout: header, aligned file data, entries, names.
    auto align = [](uint64_t v) { return (v + nether::pak::kAlign - 1) / nether::pak::kAlign * nether::pak::kAlign; };
    std::vector<nether::pak::PakEntry> entries(files.size());
    std::string                      names;
    uint64_t                         cursor = align(sizeof(nether::pak::PakHeader));
    for (size_t i = 0; i < files.size(); ++i) {
        entries[i].offset      = cursor;
        entries[i].size        = files[i].data.size();
        entries[i].name_offset = static_cast<uint32_t>(names.size());
        entries[i].name_length = static_cast<uint32_t>(files[i].name.size());
        names += files[i].name;
        names.push_back('\0');
        cursor = align(cursor + files[i].data.size());
    }

    nether::pak::PakHeader header = {};
    std::memcpy(header.magic, nether::pak::kMagic, 4);
    header.version     = nether::pak::kVersion;
    header.entry_count = static_cast<uint32_t>(files.size());
    header.toc_offset  = cursor;
    header.toc_size    = entries.size() * sizeof(nether::pak::PakEntry) + names.size();

    fs::create_directories(output.parent_path(), ec);
    std::ofstream out(output, std::ios::binary | std::ios::trunc);
    if (!out) {
        std::fprintf(stderr, "nether_pak: cannot write '%s'\n", output.string().c_str());
        return 1;
    }
    const char zeros[nether::pak::kAlign] = {};
    auto       pad_to = [&](uint64_t target) {
        const uint64_t at = static_cast<uint64_t>(out.tellp());
        out.write(zeros, static_cast<std::streamsize>(target - at));
    };
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    for (size_t i = 0; i < files.size(); ++i) {
        pad_to(entries[i].offset);
        out.write(reinterpret_cast<const char*>(files[i].data.data()), static_cast<std::streamsize>(files[i].data.size()));
    }
    pad_to(header.toc_offset);
    out.write(reinterpret_cast<const char*>(entries.data()), static_cast<std::streamsize>(entries.size() * sizeof(entries[0])));
    out.write(names.data(), static_cast<std::streamsize>(names.size()));
    if (!out) {
        std::fprintf(stderr, "nether_pak: write failed for '%s'\n", output.string().c_str());
        return 1;
    }
    std::printf("nether_pak: %zu files (%zu scripts compiled), %llu bytes -> %s\n", files.size(), compiled,
                static_cast<unsigned long long>(header.toc_offset + header.toc_size), output.string().c_str());
    return 0;
}
