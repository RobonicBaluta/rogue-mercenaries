---
title: Unlocked package
summary: The everything-unlocked zips - what the "everything_unlocked" line does, its own progress file, and how to go back to normal progress.
order: 4
group: In-game dev tools
---

# Unlocked package

The unlocked package opens every character, skin, perk, weapon, run length and hard boss from the start. It plays on its own progress file, so the normal progress is not read or changed. It is the normal package plus one line in `RogueMercenaries\adapter.json`: `"everything_unlocked": true,`.

## When to use it

- You and your testers try new content without earning it first. Testers of closed betas start on it.
- After every release, your PC gets the unlocked package; the Steam Deck gets the normal one.

## How to run it

### Make it

`scripts/package_release.ps1 -Unlocked` (with `-Manual` or `-Plugin`) makes it. See the Package a version guide. The script copies `configs\adapter.json` and adds this line right after `"developer_mode": false,`:

```
"everything_unlocked": true,
```

It also puts a notice at the top of the package's README.txt.

### Install it

As any package: expand the zip over the game folder. On your PC, keep your own `RogueMercenaries\adapter.json` and write it back after (it has `"everything_unlocked": true` already, plus your developer keys).

### Go back to normal progress

Either of these:

- Close the game and copy the normal package's files over it.
- Delete the `"everything_unlocked": true,` line from `RogueMercenaries\adapter.json`.

## What it makes and where

- Zips: `RogueMercenaries-<v>-unlocked.zip`, `-unlocked-plugin.zip`, `-unlocked-installer.zip`.
- Progress: `%LOCALAPPDATA%\RogueMercenaries\profile.unlocked.json`. The normal progress stays in `profile.json`, untouched.

## Gotchas

- A skin that wears another author's costume mod still needs that mod's files.
- The unlocked package never sends runs to the online leaderboards. MOD SETTINGS' **LEADERBOARDS** row is locked there.
- Copying either package over the other replaces `adapter.json`, so hand-made settings in it are lost. Keep a copy first.
- Content added by a later version is opened too: the unlocking runs on every load.
- The normal and unlocked zips differ only in `adapter.json`, `README.txt` and `SHA256SUMS.txt` (checked for 0.3.0a).
- It also opens the Exotic tier and gives Credits to spare.
- The script stops if `configs\adapter.json` has no `"developer_mode": false,` line to put the new line after.

## Source

- [package_release.ps1](repo:scripts/package_release.ps1)
- [unlock_all.h](repo:core/include/rm/unlock_all.h)
- [unlock_all.cpp](repo:core/runs/unlock_all.cpp)
- [settings.h](repo:adapters/re5/src/settings.h)
- [installer/install.ps1](repo:installer/install.ps1)
