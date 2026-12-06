# Contributing to NETHER

Thanks for helping. Bug reports, docs fixes, examples and code are all welcome. For
anything bigger than a small fix, open an issue first so we can agree on the approach
before you spend time on it.

## Building

| | Needs | Commands |
|---|---|---|
| Windows | [VS 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) ("Desktop development with C++"), git | `cmake --preset vs2022`, `cmake --build --preset vs-debug`, `ctest --preset vs-debug` |
| macOS | `xcode-select --install`, `brew install cmake ninja` | `cmake --preset ninja`, `cmake --build --preset ninja-debug`, `ctest --preset ninja-debug` |
| Linux | GCC 12+, CMake 3.26+, Ninja, SDL's dev packages ([list](https://netherbound-studios.github.io/NETHER-ENGINE/cpp/#build-the-engine-from-source)) | same as macOS; GPU tests run on any Vulkan driver, including Mesa's software lavapipe (`xvfb-run ctest ...` without a display) |

Dependencies are fetched and built by CMake (pinned by hash): the first configure takes a
while. Executables land in `build/<preset>/bin/<Config>/`. Quick checks:
`sandbox --frames 200` and `nether games/lua_demo --frames 120` must exit 0.

Some tests draw on the real GPU (`render_test`, `lua_render`) and are skipped in CI, which
has none: **run the full `ctest` locally** for anything touching rendering. On Windows,
also run `render_test` with `SDL_GPU_DRIVER=vulkan` (default is Direct3D 12).

## Code rules

NETHER is meant to be portable to game consoles, which shapes most of these:

- C++20 written "C-ish": structs and free functions, plain enums, function-pointer
  callbacks. No deep inheritance.
- **No exceptions, no RTTI** (the compiler flags enforce it). No modules or coroutines.
  Avoid `std::filesystem`, `<iostream>` and heavy STL in engine code; use `nether::Array<T>`.
- **All platform access goes through SDL3.** Raw Win32/POSIX/Cocoa calls only in a
  dedicated platform file (like `runtime/exe_resources_win32.cpp`). File reads go through
  `nether::fs`. Rendering uses SDL_GPU only.
- Engine allocations go through `nether::mem`; logging through `NETHER_TRACE/INFO/WARN/ERROR`;
  asserts through `NETHER_ASSERT/VERIFY/PANIC`.
- APIs must bind cleanly to Lua: plain functions, small structs, handles with generation
  checks instead of pointers. An invalid handle is a no-op, never a crash.
- **No warnings** (`/W4` on MSVC, `-Wall -Wextra -Wpedantic` on clang).
- Third-party code must be source-available and portable, added in
  `cmake/NetherDependencies.cmake` pinned by SHA256, with its license added to the notices
  list there. No prebuilt binaries.

## Shaders

- Write HLSL, named `<name>.vert.hlsl` / `<name>.frag.hlsl`, added with
  `nether_add_shaders(target SOURCES ...)`; include the generated `<name>_<stage>.h` and
  call `gfx::create_shader(nether_shaders::<name>_<stage>)`.
- Each build embeds DXIL (Windows SDK `dxc`), SPIR-V (glslang) and, on Apple, MSL
  (SPIRV-Cross); see `cmake/NetherShaders.cmake` and `engine/src/gfx/msl_from_spirv.h`.
- SDL_GPU binding rules: vertex shaders put textures/samplers in `space0` and cbuffers in
  `space1`; fragment shaders use `space2` and `space3`. Vertex inputs use `TEXCOORD<n>`
  with a matching `[[vk::location(n)]]`. Matrices are `column_major`, like `nether::Mat4`.

## Lua API changes

Every `nether.*` function needs:

1. an entry in [docs/lua-api.md](docs/lua-api.md) (`nether.lib.fn(`...), and
2. its type in [engine/lua/types/nether.d.luau](engine/lua/types/nether.d.luau).

`lua_test` fails when either is missing or stale. Bindings take names and numbers and
return handles as numbers; check every argument before creating anything with a
destructor (Luau errors longjmp, see `engine/lua/src/lua_internal.h`).

## Documentation

The site at https://netherbound-studios.github.io/NETHER-ENGINE/ is built from `docs/`
(with `mkdocs.yml`) and deployed on every push to `main`. Preview it locally:

```sh
pip install -r .github/docs/requirements.txt
mkdocs serve        # http://127.0.0.1:8000, reloads as you edit
```

`mkdocs build --strict` must pass (CI checks it on pull requests): no broken links.
`docs/runtime-readme.md` is also the README inside the runtime download, shown on the site
as *Getting started*.

## Pull requests

- One topic per PR; keep unrelated cleanups separate.
- Add or update tests in `tests/` for behavior changes (`NETHER_TEST` + `CHECK`, see
  `tests/test.h`).
- List user-facing changes under `## [Unreleased]` in [CHANGELOG.md](CHANGELOG.md).
- CI (Windows + macOS) must be green.

## Releases (maintainers)

1. Move the `[Unreleased]` entries in `CHANGELOG.md` under a new `## [X.Y.Z]` heading
   (and add its link at the bottom).
2. Set `project(NetherEngine VERSION X.Y.Z)` in `CMakeLists.txt`.
3. Commit, then tag and push: `git tag vX.Y.Z && git push origin main vX.Y.Z`.

CI checks the tag matches the version, builds and tests every platform, and publishes the
release: the runtime zips, `SHA256SUMS`, the install scripts, and the changelog section as
the release notes. `nether update` and the install command pick it up immediately.

## License

By contributing you agree that your contributions are released under NETHER's
[zlib license](LICENSE).
