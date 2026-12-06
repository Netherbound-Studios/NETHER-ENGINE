// exe_resources.h on macOS: `nether package` makes <name>.app.
//
//   <name>.app/Contents/Info.plist          name, version, bundle id, icon
//   <name>.app/Contents/MacOS/<name>        the copied nether_player
//   <name>.app/Contents/Resources/data.pak  (SDL_GetBasePath() inside a bundle)
//   <name>.app/Contents/Resources/icon.icns conf.luau's icon PNG, else the NETHER icon
//
// then an ad-hoc code signature (codesign -s -) so the bundle is sealed. Shipping
// to players without Gatekeeper warnings also needs a Developer ID signature and
// notarization, done on the finished .app. The only POSIX call is chmod: this is
// the runtime's macOS platform file.

#include "exe_resources.h"

#include "nether/core/array.h"
#include "nether_default_icon.h"  // engine/resources/nether.ico, embedded

#include <SDL3/SDL.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#ifndef NETHER_MACOS_MIN_VERSION
#define NETHER_MACOS_MIN_VERSION "11.0"
#endif

using namespace nether;

namespace {

struct Text {
    Array<char> b;
    void add(const char* s) {
        const u32 n = static_cast<u32>(SDL_strlen(s));
        SDL_memcpy(b.push_n(n), s, n);
    }
    void add_escaped(const char* s) {  // XML text
        for (const char* c = s; *c; ++c) {
            switch (*c) {
                case '&': add("&amp;"); break;
                case '<': add("&lt;"); break;
                case '>': add("&gt;"); break;
                case '"': add("&quot;"); break;
                default: b.push(*c);
            }
        }
    }
    void entry(const char* key, const char* value) {
        add("    <key>");
        add(key);
        add("</key>\n    <string>");
        add_escaped(value);
        add("</string>\n");
    }
};

void put_be32(Array<u8>& out, u32 v) {
    u8* p = out.push_n(4);
    p[0]  = static_cast<u8>(v >> 24);
    p[1]  = static_cast<u8>(v >> 16);
    p[2]  = static_cast<u8>(v >> 8);
    p[3]  = static_cast<u8>(v);
}

u32 read_le32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<u32>(p[3]) << 24); }

// The largest PNG image inside an .ico (Vista-style icons store 256x256 as PNG).
bool png_from_ico(const u8* ico, usize size, const u8*& png, usize& png_size, u32& dim) {
    if (size < 6 || ico[0] != 0 || ico[1] != 0 || ico[2] != 1) return false;
    const u32 count = ico[4] | (ico[5] << 8);
    png             = nullptr;
    dim             = 0;
    for (u32 i = 0; i < count && 6 + (i + 1) * 16 <= size; ++i) {
        const u8* e      = ico + 6 + i * 16;
        const u32 w      = e[0] ? e[0] : 256;
        const u32 bytes  = read_le32(e + 8);
        const u32 offset = read_le32(e + 12);
        if (offset + static_cast<usize>(bytes) > size || bytes < 8) continue;
        if (SDL_memcmp(ico + offset, "\x89PNG", 4) != 0 || w <= dim) continue;
        png      = ico + offset;
        png_size = bytes;
        dim      = w;
    }
    return png != nullptr;
}

// An .icns holding one PNG; the chunk type says its size class (Finder scales it).
void make_icns(const u8* png, usize png_size, u32 dim, Array<u8>& out) {
    const char* type = dim <= 16 ? "icp4" : dim <= 32 ? "icp5" : dim <= 64 ? "icp6" : dim <= 128 ? "ic07"
                     : dim <= 256 ? "ic08" : dim <= 512 ? "ic09" : "ic10";
    out.clear();
    SDL_memcpy(out.push_n(4), "icns", 4);
    put_be32(out, static_cast<u32>(8 + 8 + png_size));
    SDL_memcpy(out.push_n(4), type, 4);
    put_be32(out, static_cast<u32>(8 + png_size));
    SDL_memcpy(out.push_n(static_cast<u32>(png_size)), png, png_size);
}

bool save(const char* path, const void* data, usize size, char* error, usize error_size) {
    if (SDL_SaveFile(path, data, size)) return true;
    SDL_snprintf(error, error_size, "cannot write %s: %s", path, SDL_GetError());
    return false;
}

// "<...>/X.app/Contents/MacOS/X" -> "<...>/X.app/Contents/" (with the slash)
bool contents_dir(const char* exe_path, char* out, usize size) {
    const char* marker = SDL_strstr(exe_path, ".app/Contents/MacOS/");
    if (!marker) return false;
    SDL_snprintf(out, size, "%.*s", static_cast<int>(marker - exe_path + SDL_strlen(".app/Contents/")), exe_path);
    return true;
}

}  // namespace

bool exe_resources_supported() { return true; }

bool package_layout(const char* dest, const char* file_name, char* exe_path, usize exe_size, char* data_dir,
                    usize data_size, char* error, usize error_size) {
    char dir[1400];
    SDL_snprintf(dir, sizeof(dir), "%s%s.app/Contents/MacOS/", dest, file_name);
    SDL_snprintf(exe_path, exe_size, "%s%s", dir, file_name);
    if (!SDL_CreateDirectory(dir)) {
        SDL_snprintf(error, error_size, "cannot create %s: %s", dir, SDL_GetError());
        return false;
    }
    SDL_snprintf(data_dir, data_size, "%s%s.app/Contents/Resources/", dest, file_name);
    if (!SDL_CreateDirectory(data_dir)) {
        SDL_snprintf(error, error_size, "cannot create %s: %s", data_dir, SDL_GetError());
        return false;
    }
    return true;
}

bool set_exe_resources(const char* exe_path, const ExeInfo& info, char* error, usize error_size) {
    if (chmod(exe_path, 0755) != 0) {  // SDL_CopyFile drops the execute bit
        SDL_snprintf(error, error_size, "cannot make it executable: %s", strerror(errno));
        return false;
    }
    char contents[1400], path[1500];
    if (!contents_dir(exe_path, contents, sizeof(contents))) {
        SDL_snprintf(error, error_size, "not inside a .app bundle");
        return false;
    }

    // icon: conf.luau's PNG as is, else the NETHER icon's PNG
    const u8* png      = info.icon_png;
    usize     png_size = info.icon_png_size;
    u32       dim      = info.icon_width > info.icon_height ? info.icon_width : info.icon_height;
    if (!png && !png_from_ico(nether_default_icon, nether_default_icon_size, png, png_size, dim)) png = nullptr;
    if (png) {
        Array<u8> icns;
        make_icns(png, png_size, dim, icns);
        SDL_snprintf(path, sizeof(path), "%sResources/icon.icns", contents);
        if (!save(path, icns.data(), icns.size(), error, error_size)) return false;
    }

    Text plist;
    plist.add("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
              "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
              "<plist version=\"1.0\">\n<dict>\n");
    plist.entry("CFBundleDevelopmentRegion", "en");
    plist.entry("CFBundleExecutable", info.file_name);
    plist.entry("CFBundleIdentifier", info.bundle_id[0] ? info.bundle_id : "com.nether.game");
    plist.entry("CFBundleInfoDictionaryVersion", "6.0");
    plist.entry("CFBundleName", info.product[0] ? info.product : info.file_name);
    plist.entry("CFBundleDisplayName", info.product[0] ? info.product : info.file_name);
    plist.entry("CFBundlePackageType", "APPL");
    plist.entry("CFBundleShortVersionString", info.version_text);
    plist.entry("CFBundleVersion", info.version_text);
    if (png) plist.entry("CFBundleIconFile", "icon");
    if (info.copyright[0]) plist.entry("NSHumanReadableCopyright", info.copyright);
    plist.entry("LSApplicationCategoryType", "public.app-category.games");
    plist.entry("LSMinimumSystemVersion", NETHER_MACOS_MIN_VERSION);
    plist.add("    <key>NSHighResolutionCapable</key>\n    <true/>\n</dict>\n</plist>\n");
    SDL_snprintf(path, sizeof(path), "%sInfo.plist", contents);
    if (!save(path, plist.b.data(), plist.b.size(), error, error_size)) return false;

    // seal the bundle (ad-hoc). The linker's own signature covers only the exe.
    SDL_snprintf(path, sizeof(path), "%.*s", static_cast<int>(SDL_strlen(contents) - SDL_strlen("/Contents/")), contents);
    const char*  args[] = {"/usr/bin/codesign", "--force", "--sign", "-", path, nullptr};
    SDL_Process* proc   = SDL_CreateProcess(args, false);
    int          code   = -1;
    if (!proc || !SDL_WaitProcess(proc, true, &code) || code != 0) {
        SDL_snprintf(error, error_size, "codesign failed (%s)", proc ? "see above" : SDL_GetError());
        if (proc) SDL_DestroyProcess(proc);
        return false;
    }
    SDL_DestroyProcess(proc);
    return true;
}
