# Changelog

All notable changes to NOVA. The format follows [Keep a Changelog](https://keepachangelog.com),
versions follow [Semantic Versioning](https://semver.org) (before 1.0, minor versions may
change the API). A release's notes on GitHub are its section below.

## [Unreleased]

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
- The `nova` runtime: games as folders of Luau scripts, F5 hot reload, on-screen errors.
- `nova new`, `nova package` (exe + data.pak; a `.app` on macOS), `nova check` (type
  checking), `nova editor` (VS Code autocomplete), `nova update`.
- Native extensions: C++ compiled into a game's exe, exposed as `nova.ext.<name>`.

### Platforms and distribution
- Windows x64 and macOS 11+ (universal: Apple silicon and Intel).
- Install scripts (`install.sh`, `install.ps1`) with checksum verification; `nova update`
  and a once-a-day notice when a newer release is out.

[Unreleased]: https://github.com/Netherbound-Studios/NOVA-ENGINE/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/Netherbound-Studios/NOVA-ENGINE/releases/tag/v0.1.0
