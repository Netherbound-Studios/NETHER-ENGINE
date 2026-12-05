// Listed for a platform that doesn't exist: never compiled, and the game must
// build and run without it (nova.ext.nowhere == nil).

#include "nova/lua/extension.h"

NOVA_EXTENSION(nowhere) { return {}; }
