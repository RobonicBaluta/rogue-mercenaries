---
title: Test build on the PC
summary: Put a freshly built test DLL on your PC's RE5 with a backup you can restore, then playtest it.
order: 3
group: Desk & release
---

# Test build on the PC

A test build is a DLL fresh from `build\win32`, copied over the release you play, with a backup of what it replaced. You play it; Claude does not open the game while you can test. This is the `re5-pc-test-install` skill.

## When to use it

- A fix is built and its tests pass, and you will try it in game.
- You want to know exactly what to restore afterwards.

## How to run it

1. Build first (see the Build and tests guide). Note the DLL hash: `sha256sum build/win32/adapters/re5/Release/dinput8.dll | cut -c1-16` (Git Bash).
2. Close the game. The install refuses while it runs: `Get-Process -Name re5dx9 -ErrorAction SilentlyContinue` must print nothing.
3. Back up exactly what you will overwrite to `build\backups\pc-test-<old hash prefix>-<yyyyMMdd-HHmmss>\`:
   - `G:\SteamLibrary\steamapps\common\Resident Evil 5\dinput8.dll`
   - each config you replace from `...\Resident Evil 5\RogueMercenaries\configs\`
4. Copy `build\win32\adapters\re5\Release\dinput8.dll` to the game folder, and the changed `configs\*.json` to `RogueMercenaries\configs\`.
5. Verify: the installed DLL's SHA-256 equals the build's.
6. Record it. The change's TASKS.md entry gets "installed on the PC (DLL `<hash>`; the files before it in `build/backups/...`)".
7. Play. Your logs land in `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log` (see the Reading the logs guide). For anything new, add a row to TESTING.md: what to try and the log line that proves it.

### Restore

Close the game. Copy the backup's files back over the game folder.

## What it makes and where

- The new `dinput8.dll` (and configs) in the game folder.
- `build\backups\pc-test-<hash>-<time>\` with the files it replaced.
- A TASKS.md line, and a TESTING.md row for anything new.

## Gotchas

- Never overwrite the installed `RogueMercenaries\adapter.json`. Yours is a developer config with `"map_editor": true` and `"test_character": true`, which packages never carry. Keep it byte for byte.
- Test builds go over the newest release. When the tests end, restore that release from its backup, not an older package.
- A clean build of an unchanged tree is byte-identical, so the hash tells whether what is installed is your working tree. Compare hashes only between builds made on the same PC: the same source gave different DLLs on your two PCs.
- On your second PC, `G:` is a `subst` of `D:\Proyectos`, and `G:\SteamLibrary\steamapps\common\Resident Evil 5` is a junction to `D:\Steam\steamapps\common\Resident Evil 5`. The paths above still work there. Elevated processes do not see `G:`.
- The game folder also has the same DLL as `plugins\RogueMercenaries.dll` and `plugins\RogueMercenaries.asi`, from the package. Our own `dinput8.dll` leaves them out; they load only when another mod's `dinput8.dll` takes its place. The skill names only `dinput8.dll`, but the recent test installs replaced and backed up all three copies, so none is left on an older build.
- `build\backups\` exists only on the PC where the backup was made.

## Source

- [re5-pc-test-install skill](repo:.claude/skills/re5-pc-test-install/SKILL.md)
- [re5-build-test skill](repo:.claude/skills/re5-build-test/SKILL.md)
- [TESTING.md](repo:TESTING.md)
- [TASKS.md](repo:TASKS.md)
