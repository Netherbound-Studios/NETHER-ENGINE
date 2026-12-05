# NOVA: make 2D games in Luau

This folder is everything you need: no compiler, no install.

| File | What it is |
|---|---|
| `nova.exe` (`nova` on macOS) | runs your game while you make it, creates new games, packages them for release |
| `nova_player.exe` (`nova_player`) | the game exe that `nova package` ships (you don't run it directly) |
| `docs/lua-api.md` | the API reference: every function your scripts can call |
| `docs/nova.d.luau` | the API's type definitions, for editors (`nova new` copies it into your game) |
| `examples/lua_demo/` | Orb Runner, a small complete game to read and modify |
| `THIRD_PARTY_NOTICES.txt` | licenses of the libraries inside; ship it with your game |
| `LICENSE.txt` | NOVA's own license (zlib): your games are yours; crediting NOVA is optional |

## Quick start

Open a terminal in this folder (on Windows: right-click it > *Open in Terminal*) and run:

```
nova new mygame
nova mygame
```

A window opens with a square you can move. Open `mygame/main.luau` in any editor, change
something, save, and press **F5** in the game window: the scripts reload instantly. If a
script has an error, the game shows it on screen; fix it and press F5 again.

`print(...)` output and errors also appear in the terminal.

Try the example too: `nova examples/lua_demo`.

**Installed with the install command?** Then `nova` is on your PATH and `nova update`
upgrades it. Otherwise, on **macOS** run it as `./nova` from this folder. The download isn't notarized by Apple yet,
so if macOS says *"nova" cannot be opened*, clear the download flag once:
`xattr -dr com.apple.quarantine .` (in this folder).

## How a game is made

A game is a folder:

```
mygame/
    conf.luau      window title, size, tick rate (optional)
    main.luau      your code: defines nova.init, nova.tick, nova.draw...
    gfx/ship.png   any assets, in any subfolders
    sfx/jump.wav
```

`main.luau` defines callbacks the engine calls:

```lua
local g, input = nova.graphics, nova.input
local ship

function nova.init()           -- once: load assets, bind controls
    ship = g.load_texture("gfx/ship.png", "nearest")
    input.bind("fire", "key:space", "pad:south")
end

function nova.tick()           -- 60 times a second: gameplay
    if input.pressed("fire") then print("pew") end
end

function nova.draw()           -- every frame: drawing
    g.sprite(ship, 100, 100)
    g.text("Hello!", 16, 16)
end
```

Split your code into modules: `require("enemies")` loads `enemies.luau`,
`require("./helpers")` loads `helpers.luau` next to the calling script.

The language is [Luau](https://luau.org): Lua 5.1 plus optional types, `+=`, string
interpolation (`` `score: {score}` ``) and more. If you know Lua, you know it.

## Editor setup

Use [VS Code](https://code.visualstudio.com) with the *Luau Language Server* extension
(by JohnnyMorganz). `nova new` already set your game folder up for it: open the folder in
VS Code and you get autocomplete and signatures for every `nova.*` function, and mistakes
(`nova.graphics.rectt`, a string where a number goes) underlined as you type.

- For a game made another way: `nova editor mygame` (writes `.nova/nova.d.luau` and
  `.vscode/settings.json`; an existing settings file is kept and the needed lines printed).
- After updating NOVA, run `nova editor mygame` again to refresh the definitions.
- `nova check mygame` reports the same errors in the terminal (`--strict` for strict mode,
  or put `--!strict` at the top of a file).

## Shipping

```
nova package mygame
```

writes `dist/<title>/` with `<title>.exe`, `data.pak` (your files; scripts are
precompiled) and `THIRD_PARTY_NOTICES.txt`. Zip that folder and ship it: players need
nothing else. Options: `--name <exe name>`, `--out <folder>`, `--exclude <suffix>`
(e.g. `--exclude .psd`). Files and folders starting with `.` are left out.

On macOS you get `dist/<title>/<title>.app` (with `data.pak` and the icon inside it)
next to `THIRD_PARTY_NOTICES.txt`. The app is signed ad-hoc: it runs on your Mac, but
other Macs warn about a downloaded app until it is signed with an Apple Developer ID
and notarized (`codesign` + `xcrun notarytool` on the finished `.app`). Zip it with
`ditto -c -k --keepParent dist/<title> <title>.zip` to keep the signature intact.

Players can mod your game: a folder (or `.pak`) inside `mods/` next to the exe (on macOS,
next to the `.app`) overrides your files by path, scripts included.

Give the exe your icon and version info in `conf.luau`: `icon = "icon.png"` (a square PNG,
256x256 is ideal; it's also the window icon while you develop), `version = "1.2.0"`,
`company` and `copyright`. Without an icon the exe keeps the NOVA one.

Native code (Steam, Discord...) needs the CMake route: build your game against the NOVA
engine source with `nova_add_lua_game()` (see the engine's README).

## Tips

- Put gameplay in `nova.tick` (fixed rate, so it behaves the same on a 60 Hz and a 240 Hz
  screen) and drawing in `nova.draw`.
- For pixel art, draw into a small render target and scale it up: see `set_target` in
  the API reference.
- Save player data with `nova.save.write("save.json", text)`; read your own data files
  with `nova.fs.read("levels/1.json")`.
- Shaders: a `.hlsl` file with one `effect()` function gives sprites flashes, outlines,
  dissolves, or the whole screen a CRT look (draw into a render target, then draw that
  with the shader). See *Shaders* in the API reference.
- `nova <folder> --frames 300` runs 300 frames and exits (with code 1 if a script failed),
  for quick automated checks.
