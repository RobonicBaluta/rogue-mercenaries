---
name: re5-pc-test-install
description: Install a freshly built test DLL (and changed configs) on the user's PC copy of Resident Evil 5 with a restorable backup, then tell the user what to test. Use after a fix is built and tested, when the user will playtest; never launch the game yourself while the user can test.
---

# Install a test build on the PC

The user playtests; do not open RE5 yourself when they can (it is their machine and their game). Code, build, install,
then hand over a short test list.

1. Build first (`re5-build-test`). Note the DLL hash.
2. Refuse to install while the game runs: `Get-Process -Name re5dx9 -ErrorAction SilentlyContinue`.
3. Back up exactly what you will overwrite to `build\backups\pc-test-<old hash prefix>-<yyyyMMdd-HHmmss>\`:
   `G:\SteamLibrary\steamapps\common\Resident Evil 5\dinput8.dll`, the two plugins copies of the same DLL
   (`plugins\RogueMercenaries.dll` and `plugins\RogueMercenaries.asi`: another dinput8 loader such as Enhanced
   Movement's loads one of those instead) and each config you replace from `...\Resident Evil 5\RogueMercenaries\configs\`.
   Compare the installed configs with the repo's first (hashes): only the changed ones go in.
   The DLL carries the hashes of its commit's 10 rule files (perks, weapons, characters, routes, economy, loadouts, maps,
   stops, missions, skills; CRs and a BOM ignored): one whose text differs at all, a comment too, must go in with it,
   or every run reads "changed rule files" and never ranks (the Cheaters workshop, 2026-12-17).
4. Copy `build\win32\adapters\re5\Release\dinput8.dll` over all three copies and the changed `configs\*.json` to
   `RogueMercenaries\configs\`. Never overwrite the installed `RogueMercenaries\adapter.json`: the user's has
   `"map_editor": true` and `"test_character": true`, which packages never carry.
5. Verify: all three installed copies' SHA-256 equal the build's.
6. Record it: the TASKS.md entry for the change gets "installed on the PC (DLL `<hash>`; the files before it in
   `build/backups/...`)", and the `play-latest-build` memory gets the new hash and backup path.
7. Tell the user what to try and which log lines prove it (add a row to TESTING.md for anything new). Logs land in
   `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log` (see `re5-playtest-logs`).

Restoring: copy the backup's files back over the game folder with the game closed.
