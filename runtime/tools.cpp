// nether new / nether package: everything a Lua developer needs besides an editor,
// without a C++ toolchain. See tools.h.

#include "tools.h"

#include "nether/lua/lua.h"
#include "nether/nether.h"
#include "pak_format.h"
#include "exe_resources.h"
#include "luau_check.h"
#include "nether_definitions.h"  // engine/lua/types/nether.d.luau, embedded

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_process.h>
#include <SDL3/SDL_time.h>
#include <SDL3/SDL_timer.h>

#include <stdio.h>

using namespace nether;

#ifndef NETHER_RUNTIME_VERSION
#define NETHER_RUNTIME_VERSION "dev"
#endif
#ifndef NETHER_REPO
#define NETHER_REPO "Netherbound-Studios/NETHER-ENGINE"
#endif

namespace {

#if defined(SDL_PLATFORM_WINDOWS)
constexpr const char* kExeSuffix = ".exe";
#else
constexpr const char* kExeSuffix = "";
#endif

constexpr const char* kUsage =
    "NETHER runtime " NETHER_RUNTIME_VERSION ": make 2D games in Luau.\n"
    "\n"
    "  nether <folder> [--frames N] run the game in <folder> (main.luau + conf.luau)\n"
    "                               F5 reloads the scripts; --frames N quits after N frames\n"
    "  nether new <folder>          create a starter game in <folder>\n"
    "  nether package <folder>      build a folder ready to ship, in dist/<name>/\n"
    "      --name <name>            the exe's name (default: conf.luau's title)\n"
    "      --out <dir>              where to put it (default: dist)\n"
    "      --exclude <suffix>       leave out files whose path ends with <suffix> (repeatable)\n"
    "  nether check <folder>        type-check the scripts against the NETHER API (--strict: strict mode)\n"
    "  nether animate <image.png>   the animation editor: frames, speed, looping, preview;\n"
    "                               saves <image>.anim.json (also opens .anim.json files)\n"
    "  nether editor <folder>       set up VS Code (Luau Language Server) for the game: autocomplete\n"
    "                               and type checking of the nether API (nether new does this too)\n"
    "  nether update [version]      install the latest NETHER (or that version); needs an install\n"
    "                               made with the installer (see the README)\n"
    "  nether --version             this version, and the latest release (NETHER_NO_UPDATE_CHECK=1: no check)\n"
    "\n"
    "API reference: docs/lua-api.md (next to this exe in the NETHER download).\n";

// ---- files

bool is_file(const char* path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE;
}

bool is_dir(const char* path) {
    SDL_PathInfo info;
    return SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

bool read_file(const char* path, Array<u8>& out) {
    SDL_IOStream* io = SDL_IOFromFile(path, "rb");
    if (!io) return false;
    const Sint64 size = SDL_GetIOSize(io);
    bool         ok   = size >= 0 && size < 0x7fffffff;
    if (ok) {
        out.resize(static_cast<u32>(size));
        ok = size == 0 || SDL_ReadIO(io, out.data(), static_cast<usize>(size)) == static_cast<usize>(size);
    }
    SDL_CloseIO(io);
    return ok;
}

bool write_file(const char* path, const void* data, usize size) {
    SDL_IOStream* io = SDL_IOFromFile(path, "wb");
    if (!io) return false;
    bool ok = SDL_WriteIO(io, data, size) == size;
    ok      = SDL_CloseIO(io) && ok;
    return ok;
}

bool ends_with(const char* s, const char* suffix) {
    const usize n = SDL_strlen(s), m = SDL_strlen(suffix);
    return n >= m && SDL_strcmp(s + n - m, suffix) == 0;
}

// "games/my game" -> "games/my game/"
void folder_path(const char* in, char* out, usize size) {
    const usize len = SDL_strlen(in);
    const bool  sep = len > 0 && (in[len - 1] == '/' || in[len - 1] == '\\');
    SDL_snprintf(out, size, "%s%s", in, sep ? "" : "/");
}

// ---- nether new

constexpr const char* kTemplateConf = R"LUAU(-- Window settings, read before the game starts.
return {
    title = "%s",
    width = 1280,
    height = 720,
    vsync = true,
    -- tick_rate = 60,      -- nether.tick() calls per second
    -- organization = "",   -- save data goes in <user data>/<organization>/<title>/
    -- icon = "icon.png",   -- window icon; `nether package` also makes it the exe's icon
    -- version = "1.0.0",   -- for `nether package`: the exe's version info, with:
    -- company = "",
    -- copyright = "",
}
)LUAU";

constexpr const char* kTemplateMain = R"LUAU(-- A starter game on the NETHER runtime. Run it with:  nether <this folder>
-- F5 reloads the scripts while it runs; a script error shows on screen.
-- API reference: docs/lua-api.md in the NETHER download.

local g, input = nether.graphics, nether.input

local player = { x = 640, y = 360, size = 32, speed = 300 }

-- Once, before the first frame: load assets, bind controls.
function nether.init()
    g.set_background(0x14182aff)
    input.bind("left", "key:a", "key:left", "axis:leftx-", "pad:left")
    input.bind("right", "key:d", "key:right", "axis:leftx+", "pad:right")
    input.bind("up", "key:w", "key:up", "axis:lefty-", "pad:up")
    input.bind("down", "key:s", "key:down", "axis:lefty+", "pad:down")
    input.bind("quit", "key:escape", "pad:back")
end

-- Gameplay: a fixed step, 60 times a second (conf.luau tick_rate) on any display.
function nether.tick()
    local dt = 1 / 60
    player.x += input.axis("left", "right") * player.speed * dt
    player.y += input.axis("up", "down") * player.speed * dt
    if input.pressed("quit") then nether.quit() end
end

-- Every frame: draw. (nether.update(dt) also exists, for per-frame work that isn't gameplay.)
function nether.draw()
    local half = player.size / 2
    player.x = math.clamp(player.x, half, g.width() - half)
    player.y = math.clamp(player.y, half, g.height() - half)
    g.rect(player.x - half, player.y - half, player.size, player.size, 0xffcc33ff)
    g.text("Move: WASD / arrows / left stick.  Esc: quit.  F5: reload.", 16, 16, 0xffffffff, 2)
end
)LUAU";

bool write_editor_files(const char* root);

int cmd_new(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: nether new <folder>\n");
        return 1;
    }
    char root[1024], path[1200];
    folder_path(argv[2], root, sizeof(root));
    SDL_snprintf(path, sizeof(path), "%smain.luau", root);
    if (is_file(path)) {
        fprintf(stderr, "'%s' already has a main.luau: not overwriting it\n", root);
        return 1;
    }
    if (!SDL_CreateDirectory(root)) {
        fprintf(stderr, "cannot create '%s': %s\n", root, SDL_GetError());
        return 1;
    }

    // the title: the folder's name
    char        title[128];
    const usize len = SDL_strlen(root) - 1;  // without the trailing slash
    usize       start = len;
    while (start > 0 && root[start - 1] != '/' && root[start - 1] != '\\') --start;
    SDL_snprintf(title, sizeof(title), "%.*s", static_cast<int>(len - start), root + start);
    for (char* c = title; *c; ++c) {
        if (*c == '"' || *c == '\\') *c = '_';
    }

    char conf[1024];
    const int conf_len = SDL_snprintf(conf, sizeof(conf), kTemplateConf, title);
    SDL_snprintf(path, sizeof(path), "%sconf.luau", root);
    bool ok = write_file(path, conf, static_cast<usize>(conf_len));
    SDL_snprintf(path, sizeof(path), "%smain.luau", root);
    ok = ok && write_file(path, kTemplateMain, SDL_strlen(kTemplateMain));
    if (!ok) {
        fprintf(stderr, "cannot write into '%s': %s\n", root, SDL_GetError());
        return 1;
    }
    write_editor_files(root);  // editor comfort: a failure is reported, not fatal
    printf("Created %sconf.luau and %smain.luau\nRun it:   nether \"%s\"\n", root, root, argv[2]);
    return 0;
}

// ---- nether editor / nether check

constexpr const char* kVsCodeSettings = R"JSON({
    "luau-lsp.platform.type": "standard",
    "luau-lsp.types.definitionFiles": [".nether/nether.d.luau"],
    "luau-lsp.sourcemap.enabled": false
}
)JSON";

// Writes <root>.nether/nether.d.luau (always: it belongs to NETHER and follows its
// version) and .vscode/settings.json (only if missing: it's the developer's).
bool write_editor_files(const char* root) {
    char path[1200];
    SDL_snprintf(path, sizeof(path), "%s.nether", root);
    SDL_CreateDirectory(path);
    SDL_snprintf(path, sizeof(path), "%s.nether/nether.d.luau", root);
    if (!write_file(path, nether_definitions, nether_definitions_size)) {
        fprintf(stderr, "cannot write '%s': %s\n", path, SDL_GetError());
        return false;
    }
    SDL_snprintf(path, sizeof(path), "%s.vscode/settings.json", root);
    if (is_file(path)) {
        printf("Kept your %s: for nether autocomplete it needs\n%s", path, kVsCodeSettings);
        return true;
    }
    SDL_snprintf(path, sizeof(path), "%s.vscode", root);
    SDL_CreateDirectory(path);
    SDL_snprintf(path, sizeof(path), "%s.vscode/settings.json", root);
    if (!write_file(path, kVsCodeSettings, SDL_strlen(kVsCodeSettings))) {
        fprintf(stderr, "cannot write '%s': %s\n", path, SDL_GetError());
        return false;
    }
    return true;
}

int cmd_editor(int argc, char** argv) {
    if (argc != 3) {
        fprintf(stderr, "usage: nether editor <folder>\n");
        return 1;
    }
    char root[1024];
    folder_path(argv[2], root, sizeof(root));
    if (!is_dir(root)) {
        fprintf(stderr, "no folder '%s'\n", root);
        return 1;
    }
    if (!write_editor_files(root)) return 1;
    printf("Set up %s for VS Code: open the folder and install the \"Luau Language Server\" extension.\n", root);
    return 0;
}

int cmd_check(int argc, char** argv) {
    const char* folder = nullptr;
    bool        strict = false;
    for (int i = 2; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--strict") == 0) strict = true;
        else if (argv[i][0] != '-' && !folder) folder = argv[i];
        else {
            fprintf(stderr, "usage: nether check <folder> [--strict]\n");
            return 1;
        }
    }
    if (!folder) {
        fprintf(stderr, "usage: nether check <folder> [--strict]\n");
        return 1;
    }
    char root[1024];
    folder_path(folder, root, sizeof(root));
    if (!is_dir(root)) {
        fprintf(stderr, "no folder '%s'\n", root);
        return 1;
    }
    const int errors = nether_luau_check(reinterpret_cast<const char*>(nether_definitions), nether_definitions_size,
                                       "nether.d.luau", root, nullptr, 0, strict, false);
    return errors == 0 ? 0 : 1;
}

// ---- nether package

struct Scan {
    const char* root;  // ends with a slash
    const char* excludes[32];
    int         exclude_count = 0;
    Array<char> names;    // NUL-terminated relative paths, '/' separators
    Array<u32>  offsets;  // into names
    bool        failed = false;
};

struct ScanDir {
    Scan*       scan;
    const char* rel;  // "" or "sub/dir/"
};

void scan_folder(Scan& scan, const char* rel);

SDL_EnumerationResult SDLCALL on_entry(void* user, const char*, const char* fname) {
    ScanDir& d = *static_cast<ScanDir*>(user);
    Scan&    s = *d.scan;
    if (fname[0] == '.') return SDL_ENUM_CONTINUE;  // .git, .vscode, .DS_Store...
    char rel[1024], full[2048];
    SDL_snprintf(rel, sizeof(rel), "%s%s", d.rel, fname);
    SDL_snprintf(full, sizeof(full), "%s%s", s.root, rel);
    if (is_dir(full)) {
        if (d.rel[0] == '\0' && SDL_strcmp(fname, "dist") == 0) return SDL_ENUM_CONTINUE;  // our own output
        char sub[1024];
        SDL_snprintf(sub, sizeof(sub), "%s/", rel);
        scan_folder(s, sub);
        return s.failed ? SDL_ENUM_FAILURE : SDL_ENUM_CONTINUE;
    }
    for (int i = 0; i < s.exclude_count; ++i) {
        if (ends_with(rel, s.excludes[i])) return SDL_ENUM_CONTINUE;
    }
    s.offsets.push(s.names.size());
    const usize n = SDL_strlen(rel) + 1;
    SDL_memcpy(s.names.push_n(static_cast<u32>(n)), rel, n);
    return SDL_ENUM_CONTINUE;
}

void scan_folder(Scan& scan, const char* rel) {
    char full[2048];
    SDL_snprintf(full, sizeof(full), "%s%s", scan.root, rel);
    ScanDir d = {&scan, rel};
    if (!SDL_EnumerateDirectory(full, on_entry, &d)) {
        fprintf(stderr, "cannot list '%s': %s\n", full, SDL_GetError());
        scan.failed = true;
    }
}

int SDLCALL compare_names(void* names, const void* a, const void* b) {
    const char* base = static_cast<const char*>(names);
    return SDL_strcmp(base + *static_cast<const u32*>(a), base + *static_cast<const u32*>(b));
}

bool write_zeros(SDL_IOStream* io, usize n) {
    static const u8 kZeros[pak::kAlign] = {};
    return n == 0 || SDL_WriteIO(io, kZeros, n) == n;
}

// Writes the scanned files into a .pak (format: engine/src/core/pak_format.h),
// Luau scripts precompiled. Deterministic: sorted paths, no timestamps.
bool write_pak(Scan& scan, const char* out_path, u32& script_count) {
    const u32 count = scan.offsets.size();
    SDL_qsort_r(scan.offsets.data(), count, sizeof(u32), compare_names, scan.names.data());

    SDL_IOStream* io = SDL_IOFromFile(out_path, "wb");
    if (!io) {
        fprintf(stderr, "cannot write '%s': %s\n", out_path, SDL_GetError());
        return false;
    }
    Array<pak::PakEntry> entries;
    Array<char>          blob;
    Array<u8>            data, bytecode;
    u64                  pos = sizeof(pak::PakHeader);
    bool                 ok  = write_zeros(io, pak::kAlign) && write_zeros(io, pak::kAlign);  // header, for now
    script_count             = 0;

    for (u32 i = 0; ok && i < count; ++i) {
        const char* rel = scan.names.data() + scan.offsets[i];
        char        full[2048];
        SDL_snprintf(full, sizeof(full), "%s%s", scan.root, rel);
        if (!read_file(full, data)) {
            fprintf(stderr, "cannot read '%s'\n", full);
            ok = false;
            break;
        }
        const u8* bytes = data.data();
        usize     size  = data.size();
        if (ends_with(rel, ".luau") || ends_with(rel, ".lua")) {
            usize skip = size >= 3 && bytes[0] == 0xEF && bytes[1] == 0xBB && bytes[2] == 0xBF ? 3 : 0;  // UTF-8 BOM
            char  error[1024];
            if (!lua::compile(reinterpret_cast<const char*>(bytes + skip), size - skip, rel, bytecode, error,
                              sizeof(error))) {
                fprintf(stderr, "script error: %s\n", error);
                ok = false;
                break;
            }
            bytes = bytecode.data();
            size  = bytecode.size();
            ++script_count;
        }
        const u64 pad = (pak::kAlign - pos % pak::kAlign) % pak::kAlign;
        ok            = write_zeros(io, static_cast<usize>(pad)) && (size == 0 || SDL_WriteIO(io, bytes, size) == size);
        pos += pad;

        pak::PakEntry e;
        e.offset      = pos;
        e.size        = size;
        e.name_offset = blob.size();
        e.name_length = static_cast<u32>(SDL_strlen(rel));
        entries.push(e);
        SDL_memcpy(blob.push_n(e.name_length + 1), rel, e.name_length + 1);
        pos += size;
    }

    pak::PakHeader header = {};
    SDL_memcpy(header.magic, pak::kMagic, sizeof(header.magic));
    header.version     = pak::kVersion;
    header.entry_count = entries.size();
    header.toc_offset  = pos;
    header.toc_size    = entries.size_bytes() + blob.size();
    ok = ok && (entries.empty() || SDL_WriteIO(io, entries.data(), entries.size_bytes()) == entries.size_bytes());
    ok = ok && (blob.empty() || SDL_WriteIO(io, blob.data(), blob.size()) == blob.size());
    ok = ok && SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) == 0 && SDL_WriteIO(io, &header, sizeof(header)) == sizeof(header);
    ok = SDL_CloseIO(io) && ok;
    if (!ok) SDL_RemovePath(out_path);
    return ok;
}

// Keeps what's safe in a file name, drops spaces: "Orb Runner!" -> "OrbRunner".
void file_name_from(const char* title, char* out, usize size) {
    usize n = 0;
    for (const char* c = title; *c && n + 1 < size; ++c) {
        const bool ok = (*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') || (*c >= '0' && *c <= '9') ||
                        *c == '-' || *c == '_' || *c == '.' || (static_cast<unsigned char>(*c) >= 0x80);
        if (ok) out[n++] = *c;
    }
    out[n] = '\0';
    if (n == 0) SDL_strlcpy(out, "Game", size);
}

// "1", "1.2", "1.2.3" or "1.2.3.4" (each 0..65535) -> out; missing parts are 0.
bool parse_version(const char* text, u16 out[4]) {
    out[0] = out[1] = out[2] = out[3] = 0;
    const char* p = text;
    for (int i = 0; i < 4; ++i) {
        if (*p < '0' || *p > '9') return false;
        char*               end = nullptr;
        const unsigned long v   = SDL_strtoul(p, &end, 10);
        if (v > 65535) return false;
        out[i] = static_cast<u16>(v);
        p      = end;
        if (*p == '\0') return true;
        if (*p != '.') return false;
        ++p;
    }
    return false;  // more than 4 parts
}

// macOS CFBundleIdentifier: "com.<organization>.<identity>", lowercase, only
// a-z 0-9 '-' (other characters become '-').
void make_bundle_id(const char* organization, const char* identity, char* out, usize size) {
    usize n      = 0;
    auto  append = [&](const char* text, bool dots) {
        for (const char* c = text; *c && n + 1 < size; ++c) {
            char ch = *c;
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            const bool ok = (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || (dots && ch == '.');
            out[n++]      = ok ? ch : '-';
        }
    };
    append("com.", true);
    append(organization[0] ? organization : "nether", false);
    if (n + 1 < size) out[n++] = '.';
    append(identity[0] ? identity : "game", false);
    out[n] = '\0';
}

int cmd_package(int argc, char** argv) {
    Scan        scan;
    const char* folder = nullptr;
    const char* name   = nullptr;
    const char* out    = "dist";
    for (int i = 2; i < argc; ++i) {
        if (SDL_strcmp(argv[i], "--name") == 0 && i + 1 < argc) {
            name = argv[++i];
        } else if (SDL_strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out = argv[++i];
        } else if (SDL_strcmp(argv[i], "--exclude") == 0 && i + 1 < argc) {
            if (scan.exclude_count == 32) {
                fprintf(stderr, "too many --exclude (max 32)\n");
                return 1;
            }
            scan.excludes[scan.exclude_count++] = argv[++i];
        } else if (argv[i][0] != '-' && !folder) {
            folder = argv[i];
        } else {
            fprintf(stderr, "unexpected argument '%s'\n\n%s", argv[i], kUsage);
            return 1;
        }
    }
    if (!folder) {
        fprintf(stderr, "usage: nether package <folder> [--name <name>] [--out <dir>] [--exclude <suffix>]...\n");
        return 1;
    }

    char root[1024], path[2048];
    folder_path(folder, root, sizeof(root));
    SDL_snprintf(path, sizeof(path), "%smain.luau", root);
    if (!is_file(path)) {
        fprintf(stderr, "no main.luau in '%s'\n", root);
        return 1;
    }
    scan.root = root;

    lua::GameConfig conf;
    fs::unmount_all();
    fs::set_asset_root(root);
    if (fs::asset_exists("conf.luau") && !lua::load_config("conf.luau", conf)) {
        fprintf(stderr, "conf.luau: %s\n", lua::last_error());
        return 1;
    }
    // the name: --name, else conf.luau's title
    char file_name[128];
    file_name_from(name ? name : conf.title, file_name, sizeof(file_name));

    // the exe's version info and icon, from conf.luau
    ExeInfo info;
    info.product      = conf.title;
    info.file_name    = file_name;
    info.company      = conf.company;
    info.copyright    = conf.copyright;
    info.version_text = conf.version[0] ? conf.version : "1.0.0";
    if (!parse_version(info.version_text, info.version)) {
        fprintf(stderr, "conf.luau: version '%s' must be numbers like \"1.2.3\"\n", info.version_text);
        return 1;
    }
    Array<u8> icon, icon_file;
    if (conf.icon[0]) {
        if (!fs::read_asset(conf.icon, icon_file) ||
            !gfx::decode_image(icon_file.data(), icon_file.size(), icon, info.icon_width, info.icon_height)) {
            fprintf(stderr, "conf.luau: cannot load icon '%s' (a PNG in the game folder)\n", conf.icon);
            return 1;
        }
        info.icon_rgba     = icon.data();
        info.icon_png      = icon_file.data();
        info.icon_png_size = icon_file.size();
    }
    char bundle_id[256];
    make_bundle_id(conf.organization, conf.identity[0] ? conf.identity : conf.title, bundle_id, sizeof(bundle_id));
    info.bundle_id = bundle_id;

    char dest[1200];
    SDL_snprintf(dest, sizeof(dest), "%s/%s/", out, file_name);
    if (!SDL_CreateDirectory(dest)) {  // an existing one is fine: its files get overwritten
        fprintf(stderr, "cannot create '%s': %s\n", dest, SDL_GetError());
        return 1;
    }

    char error[256];
    char exe[1400], data_dir[1400];
    if (!package_layout(dest, file_name, exe, sizeof(exe), data_dir, sizeof(data_dir), error, sizeof(error))) {
        fprintf(stderr, "%s: %s\n", dest, error);
        return 1;
    }

    scan_folder(scan, "");
    if (scan.failed) return 1;
    u32 scripts = 0;
    SDL_snprintf(path, sizeof(path), "%sdata.pak", data_dir);
    if (!write_pak(scan, path, scripts)) return 1;

    // the game's exe: the windowed player that ships next to nether.exe
    char player[1200];
    SDL_snprintf(player, sizeof(player), "%snether_player%s", SDL_GetBasePath(), kExeSuffix);
    if (!is_file(player)) {
        fprintf(stderr, "missing %s (it ships next to nether%s)\n", player, kExeSuffix);
        return 1;
    }
    if (!SDL_CopyFile(player, exe)) {
        fprintf(stderr, "cannot write '%s': %s\n", exe, SDL_GetError());
        return 1;
    }
    if (!set_exe_resources(exe, info, error, sizeof(error))) {
        fprintf(stderr, "%s: %s\n", exe, error);
        return 1;
    }
    if (conf.icon[0] && !exe_resources_supported()) {
        printf("Note: conf.luau's icon is the window icon; this platform's exe has none.\n");
    }
    char notices[1200];
    SDL_snprintf(notices, sizeof(notices), "%sTHIRD_PARTY_NOTICES.txt", SDL_GetBasePath());
    SDL_snprintf(path, sizeof(path), "%sTHIRD_PARTY_NOTICES.txt", dest);
    if (is_file(notices) && !SDL_CopyFile(notices, path)) {
        fprintf(stderr, "cannot write '%s': %s\n", path, SDL_GetError());
        return 1;
    }

    printf("Packaged %u files (%u scripts compiled) into %s\n", scan.offsets.size(), scripts, dest);
#if defined(SDL_PLATFORM_MACOS)
    printf("Ship the whole folder: %s.app, THIRD_PARTY_NOTICES.txt\n", file_name);
#else
    printf("Ship the whole folder: %s%s, data.pak, THIRD_PARTY_NOTICES.txt\n", file_name, kExeSuffix);
#endif
    return 0;
}

// Runs the newest installer from the latest release (install/install.sh or
// install.ps1), which downloads, verifies and switches to the new version. Only
// for installs the installer made: it leaves .nether-install (holding NETHER_HOME)
// next to the exe. The running exe is never overwritten: versions live side by side.
int cmd_update(int argc, char** argv) {
    if (argc > 3) {
        fprintf(stderr, "usage: nether update [version]\n");
        return 1;
    }
    char marker[1200];
    SDL_snprintf(marker, sizeof(marker), "%s.nether-install", SDL_GetBasePath());
    usize size = 0;
    char* home = static_cast<char*>(SDL_LoadFile(marker, &size));
    if (!home) {
        printf("This copy of NETHER wasn't set up by the installer, so it can't update itself.\n"
               "Get the latest from https://github.com/%s/releases, or install it with:\n"
#if defined(SDL_PLATFORM_WINDOWS)
               "  irm https://github.com/%s/releases/latest/download/install.ps1 | iex\n",
#else
               "  curl -fsSL https://github.com/%s/releases/latest/download/install.sh | sh\n",
#endif
               NETHER_REPO, NETHER_REPO);
        return 1;
    }
    while (size > 0 && (home[size - 1] == '\n' || home[size - 1] == '\r')) home[--size] = '\0';

    SDL_Environment* env = SDL_GetEnvironment();  // what child processes inherit
    SDL_SetEnvironmentVariable(env, "NETHER_HOME", home, true);
    if (argc == 3) SDL_SetEnvironmentVariable(env, "NETHER_VERSION", argv[2], true);
    SDL_free(home);

    printf("NETHER %s: looking for %s...\n", NETHER_RUNTIME_VERSION, argc == 3 ? argv[2] : "the latest release");
    fflush(stdout);
#if defined(SDL_PLATFORM_WINDOWS)
    const char* script = "$ErrorActionPreference='Stop'; [Net.ServicePointManager]::SecurityProtocol = 'Tls12'; "
                         "& ([scriptblock]::Create((Invoke-RestMethod "
                         "'https://github.com/" NETHER_REPO "/releases/latest/download/install.ps1'))) -NoModifyPath";
    const char* args[] = {"powershell", "-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", script, nullptr};
#else
    // to a file first: with `curl | sh` a failed download would look like success
    const char* script =
        "f=$(mktemp) || exit 1; "
        "if curl -fsSL https://github.com/" NETHER_REPO "/releases/latest/download/install.sh -o \"$f\"; "
        "then sh \"$f\" --no-modify-path; rc=$?; "
        "else echo 'nether update: cannot download the installer from https://github.com/" NETHER_REPO "/releases' >&2; rc=1; fi; "
        "rm -f \"$f\"; exit $rc";
    const char* args[] = {"/bin/sh", "-c", script, nullptr};
#endif
    SDL_Process* proc = SDL_CreateProcess(args, false);  // inherits the console: the installer talks directly
    if (!proc) {
        fprintf(stderr, "cannot run the installer: %s\n", SDL_GetError());
        return 1;
    }
    int code = 1;
    SDL_WaitProcess(proc, true, &code);
    SDL_DestroyProcess(proc);
    return code;
}

// ---- update notice: is there a newer release? (curl, which macOS and Windows 10+ ship)

// "1.2.3" > "1.2.0"? Unparseable versions never count as newer.
bool newer_version(const char* candidate, const char* current) {
    u16 a[4], b[4];
    if (!parse_version(candidate, a) || !parse_version(current, b)) return false;
    for (int i = 0; i < 4; ++i) {
        if (a[i] != b[i]) return a[i] > b[i];
    }
    return false;
}

// The latest release's version from GitHub (its /releases/latest redirects to
// /releases/tag/v<version>). Empty on any failure: offline, no release, no curl.
void fetch_latest_version(char* out, usize size, int timeout_seconds) {
    out[0] = '\0';
    char timeout[16];
    SDL_snprintf(timeout, sizeof(timeout), "%d", timeout_seconds);
#if defined(SDL_PLATFORM_WINDOWS)
    const char* null_device = "NUL";
#else
    const char* null_device = "/dev/null";
#endif
    const char*  args[] = {"curl", "-fsLI", "-o", null_device, "-w", "%{url_effective}", "--max-time", timeout,
                           "https://github.com/" NETHER_REPO "/releases/latest", nullptr};
    SDL_Process* proc   = SDL_CreateProcess(args, true);
    if (!proc) return;
    usize length = 0;
    int   code   = 1;
    char* text   = static_cast<char*>(SDL_ReadProcess(proc, &length, &code));
    SDL_DestroyProcess(proc);
    if (!text) return;
    const char* tag = SDL_strstr(text, "/releases/tag/v");
    if (code == 0 && tag) {
        tag += SDL_strlen("/releases/tag/v");
        usize n = 0;
        while (n + 1 < size && ((tag[n] >= '0' && tag[n] <= '9') || tag[n] == '.')) {
            out[n] = tag[n];
            ++n;
        }
        out[n] = '\0';
    }
    SDL_free(text);
}

bool update_check_disabled() {
    const char* off = SDL_getenv("NETHER_NO_UPDATE_CHECK");
    return off && *off && SDL_strcmp(off, "0") != 0;
}

bool installed_by_installer() {
    char marker[1200];
    SDL_snprintf(marker, sizeof(marker), "%s.nether-install", SDL_GetBasePath());
    return is_file(marker);
}

// After a tool command, at most once a day (cached in the user's pref folder):
// tells installer users when `nether update` has something new.
void maybe_notify_update() {
    if (update_check_disabled() || !installed_by_installer()) return;
    char* pref = SDL_GetPrefPath("NETHER", "nether");
    if (!pref) return;
    char cache[1200];
    SDL_snprintf(cache, sizeof(cache), "%supdate-check.txt", pref);
    SDL_free(pref);

    SDL_Time now = 0;
    SDL_GetCurrentTime(&now);
    const long long now_s = static_cast<long long>(now / SDL_NS_PER_SECOND);

    char   latest[32] = "";
    usize  size       = 0;
    char*  text       = static_cast<char*>(SDL_LoadFile(cache, &size));  // "<unix seconds> <version>"
    bool   fresh      = false;
    if (text) {
        char*           rest    = nullptr;
        const long long checked = SDL_strtoll(text, &rest, 10);
        fresh                   = rest != text && now_s - checked < 24 * 60 * 60 && now_s >= checked;
        if (fresh) {
            while (*rest == ' ') ++rest;
            usize n = 0;
            while (n + 1 < sizeof(latest) && ((rest[n] >= '0' && rest[n] <= '9') || rest[n] == '.')) {
                latest[n] = rest[n];
                ++n;
            }
            latest[n] = '\0';
        }
        SDL_free(text);
    }
    if (!fresh) {
        fetch_latest_version(latest, sizeof(latest), 2);
        char line[64];
        SDL_snprintf(line, sizeof(line), "%lld %s\n", now_s, latest);  // a failed check also waits a day
        SDL_SaveFile(cache, line, SDL_strlen(line));
    }
    if (newer_version(latest, NETHER_RUNTIME_VERSION)) {
        fflush(stdout);  // after the command's own output
        fprintf(stderr, "\nNETHER %s is available (you have %s). Update with: nether update\n", latest, NETHER_RUNTIME_VERSION);
    }
}

int cmd_version() {
    printf("NETHER runtime %s\n", NETHER_RUNTIME_VERSION);
    if (update_check_disabled()) return 0;
    char latest[32];
    fetch_latest_version(latest, sizeof(latest), 3);
    if (!latest[0]) return 0;  // offline or no release: nothing to say
    if (newer_version(latest, NETHER_RUNTIME_VERSION)) {
        printf("Latest release: %s. Update with: %s\n", latest,
               installed_by_installer() ? "nether update" : "https://github.com/" NETHER_REPO "/releases");
    } else {
        printf("Up to date.\n");
    }
    return 0;
}

}  // namespace

int run_tool(int argc, char** argv) {
    if (argc < 2) return -1;
    const char* cmd = argv[1];
    int (*tool)(int, char**) = nullptr;
    if (SDL_strcmp(cmd, "new") == 0) tool = cmd_new;
    if (SDL_strcmp(cmd, "package") == 0) tool = cmd_package;
    if (SDL_strcmp(cmd, "check") == 0) tool = cmd_check;
    if (SDL_strcmp(cmd, "editor") == 0) tool = cmd_editor;
    if (tool) {
        const int result = tool(argc, argv);
        maybe_notify_update();
        return result;
    }
    if (SDL_strcmp(cmd, "update") == 0) return cmd_update(argc, argv);
    if (SDL_strcmp(cmd, "help") == 0 || SDL_strcmp(cmd, "--help") == 0 || SDL_strcmp(cmd, "-h") == 0) {
        printf("%s", kUsage);
        return 0;
    }
    if (SDL_strcmp(cmd, "--version") == 0) return cmd_version();
    return -1;
}
