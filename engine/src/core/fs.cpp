#include "nova/core/fs.h"

#include "nova/core/log.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

namespace nova::fs {
namespace {

constexpr usize kMaxPath = 1024;

char g_root[kMaxPath] = {};
bool g_root_set       = false;

}  // namespace

const char* asset_root() {
    if (!g_root_set) {
        const char* base = SDL_GetBasePath();
        SDL_snprintf(g_root, sizeof(g_root), "%sassets/", base ? base : "");
        g_root_set = true;
    }
    return g_root;
}

void set_asset_root(const char* directory) {
    if (!directory || !*directory) {
        g_root_set = false;  // back to the default
        return;
    }
    const usize len   = SDL_strlen(directory);
    const char  last  = directory[len - 1];
    const bool  slash = last == '/' || last == '\\';
    SDL_snprintf(g_root, sizeof(g_root), "%s%s", directory, slash ? "" : "/");
    g_root_set = true;
}

bool read_file(const char* path, Array<u8>& out) {
    out.clear();
    SDL_IOStream* io = SDL_IOFromFile(path, "rb");
    if (!io) {
        NOVA_ERROR("cannot open '%s': %s", path, SDL_GetError());
        return false;
    }
    const Sint64 size = SDL_GetIOSize(io);
    if (size < 0 || static_cast<u64>(size) > 0xFFFFFFFFull) {
        NOVA_ERROR("cannot size '%s': %s", path, SDL_GetError());
        SDL_CloseIO(io);
        return false;
    }
    out.resize(static_cast<u32>(size));
    const usize read = size > 0 ? SDL_ReadIO(io, out.data(), static_cast<usize>(size)) : 0;
    SDL_CloseIO(io);
    if (read != static_cast<usize>(size)) {
        NOVA_ERROR("short read on '%s'", path);
        out.clear();
        return false;
    }
    return true;
}

bool read_asset(const char* path, Array<u8>& out) {
    char full[kMaxPath];
    SDL_snprintf(full, sizeof(full), "%s%s", asset_root(), path);
    return read_file(full, out);
}

bool asset_exists(const char* path) {
    char full[kMaxPath];
    SDL_snprintf(full, sizeof(full), "%s%s", asset_root(), path);
    SDL_PathInfo info;
    return SDL_GetPathInfo(full, &info) && info.type == SDL_PATHTYPE_FILE;
}

}  // namespace nova::fs
