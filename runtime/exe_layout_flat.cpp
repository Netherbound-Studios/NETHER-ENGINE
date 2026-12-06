// exe_resources.h package_layout() everywhere but macOS: the exe and data.pak
// side by side in the dist folder.

#include "exe_resources.h"

#include <SDL3/SDL_stdinc.h>

bool package_layout(const char* dest, const char* file_name, char* exe_path, nether::usize exe_size, char* data_dir,
                    nether::usize data_size, char*, nether::usize) {
#if defined(SDL_PLATFORM_WINDOWS)
    SDL_snprintf(exe_path, exe_size, "%s%s.exe", dest, file_name);
#else
    SDL_snprintf(exe_path, exe_size, "%s%s", dest, file_name);
#endif
    SDL_strlcpy(data_dir, dest, data_size);
    return true;
}
