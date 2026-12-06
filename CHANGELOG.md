# Changelog

All notable changes to NETHER. The format follows [Keep a Changelog](https://keepachangelog.com),
versions follow [Semantic Versioning](https://semver.org) (before 1.0, minor versions may
change the API). A release's notes on GitHub are its section below.

## [Unreleased]

### Added
- Linux: x86_64 and arm64 builds (glibc 2.35+: Ubuntu 22.04+, Steam Deck), runtime
  downloads and the install script; games link the C++ runtime statically.

### Changed
- `nether update` (and the install scripts) say the latest version is already installed
  instead of downloading it again; `--force` / `-Force` reinstalls.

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

[Unreleased]: https://github.com/Netherbound-Studios/NETHER-ENGINE/compare/v0.1.0...HEAD
[0.1.0]: https://github.com/Netherbound-Studios/NETHER-ENGINE/releases/tag/v0.1.0
