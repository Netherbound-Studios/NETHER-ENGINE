#pragma once

// Command-line tools of the nether dev runtime (nether.exe; not in shipped games):
//
//   nether new <folder>                      a starter game: conf.luau + main.luau
//   nether package <folder> [--name <name>] [--out <dir>] [--exclude <suffix>]...
//                                          a folder ready to ship: <name>.exe, data.pak,
//                                          THIRD_PARTY_NOTICES.txt
//   nether help | --help, nether --version

#include "nether/app.h"

// Returns -1 when argv is not a tool command (then the runtime runs a game),
// otherwise the process exit code.
int run_tool(int argc, char** argv);

// `nether animate <image | sheet.anim.json>` (animate.cpp): the animation editor, a
// windowed tool. Fills cfg (or sets cfg.exit_code on bad arguments).
bool animate_config(int argc, char** argv, nether::AppConfig& cfg);
