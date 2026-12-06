#pragma once

// The .pak archive format. Shared by the engine (reader, fs.cpp) and the host
// packer (tools/pak). Plain data only: no engine or STL dependencies.
//
// Layout (all integers little-endian):
//   PakHeader
//   file data, each file 16-byte aligned
//   table of contents at header.toc_offset:
//     PakEntry[entry_count], sorted by path (bytewise), then
//     a blob of NUL-terminated paths ("gfx/ship.png"), indexed by name_offset
//
// Paths use '/' separators, no leading "./" or '/', and are case-sensitive.
// Luau scripts are stored precompiled (bytecode) under their source name.

#include <stdint.h>

namespace nether::pak {

inline constexpr char     kMagic[4] = {'N', 'T', 'P', 'K'};
inline constexpr uint32_t kVersion  = 1;
inline constexpr uint32_t kAlign    = 16;

struct PakHeader {
    char     magic[4];
    uint32_t version;
    uint32_t entry_count;
    uint32_t reserved;
    uint64_t toc_offset;  // from the start of the file
    uint64_t toc_size;    // entries + path blob, in bytes
};
static_assert(sizeof(PakHeader) == 32, "PakHeader layout");

struct PakEntry {
    uint64_t offset;       // from the start of the file
    uint64_t size;
    uint32_t name_offset;  // into the path blob
    uint32_t name_length;  // without the terminator
};
static_assert(sizeof(PakEntry) == 24, "PakEntry layout");

}  // namespace nether::pak
