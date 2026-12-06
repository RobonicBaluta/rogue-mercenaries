---
title: Package a version
summary: Make a version's zips in dist/ with package_release.ps1, the way the re5-release skill does it.
order: 2
group: Desk & release
---

# Package a version

`scripts/package_release.ps1` builds one zip of the mod into `dist/`. A version needs six of them. The `re5-release` skill is the whole routine: name the version, write the changelog, build, package, then install it on the PC and the Deck.

## When to use it

- You want a closed beta for testers (a version with a letter, like `0.3.6c`).
- You want a public release (no letter, like `0.3.6`).
- The desk's **Ask Claude to package** opens a Claude tab that does this.

## How to run it

### 1. Name it

You name versions. Closed betas carry a letter (`0.3.0a`, `0.3.2a`…); public ones do not. Fixes made after a release go into one next version. Never fold them into a release already made.

### 2. Prepare

1. `adapters/re5/src/version.h`: set `kModVersion`.
2. `installer/README.txt`: one `New in <version>:` bullet per change, in player terms, wrapped at 88 columns, under the previous version's lines. Update README.md's feature text where numbers changed. Add a TASKS.md entry for the version (what changed, tests, negative controls, DLL hash).
3. The desk's Roadmap: the Status page (`desk/roadmap.md`) gets the version, date and what is installed where. On the board (`desk/roadmap.json`), each item the version ships goes to Done once you confirmed it works (`python tools/bugdesk/bugdesk.py work ID done "In <version>" --version <version>`); items not played yet stay in To test with the version noted. Update any guide in `desk/guides/` whose commands changed.
4. Build and test (see the Build and tests guide). Commit on main.

### 3. Package

From the repo root, in PowerShell:

```powershell
$v = '0.3.0e'
foreach ($c in @(@{Version=$v}, @{Version=$v;Unlocked=$true}, @{Version=$v;Manual=$true}, @{Version=$v;Manual=$true;Unlocked=$true},
                 @{Version=$v;Plugin=$true}, @{Version=$v;Plugin=$true;Unlocked=$true})) { & .\scripts\package_release.ps1 @c }
```

Use hashtable splatting as above. Positional switches break.

The script's parameters:

| Parameter | What it does |
|---|---|
| `-Version` | The version. Default: `kModVersion` from `version.h` |
| `-Dll` | The DLL to package. Default: `build\win32\adapters\re5\Release\dinput8.dll` |
| `-Manual` | The release: files laid out as the game folder, no installer scripts |
| `-Plugin` | Like `-Manual`, with the DLL as `plugins\RogueMercenaries.dll` for another loader |
| `-Unlocked` | The everything-unlocked package (see its guide) |
| `-OnlineTest` | One zip for online co-op tests, with `configs\adapter.online-diag.json`. Not with `-Plugin` or `-Unlocked` |

### 4. Check

Each run prints `package: <zip> (<size> MB, <n> files)` and `sha256: <hash>`. Check that each zip's `dinput8.dll` hash equals the build's, and that its configs carry the new numbers.

### 5. After

- The PC: install the unlocked package. Back up `dinput8.dll` and the whole `RogueMercenaries` folder to `build\backups\pc-before-<v>-unlocked-<time>\` first. Keep the installed `RogueMercenaries\adapter.json` text and write it back after you expand the zip (it has `"map_editor": true` and `"test_character": true`). Verify the DLL hash.
- The Steam Deck: the normal package (see the Steam Deck guide).
- Closed betas: the changelog goes on the Nexus kit page, newest first, one change per line, in player terms.
- The desk: Claude runs `python tools/bugdesk/bugdesk.py packaged <version> <id>...` for the reports it fixed.

## What it makes and where

In `dist\`, for version `<v>`:

| Zip | Switches | What it is |
|---|---|---|
| `RogueMercenaries-<v>.zip` | `-Manual` | The release, installed by hand |
| `RogueMercenaries-<v>-plugin.zip` | `-Plugin` | The plugin version |
| `RogueMercenaries-<v>-unlocked.zip` | `-Manual -Unlocked` | The unlocked release |
| `RogueMercenaries-<v>-unlocked-plugin.zip` | `-Plugin -Unlocked` | The unlocked plugin version |
| `RogueMercenaries-<v>-installer.zip`, `-unlocked-installer.zip` | none, or `-Unlocked` | With `Install.bat`; your own installs only, never uploaded |
| `RogueMercenaries-<v>-online-test.zip` | `-OnlineTest` | Online co-op test build |

The other zips hold `dinput8.dll`, plus the same DLL again as `plugins\RogueMercenaries.dll` and `plugins\RogueMercenaries.asi` with a note. Those copies are for when another mod's `dinput8.dll` takes the game folder's place. The plugin zip has only `plugins\RogueMercenaries.dll`. Every zip has `RogueMercenaries\`, which holds the player `adapter.json`, the content configs and their pictures, `mods\` with its folder notes, `sounds\style\`, `README.txt`, the licenses and `SHA256SUMS.txt`. The script stages each one in `build\package\<name>\`.

## Gotchas

- It stops if the DLL is missing, or if the DLL does not contain the version text: rebuild after changing `version.h`.
- It stops if `configs\adapter.json` has `developer_mode` on. Testers get the player config.
- It needs Wesker's five style calls in `build\style_calls\` (`D`, `C`, `B`, `A`, `S` `.wav`). Make them with `scripts\wesker_calls\make_calls.py`. They are kept out of the public repo.
- It runs `python scripts\mod_folders.py`, so `python` must be on PATH.
- It looks for fixed lines in `installer\README.txt`. If you reword them, it stops and names the line.
- Nexus's scan flagged the installer zip in the past. Only the `-Manual` and `-Plugin` zips (and their unlocked twins) go to Nexus. Never call the release "manual" in names or texts.
- No `.bat` files, helper scripts or other people's tools go in a package.

## Source

- [package_release.ps1](repo:scripts/package_release.ps1)
- [re5-release skill](repo:.claude/skills/re5-release/SKILL.md)
- [installer/README.txt](repo:installer/README.txt)
- [version.h](repo:adapters/re5/src/version.h)
- [mod_folders.py](repo:scripts/mod_folders.py)
