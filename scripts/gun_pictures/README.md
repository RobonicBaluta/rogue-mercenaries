# Gun pictures

The named guns' own item pictures, for the weapon mods that bring none (the user, 2026-12-01: "get the model on blender
and make an icon out of it, in the same manner as the base game"). Each is a render of the mod's model, in the pose, size
and tone of its base gun's own picture, 102 x 102 with a transparent background like the game's cuts. The packs that bring
their own item picture sheet (RE4 VR, REVelations) need none: the game takes their cut of it from the player's copy.

Needs Blender 4.2 or later with [Albam](https://github.com/Brachi/albam) (0.5.0, MIT) installed as an extension, Python with
numpy, scipy, OpenCV and Pillow, and the mods in the mods folder.

## Make the pictures

```
python scripts/gun_pictures/make.py                 # every named gun with a "picture" in configs/weapons.json
python scripts/gun_pictures/make.py --only awp      # one
```

Writes `configs/guns/<picture>`. The renders are deterministic: an unchanged mod gives the same bytes.

## Check Skin Studio on the eight original models

Run the local proof from the repository root with Node.js 22 or later and `@napi-rs/canvas`. The commands below use the
existing private installation of the canvas package. Skip the first line if Node already resolves the package.

```powershell
$env:NODE_PATH = (Resolve-Path 'build/skin-art-view/node_modules').Path
$game = 'G:/SteamLibrary/steamapps/common/Resident Evil 5'
node scripts/gun_pictures/proof_studio.cjs --game $game
```

This reads the PC archives in memory through the same `readGunArchive` decoder as the browser. To check the independent
Blender import, run the exporter in a fresh background session with Albam enabled. Omit `--game` from the proof command
to use the exported meshes and diffuse maps under `build/skin-models/`.

```powershell
& 'G:/Blender/blender.exe' -b --python-exit-code 1 --python scripts/gun_pictures/export_studio.py -- $game
node scripts/gun_pictures/proof_studio.cjs
```

Each successful run replaces two files under `build/skin-models/proofs/`. Keep this ignored folder and the source meshes
local. The generator leaves the game and public package untouched.

- `contact.jpg` shows each finish from three angles at rolls 1, 417 and 1000, in mint, field and battered condition.
  Inspect both sides, the silhouette and the fit of each illustration. The Hydra eye should stay on its receiver.
- `report.json` records the input method, archive and model paths, geometry, texture sizes, placement ranges and
  counts of changed pixels. The script checks all 1,000 placement transforms twice and finds sample rolls again
  from points on the print. It checks picking a visible part of the gun and empty space, renders a sample of rolls,
  compares the base paint, artwork and wear with the camera held still, and checks for clipping in the three views.
  A failed check exits with a nonzero status. These checks cover Studio previews. In-game lighting and online
  visibility still need a separate playtest.

## A new gun

Give its `named` entry in `scripts/write_perks.py` a `'picture': '<id>.png'`, run `python scripts/write_perks.py`, then
`make.py --only <id>`. If its base gun has no pose in `poses/` yet, calibrate that base gun first.

## Calibrate a base gun (once)

In a work folder:

```
python scripts/gun_pictures/game_picture.py 0x0102 cuts/0x0102_game.png
blender -b --python scripts/gun_pictures/blender_dump.py -- geo m92f="<game>/nativePC_MT/Image/Archive/uWp02.arc"
python scripts/gun_pictures/fit_pose.py geo/m92f.npz cuts/0x0102_game.png fits/m92f.json fits/m92f_fit.png
python scripts/gun_pictures/poses.py
```

`fit_pose.py` finds the turn, size and place at which the model's silhouette covers the game's picture (an overlap of 0.8
and more for the handguns). A silhouette cannot tell a muzzle turned toward the camera from one turned away, nor the top
from the bottom; `poses.py` keeps the game's convention, which the four handguns' shading agrees on: the left side to the
camera, the muzzle turned about 37 degrees away from it, the top about 30 degrees toward it. A fit that does not hold (the
game's model is not the picture's, as the Ithaca's; or the right side) takes those turns with the picture's own slope.

`tone.py` learned `tone.json` from our renders of 13 base guns against the game's pictures: one luminance curve (the
game's pictures are darker and harder), the saturation and an unsharp mask.
