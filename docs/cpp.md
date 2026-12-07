# C++ and extensions

Use the engine from C++ when you want your own executable (name, icon, version info),
native code next to your Luau scripts, or a game written entirely in C++.

## Build the engine from source

=== "macOS"

    Needs Xcode's command line tools (`xcode-select --install`) and CMake + Ninja
    (`brew install cmake ninja`).

    ```sh
    cmake --preset ninja
    cmake --build --preset ninja-debug       # or ninja-release
    ctest --preset ninja-debug               # tests (some draw on the real GPU)
    build/ninja/bin/Debug/nether games/lua_demo
    ```

=== "Linux"

    Needs GCC 12+ (or clang 15+), CMake 3.26+, Ninja and SDL's build dependencies. On
    Ubuntu/Debian:

    ```sh
    sudo apt install g++-12 ninja-build pkg-config libasound2-dev libpulse-dev libpipewire-0.3-dev libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libdrm-dev libgbm-dev libegl1-mesa-dev libgles2-mesa-dev libwayland-dev libdecor-0-dev libdbus-1-dev libudev-dev libibus-1.0-dev
    cmake --preset ninja
    cmake --build --preset ninja-debug
    ctest --preset ninja-debug               # GPU tests need Vulkan (lavapipe works)
    build/ninja/bin/Debug/nether games/lua_demo
    ```

    The engine loads X11/Wayland, audio and Vulkan at runtime: players need none of these
    packages.

=== "Windows"

    Needs the [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/)
    (workload "Desktop development with C++"; it includes CMake) and git.

    ```
    cmake --preset vs2022
    cmake --build --preset vs-debug          # or vs-release
    ctest --preset vs-debug
    build/vs2022/bin/Debug/nether.exe games/lua_demo
    ```

Dependencies (SDL3, Luau, stb, glslang, SPIRV-Cross) are downloaded and built by CMake,
pinned by hash. The first configure takes a while.

## Use the engine from your game's repo

A game pulls the engine in with CMake's FetchContent:

```cmake
cmake_minimum_required(VERSION 3.26)
project(MyGame VERSION 1.0.0 LANGUAGES C CXX)

include(FetchContent)
FetchContent_Declare(NetherEngine
    GIT_REPOSITORY https://github.com/Netherbound-Studios/NETHER-ENGINE.git
    GIT_TAG        v0.1.0)
FetchContent_MakeAvailable(NetherEngine)
nether_project_defaults()

# A Luau game: the runtime built as your exe, running the assets folder.
nether_add_lua_game(my_game
    FOLDER    ${CMAKE_CURRENT_SOURCE_DIR}/assets
    PRODUCT   "My Game"
    VERSION   ${PROJECT_VERSION}
    COMPANY   "My Studio"
    ICON      icon.ico
    EXTENSIONS discord)            # optional native extensions, see below
nether_package(my_game)            # adds the package_my_game target

# Or a C++ game:
# nether_add_game(my_game SOURCES main.cpp ASSETS assets PRODUCT "My Game" VERSION ${PROJECT_VERSION})
```

To work on the engine and a game together, point CMake at a local engine checkout:
`-DFETCHCONTENT_SOURCE_DIR_NETHERENGINE=../NETHER-ENGINE`.

## A game in C++

The engine owns the main loop. A game implements `nether_main()` and returns plain
callbacks:

```cpp
#include "nether/nether.h"

using namespace nether;

namespace {

struct Game {
    gfx::Texture  ship;
    input::Action left, right;
    Vec2          position = {100, 100};
};
Game g_game;

bool init(void* user) {
    auto& g = *static_cast<Game*>(user);
    g.ship  = gfx::load_texture("ship.png", gfx::Filter::Nearest);
    g.left  = input::action("left");
    g.right = input::action("right");
    input::bind(g.left, input::Key::Left);
    input::bind(g.right, input::Key::Right);
    input::bind(g.left, input::GamepadAxis::LeftX, -1.0f);
    input::bind(g.right, input::GamepadAxis::LeftX, +1.0f);
    return true;
}

void fixed_update(void* user) {  // fixed_hz (60) times a second
    auto& g = *static_cast<Game*>(user);
    g.position.x += 3.0f * input::action_axis(g.left, g.right);
}

void render(void* user, gfx::Frame& frame) {
    auto& g = *static_cast<Game*>(user);
    draw::begin(frame, {.clear = true, .clear_color = gfx::rgba(0x1a1c2cff)});
    draw::texture(g.ship, g.position);
    draw::text("Arrow keys or the left stick", {16, 16});
    draw::end();
}

void shutdown(void* user) { gfx::destroy_texture(static_cast<Game*>(user)->ship); }

}  // namespace

AppConfig nether_main(int, char**) {
    AppConfig cfg;
    cfg.title        = "My Game";
    cfg.user         = &g_game;
    cfg.init         = init;
    cfg.fixed_update = fixed_update;
    cfg.render       = render;
    cfg.shutdown     = shutdown;
    return cfg;
}
```

Assets load from the `ASSETS` folder (copied next to the exe while developing, packed into
`data.pak` when shipping). The headers under
[`engine/include/nether/`](https://github.com/Netherbound-Studios/NETHER-ENGINE/tree/main/engine/include/nether)
document every function: `app.h`, `gfx/draw.h`, `gfx/texture.h`, `gfx/font.h`,
`gfx/effect.h`, `input/input.h`, `audio/audio.h`, `core/fs.h`, `core/save.h`.

The engine is written "C-ish" for console portability: no exceptions or RTTI, handles
instead of pointers, and all platform access through SDL. Your game code doesn't have to
follow those rules, but anything you want to run on consoles should.

## Collision and physics

`nether/physics/physics.h` is the same system as `nether.physics` in Lua, with handles:

```cpp
physics::create({.x = 0, .y = 400, .w = 640, .h = 32, .tag = "floor"});
physics::Body player = physics::create({.kind = physics::Kind::Character,
                                        .x = 100, .y = 300, .w = 16, .h = 24, .tag = "player"});

void fixed_update(void*) {   // each tick
    vy += 0.5f;
    physics::MoveResult r = physics::move(player, {dx, vy});
    if (r.on_ground) vy = 0;
    physics::step(1.0f / 60.0f);
    for (const physics::Contact& c : physics::contacts()) {
        if (c.self == player && c.began && SDL_strcmp(physics::tag(c.other), "coin") == 0) {
            physics::destroy(c.other);
        }
    }
}
```

In C++ you call `physics::step` yourself (the Lua runtime does it after `nether.tick`).
`physics::draw_debug()` inside a draw pass shows every body.

## Tilemaps

`nether/tilemap/tilemap.h` loads Tiled (`.tmj`) and LDtk (`.ldtk`) maps:

```cpp
tilemap::Map map = tilemap::load("maps/level1.tmj");
tilemap::build_collision(map);               // physics bodies for solid tiles
for (u32 i = 0; i < tilemap::object_count(map); ++i) {
    const tilemap::Object& o = tilemap::object(map, i);
    if (SDL_strcmp(o.type, "Coin") == 0) spawn_coin(o.x, o.y);
}
// in render, after draw::set_camera: only visible tiles are drawn
tilemap::draw(map);
```

What counts as solid, and the supported editor features, are listed in the header and in
the [Lua API reference](lua-api.md#nethertilemap).

## Native extensions

Extensions expose C++ to Luau scripts as `nether.ext.<name>`: platform SDKs (Steam,
Discord, console services) or heavy systems. They are compiled into your exe, never loaded
at runtime, and `nil` to scripts on platforms they don't support.

```cmake
nether_add_extension(discord SOURCES discord_ext.cpp PLATFORMS Windows Darwin)
nether_add_lua_game(my_game FOLDER assets EXTENSIONS discord PRODUCT "My Game")
```

One source file defines the extension with `NETHER_EXTENSION(discord)`; see
[`extension.h`](https://github.com/Netherbound-Studios/NETHER-ENGINE/blob/main/engine/lua/include/nether/lua/extension.h)
for its hooks (init, open, update, shutdown) and how to add Lua functions.

## Shipping

```sh
cmake --build --preset ninja-release --target package_my_game   # macOS, Linux
cmake --build --preset vs-release --target package_my_game      # Windows
```

writes `dist/<Product>-<version>-<platform>/` and a zip:

- **Windows**: `<Product>.exe` with your icon and version info, `data.pak`,
  `THIRD_PARTY_NOTICES.txt`. The C++ runtime is linked statically: players install
  nothing.
- **macOS**: `<Product>.app` (Info.plist, icon, `data.pak` inside), signed ad-hoc by
  default. Set `-DNETHER_CODESIGN_IDENTITY="Developer ID Application: ..."` to sign for
  distribution, then notarize the app. `BUNDLE_ID` in `nether_add_game` sets its
  identifier (default `com.<company>.<name>`).

- **Linux**: the executable, `data.pak` and `THIRD_PARTY_NOTICES.txt`. The C++ runtime
  is linked in, so it needs only glibc 2.35+ (the build machine's glibc: build on the
  oldest distro you support). It runs on the Steam Deck as is.

Packaging a Debug build is refused. Players can drop mods into a `mods/` folder next to
the exe (on macOS, next to the `.app`).
