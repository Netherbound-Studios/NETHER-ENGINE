// exe_resources.h on platforms whose executables don't carry icon/version
// resources: nothing to do.

#include "exe_resources.h"

bool exe_resources_supported() { return false; }

bool set_exe_resources(const char*, const ExeInfo&, char*, nether::usize) { return true; }
