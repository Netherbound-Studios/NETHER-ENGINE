# NETHER ENGINE: make 2D games in Luau

The NETHER download (this folder) is everything you need: no compiler, no other downloads. It works on Windows,
macOS (Apple silicon and Intel, macOS 11 or newer) and Linux (x86_64 and arm64, glibc 2.35 or
newer: Ubuntu 22.04+, the Steam Deck and other current distros).

| File | What it is |
|---|---|
| `nether.exe` (`nether` on macOS/Linux) | runs your game while you make it, creates new games, packages them for release |
| `nether_player.exe` (`nether_player`) | the game exe that `nether package` ships (you don't run it directly) |
| `docs/lua-api.md` | the API reference: every function your scripts can call |
| `docs/nether.d.luau` | the API's type definitions, for editors (`nether new` copies it into your game) |
| `examples/lua_demo/` | Orb Runner, a small complete game to read and modify |
| `THIRD_PARTY_NOTICES.txt` | licenses of the libraries inside; ship it with your game |
| `LICENSE.txt` | NETHER's own license (zlib): your games are yours; crediting NETHER is optional |

## Getting `nether` on your PATH

The easiest way is the install command, which also gives you `nether update`:

```sh
# macOS and Linux (Terminal)
curl -fsSL https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.sh | sh
```

```powershell
# Windows (PowerShell)
irm https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/latest/download/install.ps1 | iex
```

Open a new terminal afterwards. Or use this folder as it is: open a terminal in it (on
Windows: right-click it > *Open in Terminal*; on macOS: right-click it in Finder >
*New Terminal at Folder*) and type `nether` (macOS/Linux: `./nether`) in place of `nether` below.

## Quick start

```
nether new mygame
nether mygame
```

A window opens with a square you can move. Open `mygame/main.luau` in any editor, change
something, save, and press **F5** in the game window: the scripts reload instantly. If a
script has an error, the game shows it on screen; fix it and press F5 again.

`print(...)` output and errors also appear in the terminal.

Try the example too: `nether examples/lua_demo`.

**macOS says *"nether" cannot be opened*?** A zip downloaded with a browser is flagged by
Gatekeeper until NETHER is notarized by Apple. Clear the flag once, in this folder:
`xattr -dr com.apple.quarantine .` (the install command doesn't need this).

## Updating

`nether --version` tells you whether a newer release is out, and the tool commands (`new`,
`package`, `check`, `editor`) mention it once a day. With the install command's copy,
`nether update` installs it (`nether update 0.3.0` for a specific version); otherwise download
the new zip. Then run `nether editor mygame` to refresh your editor's API definitions.
Set `NETHER_NO_UPDATE_CHECK=1` to turn the checks off.

## How a game is made

A game is a folder:

```
mygame/
    conf.luau      window title, size, tick rate (optional)
    main.luau      your code: defines nether.init, nether.tick, nether.draw...
    gfx/ship.png   any assets, in any subfolders
    sfx/jump.wav
```

`main.luau` defines callbacks the engine calls:

```lua
local g, input = nether.graphics, nether.input
local ship

function nether.init()           -- once: load assets, bind controls
    ship = g.load_texture("gfx/ship.png", "nearest")
    input.bind("fire", "key:space", "pad:south")
end

function nether.tick()           -- 60 times a second: gameplay
    if input.pressed("fire") then print("pew") end
end

function nether.draw()           -- every frame: drawing
    g.sprite(ship, 100, 100)
    g.text("Hello!", 16, 16)
end
```

Split your code into modules: `require("enemies")` loads `enemies.luau`,
`require("./helpers")` loads `helpers.luau` next to the calling script.

The language is [Luau](https://luau.org): Lua 5.1 plus optional types, `+=`, string
interpolation (`` `score: {score}` ``) and more. If you know Lua, you know it.

## Animating sprites

```
nether animate mygame/gfx/hero.png
```

opens NETHER's animation editor on a sprite sheet: set the frame size, click frames into
named animations (run, jump...), set their speed and looping, watch the preview, and save
(Ctrl+S, or just close it). It writes `mygame/gfx/hero.anim.json`, which your game loads
with `nether.animation.load("gfx/hero.anim.json")`. Aseprite's JSON export works too.

## Editor setup

Use [VS Code](https://code.visualstudio.com) with the *Luau Language Server* extension
(by JohnnyMorganz). `nether new` already set your game folder up for it: open the folder in
VS Code and you get autocomplete and signatures for every `nether.*` function, and mistakes
(`nether.graphics.rectt`, a string where a number goes) underlined as you type.

- For a game made another way: `nether editor mygame` (writes `.nether/nether.d.luau` and
  `.vscode/settings.json`; an existing settings file is kept and the needed lines printed).
- `nether check mygame` reports the same errors in the terminal (`--strict` for strict mode,
  or put `--!strict` at the top of a file).

## Shipping

```
nether package mygame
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
`company` and `copyright`. Without an icon the exe keeps the NETHER one. On macOS the app's
bundle identifier is `com.<organization>.<identity>` from the same file.

Native code (Steam, Discord...) needs the CMake route: build your game against the NETHER
engine source with `nether_add_lua_game()` (see the engine's README).

## Tips

- Put gameplay in `nether.tick` (fixed rate, so it behaves the same on a 60 Hz and a 240 Hz
  screen) and drawing in `nether.draw`.
- For pixel art, draw into a small render target and scale it up: see `set_target` in
  the API reference.
- Save player data with `nether.save.write("save.json", text)`; read your own data files
  with `nether.fs.read("levels/1.json")`.
- Shaders: a `.hlsl` file with one `effect()` function gives sprites flashes, outlines,
  dissolves, or the whole screen a CRT look (draw into a render target, then draw that
  with the shader). See *Shaders* in the API reference.
- `nether <folder> --frames 300` runs 300 frames and exits (with code 1 if a script failed),
  for quick automated checks.
