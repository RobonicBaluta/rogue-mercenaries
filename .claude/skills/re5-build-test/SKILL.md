---
name: re5-build-test
description: Build Rogue Mercenaries (core + RE5 adapter) and run its tests, including a negative control for a new test. Use after any code or config change, before installing a test build or packaging, and whenever a change needs proving.
---

# Build and test Rogue Mercenaries

## Build everything and run the tests

```powershell
& .\scripts\build_core.ps1 2>&1 | Select-String -Pattern "tests passed|tests failed|error C|error LNK|FAILED"
```

- Builds two trees with the Visual Studio 2022 generator: `build\x64` (core + tests) and `build\win32` (core, tests and
  the adapter DLL). Both run CTest; expect `100% tests passed` twice (28 groups at the time of writing).
- The game DLL is `build\win32\adapters\re5\Release\dinput8.dll`. Note its SHA-256 (first 16 hex digits) whenever it is
  installed or packaged: `sha256sum build/win32/adapters/re5/Release/dinput8.dll | cut -c1-16`.
- A clean build of an unchanged tree is byte-identical to the last one: comparing the hash with an installed DLL tells
  whether the working tree is what is installed.
- The adapter (`adapters/re5/src`) has no unit tests; core logic (`core/`) and content (`configs/*.json`) do
  (`tests/test_*.cpp`, Catch2). Shipped numbers are pinned by tests (e.g. `test_charms.cpp`, `test_rosters.cpp`): a
  config change usually needs its test updated in the same change.

## Generated configs: edit the script, then run it

`configs/perks.json`, `characters.json`, `loadouts.json`, `weapons.json` and the economy's ladder come from
`python scripts/write_perks.py`; the economy's `enemy_threat` from `python scripts/write_threats.py`; campaign maps
from `scripts/campaign_maps.py` (hand edits to rosters survive it). Change the script, run it from the repo root, and
check `git diff configs/` shows only what you meant.

## Negative control for a new test (required before claiming a fix is tested)

1. Copy the file you will break to the scratchpad (never restore with `git checkout`).
2. Re-introduce the old behaviour, run `build_core.ps1`, confirm the new test fails with the expected message.
3. Copy the saved file back, set its write time (`(Get-Item $f).LastWriteTime = Get-Date`), run `build_core.ps1` again:
   all pass. `build_core.ps1` stops at the first failing tree, so restore in a separate command, not after it in the
   same script.

## Editing C++ safely

- Prefer the Edit tool. For multi-site edits write a Python script with the Write tool (in the scratchpad) that asserts
  each anchor occurs exactly once, then run it with `python -I`. Bash heredocs collapse `\\` and can insert stray
  characters; C++ paths in Python strings need `\\\\` (non-raw) or `\\` (raw).
- New engine addresses go in `adapters/re5/src/re5_layout.h` (`addr::`) with a byte signature in the signature table,
  and a capability in `engine.cpp` (`g_caps.<name> = SignatureOk(...)`) that the code checks before calling.
- Game calls are wrapped in `__try/__except` (SEH) and turn their capability off on a fault, logging once.
