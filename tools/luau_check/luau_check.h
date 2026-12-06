#pragma once

// Type-checks a NETHER Lua game against the API definitions (nether.d.luau), with the
// runtime's require() rules. Used by `nether check` (runtime/tools.cpp) and the
// nether_luau_check host tool (engine tests).
//
// A plain C interface: the implementation uses Luau.Analysis (STL, exceptions),
// built as its own library with exceptions on; callers may be built without.

#include <stddef.h>

// definitions: the text of nether.d.luau. folder: the game folder. files: paths
// relative to it, or none (file_count 0) for every .luau file in it except
// conf.luau, hidden folders skipped. Prints diagnostics to stderr as
// "file(line,col): kind: message" and a summary to stdout.
// Returns the number of errors (type and syntax errors; lint warnings are printed
// but not counted), or -1 if the definitions themselves are invalid.
int nether_luau_check(const char* definitions, size_t definitions_size, const char* definitions_name,
                    const char* folder, const char* const* files, int file_count, bool strict, bool old_solver);
