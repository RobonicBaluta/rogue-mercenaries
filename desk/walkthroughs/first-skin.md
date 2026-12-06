---
title: Your first skin mod
summary: Recolour Chris's BSAA outfit, see it in a run without writing the game's files, then install and package it the way RE5 costume mods are shared.
order: 2
group: Walkthroughs
time: 1–2 hours
needs: ARCtool (re5-tools), an image editor that saves DDS, Python 3, Rogue Mercenaries with developer_mode on
---

Your goal is a recolour of one costume: the shirt of Chris's BSAA outfit. You unpack its archive with ARCtool, recolour one texture, pack it again and see it on Chris in a Rogue Mercenaries run.

At the end you have:

- your own `uPl00ChrisNormal.arc`, worn by Chris's BSAA outfit;
- a run in which the log proves the game read your file;
- the game's own file back exactly as it was;
- a ZIP laid out the way RE5 costume mods are shared.

Where your file goes:

- Rogue Mercenaries' `mods` folder only takes the costume mods listed in [configs\characters.json](repo:configs/characters.json). Each file there is matched by name and size. There is no Custom folder for skins, as there is for guns.
- To see your recolour without touching the game folder, you use the mod's developer redirect (step 5).
- Players install a costume mod the way the game reads it: in `nativePC_MT\Image\Archive`, with a backup (step 9). The installer README says the same: a costume mod put into the game's own files is worn by the original outfit everywhere.

You need:

- ARCtool, in [re5-tools\archives-models\ARCtool](repo:re5-tools/archives-models/ARCtool/readme.txt). The [ARCtool guide](#guides/arctool) explains its flags.
- An image editor that opens and saves DDS (DXT1 and DXT5, with mipmaps).
- Python 3, for the repo's read-only archive listing and a header check.
- Rogue Mercenaries with `"developer_mode": true` in its `adapter.json`, for step 5.

In the commands, the game folder is `G:\SteamLibrary\steamapps\common\Resident Evil 5`, as in the repo's scripts. If yours is elsewhere, find it in Steam: right-click Resident Evil 5 > Manage > Browse local files.

## 1. Back up and make a work folder

Step 9 replaces a game file. A clean copy and its hash let you put it back exactly.

1. Close Resident Evil 5.
2. Make two folders outside the repo, outside the game folder and outside `RogueMercenaries\mods`: `G:\RE5Work\first-skin\original` and `G:\RE5Work\first-skin\work`. Game files must never reach GitHub. The mod's scan reads every file below `mods` (see step 11).
3. Copy `G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc` into both folders. From now on, never write to `original`.
4. Record its hash:

```
Get-FileHash "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
```

5. Copy `%LOCALAPPDATA%\RogueMercenaries\profile.json` into the work folder. Test runs change your Rogue progress. The mod is designed never to write your RE5 save during a run, so look at the outfit in a Rogue run, not in the campaign.

- [ ] `original\uPl00ChrisNormal.arc` and `work\uPl00ChrisNormal.arc` exist, both the same size as the game's file.
- [ ] You wrote down the file's SHA-256.
- [ ] `profile.json` is copied into the work folder.

## 2. Find the costume's archive and texture

Each costume is one archive, named after the character and the outfit. A recolour changes one texture inside it.

From the repo's costume research ([research\costume-mods.md](repo:research/costume-mods.md)):

| Character | Archive and the outfit it holds |
|---|---|
| Chris | `uPl00ChrisNormal` BSAA, `uPl00ChrisCos1` Safari, `Cos2` S.T.A.R.S., `Cos3` Warrior, `Cos4` Heavy Metal |
| Sheva | `uPl01ShebaNormal` BSAA, `uPl01ShebaCos1` Tribal, `Cos2` Clubbin', `Cos3` Business, `Cos4` Fairy Tale |
| Jill | `uPl02JillCos1` BSAA, `Cos2` Battle Suit, `Cos3` Desperate Escape, `Cos4` Lost in Nightmares BSAA |
| Wesker | `uPl03WeskerCos1` Midnight, `Cos2` S.T.A.R.S. |
| Josh | `uPl04JoshCos2` (Reunion and Desperate Escape) |
| Excella, Barry, Rebecca | `uPl05ExcellaNormal`, `uPl06BarryNormal`, `uPl07RebeccaNormal` |

`ChrisPlain`, `ShebaPlain`, `ArmorA/B/F` and `ChrisEp1` are used only in the story. `event\evfplNN.arc` are cutscene heads.

List what Chris's BSAA archive holds. The repo's script only reads the archive, but it creates the `--out` folder even when it only lists:

```
cd G:\Projects\re5mod
python scripts\arc_extract.py "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc" --out G:\RE5Work\first-skin\list
```

You see the model `pawn\pl\pl00\model\pl0000` and its textures in `pawn\pl\pl00\model\`: `pl00Shats_BM`, `pl00Leg_BM`, `pl00Glove_BM`, `pl00Harnes_BM`, `pl00arm_BM`, `pl00Face_BM` and more, each with `_NM` and `_MM` partners. `_BM` is the colour texture. The MT Framework converter's README calls it the diffuse map. Going by its name, `pl00Shats_BM` is the shirt. You confirm that when you open it in step 7.

In Rogue Mercenaries, Chris's **BSAA** skin wears this archive. Leon S. Kennedy's Darkside Chronicles skin is a mod over the same outfit, and it wears its own copy of this file while you pick it. So use Chris's own BSAA skin to see your recolour.

- [ ] The list shows `pawn\pl\pl00\model\pl00Shats_BM`.
- [ ] You know your costume's archive name (`uPl00ChrisNormal.arc` in this walkthrough).

## 3. Unpack it with ARCtool

The game reads `.tex` textures inside the archive. ARCtool gives you each texture as a DDS file you can paint.

```
cd G:\RE5Work\first-skin\work
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -x -pc -re5 -tex -texRE5 uPl00ChrisNormal.arc
```

What the flags do (ARCtool's own help text):

- `-x` extracts.
- `-pc` sets the platform.
- `-re5` gives each file its real RE5 extension. That matters here: the archive holds several entries named `pl0000` and `pl00`, told apart only by their types.
- `-tex -texRE5` writes a `.dds` beside each `.tex`, using RE5's texture type.

ARCtool makes a folder `uPl00ChrisNormal` beside the archive. Each `.tex` gets a `.dds` and a `.txt` of the same name. The `.txt` holds the texture's properties (`Texversion=RE5`, `Textype`, `Width`, `Height`, `Mips`), and ARCtool reads it back when it repacks. `Textype` is the format's four letters read as a number: `827611204` is DXT1 and `894720068` is DXT5.

ARCtool also writes `log.txt` in the folder you run it from. It should say `RE5 tex format selected.`

- [ ] `work\uPl00ChrisNormal\pawn\pl\pl00\model\` has `pl0000.mod` and `pl00Shats_BM.dds`.
- [ ] `log.txt` says `RE5 tex format selected.`
- [ ] You wrote down the Width, Height, Mips and Textype from `pl00Shats_BM.txt`.

## 4. Repack it unchanged (the round trip)

First prove that the tools give back a working archive. Then any later problem comes from your edit, not from the tools.

```
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -c -pc -re5 -tex -texRE5 -alwayscomp -v 7 uPl00ChrisNormal
```

- `-c` creates an archive from the folder. ARCtool writes `uPl00ChrisNormal.arc` beside the folder, over the copy in `work`. That is why `original` exists.
- `-v 7` sets the archive version. ARCtool's default is 17, but the game's own archives are version 7 (the header of `uPl00ChrisNormal.arc` says so).
- `-alwayscomp` compresses every file. `-alwayscomp`, `-v 7`, `-re5`, `-texRE5` and `-pc` are also the flags of the RE5 randomizer's ARCtool call, noted in `RESEARCH.md`.
- With `-tex`, ARCtool updates each `.tex` from the `.dds` beside it. `.dds`, `.tga` and `.txt` files never go into the archive themselves.

Check the new archive's header:

```
python -c "import sys,struct; d=open(sys.argv[1],'rb').read(8); print(d[:4], struct.unpack('<H', d[4:6])[0])" uPl00ChrisNormal.arc
```

> **Careful:** ARCtool's readme warns that converting to TEX updates every TEX file in the archive and in its extracted folder. Never run it on `original`.

- [ ] `work\uPl00ChrisNormal.arc` has a new modified time.
- [ ] The header check prints `b'ARC\x00' 7`.

## 5. Point the game at your file (developer redirect)

The mod's developer redirect makes the game read your file in place of its own, and nothing in the game folder is written. The repo's skin tests use it (`scripts/test_skin_mod.sh`).

1. Open `G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\adapter.json` and check that it has `"developer_mode": true`. Dev commands work only in developer mode, and every command is logged. Your developer config has it.
2. Start Resident Evil 5 from Steam and stay at the Play menu. Do not start a match yet.
3. Send the command. The game reads `dev.command` within half a second, then deletes it:

```
Set-Content -Path "$env:LOCALAPPDATA\RogueMercenaries\dev.command" -Value 'redirect Image\Archive\uPl00ChrisNormal.arc G:\RE5Work\first-skin\work\uPl00ChrisNormal.arc' -Encoding Ascii
```

The command's form is `redirect <path tail> <file>`. The tail may not hold spaces; the file's path may. `-Encoding Ascii` keeps PowerShell from writing a byte-order mark in front of the command.

4. Look in `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log` for:
   `dev redirect Image\Archive\uPl00ChrisNormal.arc -> G:\RE5Work\first-skin\work\uPl00ChrisNormal.arc (... in all)`
   If the line ends with `(NO SUCH FILE)`, the path is wrong.

The redirect lasts until the game closes, or until you send `redirect clear`. While it is set, the mod's skin and gun-look redirects stay as they were. `redirect clear` hands them back.

- [ ] `adapter.json` has `"developer_mode": true`.
- [ ] The log has the `dev redirect ...uPl00ChrisNormal.arc` line without `(NO SUCH FILE)`.

## 6. See the round trip in a run

Chris's BSAA outfit loads with the arena, and the log line proves it came from your file.

1. In the Play menu, choose ROGUE MERCENARIES (the last row: press Up from the first row).
2. In CHARACTERS, pick **Chris Redfield** and the **BSAA** skin. Then choose START RUN.
3. In the arena, look at Chris. With the unchanged round trip, he must look exactly as always.
4. Read the log:

```
Select-String -Path "$env:LOCALAPPDATA\RogueMercenaries\logs\adapter.log" -Pattern "uPl00ChrisNormal"
```

You want `files: ...uPl00ChrisNormal.arc read from G:\RE5Work\first-skin\work\uPl00ChrisNormal.arc`.

> **Tip:** the dev command `openlog on` logs every `.arc` the game opens (`files: the game opens ...`), which shows when the costume loads.

> **Unverified:** the skin tests set the redirect before the session's first match. Whether a costume the game loaded earlier in the same session is read again was not checked. If you see the old look, restart the game, send the redirect at the Play menu, then start the run.

- [ ] The log has `uPl00ChrisNormal.arc read from` your work file.
- [ ] Chris looks exactly as always.

## 7. Recolour the shirt

The colour is in the `_BM` textures. Change only those, so the model, the normal maps and the other maps stay as the game made them.

1. Open `work\uPl00ChrisNormal\pawn\pl\pl00\model\pl00Shats_BM.dds` in your image editor. Check that it is the shirt. If it is not, look at the other `_BM` files.
2. Recolour by painting over the parts where they are. Do not move them: the model's UVs point at those places.
3. Save over the same `.dds`. Keep its `.txt`'s Width, Height and Mips, and the format its Textype names. The MT Framework converter's README gives RE5's rules: `_BM` is DXT1, or DXT5 when its alpha matters, with a full mip chain down to 1 x 1.
4. Do not rename, delete or add `.tex` files, and leave `_NM` and `_MM` alone. RE5's normal maps use their own channel layout: alpha holds the source's red, and red is 255 (the [MT Framework converter guide](#guides/mt-material-dds-converter)).
5. Use only your own painting or RE5's own textures. Nothing from another game.

> **Tip:** you can delete the `.dds` of each texture you did not edit. ARCtool updates a `.tex` only from a `.dds` beside it, so the others go back as they were.

> **Unverified:** ARCtool's readme asks for the same resolution and mipmap count only for Xbox textures. Whether a PC RE5 texture can change size through ARCtool is not documented. Keep the size in the `.txt`.

- [ ] `pl00Shats_BM.dds` is saved with its `.txt`'s Width, Height and Mips.
- [ ] Its format matches the `.txt`'s Textype.
- [ ] No `.tex` under `work\uPl00ChrisNormal\` was renamed or deleted.

## 8. Repack and see your recolour

You use the same command and look for the same log line. Now Chris wears your colours.

1. Close Resident Evil 5, so nothing holds the file. The redirect goes with it.
2. In `work`, repack with step 4's command, then run the header check again.
3. Start the game. At the Play menu, send step 5's redirect again and check its log line.
4. Start a run as Chris in BSAA, as in step 6.

- [ ] The log again has `uPl00ChrisNormal.arc read from` your work file.
- [ ] Chris's shirt has your colours.
- [ ] The game's own `uPl00ChrisNormal.arc` still has the hash from step 1.

## 9. Install it the players' way, then put the original back

Players install a costume mod in the game's own folder, so try it once that way. Then put the game's file back, exactly.

1. Close Resident Evil 5.
2. Check that `original\uPl00ChrisNormal.arc` has the step 1 hash (`Get-FileHash`). That copy is your backup.
3. Copy your file over the game's:

```
Copy-Item "G:\RE5Work\first-skin\work\uPl00ChrisNormal.arc" "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
```

4. Start the game, with no redirect this time. Chris's BSAA outfit wears your recolour everywhere: Rogue runs, The Mercenaries and the campaign. Rogue Mercenaries writes no line for it, because it is not a listed mod skin. `openlog on` shows the game opening the archive.
5. Close the game and put the original back:

```
Copy-Item "G:\RE5Work\first-skin\original\uPl00ChrisNormal.arc" "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
Get-FileHash "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
```

Steam's Verify integrity of game files also puts the game's file back (Steam > Resident Evil 5 > Properties > Installed Files). It undoes any install like this one.

- [ ] With your file in the game folder, Chris's BSAA shirt has your colours with no redirect.
- [ ] After the restore, the game file's hash equals the one from step 1.

## 10. Package and share it

Other players need a folder they can copy into the game. Your page must say what is yours and what is not.

A layout for the ZIP:

```
Chris BSAA Recolour\
  nativePC_MT\Image\Archive\uPl00ChrisNormal.arc
  README.txt
```

- Ship only the costume archive. Some costume downloads also replace global archives (`GameResource_e`, `Msg2Resource_e`, `MerceResource`, `Merce2Resource`). Those depend on the game's language and version, and a recolour needs none of them.
- Keep the game's spelling of the archive name.
- No `.bat` files or other scripts. The project keeps packages script-free.

In `README.txt`, explain:

- what it changes: Chris's BSAA outfit, in every mode;
- how to install it: back up the game's `nativePC_MT\Image\Archive\uPl00ChrisNormal.arc`, then copy `nativePC_MT` into the game folder;
- how to undo it: put the backup back, or use Steam's Verify integrity of game files;
- for Rogue Mercenaries players: it shows on Chris's BSAA skin. A mod skin over the same outfit (Leon's Darkside Chronicles) wears its own file while picked.

For your recolour to become a Rogue skin of its own, with a build and a SKINS row, it would need an entry in `configs\characters.json`, like the other mod skins: the mod's name, author and page, each file's name and size, and a `drop_folder`. That is a change to the mod itself, not part of this walkthrough.

On Nexus, RE5 mods live at [nexusmods.com/residentevil5goldedition](https://www.nexusmods.com/residentevil5goldedition). `nexusmods.com/residentevil5` is a different game.

- Credit Capcom's model and ARCtool by FluffyQuack.
- The permissions are yours to set. If you started from another mod's texture, you need its author's yes first.
- Your other descriptions carry the Discord button block and no version number. Do the same here.
- Rogue Mercenaries' own packages never carry this archive: it is the game's archive with your texture inside.

> **Unverified:** whether Fluffy Mod Manager expects this exact folder layout was not checked. The layout above is for copying by hand.

- [ ] The ZIP holds only `nativePC_MT\Image\Archive\uPl00ChrisNormal.arc` and a `README.txt`.
- [ ] Copied into a game folder (with its backup), it shows on Chris's BSAA outfit.
- [ ] The page credits Capcom's model and ARCtool.

## 11. Troubleshooting and clean-up

Most problems show in `adapter.log` or in ARCtool's `log.txt`. Find the line, then the row.

| What you see | Why | What to do |
|---|---|---|
| No `dev redirect` line at all | `developer_mode` is off, or the command did not arrive as plain text. | Check `adapter.json`, and send the command with `-Encoding Ascii`. |
| `dev redirect ... (NO SUCH FILE)` | The path after the tail is wrong. | Fix the path and send it again. |
| The old look in the run | The costume loaded before the redirect, or you picked a mod skin over the same outfit. | Restart, send the redirect at the Play menu, and pick Chris's own BSAA skin. |
| `files: ... is missing; the game's own ... is read` | Your file moved after the redirect was set. | Put it back, or send the redirect with the new path. |
| A Rogue mod skin suddenly wears your recolour | You left your archive inside `RogueMercenaries\mods`. The scan takes a same-named archive there as "another version" of a listed mod skin whose own file is missing. Sheva's BSAA archive, for example, is listed by Defence Force, Ada and Claire. | Keep your files out of `mods`. |
| The game stops with "inflate: incorrect data check" | An archive it read is damaged. | Repack yours with step 4's flags. If it is a game file, use Steam's Verify integrity. |
| "Failed open file" | An entry names a texture the archive does not hold (Claire Ultimate II had this). | Rename or delete nothing inside the archive. |
| "ERR08 : Memory overrun" | RE5 runs in 2 GB of memory. Big costume mods on the campaign's maps can fill it. | Keep the game's texture sizes. The README suggests NTCore's [4GB Patch](https://ntcore.com/4gb-patch) (not ours). The log's `memory: the game may use ... MB` line says which applies. |
| ARCtool's `log.txt` says `RE6 tex format selected.` | `-texRE5` is missing. | Run the command again with it. |
| Your recolour vanished from the game folder | Steam's Verify integrity of game files restored the file. | Install it again (step 9). |

When you are done testing:

- [ ] You sent `redirect clear`, or closed the game.
- [ ] The game's `uPl00ChrisNormal.arc` has the hash from step 1.
- [ ] You put your `profile.json` back from the work folder, if you want your progress as it was.
