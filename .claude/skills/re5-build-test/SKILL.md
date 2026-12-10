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

## A second read before a test build (changes bigger than one file)

The user's pick (the Next Improvements workshop, 2026-12-10: "a second read before a test build"): when a change touches
more than one file (source, config or test), a fresh reviewer reads it cold before the build is installed for the user.

1. Start an agent (Agent tool, `general-purpose`) with the diff (`git diff` of exactly the change, or the commit), the
   user's words for what it should do, and the files it touches. Give it the code, not your reasoning about why the
   change is right: a reviewer handed your conclusion tends to return it confirmed.
2. Ask it for bugs only, each with the input that breaks it: wrong behaviour, the partner's PC online (re5-online-check),
   callers the change missed, a save made by the last version, a path no test reaches, the game thread's stack and
   Photo Mode's hooks for adapter code.
3. Check each finding yourself against the code before acting on it; fix what holds, and add a test where it can be
   pinned. Say in the desk report what the second read caught.

One-file changes, config-only tunings and text fixes skip it.

Never edit a source while a build of this checkout runs. MSBuild rebuilds by file time: a file compiled while you edit it
leaves an object of the old text that looks newer than your edit, and it is never rebuilt. Built against an old header,
such objects crash at run time (2026-12-10: four Win32 online tests segfaulted that way). If it happened, delete that
tree's objects (`build/win32/rm_core.dir/Release/*.obj`, `rm_tests.dir`, `rm_sim.dir`, `adapters/re5/rm_re5.dir`) and
build again.

## Landing a change: the merge gate

Desk chats share this checkout, so a build here can pass only because another chat's unfinished edit sits beside yours.
Land through the gate (the user's pick, T2 "merge with a gate"): it builds and tests your change on main's HEAD alone, in
its own worktree (`.claude/worktrees/gate`, incremental), and commits only if everything passes.

    python tools/bugdesk/gate.py land -m "message" PATH...   your changed files (committed alone; other chats' edits stay)
    python tools/bugdesk/gate.py land --from REV             a worktree's commits, put on main's HEAD, then main moves to them
    python tools/bugdesk/gate.py status                      who holds it; one landing at a time (the others wait)

A failure prints the build's errors and failing checks and lands nothing: fix and land again. The message is the whole
commit message (its Co-Authored-By line included). `desk/roadmap.json` goes in the same landing as the work it describes.
The gate's full log is `.claude/worktrees/gate/build/gate.log`.
