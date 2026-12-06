// exe_resources.h on Windows: the platform file of `nether package` (raw Win32 is
// allowed here only). Replaces RT_GROUP_ICON/RT_ICON and RT_VERSION in the
// copied player exe with UpdateResource, like rc.exe would have written them.

#include "exe_resources.h"

#include "nether/core/array.h"

#include <SDL3/SDL_stdinc.h>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

using namespace nether;

namespace {

constexpr WORD kLang = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);
// RT_* as wide names (the build isn't UNICODE, so the macros are the narrow ones)
const LPCWSTR kIcon      = MAKEINTRESOURCEW(3);
const LPCWSTR kGroupIcon = MAKEINTRESOURCEW(14);
const LPCWSTR kVersion   = MAKEINTRESOURCEW(16);
constexpr u32  kIconSizes[] = {256, 64, 48, 32, 24, 16};

void set_error(char* error, usize size, const char* what) {
    SDL_snprintf(error, size, "%s (Windows error %lu)", what, static_cast<unsigned long>(GetLastError()));
}

// UTF-8 -> UTF-16, null-terminated.
void widen(const char* utf8, Array<wchar_t>& out) {
    out.clear();
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8 ? utf8 : "", -1, nullptr, 0);
    out.resize(static_cast<u32>(n > 0 ? n : 1));
    out[0] = 0;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, utf8 ? utf8 : "", -1, out.data(), n);
}

// ---- existing resources (to delete)

struct Existing {
    LPCWSTR type;
    WORD    id;
    WORD    lang;
};

struct Enumeration {
    Array<Existing> found;
    LPCWSTR         type = nullptr;
    WORD            id   = 0;
};

BOOL CALLBACK on_language(HMODULE, LPCWSTR, LPCWSTR, WORD lang, LONG_PTR user) {
    Enumeration* e = reinterpret_cast<Enumeration*>(user);
    e->found.push({e->type, e->id, lang});
    return TRUE;
}

BOOL CALLBACK on_name(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR user) {
    if (!IS_INTRESOURCE(name)) return TRUE;  // the player only has numbered ones
    Enumeration* e = reinterpret_cast<Enumeration*>(user);
    e->type        = type;
    e->id          = static_cast<WORD>(reinterpret_cast<ULONG_PTR>(name));
    EnumResourceLanguagesW(module, type, name, on_language, user);
    return TRUE;
}

// ---- icon images: 32-bit DIBs (BITMAPINFOHEADER + BGRA bottom-up + AND mask)

// The source centered in a square (transparent margins), box-filtered to size x
// size with premultiplied alpha; appended to out as an icon DIB.
void append_icon_dib(const ExeInfo& info, u32 size, Array<u8>& out) {
    const u32 sw = info.icon_width, sh = info.icon_height;
    const u32 side = sw > sh ? sw : sh;
    const f32 ox = static_cast<f32>(side - sw) * 0.5f, oy = static_cast<f32>(side - sh) * 0.5f;
    const f32 scale = static_cast<f32>(side) / static_cast<f32>(size);

    BITMAPINFOHEADER header = {};
    header.biSize     = sizeof(header);
    header.biWidth    = static_cast<LONG>(size);
    header.biHeight   = static_cast<LONG>(size * 2);  // color + mask
    header.biPlanes   = 1;
    header.biBitCount = 32;
    const u32 at      = out.size();
    const u32 mask_row = ((size + 31) / 32) * 4;
    out.resize(at + sizeof(header) + size * size * 4 + mask_row * size);
    SDL_memcpy(out.data() + at, &header, sizeof(header));
    u8* pixels = out.data() + at + sizeof(header);
    u8* mask   = pixels + size * size * 4;
    SDL_memset(mask, 0, mask_row * size);

    for (u32 y = 0; y < size; ++y) {
        for (u32 x = 0; x < size; ++x) {
            // source area of this pixel, in source pixel coordinates
            const f32 x0 = static_cast<f32>(x) * scale - ox, x1 = x0 + scale;
            const f32 y0 = static_cast<f32>(y) * scale - oy, y1 = y0 + scale;
            i32 ix0 = static_cast<i32>(SDL_floorf(x0)), ix1 = static_cast<i32>(SDL_ceilf(x1));
            i32 iy0 = static_cast<i32>(SDL_floorf(y0)), iy1 = static_cast<i32>(SDL_ceilf(y1));
            if (ix1 <= ix0) ix1 = ix0 + 1;
            if (iy1 <= iy0) iy1 = iy0 + 1;
            f32 r = 0, g = 0, b = 0, a = 0, n = 0;
            for (i32 sy = iy0; sy < iy1; ++sy) {
                for (i32 sx = ix0; sx < ix1; ++sx) {
                    n += 1;
                    if (sx < 0 || sy < 0 || sx >= static_cast<i32>(sw) || sy >= static_cast<i32>(sh)) continue;
                    const u8* p  = info.icon_rgba + (static_cast<u32>(sy) * sw + static_cast<u32>(sx)) * 4;
                    const f32 pa = p[3] / 255.0f;
                    r += p[0] * pa;
                    g += p[1] * pa;
                    b += p[2] * pa;
                    a += pa;
                }
            }
            u8* d = pixels + ((size - 1 - y) * size + x) * 4;  // bottom-up
            if (a > 0) {
                d[0] = static_cast<u8>(SDL_min(b / a, 255.0f));
                d[1] = static_cast<u8>(SDL_min(g / a, 255.0f));
                d[2] = static_cast<u8>(SDL_min(r / a, 255.0f));
            } else {
                d[0] = d[1] = d[2] = 0;
            }
            const u8 alpha = static_cast<u8>(SDL_min(a / n * 255.0f + 0.5f, 255.0f));
            d[3]           = alpha;
            if (alpha == 0) mask[(size - 1 - y) * mask_row + x / 8] |= static_cast<u8>(0x80 >> (x % 8));
        }
    }
}

#pragma pack(push, 2)
struct GroupHeader {
    WORD reserved;
    WORD type;  // 1 = icon
    WORD count;
};
struct GroupEntry {
    BYTE  width;  // 0 = 256
    BYTE  height;
    BYTE  colors;
    BYTE  reserved;
    WORD  planes;
    WORD  bit_count;
    DWORD bytes;
    WORD  id;  // kIcon id
};
#pragma pack(pop)

// ---- VS_VERSIONINFO

struct VersionWriter {
    Array<u8> b;

    void put(const void* data, usize size) {
        const u32 at = b.size();
        b.resize(at + static_cast<u32>(size));
        SDL_memcpy(b.data() + at, data, size);
    }
    void put_u16(u16 v) { put(&v, 2); }
    void align() {
        while (b.size() % 4) b.push(0);
    }
    void put_wide(const wchar_t* s) { put(s, (SDL_wcslen(s) + 1) * sizeof(wchar_t)); }

    // wLength, wValueLength, wType, szKey, padding; the value follows.
    u32 begin(const wchar_t* key, u16 value_length, u16 type) {
        align();
        const u32 at = b.size();
        put_u16(0);  // patched by end()
        put_u16(value_length);
        put_u16(type);
        put_wide(key);
        align();
        return at;
    }
    void end(u32 at) {
        const u16 length = static_cast<u16>(b.size() - at);
        SDL_memcpy(b.data() + at, &length, 2);
    }
    void string(const wchar_t* key, const char* utf8) {
        Array<wchar_t> value;
        widen(utf8, value);
        const u32 at = begin(key, static_cast<u16>(SDL_wcslen(value.data()) + 1), 1);
        put_wide(value.data());
        end(at);
    }
};

void build_version(const ExeInfo& info, Array<u8>& out) {
    VS_FIXEDFILEINFO fixed = {};
    fixed.dwSignature      = 0xFEEF04BD;
    fixed.dwStrucVersion   = 0x00010000;
    fixed.dwFileVersionMS  = (static_cast<DWORD>(info.version[0]) << 16) | info.version[1];
    fixed.dwFileVersionLS  = (static_cast<DWORD>(info.version[2]) << 16) | info.version[3];
    fixed.dwProductVersionMS = fixed.dwFileVersionMS;
    fixed.dwProductVersionLS = fixed.dwFileVersionLS;
    fixed.dwFileFlagsMask  = VS_FFI_FILEFLAGSMASK;
    fixed.dwFileOS         = VOS_NT_WINDOWS32;
    fixed.dwFileType       = VFT_APP;

    char original[160];
    SDL_snprintf(original, sizeof(original), "%s.exe", info.file_name);

    VersionWriter w;
    const u32     root = w.begin(L"VS_VERSION_INFO", sizeof(fixed), 0);
    w.put(&fixed, sizeof(fixed));
    const u32 sfi   = w.begin(L"StringFileInfo", 0, 1);
    const u32 table = w.begin(L"040904b0", 0, 1);
    w.string(L"CompanyName", info.company);
    w.string(L"FileDescription", info.product);
    w.string(L"FileVersion", info.version_text);
    w.string(L"InternalName", info.file_name);
    w.string(L"LegalCopyright", info.copyright);
    w.string(L"OriginalFilename", original);
    w.string(L"ProductName", info.product);
    w.string(L"ProductVersion", info.version_text);
    w.end(table);
    w.end(sfi);
    const u32 vfi = w.begin(L"VarFileInfo", 0, 1);
    const u32 var = w.begin(L"Translation", 4, 0);
    w.put_u16(0x0409);
    w.put_u16(1200);  // UTF-16
    w.end(var);
    w.end(vfi);
    w.end(root);
    out.clear();
    out.resize(w.b.size());
    SDL_memcpy(out.data(), w.b.data(), w.b.size());
}

}  // namespace

bool exe_resources_supported() { return true; }

bool set_exe_resources(const char* exe_path, const ExeInfo& info, char* error, usize error_size) {
    Array<wchar_t> path;
    widen(exe_path, path);

    // what the player has now, to replace (icons, groups, version; any language)
    Enumeration existing;
    {
        HMODULE module = LoadLibraryExW(path.data(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        if (!module) {
            set_error(error, error_size, "cannot open the exe");
            return false;
        }
        if (info.icon_rgba) {
            EnumResourceNamesW(module, kGroupIcon, on_name, reinterpret_cast<LONG_PTR>(&existing));
            EnumResourceNamesW(module, kIcon, on_name, reinterpret_cast<LONG_PTR>(&existing));
        }
        EnumResourceNamesW(module, kVersion, on_name, reinterpret_cast<LONG_PTR>(&existing));
        FreeLibrary(module);
    }

    HANDLE update = BeginUpdateResourceW(path.data(), FALSE);
    if (!update) {
        set_error(error, error_size, "cannot update the exe's resources");
        return false;
    }
    bool ok = true;
    for (const Existing& e : existing.found) {
        ok = ok && UpdateResourceW(update, e.type, MAKEINTRESOURCEW(e.id), e.lang, nullptr, 0);
    }

    if (ok && info.icon_rgba) {
        constexpr u32 kCount = sizeof(kIconSizes) / sizeof(kIconSizes[0]);
        Array<u8>     group;
        group.resize(sizeof(GroupHeader) + kCount * sizeof(GroupEntry));
        GroupHeader header = {0, 1, static_cast<WORD>(kCount)};
        SDL_memcpy(group.data(), &header, sizeof(header));
        for (u32 i = 0; i < kCount && ok; ++i) {
            const u32 size = kIconSizes[i];
            Array<u8> dib;
            append_icon_dib(info, size, dib);
            const WORD id = static_cast<WORD>(i + 1);
            ok = UpdateResourceW(update, kIcon, MAKEINTRESOURCEW(id), kLang, dib.data(), dib.size()) != FALSE;
            GroupEntry entry = {};
            entry.width      = static_cast<BYTE>(size >= 256 ? 0 : size);
            entry.height     = entry.width;
            entry.planes     = 1;
            entry.bit_count  = 32;
            entry.bytes      = dib.size();
            entry.id         = id;
            SDL_memcpy(group.data() + sizeof(GroupHeader) + i * sizeof(GroupEntry), &entry, sizeof(entry));
        }
        ok = ok && UpdateResourceW(update, kGroupIcon, MAKEINTRESOURCEW(1), kLang, group.data(), group.size());
    }

    if (ok) {
        Array<u8> version;
        build_version(info, version);
        ok = UpdateResourceW(update, kVersion, MAKEINTRESOURCEW(VS_VERSION_INFO), kLang, version.data(), version.size()) != FALSE;
    }

    if (!ok) {
        set_error(error, error_size, "cannot write the exe's resources");
        EndUpdateResourceW(update, TRUE);  // discard
        return false;
    }
    if (!EndUpdateResourceW(update, FALSE)) {
        set_error(error, error_size, "cannot save the exe's resources");
        return false;
    }
    return true;
}
