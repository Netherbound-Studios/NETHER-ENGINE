#pragma once

// File access. All engine and game file reads go through here so platforms
// with special storage rules (consoles: read-only packages, save-data APIs)
// only need this one file changed.
//
// Assets are read-only game data addressed by relative path ("gfx/ship.png").
// They are looked up in the mounted sources, newest mount first, then in the
// asset root directory:
//
//   mods/zz_mod/   (mounted last: wins)
//   mods/aa_mod/
//   data.pak       (shipped games)
//   asset root     ("<exe dir>/assets/" by default: dev builds)
//
// At startup the engine mounts "<exe dir>/data.pak" if it exists, then every
// subfolder and .pak in "<exe dir>/mods/" in alphabetical order, so mods can
// replace or add any asset or script. In a macOS app bundle "<exe dir>" is
// Contents/Resources/ (data.pak) and mods/ sits next to the .app.

#include "nether/core/array.h"
#include "nether/core/types.h"

namespace nether::fs {

const char* asset_root();
void        set_asset_root(const char* directory);  // null = back to the default

// Reads a whole asset into out. Logs and returns false on failure.
bool read_asset(const char* path, Array<u8>& out);

// True if the asset exists in any source (no logging).
bool asset_exists(const char* path);

// Lists an asset folder across every source (asset root, mounted folders and
// paks, mods): each name once, sorted bytewise, subfolders with a trailing '/'
// ("levels/"), hidden names (".git") left out. folder "" = the top level.
// Appends the names to out, each NUL-terminated, one after another; returns
// how many. 0 if the folder is empty or exists nowhere.
u32 list_assets(const char* folder, Array<char>& out);

// ---- mounts ----
constexpr i32 kMaxMounts = 32;

bool mount_directory(const char* directory);
bool mount_pak(const char* pak_path);
// Mounts each subfolder and .pak file of mods_dir, alphabetically. Returns how many.
i32  mount_mods(const char* mods_dir);
void unmount_all();
i32  mount_count();
const char* mount_path(i32 index);  // 0 = lowest priority; "" if out of range

// Reads a whole file by OS path. Prefer read_asset for game data.
bool read_file(const char* path, Array<u8>& out);

}  // namespace nether::fs
