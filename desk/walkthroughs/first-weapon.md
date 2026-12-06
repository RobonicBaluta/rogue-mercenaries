---
title: Your first weapon mod
summary: Recolour the M92F, load it in Rogue Mercenaries as a gun of your own, give it an item picture and package it to share.
order: 1
group: Walkthroughs
time: 3–4 hours
needs: ARCtool (re5-tools), an image editor that saves DDS, Python 3 with numpy OpenCV and Pillow, Blender 5.1 with Albam 0.5.0, Rogue Mercenaries with test_character on
---

Your goal is a gun of your own: the game's M92F model with your colours. You unpack the M92F's archive with ARCtool, recolour its texture, pack it again and put it in Rogue Mercenaries' `mods\Custom` folder. The Tester hands it to you in a run, and the log proves the game read your file.

At the end you have:

- `mods\Custom\my_m92f\` with `gun.json`, your `uWp02.arc` and a 102 x 102 `picture.png`;
- the gun in a run, marked YOURS on the Tester's TEST WEAPON screen;
- a ZIP that other players can install.

The game's own files never change. Rogue Mercenaries reads your archive in place of the M92F's only while a run holds your gun. Everywhere else the M92F stays the game's.

You need:

- ARCtool, in [re5-tools\archives-models\ARCtool](repo:re5-tools/archives-models/ARCtool/readme.txt). The [ARCtool guide](#guides/arctool) explains its flags.
- An image editor that opens and saves DDS (DXT1 and DXT5, with mipmaps).
- Python 3 with numpy, OpenCV and Pillow, for the repo's scripts.
- Blender with Albam 0.5.0, for the item picture and for the optional reshape. The repo's scripts expect `G:\Blender\blender.exe`.
- Rogue Mercenaries with `"test_character": true` in its `adapter.json`.

In the commands, the game folder is `G:\SteamLibrary\steamapps\common\Resident Evil 5`, as in the repo's scripts. If yours is elsewhere, find it in Steam: right-click Resident Evil 5 > Manage > Browse local files.

## 1. Back up and make a work folder

You will copy, unpack and repack a game archive. A clean copy and a recorded starting state let you undo any mistake.

1. Close Resident Evil 5.
2. Make two folders outside the repo, outside the game folder and outside `RogueMercenaries\mods`: `G:\RE5Work\first-weapon\original` and `G:\RE5Work\first-weapon\work`. Game files must never reach GitHub. The mod's scan reads every file below `mods`.
3. Copy `G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uWp02.arc` into both folders. From now on, never write to `original`.
4. Record the game file's hash. This walkthrough never writes to the game folder, so the hash must be the same at the end:

```
Get-FileHash "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uWp02.arc"
```

5. Copy `%LOCALAPPDATA%\RogueMercenaries\profile.json` into the work folder. Test runs change your Rogue progress, and the repo's test scripts save and restore this file the same way. The mod is designed never to write your RE5 save during a run.

- [ ] `original\uWp02.arc` and `work\uWp02.arc` exist, both the same size as the game's file.
- [ ] You wrote down the SHA-256 of the game's `uWp02.arc`.
- [ ] `profile.json` is copied into the work folder.

## 2. Find the gun's archive

Each gun's model, textures, sounds and moves sit in one archive. You must change the right one.

Rogue Mercenaries finds a gun's archive with one rule (`GunArchiveName` in `mod.cpp`): `uWp`, then the low byte of the gun's `game_item` from [configs\weapons.json](repo:configs/weapons.json) as two lower-case hex digits, then `.arc`. The M92F's `game_item` is `0x102`, so its archive is `uWp02.arc`. A few more:

| Gun | id in weapons.json | game_item | Archive |
|---|---|---|---|
| M92F | `m92f` | 0x102 | `uWp02.arc` |
| VZ61 | `vz61` | 0x103 | `uWp03.arc` |
| Ithaca M37 | `ithaca_m37` | 0x104 | `uWp04.arc` |
| S75 | `s75` | 0x105 | `uWp05.arc` |
| S and W M29 | `m29` | 0x10b | `uWp0b.arc` |
| H&K P8 | `h_and_k_p8` | 0x110 | `uWp10.arc` |
| SIG P226 | `sig_p226` | 0x111 | `uWp11.arc` |
| Lightning Hawk | `l_hawk` | 0x11a | `uWp1a.arc` |
| Px4 | `px4` | 0x11f | `uWp1f.arc` |
| Samurai Edge | `samurai_edge` | 0x129 | `uWp29.arc` |

[research\weapon-mods.md](repo:research/weapon-mods.md) lists every gun's archive, and the knives and grenades too.

Now list what the archive holds. The repo's script only reads the archive, but it creates the `--out` folder even when it only lists:

```
cd G:\Projects\re5mod
python scripts\arc_extract.py "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uWp02.arc" --out G:\RE5Work\first-weapon\list
```

For the M92F you see:

- the model `pawn\wp\wp02\model\wp0200` (type `58a15856`, a model);
- its textures (type `241f5deb`): `wp0200_BM`, `wp0200_NM`, `wp0200_MM`, `wp0201_BM`, `wp0201_NM`, `wp0202_BM`, `wp0202_NM`, `wp0202_MM`;
- its moves, sounds and effects.

`_BM` is the colour texture. The MT Framework converter's README calls it the diffuse map. `_NM` is the normal map. For a recolour, change only `_BM` textures.

- [ ] The list shows `pawn\wp\wp02\model\wp0200` and `wp0200_BM`.
- [ ] You know your gun's archive name (`uWp02.arc` in this walkthrough).

## 3. Unpack it with ARCtool

The game reads `.tex` textures inside the archive. ARCtool gives you each texture as a DDS file you can paint.

```
cd G:\RE5Work\first-weapon\work
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -x -pc -re5 -tex -texRE5 uWp02.arc
```

What the flags do (ARCtool's own help text):

- `-x` extracts.
- `-pc` sets the platform.
- `-re5` gives each file its real RE5 extension, such as `.mod` or `.tex`.
- `-tex -texRE5` writes a `.dds` beside each `.tex`, using RE5's texture type.

ARCtool makes a folder `uWp02` beside the archive. Your textures are in `uWp02\pawn\wp\wp02\model\`. Each `.tex` gets a `.dds` and a `.txt` of the same name. The `.txt` holds the texture's properties, and ARCtool reads it back when it repacks:

```
TEX
Texversion=RE5
Textype=827611204
Width=...
Height=...
Mips=...
```

`Textype` is the format's four letters read as a number: `827611204` is DXT1 and `894720068` is DXT5.

ARCtool also writes `log.txt` in the folder you run it from. It should say `RE5 tex format selected.` In the repo's validation logs, an extraction run without `-texRE5` said `RE6 tex format selected.`

- [ ] `work\uWp02\pawn\wp\wp02\model\` has `wp0200.mod` and `wp0200_BM.dds`.
- [ ] `log.txt` says `RE5 tex format selected.`
- [ ] You wrote down the Width, Height, Mips and Textype from `wp0200_BM.txt` and `wp0201_BM.txt`.

## 4. Repack it unchanged (the round trip)

First prove that the tools give back a working archive. Then any later problem comes from your edit, not from the tools. The Custom folder's README asks for the same round trip.

```
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -c -pc -re5 -tex -texRE5 -alwayscomp -v 7 uWp02
```

- `-c` creates an archive from the folder. ARCtool writes `uWp02.arc` beside the folder, over the copy in `work`. That is why `original` exists.
- `-v 7` sets the archive version. ARCtool's default is 17, but the game's own archives are version 7 (the header of `uWp02.arc` says so).
- `-alwayscomp` compresses every file. `-alwayscomp`, `-v 7`, `-re5`, `-texRE5` and `-pc` are also the flags of the RE5 randomizer's ARCtool call, noted in `RESEARCH.md`.
- With `-tex`, ARCtool updates each `.tex` from the `.dds` beside it. `.dds`, `.tga` and `.txt` files never go into the archive themselves.

Check the new archive's header:

```
python -c "import sys,struct; d=open(sys.argv[1],'rb').read(8); print(d[:4], struct.unpack('<H', d[4:6])[0])" uWp02.arc
```

> **Careful:** ARCtool's readme warns that converting to TEX updates every TEX file in the archive and in its extracted folder. Never run it on `original`.

- [ ] `work\uWp02.arc` has a new modified time.
- [ ] The header check prints `b'ARC\x00' 7`.

## 5. Make it a gun of your own in mods\Custom

Rogue Mercenaries reads a Custom gun's archive in place of its base gun's only while a run holds that gun. The game's M92F stays as it is.

1. Make the folder `G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\mods\Custom\my_m92f\`. Its name becomes the gun's id, `custom_my_m92f`: letters and digits are lower-cased, and anything else becomes `_`.
2. Copy `work\uWp02.arc` into it.
3. Save this as `gun.json` beside it:

```json
{
  "name": "My M92F",
  "base": "m92f",
  "description": "My first recolour.",
  "author": "Your name",
  "archive": "uWp02.arc"
}
```

Only `name` and `base` are required. `base` is a gun id from `configs\weapons.json`. A gun file may also set a named gun's stats (`damage_pct`, `magazine`, `reload_on_kill`, `pierce_pct` with `pierce_count`, `knockdown`, `headshot_kill`, `infinite_ammo`, `uniques`, `affixes`, `rarity`). Leave them out for now.

The game looks for the archive in this order: the one `gun.json` names, then one named as the base gun's (`uWp02.arc`), then the only `.arc` in the folder or below it. It matches by name, not by size, so a new export works with no other change. The [Custom guns README](repo:installer/custom_guns_readme.txt) has the details.

> **Careful:** `gun.json` must sit directly in `Custom\<folder>\`. The game looks only one folder down.

- [ ] `mods\Custom\my_m92f\` holds `gun.json` and `uWp02.arc`.
- [ ] `gun.json`'s `"base"` is `m92f`.

## 6. See the round trip in a run

For now, the Tester's TEST WEAPON screen is the only way to get a Custom gun. Where your guns drop in normal runs comes later. The log proves which file the game read.

1. Open `G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\adapter.json` and check that it has `"test_character": true`. That setting lists the Tester. Your developer config has it, and the packages never carry it.
2. Start Resident Evil 5 from Steam. In the Play menu, choose ROGUE MERCENARIES (the last row: press Up from the first row).
3. In CHARACTERS, pick **Tester** and its skin **Test Kit**. It starts with the flamethrower only. Then choose START RUN, at any length.
4. In the arena, press the special: Q on the keyboard, or LB+RB on a controller. The TESTER screen opens. Choose WEAPON to open TEST WEAPON. Your gun comes after the game's guns, first of the named ones, as `MY M92F   YOURS`. Pick it. A row that says "Not loaded in this match." cannot be picked.
5. The look comes with the next arena's load, so clear this arena.

> **Tip:** with `"developer_mode": true`, the dev command `force_complete` ends the arena. Put it in `dev.command`:
> `Set-Content -Path "$env:LOCALAPPDATA\RogueMercenaries\dev.command" -Value 'force_complete' -Encoding Ascii`

Then read `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log`:

```
Select-String -Path "$env:LOCALAPPDATA\RogueMercenaries\logs\adapter.log" -Pattern "custom_my_m92f|custom guns:|uWp02.arc read from"
```

These are the lines the code writes, in order:

- At start: `custom guns: custom_my_m92f "My M92F" on m92f from my_m92f, by Your name`
- At start: `mods: weapon looks: ... custom_my_m92f found (Custom\my_m92f\uWp02.arc as uWp02.arc);` (a long line may be split into parts marked `(2)`, `(3)`)
- When you pick the gun: `tester: the gun is now m92f as custom_my_m92f`
- Then: `mods: the run holds custom_my_m92f: its look from uWp02.arc for the next loads`
- In the next arena: `files: ...uWp02.arc read from ...\mods\Custom\my_m92f\uWp02.arc`

Tester runs never go to the online leaderboards, like every run with developer settings.

- [ ] The log has the `custom guns: custom_my_m92f` line.
- [ ] TEST WEAPON lists `MY M92F   YOURS`, and you picked it.
- [ ] In the next arena, the log shows `uWp02.arc read from` your Custom file.
- [ ] The gun looks exactly like the game's M92F.

## 7. Recolour the texture

The colour is in the `_BM` textures. Change only those, so the model, the normal maps and the other maps stay as the game made them.

1. Open `work\uWp02\pawn\wp\wp02\model\wp0200_BM.dds` and `wp0201_BM.dds` in your image editor, and see which parts of the gun each one covers. The M92F has three texture sets: `wp0200`, `wp0201` and `wp0202`.
2. Recolour by painting over the parts where they are. Do not move them: the model's UVs point at those places.
3. Save over the same `.dds`. Keep its `.txt`'s Width, Height and Mips, and the format its Textype names. The MT Framework converter's README gives RE5's rules: `_BM` is DXT1, or DXT5 when its alpha matters, with a full mip chain down to 1 x 1.
4. Do not rename, delete or add `.tex` files, and leave `_NM` and `_MM` alone. RE5's normal maps use their own channel layout: alpha holds the source's red, and red is 255 (the [MT Framework converter guide](#guides/mt-material-dds-converter)).

> **Tip:** you can delete the `.dds` of each texture you did not edit. ARCtool updates a `.tex` only from a `.dds` beside it, so the others go back as they were.

> **Unverified:** ARCtool's readme asks for the same resolution and mipmap count only for Xbox textures. Whether a PC RE5 texture can change size through ARCtool is not documented. Keep the size in the `.txt`.

- [ ] Each edited `_BM.dds` has its `.txt`'s Width, Height and Mips.
- [ ] Its format matches the `.txt`'s Textype.
- [ ] No `.tex` under `work\uWp02\` was renamed or deleted.

## 8. Repack and see your recolour

You use the same command and look for the same log lines. Now the look shows your edit.

1. Close Resident Evil 5, so nothing holds the file.
2. In `work`, repack with step 4's command, then run the header check again.
3. Copy `work\uWp02.arc` over `mods\Custom\my_m92f\uWp02.arc`.
4. Play as in step 6: as the Tester, TEST WEAPON, `MY M92F   YOURS`, then the next arena.
5. Run `Get-FileHash` on the game's `uWp02.arc` again and compare it with step 1.

- [ ] The log again has `custom_my_m92f found`.
- [ ] In the next arena, the gun in your hands has your colours.
- [ ] The game's `uWp02.arc` still has the hash from step 1.

## 9. Make its item picture

Without `picture.png`, your gun shows the M92F's picture. The repo's [gun_pictures](repo:scripts/gun_pictures/README.md) renders a model in the pose, size and tone of its base gun's own item picture, the way the mod made pictures for the weapon packs.

`make.py` only handles the named guns in `configs\weapons.json`. For a Custom gun, run its two halves yourself.

You need Blender 4.2 or later with Albam installed as an extension. The render script imports it as `bl_ext.user_default.albam`. You also need Python with numpy, OpenCV and Pillow; the README lists scipy too.

1. Render at four times the size, in the M92F's pose:

```
cd G:\Projects\re5mod
& "G:\Blender\blender.exe" -b --python scripts\gun_pictures\blender_render.py -- scripts\gun_pictures\style.json 408 "G:/SteamLibrary/steamapps/common/Resident Evil 5/RogueMercenaries/mods/Custom/my_m92f/uWp02.arc|scripts/gun_pictures/poses/m92f.json|G:/RE5Work/first-weapon/my_m92f_4x.png|1|wp0200.mod"
```

The last argument is one job, split by `|`: the archive, the base gun's pose, the PNG to write, `1` to frame the model in the base picture's box, and the model's file name. For the M92F, `make.py` passes `wp0200.mod`. Blender prints `RENDER wrote ...` when it is done.

2. Bring the render down to 102 x 102 in the game's tone, with `make.py`'s own `to_item_picture`. Save this as `G:\RE5Work\first-weapon\picture.py`:

```python
import json, sys
sys.path.insert(0, r'G:\Projects\re5mod\scripts\gun_pictures')
from PIL import Image
from make import to_item_picture
tone = json.load(open(r'G:\Projects\re5mod\scripts\gun_pictures\tone.json'))
Image.fromarray(to_item_picture(sys.argv[1], tone), 'RGBA').save(sys.argv[2])
```

```
python G:\RE5Work\first-weapon\picture.py G:\RE5Work\first-weapon\my_m92f_4x.png "G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\mods\Custom\my_m92f\picture.png"
```

3. The game takes `picture.png` by default, or the name in `gun.json`'s `"picture"`. Restart the game so it reads the new picture.

Poses exist for 16 base guns in [scripts\gun_pictures\poses](repo:scripts/gun_pictures/poses). For another base gun, calibrate it first, as the README explains.

- [ ] `my_m92f_4x.png` is 408 x 408 with a transparent background.
- [ ] `picture.png` is 102 x 102.
- [ ] The `MY M92F   YOURS` row in TEST WEAPON shows your picture.

## 10. Optional: reshape it in Blender with Albam

A recolour keeps the game's shape. A new shape needs the model route. The Custom README's first rule for that route is a round trip: export through Albam unchanged, and it must look exactly like the base gun.

The steps below come from Albam's v0.5.0 source and its wiki ([tutorial](https://github.com/Brachi/albam/wiki/3.-Tutorial:-MTFramework-games)).

1. Copy `original\uWp02.arc` to `G:\RE5Work\first-weapon\albam\uWp02.arc`.
2. In Blender, open the 3D Viewport's sidebar (N) and its tab **Albam [Beta]**. In **Import**, set the game selector to Resident Evil 5; the repo's render script sets it to `re5`. Add your archive with the add-file icon.
3. In **File Explorer**, open the archive's tree, select `wp0200.mod` (under `pawn/wp/wp02/model`) and press **import item**. Keep **Import main LODs only** on; it is on by default.
4. Round trip first: in **Export**, select the imported item and press **Export**. Albam reports "Export successful". Under it, in **File Explorer2**, use **Pack item**. It opens a file browser and writes a whole archive: the source archive with your exported files. Save it as `mods\Custom\my_m92f_shape\uWp02.arc`, with a `gun.json` of its own (`"name": "My M92F Shape"`), so your recolour stays as it is.
5. Test it as in step 6. It is a second YOURS gun, and it must look exactly like the M92F.
6. Now reshape. Before each export, follow the wiki's checklist: textures in DDS, meshes triangulated, and scale, rotation and location applied. Keep the objects whose names end in `.mod` and `.arc`; export needs them. Albam's RE5 exporter stops on:
   - `Mesh ... is influenced by more than 32 bones, which is not supported`
   - `The mesh object has no Armature modifier`
   - `The mesh object has one or more vertices with zero skin weights`

   Its index buffer is 16-bit.

> **Careful:** **Update arc** overwrites the `.arc` you choose. Never point it, or **Pack item**, at the game's own archive.

> **Unverified:** in Albam 0.5.0's source, the add-file, pack and update buttons are icons with no text, and the game selector has no label. These names were read from the source on GitHub, not checked in your Blender. Hover over an icon to see its tooltip.

- [ ] The unchanged Albam export, in its own Custom folder, looks exactly like the M92F in a run.
- [ ] Your reshaped export goes through **Export** with no error pop-up.
- [ ] The game's `uWp02.arc` still has the hash from step 1.

## 11. Package and share it

Other players need a folder they can drop in. Your page must say what is yours and what is not.

A layout for the ZIP:

```
My M92F\
  For Rogue Mercenaries\my_m92f\gun.json
  For Rogue Mercenaries\my_m92f\picture.png
  For Rogue Mercenaries\my_m92f\uWp02.arc
  For the game folder\nativePC_MT\Image\Archive\uWp02.arc
  README.txt
```

In `README.txt`, explain:

- what it changes: the M92F's look;
- the Rogue Mercenaries install: extract `my_m92f` into `RogueMercenaries\mods\Custom` by hand. A ZIP dropped into `Custom` unpacks into a folder named after the ZIP, but the gun list is read as the game starts. Then play the Tester (`"test_character": true` in `adapter.json`) and pick the gun in TEST WEAPON, as the Custom folder's README says;
- the plain RE5 install: back up the game's `nativePC_MT\Image\Archive\uWp02.arc`, then copy `nativePC_MT` into the game folder;
- how to undo it: put the backup back, or use Steam's Verify integrity of game files.

Rules from the project:

- No `.bat` files or other scripts in the package. Nexus's scan flagged the mod's installer scripts before.
- Rogue Mercenaries' own packages never carry this archive. `uWp02.arc` is the game's archive with your texture inside: the model, sounds and moves are Capcom's. Shipping your own guns with the mod would mean shipping only your files and building the archive from the player's own game at run time. That is a plan on the Next Plan page, not built yet.
- Nothing from another game goes into your files.

On Nexus, RE5 mods live at [nexusmods.com/residentevil5goldedition](https://www.nexusmods.com/residentevil5goldedition). `nexusmods.com/residentevil5` is a different game.

- Credit Capcom's model, ARCtool by FluffyQuack, and Albam by Brachi if you used it.
- The permissions are yours to set. If a texture came from another mod, you need its author's yes first. Cond3mned's gun pack page, for example, asks for permission before any re-upload.
- Your other descriptions carry the Discord button block and no version number. Do the same here.

- [ ] The ZIP holds only your folders and a `README.txt`: no scripts and no other game files.
- [ ] Extracted into a clean `mods\Custom`, the gun loads (the `custom guns:` line).
- [ ] The page credits Capcom's model and the tools you used.

## 12. Troubleshooting and clean-up

Most problems name themselves in `adapter.log`. Find the line, then the row.

| What you see | Why | What to do |
|---|---|---|
| `custom guns: mods\Custom\my_m92f\gun.json left out: ...` | The file cannot be read, or it is not valid JSON. | Fix the JSON. The reason is at the end of the line. |
| `custom guns: custom_my_m92f left out: ...` | The content refused the gun, for example a `base` that is not a gun id. | Use an id from `configs\weapons.json`. |
| `custom_my_m92f missing its archive (...)` | No `.arc` matches. Either `gun.json` names a file that is not there, or there are several `.arc` files and none is named as the base gun's. | Name the archive in `gun.json`, or keep one `.arc` in the folder. |
| No YOURS row in TEST WEAPON | `gun.json` is not directly in `Custom\<folder>\`, or the Tester is not listed. | Move the folder up; check `"test_character": true`. |
| A row says "Not loaded in this match." | The base gun's model is not loaded in this match. A run normally loads every gun of the content, so this is rare. | Start a new run and look again. |
| The gun still looks stock | The look comes from the next arena's load. | Clear the arena, then look again. |
| `files: ... is missing; the game's own ... is read` | The file moved after the game started. | Put it back and restart the game. |
| The game stops with "inflate: incorrect data check" | An archive it read is damaged. | Repack yours with step 4's flags. If it is a game file, use Steam's Verify integrity. |
| "Failed open file" | An entry names a texture the archive does not hold (Claire Ultimate II had this). | Rename or delete nothing inside the archive. |
| "ERR08 : Memory overrun" | RE5 runs in 2 GB of memory, and big textures add up. | Keep the game's texture sizes. The README suggests NTCore's [4GB Patch](https://ntcore.com/4gb-patch) (not ours). The log's `memory: the game may use ... MB` line says which applies. |
| ARCtool's `log.txt` says `RE6 tex format selected.` | `-texRE5` is missing. | Run the command again with it. |
| No `RENDER wrote` from Blender, or an import error for `bl_ext.user_default.albam` | Albam is not installed as an extension in that Blender. | Install it there, or pass the right `blender.exe`. |
| Albam's error pop-up when exporting | A mesh has over 32 bones, no Armature modifier, or zero-weight vertices. | Fix the mesh as step 10 says. |

When you are done testing:

- [ ] The game's `uWp02.arc` still has the hash from step 1.
- [ ] You put your `profile.json` back from the work folder, if you want your progress as it was.
