#pragma once

// `nova package`: gives the copied nova_player exe the game's icon and version
// info. Windows only (exe_resources_win32.cpp); elsewhere it does nothing (an
// ELF or a Mac bundle carries its icon differently: the window icon from
// conf.luau still applies there at runtime).

#include "nova/core/types.h"

struct ExeInfo {
    const nova::u8* icon_rgba = nullptr;  // RGBA8, row 0 = top; nullptr = keep the NOVA icon
    nova::u32       icon_width  = 0;
    nova::u32       icon_height = 0;
    nova::u16       version[4]  = {1, 0, 0, 0};
    const char*     version_text = "1.0.0";
    const char*     product      = "";  // UTF-8
    const char*     file_name    = "";  // without .exe
    const char*     company      = "";
    const char*     copyright    = "";
};

// True when the platform's exes carry these (Windows).
bool exe_resources_supported();

// Rewrites the icon and version resources of the exe at path (UTF-8). On failure
// writes a message into error.
bool set_exe_resources(const char* exe_path, const ExeInfo& info, char* error, nova::usize error_size);
