# Changelog

All notable changes to NETHER. The format follows [Keep a Changelog](https://keepachangelog.com),
versions follow [Semantic Versioning](https://semver.org) (before 1.0, minor versions may
change the API). A release's notes on GitHub are its section below.

## [Unreleased]

## [0.3.5]

Linux, collision and physics, tilemaps from Tiled and LDtk, sprite animation with its own
editor, and a documentation site.

### Added
- Linux: x86_64 and arm64 builds (glibc 2.35+: Ubuntu 22.04 and newer, the Steam Deck),
  runtime downloads and the install script; games link the C++ runtime statically.
- `nether.physics` (and `nether::physics` in C++): collision and physics on Box2D v3, in
  pixels. Static bodies, characters (`body:move` slides along walls, walks slopes, steps up
  ledges, lands on one-way platforms, pushes crates; `on_ground`/`on_wall`/`on_ceiling`) and
  physics bodies (gravity, bounce, impulses). Tags, sensors, `on_hit`/`on_leave` callbacks,
  `touching`, raycasts and area queries, a debug view, convex polygon bodies for slopes.
  Example: `games/physics_demo`.
- `nether.tilemap` (and `nether::tilemap`): levels from Tiled (`.tmj` JSON maps, `.tsj`
  tilesets; CSV/base64/zlib/gzip data, infinite maps, flipped and animated tiles, group
  and object layers, custom properties, tile collision shapes) and LDtk (`.ldtk`, IntGrid,
  Tiles/AutoLayer layers, entities and fields). Drawing culled to the camera,
  `map:collide()` for physics (solid, one-way and sensor tiles merged into few bodies),
  objects for spawning. Example: `games/platformer_demo`, a level you can open in Tiled.
- `nether.animation` (and `nether::animation`): sprite-sheet animations from NETHER's
  `.anim.json` or Aseprite's JSON export (tags in every direction, per-frame durations,
  trimmed frames). Players advance by themselves each frame; `play`, `draw` with flips,
  scale and rotation around the sheet's origin; `on_end` for one-shot animations.
- `nether animate <image.png>`: an animation editor to set the frame grid and origin,
  click frames into named animations, set speed, looping and per-frame durations, and
  preview them; it writes the sheet's `.anim.json`.
- `nether::devui`: Dear ImGui for development tools, rendered on SDL_GPU with the engine's
  own shaders (only in the `nether` command, never in shipped games).
- `draw::visible_rect()`: the world area the current pass shows.
- Documentation site: https://netherbound-studios.github.io/NETHER-ENGINE/

### Changed
- `nether update` (and the install scripts) say the latest version is already installed
  instead of downloading it again; `--force` / `-Force` reinstalls.

### Fixed
- A script module read the values other modules' globals had when it was loaded, not their
  current values (`require`d code saw `score = 1` after main set it to 2). Globals are now
  always read live; built-in calls stay as fast as before.
- `nether.version` always said `"0.1.0"`; it now reports the engine's real version.

## [0.1.0]

The first public release.

### Engine
- 2D rendering on SDL_GPU (Direct3D 12, Vulkan, Metal): batched sprites, shapes and text,
  render targets, blend modes, custom HLSL pixel shaders (effects) compiled at runtime.
- TrueType fonts (stb_truetype) with a built-in default font.
- Input: keyboard, mouse, 4 gamepads with rumble, named actions with bindings, text input,
  last-used device detection.
- Audio: software mixer with WAV/OGG sounds, buses and streamed music.
- Fixed-rate game tick, save data in the user's folder, a virtual file system with `.pak`
  archives and drop-in mods.

### Luau
- The `nether` runtime: games as folders of Luau scripts, F5 hot reload, on-screen errors.
- `nether new`, `nether package` (exe + data.pak; a `.app` on macOS), `nether check` (type
  checking), `nether editor` (VS Code autocomplete), `nether update`.
- Native extensions: C++ compiled into a game's exe, exposed as `nether.ext.<name>`.

### Platforms and distribution
- Windows x64 and macOS 11+ (universal: Apple silicon and Intel).
- Install scripts (`install.sh`, `install.ps1`) with checksum verification; `nether update`
  and a once-a-day notice when a newer release is out.

[Unreleased]: https://github.com/Netherbound-Studios/NETHER-ENGINE/compare/v0.3.5...HEAD
[0.3.5]: https://github.com/Netherbound-Studios/NETHER-ENGINE/compare/v0.1.0...v0.3.5
[0.1.0]: https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/tag/v0.1.0
