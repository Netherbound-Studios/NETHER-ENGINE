## What and why

<!-- What this changes, and the problem it solves. Link the issue if there is one. -->

## Checklist

- [ ] Builds without warnings (`/W4` on MSVC, `-Wall -Wextra` on clang)
- [ ] `ctest` passes (run the GPU tests locally after renderer changes: CI has no GPU)
- [ ] New or changed `nether.*` functions are in `docs/lua-api.md` and `engine/lua/types/nether.d.luau`
- [ ] Follows the code rules in [CONTRIBUTING.md](../CONTRIBUTING.md) (no exceptions/RTTI, platform access through SDL...)
- [ ] User-facing changes are listed under `## [Unreleased]` in `CHANGELOG.md`
