---
title: Map editor
summary: Add or take out spawn points, set starts and hide objects in an arena (F8), then fold your edits into configs/maps.json.
order: 1
group: In-game dev tools
---

# Map editor

A window over the game, in an arena. You add spawn points (and points only big enemies use) where you stand, where you aim or on a map seen from above, take out the map's points (one behind a door that never opens, say), set the players' starts, hide objects such as doors and levers, and test whether enemies from a point reach you, several points at once. The changes save at once and the arena's waves use them at once. `scripts/fold_map_edits.py` later writes them into `configs/maps.json` for a release.

## When to use it

- A map has a spawn point where enemies get stuck, or needs more points.
- Big enemies or dogs should come only from points you trust.
- A door or lever on a map should go.
- You want to fix a map and check the fix in game.

## How to run it

### Turn it on

Add this line to the installed `RogueMercenaries\adapter.json` (in the game folder):

```
"map_editor": true,
```

Packages never carry it. Your PC's adapter.json already has it.

### Open it

1. In the Rogue menu, **MAP EDITOR** ("Start a run on any map, then F8 in the arena") opens **MAP EDITOR   CHOOSE A MAP**. Pick a map: a run starts there, and you are invulnerable in it.
2. In the arena, aim at the ground, then press **F8** (pad: hold **L3 + R3** for a moment; a quick click of both is the game's taunt). The laser is the middle of the screen when the editor opened.
3. Move with the D-pad and press with A, or use the mouse. **B**, **F8** or **L3 + R3** close it.

### What the window does

Above the tabs: the map's counts, **Invulnerable** (no damage to you), **Hold the arena's waves** (no new enemies from the director), **Points in the world** (the markers on screen) and **Undo** (the last change, up to 40 back; the button names it). **LB** and **RB** step through the tabs.

| Tab | What is in it |
|---|---|
| **Points** | At the laser: **Add a spawn point there**, **Add a big-enemy point there**, **Take out the point there**, **Put back the point there**, **Test enemy there** with its class. Where you stand: **Add a spawn point here**, **Add a big-enemy point here**, **Take out the nearest point**, **Nearest point: for big enemies**, the players' starts. **Go to the previous / next point**, **Go to the laser**. **Points near you**: each with **Go**, **Take out**, **Big: on/off** and **Test**. **This whole map**: **Take out all the map's points**, **Reset this map's edits** (press twice) |
| **Map view** | The floor seen from above, drawn by the game's own collision rays, nearest you first (a progress bar while it draws). Your floor green-grey, lower blue, higher sand, walls near white, floor under a roof dark and striped. Points as on screen, enemies red, you a white arrow, a scale at the bottom left |
| **Tests** | The test enemy's class, and another for big-enemy points if you like. **at once** (1 to 8), **Test the N nearest untested**, **Test every point**, **Test the point at the laser**, **Stop every test**, **Keep testing**. The running tests, then the results: **Take out the N that do not**, **Forget the results**, **Each result** with **Go** |
| **Objects** | Objects at the laser and near you: **Take out** or **Put back**. It changes from the next time the map loads |
| **Other maps** | Starts the arena again on the map you pick (this one's kills do not count) |

### The map view

- **A left click** on the floor does what **a left click on the map** says: add a spawn point (the default), add a big-enemy point, send you there, or only choose the spot. A click on a point chooses it instead of adding one.
- **Shift + click** adds a big-enemy point. **A right click** opens a menu of everything at that spot: add, big-enemy point, **Send me here**, **Test uEm10 here**, and for a point under it **Take out**, **For big enemies**, **Test**, **Go to**; for a taken-out point, **Put back**.
- **The wheel** zooms around the pointer, **a right or middle drag** moves the map, **Follow you** puts you back in the middle, **Fit** shows the whole drawing, **Turn with the camera** puts the camera's way up.
- **Pad:** the right stick moves the map under the crosshair (that is the chosen spot), **LT / RT** zoom, then the D-pad down to the buttons under the map.
- **Draw it again from your floor** redraws around the height you stand at (for maps with floors above each other). **cells** sets 0.5, 1 or 2 m. **roof over** sets how high above your floor a hit counts as a roof or a wall (2.2 m).
- A hollow point stands on another floor (2.5 m above or below the drawn one).
- **Small map when closed** keeps a small copy at the right of the screen while you play.

> **Unverified:** how fast the drawing goes and how well it shows walls depend on the game's collision query, which was never timed or tried this way. The editor gives it 1.5 ms a game tick. A thin rail or fence can slip between cells.

### Fold the edits into maps.json

1. Copy the game's file into `research/map_edits/`, named by date like the earlier ones. From the repo root, in PowerShell:

```powershell
Copy-Item "$env:LOCALAPPDATA\RogueMercenaries\map_edits.json" research\map_edits\2026-12-06-user.json
python scripts/fold_map_edits.py research\map_edits\2026-12-06-user.json
```

2. Read what it prints: one line per map it changed. Maps that are not in `maps.json` are skipped.
3. Check `git diff configs/maps.json`.
4. Empty the game's `map_edits.json`. Otherwise the added points apply twice.

`python scripts/fold_map_edits.py --check` only tests that reading and rewriting `maps.json` leaves it unchanged.

## What it makes and where

- `%LOCALAPPDATA%\RogueMercenaries\map_edits.json`: every change, written at once. The log says `map editor: map N: ... points added, ... taken out, ... objects hidden (map_edits.json)` when it loads.
- After folding: `configs/maps.json` with the points, starts (`start`, `start2`), `special_points` and `hide_models` changed.

## Gotchas

- The file is read on any install, even with `map_editor` off. Edits play wherever the file is.
- An object you take out stays until the map loads again.
- The editor's run is invulnerable only while that run lasts. The checkbox goes off when it ends.
- `fold_map_edits.py` uses the relative path `configs/maps.json`: run it from the repo root.
- `--check` says DIFFERENT today: Uroboros Aheri's `tuning` sits on one line in maps.json and a fold spreads it over seven. Only the layout changes.
- A taken-out point is matched to the map's points within half a metre.
- If the window says "Could not write map_edits.json!", the change is not saved.
- You check map and door fixes in game yourself; Claude ships the fix with the editor's map start.

## Source

- [map_editor.cpp](repo:adapters/re5/src/map_editor.cpp)
- [map_editor.h](repo:adapters/re5/src/map_editor.h)
- [fold_map_edits.py](repo:scripts/fold_map_edits.py)
- [Saved edits](repo:research/map_edits)
- [configs/maps.json](repo:configs/maps.json)
