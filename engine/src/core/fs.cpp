#include "nether/core/fs.h"

#include "fs_internal.h"
#include "nether/core/log.h"
#include "pak_format.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

namespace nether::fs {
namespace {

constexpr usize kMaxPath = 1024;

char g_root[kMaxPath] = {};
bool g_root_set       = false;

struct Mount {
    bool                used = false;
    bool                is_pak = false;
    char                path[kMaxPath] = {};  // directory (with trailing '/') or pak file
    Array<pak::PakEntry> entries;             // pak only, sorted by name
    Array<char>          names;
};

Mount g_mounts[kMaxMounts];
i32   g_mount_count = 0;

bool file_exists(const char* path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

// Normalizes an asset path into out: '/' separators, no leading "./" or '/'.
// Rejects ".." so assets can't reach outside their source.
bool normalize(const char* path, char* out, usize out_size) {
    if (!path) return false;
    while (path[0] == '.' && (path[1] == '/' || path[1] == '\\')) path += 2;
    while (*path == '/' || *path == '\\') ++path;
    usize n = 0;
    for (const char* p = path; *p; ++p) {
        if (n + 1 >= out_size) return false;
        out[n++] = *p == '\\' ? '/' : *p;
    }
    out[n] = '\0';
    if (n == 0) return false;
    for (const char* p = out; (p = SDL_strstr(p, "..")) != nullptr; p += 2) {
        const bool starts = p == out || p[-1] == '/';
        const bool ends   = p[2] == '\0' || p[2] == '/';
        if (starts && ends) return false;
    }
    return true;
}

int compare_name(const Mount& m, const pak::PakEntry& e, const char* name) {
    const char* entry_name = m.names.data() + e.name_offset;
    const usize len        = SDL_strlen(name);
    const usize common     = len < e.name_length ? len : e.name_length;
    const int   c          = SDL_memcmp(entry_name, name, common);
    if (c != 0) return c;
    return e.name_length < len ? -1 : e.name_length > len ? 1 : 0;
}

const pak::PakEntry* pak_find(const Mount& m, const char* name) {
    u32 lo = 0, hi = m.entries.size();
    while (lo < hi) {
        const u32 mid = lo + (hi - lo) / 2;
        const int c   = compare_name(m, m.entries[mid], name);
        if (c == 0) return &m.entries[mid];
        if (c < 0) lo = mid + 1;
        else hi = mid;
    }
    return nullptr;
}

bool pak_read(const Mount& m, const pak::PakEntry& e, Array<u8>& out) {
    out.clear();
    SDL_IOStream* io = SDL_IOFromFile(m.path, "rb");
    if (!io) {
        NETHER_ERROR("cannot open pak '%s': %s", m.path, SDL_GetError());
        return false;
    }
    out.resize(static_cast<u32>(e.size));
    bool ok = SDL_SeekIO(io, static_cast<Sint64>(e.offset), SDL_IO_SEEK_SET) >= 0;
    ok      = ok && (e.size == 0 || SDL_ReadIO(io, out.data(), static_cast<usize>(e.size)) == e.size);
    SDL_CloseIO(io);
    if (!ok) {
        NETHER_ERROR("short read in pak '%s'", m.path);
        out.clear();
    }
    return ok;
}

Mount* new_mount() {
    if (g_mount_count >= kMaxMounts) {
        NETHER_ERROR("fs: too many mounts (max %d)", kMaxMounts);
        return nullptr;
    }
    return &g_mounts[g_mount_count];
}

bool load_pak_index(Mount& m, const char* path) {
    SDL_IOStream* io = SDL_IOFromFile(path, "rb");
    if (!io) {
        NETHER_ERROR("cannot open pak '%s': %s", path, SDL_GetError());
        return false;
    }
    const Sint64   file_size = SDL_GetIOSize(io);
    pak::PakHeader h         = {};
    bool ok = file_size >= static_cast<Sint64>(sizeof(h)) && SDL_ReadIO(io, &h, sizeof(h)) == sizeof(h) &&
              SDL_memcmp(h.magic, pak::kMagic, 4) == 0 && h.version == pak::kVersion &&
              h.toc_offset <= static_cast<u64>(file_size) && h.toc_size <= static_cast<u64>(file_size) - h.toc_offset &&
              static_cast<u64>(h.entry_count) * sizeof(pak::PakEntry) <= h.toc_size && h.toc_size < 0x7FFFFFFFull;
    if (ok) {
        const usize entry_bytes = static_cast<usize>(h.entry_count) * sizeof(pak::PakEntry);
        const usize name_bytes  = static_cast<usize>(h.toc_size) - entry_bytes;
        m.entries.resize(h.entry_count);
        m.names.resize(static_cast<u32>(name_bytes));
        ok = SDL_SeekIO(io, static_cast<Sint64>(h.toc_offset), SDL_IO_SEEK_SET) >= 0 &&
             (entry_bytes == 0 || SDL_ReadIO(io, m.entries.data(), entry_bytes) == entry_bytes) &&
             (name_bytes == 0 || SDL_ReadIO(io, m.names.data(), name_bytes) == name_bytes);
        // Validate every entry so lookups and reads never go out of bounds.
        for (u32 i = 0; ok && i < m.entries.size(); ++i) {
            const pak::PakEntry& e = m.entries[i];
            ok = static_cast<u64>(e.name_offset) + e.name_length < name_bytes &&
                 m.names[e.name_offset + e.name_length] == '\0' && e.offset <= static_cast<u64>(file_size) &&
                 e.size <= static_cast<u64>(file_size) - e.offset && e.size <= 0xFFFFFFFFull;
        }
    }
    SDL_CloseIO(io);
    if (!ok) {
        NETHER_ERROR("'%s' is not a valid pak", path);
        m.entries.reset();
        m.names.reset();
    }
    return ok;
}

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
        NETHER_ERROR("cannot open '%s': %s", path, SDL_GetError());
        return false;
    }
    const Sint64 size = SDL_GetIOSize(io);
    if (size < 0 || static_cast<u64>(size) > 0xFFFFFFFFull) {
        NETHER_ERROR("cannot size '%s': %s", path, SDL_GetError());
        SDL_CloseIO(io);
        return false;
    }
    out.resize(static_cast<u32>(size));
    const usize read = size > 0 ? SDL_ReadIO(io, out.data(), static_cast<usize>(size)) : 0;
    SDL_CloseIO(io);
    if (read != static_cast<usize>(size)) {
        NETHER_ERROR("short read on '%s'", path);
        out.clear();
        return false;
    }
    return true;
}

bool read_asset(const char* path, Array<u8>& out) {
    char name[kMaxPath];
    if (!normalize(path, name, sizeof(name))) {
        NETHER_ERROR("invalid asset path '%s'", path ? path : "(null)");
        out.clear();
        return false;
    }
    char full[kMaxPath * 2];
    for (i32 i = g_mount_count - 1; i >= 0; --i) {
        const Mount& m = g_mounts[i];
        if (m.is_pak) {
            if (const pak::PakEntry* e = pak_find(m, name)) return pak_read(m, *e, out);
        } else {
            SDL_snprintf(full, sizeof(full), "%s%s", m.path, name);
            if (file_exists(full)) return read_file(full, out);
        }
    }
    SDL_snprintf(full, sizeof(full), "%s%s", asset_root(), name);
    if (g_mount_count > 0 && !file_exists(full)) {
        NETHER_ERROR("asset '%s' not found (asset root and %d mount(s))", name, g_mount_count);
        out.clear();
        return false;
    }
    return read_file(full, out);
}

bool asset_exists(const char* path) {
    char name[kMaxPath];
    if (!normalize(path, name, sizeof(name))) return false;
    char full[kMaxPath * 2];
    for (i32 i = g_mount_count - 1; i >= 0; --i) {
        const Mount& m = g_mounts[i];
        if (m.is_pak) {
            if (pak_find(m, name)) return true;
        } else {
            SDL_snprintf(full, sizeof(full), "%s%s", m.path, name);
            if (file_exists(full)) return true;
        }
    }
    SDL_snprintf(full, sizeof(full), "%s%s", asset_root(), name);
    return file_exists(full);
}

namespace {

// Names gathered by list_assets, before sorting and removing duplicates.
struct Listing {
    Array<char> names;  // NUL-terminated, one after another
    Array<u32>  offsets;

    void add(const char* name, usize len, bool is_dir) {
        if (len == 0 || name[0] == '.') return;
        offsets.push(names.size());
        char* dst = names.push_n(static_cast<u32>(len + (is_dir ? 2 : 1)));
        SDL_memcpy(dst, name, len);
        if (is_dir) dst[len++] = '/';
        dst[len] = '\0';
    }
};

struct ListDir {
    Listing*    listing;
    const char* dir;  // ends with '/'
};

SDL_EnumerationResult SDLCALL list_entry(void* user, const char*, const char* fname) {
    const ListDir& d = *static_cast<ListDir*>(user);
    char           full[kMaxPath * 2];
    SDL_snprintf(full, sizeof(full), "%s%s", d.dir, fname);
    SDL_PathInfo info;
    if (SDL_GetPathInfo(full, &info) && info.type != SDL_PATHTYPE_NONE) {
        d.listing->add(fname, SDL_strlen(fname), info.type == SDL_PATHTYPE_DIRECTORY);
    }
    return SDL_ENUM_CONTINUE;
}

void list_directory(Listing& listing, const char* base, const char* prefix) {
    char dir[kMaxPath * 2];
    SDL_snprintf(dir, sizeof(dir), "%s%s", base, prefix);
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return;
    ListDir d = {&listing, dir};
    SDL_EnumerateDirectory(dir, list_entry, &d);
}

// prefix: "" or "folder/"
void list_pak(Listing& listing, const Mount& m, const char* prefix) {
    const usize plen = SDL_strlen(prefix);
    for (const pak::PakEntry& e : m.entries) {
        const char* name = m.names.data() + e.name_offset;
        if (e.name_length <= plen || SDL_memcmp(name, prefix, plen) != 0) continue;
        const char* rest  = name + plen;
        const char* slash = SDL_strchr(rest, '/');
        listing.add(rest, slash ? static_cast<usize>(slash - rest) : SDL_strlen(rest), slash != nullptr);
    }
}

int SDLCALL compare_listed(void* names, const void* a, const void* b) {
    const char* base = static_cast<const char*>(names);
    return SDL_strcmp(base + *static_cast<const u32*>(a), base + *static_cast<const u32*>(b));
}

}  // namespace

u32 list_assets(const char* folder, Array<char>& out) {
    // "", ".", "/" = the top level; otherwise "levels" or "levels/" -> "levels/"
    char prefix[kMaxPath] = {};
    if (folder && *folder && SDL_strcmp(folder, ".") != 0 && SDL_strcmp(folder, "/") != 0) {
        if (!normalize(folder, prefix, sizeof(prefix) - 1)) return 0;
        const usize len = SDL_strlen(prefix);
        if (prefix[len - 1] != '/') {
            prefix[len]     = '/';
            prefix[len + 1] = '\0';
        }
    }

    Listing listing;
    list_directory(listing, asset_root(), prefix);
    for (i32 i = 0; i < g_mount_count; ++i) {
        const Mount& m = g_mounts[i];
        if (m.is_pak) list_pak(listing, m, prefix);
        else list_directory(listing, m.path, prefix);
    }

    const u32 n = listing.offsets.size();
    SDL_qsort_r(listing.offsets.data(), n, sizeof(u32), compare_listed, listing.names.data());
    u32         count = 0;
    const char* prev  = nullptr;
    for (u32 i = 0; i < n; ++i) {
        const char* name = listing.names.data() + listing.offsets[i];
        if (prev && SDL_strcmp(prev, name) == 0) continue;
        const usize len = SDL_strlen(name) + 1;
        SDL_memcpy(out.push_n(static_cast<u32>(len)), name, len);
        prev = name;
        ++count;
    }
    return count;
}

bool mount_directory(const char* directory) {
    SDL_PathInfo info;
    if (!directory || !SDL_GetPathInfo(directory, &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        NETHER_ERROR("mount: '%s' is not a directory", directory ? directory : "(null)");
        return false;
    }
    Mount* m = new_mount();
    if (!m) return false;
    const usize len   = SDL_strlen(directory);
    const bool  slash = len > 0 && (directory[len - 1] == '/' || directory[len - 1] == '\\');
    SDL_snprintf(m->path, sizeof(m->path), "%s%s", directory, slash ? "" : "/");
    m->is_pak = false;
    m->used   = true;
    ++g_mount_count;
    NETHER_INFO("mounted directory %s", m->path);
    return true;
}

bool mount_pak(const char* pak_path) {
    if (!pak_path) return false;
    Mount* m = new_mount();
    if (!m || !load_pak_index(*m, pak_path)) return false;
    SDL_strlcpy(m->path, pak_path, sizeof(m->path));
    m->is_pak = true;
    m->used   = true;
    ++g_mount_count;
    NETHER_INFO("mounted pak %s (%u files)", pak_path, m->entries.size());
    return true;
}

i32 mount_mods(const char* mods_dir) {
    SDL_PathInfo info;
    if (!mods_dir || !SDL_GetPathInfo(mods_dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) return 0;

    int    count = 0;
    char** names = SDL_GlobDirectory(mods_dir, nullptr, 0, &count);
    if (!names) return 0;
    SDL_qsort(names, static_cast<size_t>(count), sizeof(char*), [](const void* a, const void* b) {
        return SDL_strcmp(*static_cast<char* const*>(a), *static_cast<char* const*>(b));
    });

    const usize len   = SDL_strlen(mods_dir);
    const bool  slash = len > 0 && (mods_dir[len - 1] == '/' || mods_dir[len - 1] == '\\');
    i32         mounted = 0;
    for (int i = 0; i < count; ++i) {
        if (SDL_strchr(names[i], '/') || SDL_strchr(names[i], '\\')) continue;  // only direct children
        char full[kMaxPath];
        SDL_snprintf(full, sizeof(full), "%s%s%s", mods_dir, slash ? "" : "/", names[i]);
        if (!SDL_GetPathInfo(full, &info)) continue;
        const usize n      = SDL_strlen(names[i]);
        const bool  is_pak = info.type == SDL_PATHTYPE_FILE && n > 4 && SDL_strcasecmp(names[i] + n - 4, ".pak") == 0;
        if (info.type == SDL_PATHTYPE_DIRECTORY ? mount_directory(full) : is_pak && mount_pak(full)) ++mounted;
    }
    SDL_free(names);
    return mounted;
}

void unmount_all() {
    for (Mount& m : g_mounts) {
        m.entries.reset();
        m.names.reset();
        m.used    = false;
        m.is_pak  = false;
        m.path[0] = '\0';
    }
    g_mount_count = 0;
}

i32 mount_count() { return g_mount_count; }

const char* mount_path(i32 index) { return index >= 0 && index < g_mount_count ? g_mounts[index].path : ""; }

namespace detail {

void mount_defaults() {
    const char* base = SDL_GetBasePath();
    if (!base) return;
    char path[kMaxPath];
    SDL_snprintf(path, sizeof(path), "%sdata.pak", base);
    if (file_exists(path)) mount_pak(path);
    // mods/ next to the exe; in a macOS app bundle (base = X.app/Contents/Resources/,
    // where data.pak is) next to X.app instead: changing the bundle breaks its signature.
    const char* bundle_tail = ".app/Contents/Resources/";
    const usize base_len    = SDL_strlen(base);
    const usize tail_len    = SDL_strlen(bundle_tail);
    if (base_len > tail_len && SDL_strcmp(base + base_len - tail_len, bundle_tail) == 0) {
        usize dir_len = base_len - tail_len;  // ends at the bundle's name
        while (dir_len > 0 && base[dir_len - 1] != '/') --dir_len;
        SDL_snprintf(path, sizeof(path), "%.*smods", static_cast<int>(dir_len), base);
    } else {
        SDL_snprintf(path, sizeof(path), "%smods", base);
    }
    const i32 mods = mount_mods(path);
    if (mods > 0) NETHER_INFO("%d mod(s) mounted", mods);
}

void shutdown() { unmount_all(); }

}  // namespace detail
}  // namespace nether::fs
