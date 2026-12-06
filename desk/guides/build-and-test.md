---
title: Build and tests
summary: Build the core and the RE5 adapter for x64 and Win32 with build_core.ps1, run the tests, and prove a new test with a negative control.
order: 1
group: Build & test
---

# Build and tests

`scripts/build_core.ps1` configures, builds and tests two trees with CMake and the Visual Studio 2022 generator: `build\x64` (core and tests) and `build\win32` (core, tests and the game DLL). This is the `re5-build-test` skill.

## When to use it

- After any code or config change.
- Before installing a test build or packaging a version.
- When a change needs proving.

## How to run it

From the repo root, in PowerShell:

```powershell
& .\scripts\build_core.ps1 2>&1 | Select-String -Pattern "tests passed|tests failed|error C|error LNK|FAILED"
```

Or the full output:

```
powershell -ExecutionPolicy Bypass -File scripts\build_core.ps1
```

Expect `100% tests passed` twice, once per tree.

| Option | What it does |
|---|---|
| `-Config Release` | The default. Also `Debug` or `RelWithDebInfo` |
| `-CoreOnly` | Builds only `rm_core`, `rm_tests` and `rm_sim` (no game DLL, no `rm_unpack`) |
| `-SkipX64` | Leaves out the x64 tree |
| `-SkipWin32` | Leaves out the Win32 tree (and so the game DLL) |

`scripts/build_win32.ps1` only configures and builds `build\win32` in Release. It runs no tests. Its one parameter is `-BuildDirectory` (default `build\win32`).

### Run part of the tests

- One tag of Catch2 tests: `build\win32\Release\rm_tests.exe "[persistence]"`. Tags include rng, content, perks, weapons, economy, shop, rewards, routes, run, persistence, telemetry and zip.
- Content checks only: `rm_tests "[content]"` loads `configs/` and lists the loader's errors.
- CTest by hand: `& $ctest --test-dir build\x64 -C Release --output-on-failure`. TESTING.md says where `$cmake` and `$ctest` are.

### Generated configs

Some configs come from scripts. Change the script, run it from the repo root, then check that `git diff configs/` shows only what you meant.

| Config | Script |
|---|---|
| `perks.json`, `characters.json`, `loadouts.json`, `weapons.json`, the economy's ladder | `python scripts/write_perks.py` |
| The economy's `enemy_threat` | `python scripts/write_threats.py` |
| Campaign maps | `scripts/campaign_maps.py` (hand edits to rosters survive it) |

### Negative control for a new test

Do this before you call a fix tested:

1. Copy the file you will break to a scratch folder. Never restore with `git checkout`.
2. Put the old behaviour back, run `build_core.ps1`, and confirm the new test fails with the expected message.
3. Copy the saved file back and touch it: `(Get-Item $f).LastWriteTime = Get-Date`. Run `build_core.ps1` again: all pass. Restore in a separate command, because `build_core.ps1` stops at the first failing tree.

## What it makes and where

| File | What it is |
|---|---|
| `build\win32\adapters\re5\Release\dinput8.dll` | The game DLL |
| `build\x64\Release\rm_tests.exe`, `build\win32\Release\rm_tests.exe` | The Catch2 tests |
| `build\x64\Release\rm_sim.exe` | The headless run simulator (see TESTING.md) |
| `build\x64\Release\rm_unpack.exe`, `build\win32\Release\rm_unpack.exe` | The RAR and 7z unpacker the desk uses |

Note the DLL's hash whenever you install or package it: `sha256sum build/win32/adapters/re5/Release/dinput8.dll | cut -c1-16` (Git Bash).

## Gotchas

- It exits non-zero at the first configure, build or test failure, and prints `=== FAILED: ...`.
- After the Win32 build it runs `python -I scripts\stack_frames.py` on the DLL. A stack frame over budget fails the build: the game's thread has little stack where the mod's hooks run.
- CMake does not need to be on PATH. The script finds Visual Studio's copy with `vswhere`.
- Warnings are errors in project code (`RM_WARNINGS_AS_ERRORS`, on by default).
- The adapter (`adapters/re5/src`) has no unit tests. Core logic (`core/`) and content (`configs/*.json`) do, in `tests/test_*.cpp`. Shipped numbers are pinned by tests, so a config change usually needs its test updated too.
- A clean build of an unchanged tree gives the same bytes. Hashes differ between your two PCs for the same source, so compare hashes only between builds made on one PC.
- New engine addresses go in `adapters/re5/src/re5_layout.h` with a byte signature and a capability check (see the Ghidra guide).
- From empty, a full build took 33 minutes on your second PC.

## Source

- [build_core.ps1](repo:scripts/build_core.ps1)
- [build_win32.ps1](repo:scripts/build_win32.ps1)
- [CMakeLists.txt](repo:CMakeLists.txt)
- [re5-build-test skill](repo:.claude/skills/re5-build-test/SKILL.md)
- [TESTING.md](repo:TESTING.md)
- [tests](repo:tests)
