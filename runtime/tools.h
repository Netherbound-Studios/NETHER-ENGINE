#pragma once

// Command-line tools of the nether dev runtime (nether.exe; not in shipped games):
//
//   nether new <folder>                      a starter game: conf.luau + main.luau
//   nether package <folder> [--name <name>] [--out <dir>] [--exclude <suffix>]...
//                                          a folder ready to ship: <name>.exe, data.pak,
//                                          THIRD_PARTY_NOTICES.txt
//   nether help | --help, nether --version

// Returns -1 when argv is not a tool command (then the runtime runs a game),
// otherwise the process exit code.
int run_tool(int argc, char** argv);
