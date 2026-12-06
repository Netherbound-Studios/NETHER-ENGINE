# NETHER ENGINE

**Documentation: https://netherbound-studios.github.io/NETHER-ENGINE/**

A 2D game engine in C++20 on [SDL3](https://libsdl.org), built to make games three ways:

- **Pure Luau**: a folder of scripts and assets, run by the `nether` runtime. No compiler
  needed. ([Lua API reference](docs/lua-api.md))
- **C++ + Luau**: native code where it matters (platform SDKs, heavy systems) as
  extensions, gameplay in scripts.
- **Pure C++**: link the engine library and write the game against its C-style API.

PC first (Windows, macOS and Linux, including the Steam Deck); written to stay portable to consoles through SDL3's console
ports: no exceptions or RTTI, all platform access through SDL, rendering through SDL_GPU
(Direct3D 12, Vulkan, Metal), Luau interpreted only (no JIT).

What's in it: sprite/shape/text batching, render targets, blend modes and custom HLSL
pixel shaders, TrueType fonts, keyboard/mouse/4 gamepads with action bindings, rumble and
text input, a software audio mixer (WAV, OGG, streamed music, buses), a fixed-rate game
tick, save data, a virtual file system with `.pak` archives and drop-in mods, hot reload
of scripts, editor autocomplete and type checking for the Lua API, and one-command
packaging (with your icon and version info).

## Make a game in Luau (no C++)

Install the `nether` command:

```sh
# macOS and Linux
curl -fsSL https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.sh | sh
```

```powershell
# Windows (PowerShell)
irm https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.ps1 | iex
```

It goes into `~/.nether` (Windows: `%LOCALAPPDATA%\nether`), is added to your PATH and checked
against the release's SHA256SUMS. Later, `nether update` gets the newest version (`nether update
0.3.0` a specific one). Options: a specific version (`| sh -s -- --version 0.2.0`, or
`$env:NETHER_VERSION` on Windows), `--no-modify-path`, `--uninstall`.

Or download the runtime zip for your system from the
[releases](https://github.com/Netherbound-Studios/NETHER-ENGINE/releases) and unzip it anywhere. Then:

```
nether new mygame       # a starter game
nether mygame           # run it; F5 reloads the scripts
nether package mygame   # dist/<title>/: the exe + data.pak (macOS: a .app), ready to ship
```

The zip's [README](docs/runtime-readme.md) walks through it, and
[docs/lua-api.md](docs/lua-api.md) lists every function. `games/lua_demo` is a small
complete game.

## Build from source

macOS: Xcode's command line tools (`xcode-select --install`) and CMake + Ninja
(`brew install cmake ninja`), then `cmake --preset ninja`, `cmake --build --preset
ninja-debug`, `ctest --preset ninja-debug`. Everything runs on Metal.

Windows: needs the [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
(workload "Desktop development with C++"; it includes CMake) and git. Dependencies (SDL3,
Luau, stb, glslang...) are downloaded and built by CMake, pinned by hash.

```
cmake --preset vs2022
cmake --build --preset vs-debug          # or vs-release
ctest --preset vs-debug                  # tests (some draw on the real GPU)
build/vs2022/bin/Debug/nether.exe games/lua_demo
```

Release packages:

```
cmake --build --preset vs-release --target package_runtime      # the runtime zip above
cmake --build --preset vs-release --target package_orb_runner   # a game, see below
```

Both land in `dist/`.

## Use the engine from a game repo

A game with its own exe (name, icon, version info, native extensions) pulls the engine in
with CMake:

```cmake
cmake_minimum_required(VERSION 3.26)
project(MyGame VERSION 1.0.0 LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(NetherEngine
    GIT_REPOSITORY https://github.com/Netherbound-Studios/NETHER-ENGINE.git
    GIT_TAG        <commit>)
FetchContent_MakeAvailable(NetherEngine)
nether_project_defaults()

# A Luau game: the runtime built as your exe, running the assets folder.
nether_add_lua_game(my_game
    FOLDER    ${CMAKE_CURRENT_SOURCE_DIR}/assets
    PRODUCT   "My Game"
    VERSION   ${PROJECT_VERSION}
    ICON      icon.ico
    EXTENSIONS discord)            # optional native extensions, see below
nether_package(my_game)              # package_my_game -> dist/

# Or a C++ game: nether_add_game(my_game SOURCES main.cpp ASSETS assets)
```

**Native extensions** expose C++ to scripts as `nether.ext.<name>`: define one with
`NETHER_EXTENSION(name)` (see [extension.h](engine/lua/include/nether/lua/extension.h)) and
`nether_add_extension(name SOURCES ... [PLATFORMS Windows ...])`. They are compiled in,
never loaded at runtime, and absent (`nil`) on platforms they don't support.

[NOVA LANCER](https://github.com/Netherbound-Studios/NOVA-LANCER-LUA) is a complete game
built this way, with a Discord Rich Presence extension.

## Repository layout

| Path | |
|---|---|
| `engine/` | the library: `include/nether/` public headers, `src/` implementation, `lua/` the Luau bindings |
| `runtime/` | `nether.exe` (run / new / package) and `nether_player.exe` |
| `games/` | `lua_demo` (Orb Runner, pure Luau), `sandbox` (C++ test bed) |
| `tests/` | test executables, run by ctest |
| `tools/` | host tools: shader compiler, pak builder |
| `install/` | `install.sh` / `install.ps1`: the installers (attached to every release) |
| `cmake/` | build functions: `nether_add_game`, `nether_add_lua_game`, `nether_add_extension`, `nether_package` |
| `docs/` | Lua API reference, runtime README |

Contributing: see [CONTRIBUTING.md](CONTRIBUTING.md) (build, code rules, PRs, releases).
Changes per version: [CHANGELOG.md](CHANGELOG.md).

## License

NETHER is released under the [zlib license](LICENSE): use it for anything, commercial games
included, and change it freely. Crediting NETHER in a shipped game is appreciated but not
required. Your games, scripts and assets are yours, under any terms you choose.

Third-party licenses are collected into `THIRD_PARTY_NOTICES.txt` at build time and ship
with every package.
