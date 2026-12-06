#pragma once

// Player data: saves, settings, profiles. Goes through SDL's user storage, which
// maps to each platform's rules: on PC a per-user folder
// (Windows: %APPDATA%\<organization>\<identity>\), on consoles the save-data
// APIs. Never write next to the executable: an installed game's folder can be
// read-only.
//
//   save::write("settings.json", text, len);
//   Array<u8> bytes;
//   if (save::read("settings.json", bytes)) ...
//
// Names are relative paths inside the game's storage ("profile/slot1.json").
// Each call opens and closes the storage, so every write is committed.

#include "nether/core/array.h"
#include "nether/core/types.h"

namespace nether::save {

// Who the data belongs to. Set before the first read/write (the app layer does
// it from AppConfig::organization / identity).
void set_identity(const char* organization, const char* identity);

bool write(const char* name, const void* data, usize size);
bool read(const char* name, Array<u8>& out);  // false if missing or unreadable (no error log if missing)
bool exists(const char* name);
bool remove(const char* name);

// The folder storage lives in on PC (for "open save folder" buttons and logs); "" elsewhere.
const char* folder();

}  // namespace nether::save
