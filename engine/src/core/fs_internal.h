#pragma once

namespace nova::fs::detail {

// Mounts "<exe dir>/data.pak" and "<exe dir>/mods/*" if present. Runs before nova_main.
void mount_defaults();
// Unmounts everything (frees the pak indexes).
void shutdown();

}  // namespace nova::fs::detail
