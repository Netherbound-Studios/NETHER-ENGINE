// nether_luau_check: type-checks a NETHER Lua game against the API definitions
// (engine/lua/types/nether.d.luau), the way an editor's Luau Language Server does.
// The engine's tests use it to keep nether.d.luau valid and usable.
//
//   nether_luau_check --definitions <nether.d.luau> [--strict] [--solver=old|new] <game folder> [file...]
//
// Exit code 1 on invalid definitions, syntax errors or type errors.

#include "luau_check.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    const char*              definitions = nullptr;
    const char*              folder      = nullptr;
    std::vector<const char*> files;
    bool                     strict = false, old_solver = false, bad = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--definitions") == 0 && i + 1 < argc) definitions = argv[++i];
        else if (std::strcmp(argv[i], "--strict") == 0) strict = true;
        else if (std::strcmp(argv[i], "--solver=old") == 0) old_solver = true;
        else if (std::strcmp(argv[i], "--solver=new") == 0) old_solver = false;
        else if (argv[i][0] == '-') bad = true;
        else if (!folder) folder = argv[i];
        else files.push_back(argv[i]);
    }
    if (bad || !definitions || !folder) {
        fprintf(stderr, "usage: nether_luau_check --definitions <nether.d.luau> [--strict] [--solver=old|new] <game folder> [file...]\n");
        return 2;
    }
    std::ifstream in(definitions, std::ios::binary);
    if (!in) {
        fprintf(stderr, "cannot read %s\n", definitions);
        return 1;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string defs = ss.str();
    const int errors = nether_luau_check(defs.data(), defs.size(), definitions, folder, files.data(), static_cast<int>(files.size()),
                                       strict, old_solver);
    return errors == 0 ? 0 : 1;
}
