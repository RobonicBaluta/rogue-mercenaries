---
title: Gun pictures
summary: Render the item pictures of mod guns and your own guns in Blender with Albam, in the pose and tone of the game's own pictures.
order: 4
group: Game data
---

# Gun pictures

`scripts/gun_pictures/` makes the named guns' own item pictures for the weapon mods that bring none. Blender renders the mod's model through the Albam add-on, in its base gun's pose. Then the script brings it down to 102 x 102 in the game's tone, with a transparent background like the game's cuts. The same pipeline can make your own guns' pictures.

## When to use it

- A new weapon mod's gun needs an inventory picture.
- You calibrated a new base gun and want its mod guns pictured.
- Packs that bring their own item picture sheet (RE4 VR, REVelations) need none.

## How to run it

### What it needs

- Blender 4.2 or later with Albam 0.5.0 installed as an extension. On your main PC that is Blender 5.1 at `G:\Blender\blender.exe`.
- Python with numpy, scipy, OpenCV and Pillow.
- The mods in the game's mods folder.

### Make the pictures

From the repo root:

```
python scripts/gun_pictures/make.py                 # every named gun with a "picture" in configs/weapons.json
python scripts/gun_pictures/make.py --only awp      # one
```

| Option | What it does |
|---|---|
| `--mods DIR` | The mods folder. Default `G:/SteamLibrary/steamapps/common/Resident Evil 5/RogueMercenaries/mods` |
| `--blender EXE` | Blender. Default `G:/Blender/blender.exe` |
| `--only ID ...` | Only these guns |
| `--keep DIR` | Keep the 4x renders in this folder |

### A new gun

1. Give its `named` entry in `scripts/write_perks.py` a `'picture': '<id>.png'`.
2. Run `python scripts/write_perks.py`.
3. Run `python scripts/gun_pictures/make.py --only <id>`.

If its base gun has no pose in `poses/` yet, calibrate that base gun first.

### Calibrate a base gun (once)

In a work folder:

```
python scripts/gun_pictures/game_picture.py 0x0102 cuts/0x0102_game.png
blender -b --python scripts/gun_pictures/blender_dump.py -- geo m92f="<game>/nativePC_MT/Image/Archive/uWp02.arc"
python scripts/gun_pictures/fit_pose.py geo/m92f.npz cuts/0x0102_game.png fits/m92f.json fits/m92f_fit.png
python scripts/gun_pictures/poses.py
```

`fit_pose.py` finds the turn, size and place at which the model's silhouette covers the game's picture (an overlap of 0.8 or more for the handguns). `poses.py` keeps the game's convention: the left side to the camera, the muzzle turned about 37 degrees away, the top about 30 degrees toward it.

## What it makes and where

- `configs/guns/<picture>`: one PNG per gun, 102 x 102, transparent background. An unchanged mod gives the same bytes.
- The packages copy `configs\guns\*.png`. The game shows a picture only while that mod's files are found.

## Gotchas

- The mod's archive is found by name (any case) and exact size, as the game does. A different version of the mod is not found.
- Nothing of a mod is kept but the picture. The mods folder is only read.
- Blender headless: `blender -b --python X -- ...`. The add-on's module is `bl_ext.user_default.albam`.
- Albam names a root by file name, so a second `uWp02.arc` finds the first one's entries. The scripts clear `scene.albam.vfs.file_list` before each file.
- `G:\Blender` is on your main PC. On your second PC, pass `--blender` with that PC's Blender.
- `tone.json` was learned from renders of 13 base guns against the game's pictures (`tone.py`): a luminance curve, the saturation and an unsharp mask.

> **Unverified:** whether your second PC has Blender with Albam at all; `G:\Blender` is not there. Check that a Blender 4.2 or later is installed on it and that Albam is enabled in it, before you run `make.py` there.

## Source

- [gun_pictures README](repo:scripts/gun_pictures/README.md)
- [make.py](repo:scripts/gun_pictures/make.py)
- [poses](repo:scripts/gun_pictures/poses)
- [write_perks.py](repo:scripts/write_perks.py)
- [configs/guns](repo:configs/guns)
