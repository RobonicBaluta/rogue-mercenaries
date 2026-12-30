---
title: Menu icons and item pictures
summary: make_icons.py redraws the menu icons; item_pictures.py maps each gun to its cut of the game's item picture sheet.
order: 5
group: Game data
---

# Menu icons and item pictures

Two scripts that write files under `configs/`. `make_icons.py` draws the menu icons from simple shapes: original art, a badge per icon. `item_pictures.py` finds where each gun's inventory picture sits in the game's item picture sheet, so the mod can draw it (and recolour it for an element).

## When to use it

- `make_icons.py`: you added or changed an icon drawing, or want to review all icons on one sheet.
- `item_pictures.py`: a gun the mod hands out needs its picture place, or the game's tables are read again.

## How to run it

From the repo root.

### make_icons.py

```
python scripts/make_icons.py [--sheet] [--silhouette]
```

| Option | What it does |
|---|---|
| `--sheet` | Also writes `build/icons_sheet.png`: every icon on a dark background, for review |
| `--silhouette` | The earlier look: metal silhouettes instead of badges |

To add an icon, write its drawing function and add it to the `ICONS` table near the end of the script.

The shared **box** badge also appears in Rogue Launcher. After changing its shape, run `python scripts/make_icons.py --launcher` to rebuild the launcher strip.

### Shop and opening cases

The Field and Taunt Crates have separate full-colour icons. Run this from the repository root with Blender 5 to render the closed and open states from the same model.

```powershell
& 'G:/Blender/blender.exe' -b --factory-startup --python-exit-code 1 --python scripts/render_crate_icons.py
```

The four 384 × 384 transparent PNGs go into `configs/icons`. Check the amber Field case and teal Taunt case in **SHOP → LOOKS**, then try a single opening and **OPEN 5**. The lid should stay shut while the reels spin and open when the last one lands. Leave the space below the case clear for its name.

### item_pictures.py

```
python scripts/item_pictures.py [--dump build/dump/re5dx9_mem.exe] [--game "<RE5 folder>"]
```

| Option | Default |
|---|---|
| `--dump` | `build/dump/re5dx9_mem.exe` (the unpacked game's memory dump) |
| `--game` | `G:\SteamLibrary\steamapps\common\Resident Evil 5` |
| `--out` | `configs/item_pictures.json` |

It reads the item box layout from the game's `ShopResource.arc` and the item box table from the dump. It prints `<n> item pictures, <m> model folders -> <out>`.

## What it makes and where

- `make_icons.py`: `configs/icons/<name>.png`, 128 x 128 RGBA, one per entry in `ICONS`. It prints `<n> icons in configs\icons`.
- `item_pictures.py`: `configs/item_pictures.json`.
- The packages copy `configs\icons\*.png` and every `configs\*.json`.

## Gotchas

- `make_icons.py` writes to the relative path `configs/icons`: run it from the repo root.
- It needs Pillow. `item_pictures.py` needs only the Python standard library.
- The adapter tints each icon like the row it sits on.
- A perk or menu row names its icon. The content tests check that every perk's icon has a `configs/icons/<icon>.png`, so run the build after adding one.
- `item_pictures.py` needs `build/dump/re5dx9_mem.exe`. It is not in git; your PCs have it from the handoff kit.
- Guns a run hands out that have no record in the game's table get fixed picture slots from the script's `EXTRA` table: the Px4's own unused picture, and the cuts of the Samurai Edge and flamethrower treasures.

## Source

- [make_icons.py](repo:scripts/make_icons.py)
- [render_crate_icons.py](repo:scripts/render_crate_icons.py)
- [item_pictures.py](repo:scripts/item_pictures.py)
- [configs/icons](repo:configs/icons)
- [TESTING.md, Commands](repo:TESTING.md)
