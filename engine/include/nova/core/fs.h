#pragma once

// File access. All engine and game file reads go through here so platforms
// with special storage rules (consoles: read-only packages, save-data APIs)
// only need this one file changed.
//
// Assets: read-only game data, resolved relative to the asset root. By default
// that is "<executable dir>/assets/"; nova_add_game(... ASSETS dir) copies a
// game's asset folder there after every build.

#include "nova/core/array.h"
#include "nova/core/types.h"

namespace nova::fs {

const char* asset_root();
void        set_asset_root(const char* directory);

// Reads a whole asset ("textures/player.png") into out. Logs and returns false on failure.
bool read_asset(const char* path, Array<u8>& out);

// True if the asset exists as a file (no logging).
bool asset_exists(const char* path);

// Reads a whole file by OS path. Prefer read_asset for game data.
bool read_file(const char* path, Array<u8>& out);

}  // namespace nova::fs
