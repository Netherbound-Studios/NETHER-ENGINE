#pragma once

// `nether package`: the platform part of making the shipped game from the copied
// nether_player exe.
//   Windows: the exe gets the game's icon and version info (exe_resources_win32.cpp).
//   macOS:   a <name>.app bundle: Info.plist, .icns icon, ad-hoc code signature
//            (exe_resources_macos.cpp).
//   Linux:   the execute bit the copy dropped (exe_resources_posix.cpp). An ELF
//            carries no icon: the window icon from conf.luau applies at runtime.

#include "nether/core/types.h"

struct ExeInfo {
    const nether::u8* icon_rgba = nullptr;  // RGBA8, row 0 = top; nullptr = keep the NETHER icon
    nether::u32       icon_width  = 0;
    nether::u32       icon_height = 0;
    nether::u16       version[4]  = {1, 0, 0, 0};
    const char*     version_text = "1.0.0";
    const char*     product      = "";  // UTF-8
    const char*     file_name    = "";  // without .exe
    const char*     company      = "";
    const char*     copyright    = "";
    const nether::u8* icon_png      = nullptr;  // the icon file as is (macOS embeds the PNG)
    nether::usize     icon_png_size = 0;
    const char*     bundle_id     = "";  // macOS CFBundleIdentifier, e.g. "com.studio.game"
};

// True when the packaged game carries the icon (Windows exe, macOS bundle).
bool exe_resources_supported();

// Where the copied player and data.pak go inside dest (a folder ending in '/'),
// creating any folders needed: dest<name>.exe and dest on Windows; on macOS
// dest<name>.app/Contents/MacOS/<name> and .../Contents/Resources/.
bool package_layout(const char* dest, const char* file_name, char* exe_path, nether::usize exe_size, char* data_dir,
                    nether::usize data_size, char* error, nether::usize error_size);

// Finishes the copied player at exe_path (from package_layout): see above. On
// failure writes a message into error.
bool set_exe_resources(const char* exe_path, const ExeInfo& info, char* error, nether::usize error_size);
