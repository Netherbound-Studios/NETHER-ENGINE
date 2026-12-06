// Listed for a platform that doesn't exist: never compiled, and the game must
// build and run without it (nether.ext.nowhere == nil).

#include "nether/lua/extension.h"

NETHER_EXTENSION(nowhere) { return {}; }
