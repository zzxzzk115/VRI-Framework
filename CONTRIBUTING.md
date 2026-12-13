# Contributing to VRI-Framework

The following conventions keep the tree consistent across platforms.

## One-time setup

Enable the git hooks and provision the pinned formatter (clang-format 20.1.0) into a
repo-local virtualenv:

```sh
scripts/setup-hooks.sh        # Linux / macOS
```
```powershell
scripts\setup-hooks.ps1       # Windows
```

This points `core.hooksPath` at `scripts/hooks/` and installs clang-format 20.1.0 under
`scripts/.cf-venv/` (git-ignored). If clang-format 20.x is already on `PATH`, the script
uses it and skips the download. Without a usable Python, the script prints other ways to
obtain clang-format. Until clang-format is available, the hook skips the check and does not
block the commit; CI still enforces formatting.

## Code style

House style mirrors [VRI](../VRI): namespace `vrf`; types/structs/enums `CamelCase`;
methods `PascalCase` (`CreateBuffer`, `Init`, `Run`); private members `m_camelBack`;
static class members `s_`; locals/params `camelBack`; public/struct data members bare
`camelBack`. Public headers are C++-only `.hpp` with `#pragma once`. Errors use
`vrf::Expected<T>` (`std::expected<T, vrf::Error>`).

C++ is formatted with clang-format 20.1.0 using the root `.clang-format`, which is
byte-identical to VRI's. CI pins that exact version, and output differs between clang-format
major versions, so use the provisioned binary. The pre-commit hook checks the staged C/C++
files under `source/ examples/ tests/` with the command CI runs
(`clang-format --dry-run --Werror`) and rejects a commit that is not formatted, printing the fix.

Check or fix the whole tree:

```sh
scripts/check-format.sh          # check (exit 1 on violations)
scripts/check-format.sh --fix    # reformat in place
```
```powershell
scripts\check-format.ps1         # check
scripts\check-format.ps1 -Fix    # reformat in place
```

Bypass the hook for a single commit (e.g. a WIP checkpoint):

```sh
git commit --no-verify
```

Generated shader headers (`examples/*/shaders/*_spv.h`, `mesh_vshlib.h`) are exempt via
their own `DisableFormat` `.clang-format` files, and the vendored third-party code under
`external/` (GaussForge, spz) is not formatted. CI checks only `source/ examples/ tests/`.

## Commits

Commit messages follow [Conventional Commits](https://www.conventionalcommits.org)
(`feat:`, `fix:`, `docs:`, `chore:`, `style:`, …), matching the existing history.

## Building & running

See the [README](README.md) for build/run instructions and the framework's options
(window backends, VRI backend selection, optional loaders).
