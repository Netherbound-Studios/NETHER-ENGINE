// nether::fs tests: asset root, directory mounts, paks, mod overlay order, and
// rejection of bad paths and corrupt paks.

#include "test.h"

#include "core/pak_format.h"
#include "nether/nether.h"

#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_iostream.h>

using namespace nether;

namespace {

char g_tmp[512];

const char* tmp(const char* rel) {
    static char buf[4][768];
    static int  next = 0;
    char*       out  = buf[next++ % 4];
    SDL_snprintf(out, 768, "%s%s", g_tmp, rel);
    return out;
}

void write_file(const char* path, const void* data, usize size) {
    SDL_IOStream* io = SDL_IOFromFile(path, "wb");
    SDL_WriteIO(io, data, size);
    SDL_CloseIO(io);
}

void write_text(const char* path, const char* text) { write_file(path, text, SDL_strlen(text)); }

bool asset_is(const char* asset, const char* expected) {
    Array<u8> bytes;
    if (!fs::read_asset(asset, bytes)) return false;
    return bytes.size() == SDL_strlen(expected) && SDL_memcmp(bytes.data(), expected, bytes.size()) == 0;
}

// Minimal pak writer (the real one is tools/pak). Files must be given sorted.
struct PakFile {
    const char* name;
    const char* text;
};
void write_pak(const char* path, const PakFile* files, u32 count) {
    pak::PakHeader h = {};
    SDL_memcpy(h.magic, pak::kMagic, 4);
    h.version     = pak::kVersion;
    h.entry_count = count;

    Array<u8>        data;
    Array<pak::PakEntry> entries;
    Array<char>      names;
    u64              cursor = sizeof(h);
    for (u32 i = 0; i < count; ++i) {
        const usize len = SDL_strlen(files[i].text);
        pak::PakEntry e = {cursor, len, names.size(), static_cast<u32>(SDL_strlen(files[i].name))};
        entries.push(e);
        for (const char* c = files[i].name; *c; ++c) names.push(*c);
        names.push('\0');
        for (usize b = 0; b < len; ++b) data.push(static_cast<u8>(files[i].text[b]));
        cursor += len;
    }
    h.toc_offset = cursor;
    h.toc_size   = entries.size_bytes() + names.size();

    SDL_IOStream* io = SDL_IOFromFile(path, "wb");
    SDL_WriteIO(io, &h, sizeof(h));
    SDL_WriteIO(io, data.data(), data.size());
    SDL_WriteIO(io, entries.data(), entries.size_bytes());
    SDL_WriteIO(io, names.data(), names.size());
    SDL_CloseIO(io);
}

}  // namespace

NETHER_TEST(asset_root_and_paths) {
    fs::set_asset_root(tmp("root"));
    CHECK(fs::asset_exists("a.txt"));
    CHECK(asset_is("a.txt", "root a"));
    CHECK(asset_is("./sub\\b.txt", "root b"));  // normalized
    CHECK(asset_is("/sub/b.txt", "root b"));
    CHECK(!fs::asset_exists("../escape.txt"));  // can't leave the source
    CHECK(!fs::asset_exists("sub/../a.txt"));
    CHECK(!fs::asset_exists("missing.txt"));
    Array<u8> bytes;
    CHECK(!fs::read_asset("missing.txt", bytes));
}

NETHER_TEST(mounts_override_in_order) {
    fs::set_asset_root(tmp("root"));
    const PakFile files[] = {{"a.txt", "pak a"}, {"only_pak.txt", "pak only"}, {"sub/b.txt", "pak b"}};
    write_pak(tmp("data.pak"), files, 3);

    CHECK(fs::mount_pak(tmp("data.pak")));
    CHECK(fs::mount_count() == 1);
    CHECK(asset_is("a.txt", "pak a"));       // pak beats the asset root
    CHECK(asset_is("sub/b.txt", "pak b"));
    CHECK(asset_is("only_pak.txt", "pak only"));
    CHECK(asset_is("only_root.txt", "root only"));  // root is still the fallback
    CHECK(!fs::asset_exists("sub"));         // directories aren't assets
    CHECK(!fs::asset_exists("a.tx"));        // no prefix matches
    CHECK(!fs::asset_exists("a.txtx"));

    // Mods: subfolders and paks, alphabetical, later wins.
    CHECK(fs::mount_mods(tmp("mods")) == 2);
    CHECK(fs::mount_count() == 3);
    CHECK(asset_is("a.txt", "mod z a"));     // z_mod (dir) mounted after a_mod.pak
    CHECK(asset_is("sub/b.txt", "mod a b")); // only in a_mod.pak
    CHECK(asset_is("only_pak.txt", "pak only"));

    fs::unmount_all();
    CHECK(fs::mount_count() == 0);
    CHECK(asset_is("a.txt", "root a"));
}

// Joins list_assets output as "a|b/|c" for easy comparison.
const char* listing(const char* folder) {
    static char joined[512];
    Array<char> names;
    const u32   n   = fs::list_assets(folder, names);
    usize       len = 0;
    joined[0]       = '\0';
    const char* p   = names.data();
    for (u32 i = 0; i < n; ++i) {
        len += SDL_snprintf(joined + len, sizeof(joined) - len, "%s%s", i ? "|" : "", p);
        p += SDL_strlen(p) + 1;
    }
    return joined;
}

NETHER_TEST(list_assets_merges_sources) {
    fs::set_asset_root(tmp("root"));
    CHECK(SDL_strcmp(listing(""), "a.txt|only_root.txt|sub/") == 0);
    CHECK(SDL_strcmp(listing("sub"), "b.txt") == 0);
    CHECK(SDL_strcmp(listing("./sub/"), "b.txt") == 0);
    CHECK(SDL_strcmp(listing("missing"), "") == 0);
    CHECK(SDL_strcmp(listing("../"), "") == 0);  // can't leave the source

    const PakFile files[] = {{"a.txt", "pak a"}, {"levels/1.json", "{}"}, {"levels/deep/x.bin", "x"}, {"sub/c.txt", "c"}};
    write_pak(tmp("list.pak"), files, 4);
    CHECK(fs::mount_pak(tmp("list.pak")));
    CHECK(fs::mount_mods(tmp("mods")) == 2);  // a_mod.pak (a.txt, sub/b.txt) + z_mod/ (a.txt)
    CHECK(SDL_strcmp(listing(""), "a.txt|levels/|only_root.txt|sub/") == 0);  // each name once
    CHECK(SDL_strcmp(listing("sub"), "b.txt|c.txt") == 0);
    CHECK(SDL_strcmp(listing("levels"), "1.json|deep/") == 0);
    CHECK(SDL_strcmp(listing("levels/deep"), "x.bin") == 0);
    fs::unmount_all();
}

NETHER_TEST(rejects_bad_paks) {
    write_text(tmp("garbage.pak"), "definitely not a pak file, just text");
    CHECK(!fs::mount_pak(tmp("garbage.pak")));
    CHECK(!fs::mount_pak(tmp("nope.pak")));
    CHECK(!fs::mount_directory(tmp("nope_dir")));

    // A header whose table of contents points past the end of the file.
    pak::PakHeader h = {};
    SDL_memcpy(h.magic, pak::kMagic, 4);
    h.version     = pak::kVersion;
    h.entry_count = 1000;
    h.toc_offset  = sizeof(h);
    h.toc_size    = 1000 * sizeof(pak::PakEntry);
    write_file(tmp("truncated.pak"), &h, sizeof(h));
    CHECK(!fs::mount_pak(tmp("truncated.pak")));

    // An entry whose data runs past the end of the file.
    struct {
        pak::PakHeader h;
        pak::PakEntry  e;
        char           name[6];
    } bad = {};
    SDL_memcpy(bad.h.magic, pak::kMagic, 4);
    bad.h.version     = pak::kVersion;
    bad.h.entry_count = 1;
    bad.h.toc_offset  = sizeof(pak::PakHeader);
    bad.h.toc_size    = sizeof(pak::PakEntry) + 6;
    bad.e             = {0, 1u << 30, 0, 5};
    SDL_memcpy(bad.name, "a.txt", 6);
    write_file(tmp("bad_entry.pak"), &bad, sizeof(pak::PakHeader) + sizeof(pak::PakEntry) + 6);
    CHECK(!fs::mount_pak(tmp("bad_entry.pak")));

    CHECK(fs::mount_count() == 0);
}

int main(int, char**) {
    SDL_snprintf(g_tmp, sizeof(g_tmp), "%s", NETHER_TEST_TMP_DIR);
    SDL_RemovePath(tmp("mods/z_mod/a.txt"));
    SDL_CreateDirectory(tmp("root/sub"));
    SDL_CreateDirectory(tmp("mods/z_mod"));
    write_text(tmp("root/a.txt"), "root a");
    write_text(tmp("root/sub/b.txt"), "root b");
    write_text(tmp("root/only_root.txt"), "root only");
    write_text(tmp("escape.txt"), "outside");
    write_text(tmp("mods/z_mod/a.txt"), "mod z a");
    const PakFile mod_files[] = {{"a.txt", "mod a a"}, {"sub/b.txt", "mod a b"}};
    write_pak(tmp("mods/a_mod.pak"), mod_files, 2);
    write_text(tmp("mods/readme.txt"), "not a mod: ignored");

    const int result = nether_test::run_all();
    fs::unmount_all();
    fs::set_asset_root(nullptr);
    return result;
}
