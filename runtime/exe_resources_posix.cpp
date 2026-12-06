// exe_resources.h on macOS/Linux: no icon/version resources in the file, but the
// copy (SDL_CopyFile) drops the execute permission, so set it back. A platform
// file: the only POSIX call in the runtime.

#include "exe_resources.h"

#include <SDL3/SDL.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>

bool exe_resources_supported() { return false; }

bool set_exe_resources(const char* exe_path, const ExeInfo&, char* error, nether::usize error_size) {
    if (chmod(exe_path, 0755) != 0) {
        SDL_snprintf(error, error_size, "cannot make it executable: %s", strerror(errno));
        return false;
    }
    return true;
}
