# NETHER ENGINE

A 2D game engine in C++20 on [SDL3](https://libsdl.org), for making games three ways:

- **Pure Luau**: a folder of scripts and assets, run by the `nether` command. No compiler
  needed. Start with [Getting started](getting-started.md).
- **C++ + Luau**: gameplay in scripts, native code where it matters (platform SDKs, heavy
  systems) as [extensions](cpp.md#native-extensions).
- **Pure C++**: link the engine library and write the game against its C-style API. See
  [C++ and extensions](cpp.md).

Runs on Windows, macOS (Apple silicon and Intel) and Linux (x86_64, arm64, Steam Deck),
rendering through SDL_GPU on Direct3D 12, Vulkan or Metal. Written to stay portable to game consoles: no exceptions or RTTI, all
platform access through SDL, Luau interpreted only (no JIT).

## Install

=== "macOS / Linux"

    ```sh
    curl -fsSL https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.sh | sh
    ```

=== "Windows (PowerShell)"

    ```powershell
    irm https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.ps1 | iex
    ```

Then, in a new terminal:

```
nether new mygame       # a starter game
nether mygame           # run it; F5 reloads the scripts
nether package mygame   # dist/<title>/, ready to ship (macOS: a .app)
```

`nether update` gets new versions. Prefer a plain download? Every
[release](https://github.com/Netherbound-Studios/NETHER-ENGINE/releases) has a zip per
platform that runs from any folder.

## What's in it

- Sprites, shapes and text, batched; render targets; blend modes; custom HLSL pixel
  shaders (effects) compiled at runtime.
- TrueType fonts, with a built-in default font.
- Keyboard, mouse and 4 gamepads with action bindings, rumble and text input.
- A software audio mixer: WAV and OGG sounds, buses, streamed music.
- Collision and physics (Box2D): walls, characters that slide, step and land on
  platforms, crates that tumble, callbacks when things touch.
- Levels from Tiled and LDtk: tile layers, objects, properties, collision in one call.
- A fixed-rate game tick, save data, a virtual file system with `.pak` archives and drop-in
  mods.
- Hot reload of scripts, on-screen script errors, editor autocomplete and type checking
  for the whole Lua API (`nether editor`, `nether check`).
- One-command packaging with your icon and version info.

## A taste

```lua
local g, input = nether.graphics, nether.input
local ship, x = nil, 100

function nether.init()
    ship = g.load_texture("gfx/ship.png", "nearest")
    input.bind("right", "key:right", "pad:right")
end

function nether.tick()          -- 60 times a second
    if input.down("right") then x += 2 end
end

function nether.draw()
    g.sprite(ship, x, 100)
    g.text(`x = {x}`, 16, 16)
end
```

Every function is in the [Lua API reference](lua-api.md).

## License

NETHER ENGINE is released under the [zlib license](https://github.com/Netherbound-Studios/NETHER-ENGINE/blob/main/LICENSE):
use it for anything, commercial games included. Your games, scripts and assets are yours.
