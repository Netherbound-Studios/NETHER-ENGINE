#include "nether/core/save.h"

#include "nether/core/log.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_storage.h>
#include <SDL3/SDL_timer.h>

namespace nether::save {
namespace {

char g_org[128]      = "NETHER";
char g_identity[128] = "game";
char g_folder[1024]  = {};

// Opens user storage and waits until it's ready (immediate on PC).
SDL_Storage* open_storage() {
    SDL_Storage* s = SDL_OpenUserStorage(g_org, g_identity, 0);
    if (!s) {
        NETHER_ERROR("save: cannot open user storage: %s", SDL_GetError());
        return nullptr;
    }
    for (int i = 0; i < 5000 && !SDL_StorageReady(s); ++i) SDL_Delay(1);
    if (!SDL_StorageReady(s)) {
        NETHER_ERROR("save: user storage not ready");
        SDL_CloseStorage(s);
        return nullptr;
    }
    return s;
}

bool valid_name(const char* name) {
    if (!name || !*name || name[0] == '/' || name[0] == '\\') return false;
    return SDL_strstr(name, "..") == nullptr;
}

// Creates the parent folders of name ("a/b/c.json" -> "a", "a/b").
void make_parents(SDL_Storage* s, const char* name) {
    char path[512];
    SDL_strlcpy(path, name, sizeof(path));
    for (char* c = path; *c; ++c) {
        if (*c != '/') continue;
        *c = '\0';
        SDL_CreateStorageDirectory(s, path);
        *c = '/';
    }
}

}  // namespace

void set_identity(const char* organization, const char* identity) {
    if (organization && *organization) SDL_strlcpy(g_org, organization, sizeof(g_org));
    if (identity && *identity) SDL_strlcpy(g_identity, identity, sizeof(g_identity));
    g_folder[0] = '\0';
}

bool write(const char* name, const void* data, usize size) {
    if (!valid_name(name) || (!data && size > 0)) {
        NETHER_ERROR("save::write: invalid name or data");
        return false;
    }
    SDL_Storage* s = open_storage();
    if (!s) return false;
    make_parents(s, name);
    const bool ok = SDL_WriteStorageFile(s, name, data, size);
    if (!ok) NETHER_ERROR("save::write '%s': %s", name, SDL_GetError());
    SDL_CloseStorage(s);  // commits
    return ok;
}

bool read(const char* name, Array<u8>& out) {
    out.clear();
    if (!valid_name(name)) return false;
    SDL_Storage* s = open_storage();
    if (!s) return false;
    Uint64 size = 0;
    bool   ok   = SDL_GetStorageFileSize(s, name, &size) && size <= 0xFFFFFFFFull;
    if (ok) {
        out.resize(static_cast<u32>(size));
        ok = size == 0 || SDL_ReadStorageFile(s, name, out.data(), size);
        if (!ok) {
            NETHER_ERROR("save::read '%s': %s", name, SDL_GetError());
            out.clear();
        }
    }
    SDL_CloseStorage(s);
    return ok;
}

bool exists(const char* name) {
    if (!valid_name(name)) return false;
    SDL_Storage* s = open_storage();
    if (!s) return false;
    SDL_PathInfo info;
    const bool   ok = SDL_GetStoragePathInfo(s, name, &info) && info.type == SDL_PATHTYPE_FILE;
    SDL_CloseStorage(s);
    return ok;
}

bool remove(const char* name) {
    if (!valid_name(name)) return false;
    SDL_Storage* s = open_storage();
    if (!s) return false;
    const bool ok = SDL_RemoveStoragePath(s, name);
    SDL_CloseStorage(s);
    return ok;
}

const char* folder() {
    if (!g_folder[0]) {
        char* pref = SDL_GetPrefPath(g_org, g_identity);
        if (pref) {
            SDL_strlcpy(g_folder, pref, sizeof(g_folder));
            SDL_free(pref);
        }
    }
    return g_folder;
}

}  // namespace nether::save
