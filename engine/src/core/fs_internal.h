#pragma once

namespace nether::fs::detail {

// Mounts "<exe dir>/data.pak" and "<exe dir>/mods/*" if present. Runs before nether_main.
void mount_defaults();
// Unmounts everything (frees the pak indexes).
void shutdown();

}  // namespace nether::fs::detail
