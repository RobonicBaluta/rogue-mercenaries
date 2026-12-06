---
title: Game control scripts
summary: gamectl.ps1 launches and drives the game for automated tests; game_config.ps1 switches RE5 to a small window and back.
order: 2
group: Build & test
---

# Game control scripts

Two PowerShell scripts for automated in-game tests. `gamectl.ps1` launches RE5 through Steam, sends keys, takes pictures and closes it. `game_config.ps1` switches the game's `config.ini` to a small windowed mode and puts yours back.

## When to use it

- Claude runs automated tests while you are away. When you can test, you play instead; Claude does not open the game.
- A test left your game in a 1280x720 window: run `game_config.ps1 -Mode restore`.
- Steam refuses to start RE5 after a test (`AppError_16`): run `gamectl.ps1 -Action reap`.

## How to run it

From the repo root, with the game closed for `launch` and `game_config.ps1`.

### game_config.ps1

```
scripts\game_config.ps1 -Mode test
scripts\game_config.ps1 -Mode restore
scripts\game_config.ps1 -Mode status
```

| Mode | What it does |
|---|---|
| `test` | Backs up your `config.ini` once, then sets `Resolution=1280x720`, `FullScreen=OFF`, `RefreshRate=60Hz` and `VSYNC=ON`. `-Resolution` picks another size |
| `restore` | Puts the backup back, byte for byte |
| `status` | Shows the config path, whether a backup exists, and the current resolution lines |

### gamectl.ps1

```
scripts\gamectl.ps1 -Action launch|shot|capture|keys|focus|close|kill|reap|status
```

| Action | What it does |
|---|---|
| `launch` | Starts the game with `steam://rungameid/21690` and waits up to 20 s for `re5dx9` |
| `status` | Running or not, with pid, window, title, responding, memory |
| `focus` | Brings the game window to the front |
| `keys` | Sends `-Keys` to the focused game (see below) |
| `shot` | A picture of the game window's content (`-Out` sets the file) |
| `capture` | A picture from inside the game (developer builds of the mod only) |
| `close` | Asks the window to close |
| `kill` | Ends `re5dx9` |
| `reap` | Ends the game's leftover `Launcher.exe` after `re5dx9` has exited |

`-Keys` takes comma-separated tokens. Each can have `:holdMs` and `+waitMs`:

- key names: `enter`, `esc`, `up`, `down`, `left`, `right`, `space`, `a`–`z`, `0`–`9`, `tab`, `shift`, `ctrl`, `alt`, `f1`–`f12` and others;
- `down=<key>` and `up=<key>`: press or release only;
- `lclick`, `rclick`, `mclick`, `ldown`, `lup`, `rdown`, `rup`: mouse buttons;
- `move=<dx>/<dy>`: a relative mouse move;
- `wait`: just sleep (use `+ms`).

Example: `-Keys "down,enter:200+1500,rdown+300,lclick+200,rup"`. `-DefaultHoldMs` (80) and `-DefaultGapMs` (350) set the defaults.

## What it makes and where

- `game_config.ps1`: edits `Documents\CAPCOM\RESIDENT EVIL 5\config.ini`; the original is kept in `build\backup\config.ini.original`.
- `gamectl.ps1 shot`: `build\shots\shot-<time>.png`. `capture`: `build\shots\cap-<time>.png`, through `%LOCALAPPDATA%\RogueMercenaries\captures`.

## Gotchas

- `gamectl.ps1` has the game folder fixed as `G:\SteamLibrary\steamapps\common\Resident Evil 5`, used to find `Launcher.exe`.
- Never start `re5dx9.exe` directly: SteamStub ends it and Steam starts another. `launch` goes through Steam.
- `keys` stops if RE5 is not the foreground window, so it never types into another program. It needs an otherwise idle PC.
- Never send blind keys on the Play menu. Once an early Enter started your campaign and the save changed.
- A `shot` of a covered window comes out black. Use `capture` with a developer build.
- `capture` needs the mod in developer mode; otherwise it says "no capture".
- The game's own Mercenaries results and its game-over "No" write the save. Tests that end a match outside a run must back up the save.

## Source

- [gamectl.ps1](repo:scripts/gamectl.ps1)
- [game_config.ps1](repo:scripts/game_config.ps1)
- [TESTING.md, Commands](repo:TESTING.md)
- [Engine map, launching](repo:research/re5-engine-map.md)
