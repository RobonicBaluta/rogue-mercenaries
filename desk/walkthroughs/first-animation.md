---
title: Your first animation mod
summary: Swap two of Chris's melee moves in his BSAA outfit, prove it in The Mercenaries, then optionally bring a move in through the RE5 Workbench.
order: 3
group: Walkthroughs
time: 2–3 hours (the optional Workbench stage: 1–2 more)
needs: ARCtool (re5-tools), the melee LMT lists (re5-tools), Python 3 with numpy and matplotlib, Rogue Mercenaries with developer_mode on, Blender with Albam and RE5 Animation Workbench (optional stage)
---

Your goal is one small, clear change: Chris in his BSAA outfit does his **Hook** where he used to do his **Straight**, and the Straight where he used to do the Hook. You swap two entries in his melee animation file, `pl00action.lmt`, inside `uPl00ChrisNormal.arc`. No animation data is changed or added, so it is the safest first animation mod there is.

At the end you have:

- your own `uPl00ChrisNormal.arc` with the two moves swapped;
- a match of The Mercenaries in which you saw the swap, and a log line that proves the game read your file;
- the game's own file back exactly as it was;
- a ZIP laid out the way RE5 costume and animation mods are shared.

How animations work here, in short:

- Each character keeps his moves in `.lmt` files (animation lists) inside his outfit's `.arc` archive. Chris's melee moves are in `pawn\pl\pl00\motion\pl00action`.
- An `.lmt` starts with a table of 256 slots. Each slot holds a pointer to one motion, or 0 for an empty slot. The pointer of slot N sits at byte 8 + 4 × N.
- The game picks a melee move by its slot number. Swap two pointers and the two slots play each other's motion.

You need:

- ARCtool, in [re5-tools\archives-models\ARCtool](repo:re5-tools/archives-models/ARCtool/readme.txt). The [ARCtool guide](#guides/arctool) explains its flags.
- The melee lists in `re5-tools\animation`. The [LMT lists and hitbox list guide](#guides/lmt-lists-hitboxes) says what each file is.
- Python 3 with numpy and matplotlib (`python -m pip install numpy matplotlib`), for the repo's [motion_sheet.py](repo:scripts/motion_sheet.py) and [arc_extract.py](repo:scripts/arc_extract.py). Both only read archives.
- Rogue Mercenaries with `"developer_mode": true` in its `adapter.json`, for the developer redirect in step 9.
- Only for the optional stage (step 13): Blender 4.2 or newer with [Albam](https://github.com/Brachi/albam) 0.5.0 and the RE5 Animation Workbench 0.9.86 zip. The [Workbench guide](#guides/re5-workbench) covers it.

In the commands, the game folder is `G:\SteamLibrary\steamapps\common\Resident Evil 5`, as in the repo's scripts. If yours is elsewhere, find it in Steam: right-click Resident Evil 5 > Manage > Browse local files.

> **Tip:** ARCtool, Blender, Albam and the Workbench are downloaded tools. You run them yourself. Everything the repo's scripts do here is read archives and write pictures.

## 1. Choose the two moves

A swap is only easy to see if you know which slot is which move, and some slots do more than one job.

1. Make a folder for the lists, then unpack them with the repo's own unpacker:

```
New-Item -ItemType Directory G:\RE5Work\melee-lists
G:\Projects\re5mod\build\x64\Release\rm_unpack.exe "G:\Projects\re5mod\re5-tools\animation\Default melee LMT lists for all characters.rar" G:\RE5Work\melee-lists
```

2. Open `Chris pl00action.odt` (LibreOffice or Word). Its entries 1 to 9 are Chris's melee moves.
3. Read the table below. It joins the list with what the file and the Workbench's profile table say.

| List | Raw slot | Hex | The list's name | Move | Frames | HIT entry |
|---|---|---|---|---|---|---|
| 1 | 10 | `a` | Arm (Front) | Hook | 86 | 16 |
| 2 | 11 | `b` | Leg (Front) | Uppercut | 85 | 21 |
| 3 | 12 | `c` | Help | Hammer blow | 131 | 22 |
| 4 | 13 | `d` | Ground | Stomp | 100 | 23 |
| 5 | 14 | `e` | Back Finisher | Backhand | 201 | 20 |
| 6 | 15 | `f` | Front Finisher | Haymaker | 155 | 19 |
| 7 | 16 | `10` | Leg (Back) | Neckbreaker | 176 | none: a grapple |
| 8 | 17 | `11` | Arm (Back) | Kick | 81 | 18 |
| 9 | 18 | `12` | Head Flash | Straight | 110 | 17 |

There are three kinds of number. Keep them apart:

- **List number**: the lists and the Workbench's **Animation** field count filled slots from 1 and skip empty ones.
- **Raw slot**: the position in the file's table of 256, empty slots included. The game uses it. Chris's slots 0–9 are empty, so list 1 is raw 10. The lists' 87 (Taunt) is raw 188.
- **Hex**: the raw slot in hexadecimal. `motion_sheet.py` takes this one.

Frames are at 60 per second, so the Hook lasts about 1.4 s and the Straight about 1.8 s. The Workbench's notes call raw 18 Chris's "head melee".

This walkthrough swaps **raw 10 (Hook)** and **raw 18 (Straight)**. Both are plain strikes from the front. Neither is the grapple, and neither slot is shared with another job.

> **Careful:** leave raw 11 and raw 16 for later. The Workbench's profile table uses raw 11 for the Licker counter too (HIT entry 24), and raw 16 is a grapple that takes the enemy with it.

> **Unverified:** the HIT entries come from the Workbench's `native_melee_profiles.json`, read from its author's `re5dx9.exe`, and that file's hash differs from the Steam one. The repo's hitbox list agrees on every row in the table: HIT entry N starts at byte 16 + 42 × N, so entry 16 is row `0x2B0` ("Arm Front") and entry 21 is `0x382` ("Leg Front for Chris"). This swap changes no hitbox, so it doesn't depend on them. Check them in the Workbench (step 7) before you edit a hitbox.

> **Tip:** Grim's LMT file (`Grims LMT File.zip`) puts every Mercenaries and Reunion melee move into one `.lmt` with a PDF list. Its author calls it experimental. You don't need it for this walkthrough.

- [ ] `G:\RE5Work\melee-lists` holds `Chris pl00action.odt` and seven other lists.
- [ ] You know the two raw slots: 10 (Hook) and 18 (Straight).
- [ ] You know why raw 11 and raw 16 are left out.

## 2. Find the archive that holds the moves

Each outfit's archive carries its own copy of the character's moves. You change only the copy that Chris's BSAA outfit reads.

1. List the archives that carry an action list. Run this from the repo folder (the script makes an empty `build\extract` there, which git ignores):

```
cd G:\Projects\re5mod
$arcs = Get-ChildItem "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl0*.arc"
foreach ($a in $arcs) { $hit = python scripts\arc_extract.py $a.FullName | Select-String 'action$'; if ($hit) { "$($a.Name): $hit" } }
```

2. Find this line. The columns are the type, the size in bytes and the name:

```
uPl00ChrisNormal.arc: 76820d81   1698524 pawn\pl\pl00\motion\pl00action
```

What the list showed on the Steam build this walkthrough was checked with:

| Character | Action list | Archives |
|---|---|---|
| Chris | `pawn\pl\pl00\motion\pl00action`, 1,698,524 bytes | `uPl00ChrisNormal` (BSAA), `Cos1`, `Cos2`, `Plain`, `ArmorA`, `ArmorB`, `ArmorF`, and `uPl04Josh` |
| Chris | the same name, 1,765,760 bytes (it adds Reunion moves) | `uPl00ChrisCos3`, `Cos4`, `Ep1`, and `uPl04JoshCos1` |
| Sheva | `pawn\pl\pl01\motion\pl01action` | `uPl01Sheba...` (note the spelling) |
| Jill | `pawn\pl\pl01\motion\pl02action`, or `pl0203action` in `Cos3` and `Cos4` | `uPl02Jill...` |
| Wesker | `pawn\pl\pl00\motion\pl03action` | `uPl03WeskerCos1`, `Cos2` |
| Josh, Excella, Barry, Rebecca | `pl04action`, `pl05action`, `pl06action`, `pl07action` | `uPl04JoshCos2`, `uPl05ExcellaNormal`, `uPl06BarryNormal`, `uPl07RebeccaNormal` |

Chris's outfits, from [research\costume-mods.md](repo:research/costume-mods.md): `Normal` is BSAA, `Cos1` Safari, `Cos2` S.T.A.R.S., `Cos3` Warrior, `Cos4` Heavy Metal.

Some campaign stage archives (`s100`, `s202`, `s209`, `s300`, `s505`) and the human NPC archives (`uEm85Excella` to `uEm9fBsaa_bravo`) carry a copy of Chris's `pl00action` too. The game's own Mercenaries stages (`s400` to `s407`) carry none. That is why you test in The Mercenaries (step 10).

- [ ] The list shows `uPl00ChrisNormal.arc` with `pl00action` at 1,698,524 bytes.
- [ ] You know that the swap reaches only the BSAA outfit.

## 3. Back up and make a work folder

Step 11 replaces a game file for a while. A clean copy and its hash let you put it back exactly.

1. Close Resident Evil 5.
2. Make two folders outside the repo, the game folder and `RogueMercenaries\mods`: `G:\RE5Work\first-animation\original` and `G:\RE5Work\first-animation\work`. Game files must never reach GitHub, and the mod reads every file below `mods`.
3. Copy the archive into both:

```
$game = "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
Copy-Item $game G:\RE5Work\first-animation\original\
Copy-Item $game G:\RE5Work\first-animation\work\
Get-FileHash $game
```

4. Write down the hash. On the Steam build this walkthrough was checked with, the file is 10,483,139 bytes and its SHA-256 is `CCA051F05A54D8F85278BC57757707FE48E85E47711B6A68BBDC92C6D4E2C790`. If yours differs, something (a costume mod, perhaps) has replaced it. Find out what before you go on: the hashes in later steps assume the game's own file.

From now on, never write to `original`.

- [ ] `original` and `work` each hold `uPl00ChrisNormal.arc`, the same size as the game's file.
- [ ] You wrote down the game file's SHA-256.
- [ ] The hash matches the one above, or you know why it doesn't.

## 4. Unpack the archive with ARCtool

ARCtool turns the archive into a folder of files you can edit, and later turns the folder back into an archive.

```
cd G:\RE5Work\first-animation\work
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -x -pc -re5 uPl00ChrisNormal.arc
```

What the flags do, from ARCtool's help (`ARCtool.exe -h`):

- `-x` extracts.
- `-pc` sets the platform.
- `-re5` gives each file its RE5 extension. That matters here: the archive holds several entries named `pl00`, told apart only by their types.
- No `-tex`: no texture is converted. You don't need any.

ARCtool makes the folder `uPl00ChrisNormal` beside the archive and writes `log.txt` where you ran it.

Check the animation file. It must still be the game's own:

```
Get-FileHash G:\RE5Work\first-animation\work\uPl00ChrisNormal\pawn\pl\pl00\motion\pl00action.lmt
```

You want `B75F777D8C2BD5C777725314D6BC8FCA45A192C491CB6187774B382453353ECA`, at 1,698,524 bytes.

Then find the hitbox file:

```
Get-ChildItem G:\RE5Work\first-animation\work\uPl00ChrisNormal\pawn\pl\pl00\soft | Select-Object Name, Length
```

The hitbox file is the 1,402-byte one. It starts with the four bytes `HIT `. The archive holds a second, 104-byte entry with the same name, `pl00`, and another type.

> **Unverified:** which extension ARCtool gives each `pl00` in `soft` was not seen in an extraction. ARCtool's data lists `hit` next to the 1,402-byte entry's type (`0253F147`), and the Workbench's notes open a file called `pl00.hit`. Go by the size.

- [ ] `work\uPl00ChrisNormal\pawn\pl\pl00\motion\pl00action.lmt` exists.
- [ ] Its SHA-256 starts with `B75F777D`.
- [ ] You found the 1,402-byte hitbox file in `soft`.

## 5. Look at the two moves

Know what each move looks like before you change anything. Then you can tell the swap apart from a mistake.

1. Draw both moves as stick figures, from the game's own archive:

```
python G:\Projects\re5mod\scripts\motion_sheet.py uPl00ChrisNormal.arc "pawn\pl\pl00\model\pl0000" "pawn\pl\pl00\motion\pl00action" a,12 G:\RE5Work\first-animation\before.png
```

`a,12` is raw 10 and raw 18 in hex. With a plain archive name, the script reads the game's `Archive` folder. It takes about ten seconds.

2. Open `before.png`. Each picture's title has the view, the hex slot and the frame, like `side 0x00a f0/86`. The `0x00a` row is the Hook (86 frames), the `0x012` row the Straight (110 frames).
3. Now watch them in the game, still unchanged. Start Resident Evil 5 and play a match of the game's own The Mercenaries as Chris in his BSAA outfit, on any stage.
4. Stagger Majini in different ways: a shot to the head, to an arm, to a leg, and a flash grenade if you find one. When the melee prompt shows, press it. Write down which stagger gives the Hook and which gives the Straight.
5. Close the game.

> **Unverified:** the lists name each slot (Arm (Front), Head Flash) but not the stagger that starts it. Your notes from this match are the check, and step 10 uses them.

- [ ] `before.png` shows `0x00a` at 86 frames and `0x012` at 110 frames.
- [ ] You saw both moves in the game.
- [ ] You wrote down which stagger gives the Hook and which gives the Straight.

## 6. Swap the two slots

The game reads the pointer in the slot, so swapping two pointers swaps the moves. The motions' data stays where it was, and the file keeps its size.

1. Save this script as `G:\RE5Work\first-animation\swap_slots.py`, outside the extracted folder:

```python
# Shows Chris's melee slots (raw 10-18) of an .lmt; with two raw slot numbers, swaps them in place.
import struct
import sys

path = sys.argv[1]
data = bytearray(open(path, 'rb').read())
assert data[:4] == b'LMT\0', 'not an LMT file'


def header(slot):
    return struct.unpack_from('<I', data, 8 + 4 * slot)[0]


def show(label):
    print(label)
    for slot in range(10, 19):
        h = header(slot)
        frames = struct.unpack_from('<I', data, h + 8)[0] if h else 0
        print(f'  raw slot {slot}: pointer at 0x{8 + 4 * slot:02X} = 0x{h:X}, {frames} frames')


show('now')
if len(sys.argv) == 4:
    a, b = int(sys.argv[2]), int(sys.argv[3])
    assert header(a) and header(b), 'both slots must hold a motion'
    pa, pb = 8 + 4 * a, 8 + 4 * b
    data[pa:pa + 4], data[pb:pb + 4] = data[pb:pb + 4], data[pa:pa + 4]
    open(path, 'wb').write(data)
    show('after the swap')
```

2. Look first. With only the file, it changes nothing:

```
python G:\RE5Work\first-animation\swap_slots.py G:\RE5Work\first-animation\work\uPl00ChrisNormal\pawn\pl\pl00\motion\pl00action.lmt
```

You want `raw slot 10: pointer at 0x30 = 0x410, 86 frames` and `raw slot 18: pointer at 0x50 = 0xA10, 110 frames`.

3. Swap:

```
python G:\RE5Work\first-animation\swap_slots.py G:\RE5Work\first-animation\work\uPl00ChrisNormal\pawn\pl\pl00\motion\pl00action.lmt 10 18
```

After the swap it prints `raw slot 10: pointer at 0x30 = 0xA10, 110 frames` and `raw slot 18: pointer at 0x50 = 0x410, 86 frames`. The other seven lines stay the same.

4. Check the result with `Get-FileHash`. A file swapped once from the game's own has the SHA-256 `D7B550DA5940531AA0F752A38D02A06ACC3DB01EFB57B3D369229F7813BA1FB5` and is still 1,698,524 bytes.

Running the swap a second time swaps the slots back. If you lose track, run it without slot numbers and read the frames.

> **Tip:** with a hex editor instead, swap the four bytes at `0x30` (`10 04 00 00`) with the four at `0x50` (`10 0A 00 00`). Change nothing else.

> **Careful:** the script checks only that both slots hold a motion. In this file no two slots share a motion, so the swap leaves every motion with one slot. Whether the game copes when two slots point at the same motion was not checked. Don't copy one pointer over another.

- [ ] The script printed `0xA10, 110 frames` for raw 10 and `0x410, 86 frames` for raw 18.
- [ ] The swapped file's SHA-256 starts with `D7B550DA`.
- [ ] Nothing new was saved inside `work\uPl00ChrisNormal\`.

## 7. Check what moves with the motion and what stays

A swap moves the animation but not everything a melee move needs. Knowing which half stays tells you what to look at if a move misses.

| Part of the move | Where it lives | After the swap |
|---|---|---|
| The animation, root travel and camera | the motion in `pl00action.lmt` | moves with the motion |
| The hit windows and sound cues (attack events) | the motion's event data in the same file | move with the motion |
| Which hitbox entry is used, the damage and the activation mask | the game's melee profile for the slot, in `re5dx9.exe` | stays with the slot |
| The hitbox shapes | the 1,402-byte HIT file in `soft` | unchanged |

So after the swap, the Head Flash slot plays the Hook, with the Hook's hit windows, but it uses HIT entry 17, the Straight's hitbox. The Arm (Front) slot plays the Straight with entry 16, the Hook's hitbox. The Workbench's README says the same: "The donor's original head-slot entry is not automatically the destination entry."

The HIT file's layout, as the repo read it: the 4 bytes `HIT `, a version (100), the number of entries (33), then 42 bytes per entry from byte 16. Entry N starts at byte 16 + 42 × N:

| HIT entry | Starts at | The hitbox list's row there |
|---|---|---|
| 16 | `0x2B0` | `0x2B0 Arm Front` |
| 17 | `0x2DA` | `0x2E0` and `0x2F0`, Head Flash |

For this first swap, change no hitbox. Test first (step 10). If a swapped move misses, the Workbench shows why:

1. In the Workbench's **Preview animations & hitboxes** task, load the swapped `pl00action.lmt` onto Chris (step 13 has the setup).
2. **Open HIT** with the 1,402-byte file. The Workbench numbers entries from 1, so game entry 17 shows as entry 18 ("Selected entry 18 (game index 17)").
3. Select it, choose the Hook's animation and press **Attach to animated character**. Scrub the timeline and watch whether the shape follows the fist that hits.

> **Careful:** the Workbench saves beside the file you opened unless you choose another path (its attack save defaults to `<name>_events.lmt`). Anything left inside `work\uPl00ChrisNormal\` goes into the archive when you repack. Open copies kept in `G:\RE5Work\first-animation`, and save there.

- [ ] You can say which hitbox entry the Hook uses after the swap (17).
- [ ] You know the HIT file stays unchanged for this first test.

## 8. Repack and check the archive

ARCtool rebuilds the archive from the folder, so everything in the folder goes in. A count and a picture prove that only your change did.

1. Delete the unchanged copy in `work`. `original` has one, and ARCtool writes the new archive under the same name:

```
Remove-Item G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc
```

2. Repack:

```
cd G:\RE5Work\first-animation\work
& "G:\Projects\re5mod\re5-tools\archives-models\ARCtool\ARCtool.exe" -c -pc -re5 -alwayscomp -v 7 uPl00ChrisNormal
```

- `-c` creates an archive from the folder.
- `-pc`: ARCtool's help says the platform matters when repacking, and its default is Xbox.
- `-v 7`: the archive version. ARCtool's default is 17. The game's archives are version 7.
- `-alwayscomp` compresses every file. `motion_sheet.py` reads every entry as compressed.
- These are the flags of the RE5 randomizer's ARCtool call (noted in `RESEARCH.md`), without its `-xfs` and `-texRE5`.

3. `log.txt` should end with a line like `uPl00ChrisNormal.arc created with 79 files. All files compressed.`
4. Count the entries and find the animation list:

```
cd G:\Projects\re5mod
python scripts\arc_extract.py G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc | Measure-Object -Line
python scripts\arc_extract.py G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc | Select-String pl00action
```

You want 79 lines, the same as the game's file, and `76820d81   1698524 pawn\pl\pl00\motion\pl00action`.

5. Draw the moves again, from your archive this time:

```
python G:\Projects\re5mod\scripts\motion_sheet.py G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc "pawn\pl\pl00\model\pl0000" "pawn\pl\pl00\motion\pl00action" a,12 G:\RE5Work\first-animation\after.png
```

In `after.png`, the `0x00a` row now shows 110 frames and the Straight's poses, and `0x012` shows 86 frames and the Hook's.

> **Unverified:** the repo has repacked an archive with ARCtool and read it back on disk (`research\scratch\arc_validation`), but no repacked character archive was loaded in the game for this walkthrough. Step 10 is the first real proof.

- [ ] `log.txt` says 79 files.
- [ ] `arc_extract.py` lists 79 entries, with `pl00action` at 1,698,524 bytes.
- [ ] `after.png` shows `0x00a` at 110 frames and `0x012` at 86 frames.

## 9. Point the game at your archive (developer redirect)

The mod's developer redirect makes the game read your file in place of its own, and nothing in the game folder is written.

The redirect reads your whole archive, so it also works in the game's own The Mercenaries. To load the edit from Rogue Mercenaries' `mods\Motions` folder instead, without the archive, and share only what you changed, see step 12.

1. Open `G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\adapter.json` and check that it has `"developer_mode": true`. Dev commands work only in developer mode, and every command is logged.
2. Start Resident Evil 5 from Steam and stay at the Play menu. Don't start a match yet: an archive the game has already loaded is not read again until its next load.
3. Send the command. The game reads `dev.command` within half a second, then deletes it:

```
Set-Content -Path "$env:LOCALAPPDATA\RogueMercenaries\dev.command" -Value 'redirect Image\Archive\uPl00ChrisNormal.arc G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc' -Encoding Ascii
```

The command's form is `redirect <path tail> <file>`. The tail may not hold spaces. `-Encoding Ascii` keeps PowerShell from writing a byte-order mark in front of the command.

4. Look in `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log` for:
   `dev redirect Image\Archive\uPl00ChrisNormal.arc -> G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc (... in all)`
   If the line ends with `(NO SUCH FILE)`, the path is wrong.

The redirect lasts until the game closes, or until you send `redirect clear`. While it is set, the mod's own skin, gun, music and effect redirects stay as they were.

> **Tip:** the dev command `openlog on` logs every archive the game opens (`files: the game opens ...`). Send it the same way if you want to see when Chris's archive loads.

- [ ] `adapter.json` has `"developer_mode": true`.
- [ ] The log has the `dev redirect ...uPl00ChrisNormal.arc` line without `(NO SUCH FILE)`.

## 10. Test the swap in The Mercenaries

The game's own Mercenaries stages carry no copy of `pl00action`, so there Chris's moves should come from his outfit's archive: yours.

1. With the redirect set, start a match of The Mercenaries as Chris in his BSAA outfit, on the same stage as in step 5.
2. Repeat step 5's staggers. The stagger that gave the Straight must now give the Hook, and the one that gave the Hook must now give the Straight.
3. Check whether each move still hits. If one swings through the enemy, that is step 7's hitbox staying with the slot.
4. Close the game, then read the log:

```
Select-String -Path "$env:LOCALAPPDATA\RogueMercenaries\logs\adapter.log" -Pattern "uPl00ChrisNormal"
```

You want `files: ...uPl00ChrisNormal.arc read from G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc`. The moves you saw plus this line prove the change came from your file.

> **Tip:** a Rogue Mercenaries run as **Chris Redfield** in the **BSAA** skin (ROGUE MERCENARIES > CHARACTERS > START RUN) reads the same archive. Copy `%LOCALAPPDATA%\RogueMercenaries\profile.json` into the work folder first, because runs change your Rogue progress.

> **Unverified:** whether the swapped moves still connect was not tried. Nor was which copy of `pl00action` Chris uses when a stage or NPC archive with its own copy is loaded too (the campaign arenas built on `s100`, `s202`, `s209`, `s300` or `s505`). Test in The Mercenaries first.

- [ ] The stagger that gave the Straight now gives the Hook.
- [ ] The stagger that gave the Hook now gives the Straight.
- [ ] The log has `uPl00ChrisNormal.arc read from` your work file.
- [ ] You noted whether each swapped move still hits.

## 11. Install it the players' way, then put the original back

Players install an archive mod by putting it in the game folder. Trying it once that way shows that your file works without the mod's redirect.

1. Close Resident Evil 5, so nothing holds the file. The redirect goes with it.
2. Check that the game's file still has the hash from step 3. Your backup in `original` is what you will put back.
3. Copy your archive over the game's:

```
Copy-Item G:\RE5Work\first-animation\work\uPl00ChrisNormal.arc "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
```

4. Start the game, send no redirect, and play one Mercenaries match as Chris in BSAA. The moves must be swapped, as in step 10.
5. Close the game and put the original back:

```
Copy-Item G:\RE5Work\first-animation\original\uPl00ChrisNormal.arc "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
Get-FileHash "G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\uPl00ChrisNormal.arc"
```

6. Start the game once more, with no redirect, and check that the Straight is back where it was. This is your control: it proves the swap came from your file and nothing else.

> **Careful:** never leave the game folder with a changed file you have no copy of. If the hash in step 5 is not the one you wrote down in step 3, copy from `original` again.

- [ ] With your file in the game folder and no redirect, the moves were swapped.
- [ ] The game's `uPl00ChrisNormal.arc` has the hash from step 3 again.
- [ ] With the original back, the Straight is back where it was.

## 12. Share it

Share only what you changed. Rogue Mercenaries' `mods\Motions` folder turns your list into the bytes you changed (a small `.rmedit` file), and each player's game builds your list again from their own copy of it. No game file leaves your PC.

#### Through mods\Motions (what you changed only)

1. Make a folder for the edit, named as you want it called: `G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\mods\Motions\Chris Hook-Straight swap`.
2. Copy your swapped list into it under the list's own name:

```
Copy-Item G:\RE5Work\first-animation\work\uPl00ChrisNormal\pawn\pl\pl00\motion\pl00action.lmt "G:\SteamLibrary\steamapps\common\Resident Evil 5\RogueMercenaries\mods\Motions\Chris Hook-Straight swap\"
```

3. Start the game, with no redirect. The folder now holds `pl00action.rmedit`, and `adapter.log` says how it was made:

```
motions: Chris Hook-Straight swap\pl00action.lmt made into pl00action.rmedit (130 bytes) from the game's pawn\pl\pl00\motion\pl00action (1698524 bytes, SHA-256 b75f777d, in ...): 2 of its 1698524 bytes are yours; raw slots 10 (86 -> 110 frames), 18 (110 -> 86 frames)
motions: on: "Chris Hook-Straight swap" (yours, Chris Hook-Straight swap\pl00action.rmedit): ...
```

4. Play a Rogue Mercenaries run as **Chris Redfield** in the **BSAA** skin and repeat step 5's staggers: the moves are swapped. The log has `moves: chris_bsaa (...): its own pawn\pl\rm\m...\pl00action put in motion slot ... ; your edit "Chris Hook-Straight swap"`.
5. Share the folder without `pl00action.lmt`: `pl00action.rmedit` is all a player needs. They put the folder into their own `mods\Motions`.

The edit goes on every outfit whose archive holds the copy it was made from: the same 1,698,524-byte list with the same SHA-256 (step 2's table). Warrior and Heavy Metal carry a longer copy: there the log says `another copy ... it stays as it is`. Edit that copy too, in a folder of its own, to cover it. Only the game's own lists work here: a costume mod's own list (or another character's, named as this one) is mostly bytes the game doesn't have, and it is left out with a line that says so. A file with another name works when an `edit.json` beside it names the list; `mods\Motions\README.txt` shows how.

`G:\Projects\re5mod\build\x64\Release\rm_motionedit.exe` does the same outside the game: `make` an edit from an archive and your list, `apply` it to another archive (a player's side), `show` what an `.rmedit` names.

> **Careful:** the `.lmt` is a whole game file, and so is your archive. Neither goes into anything you share, and the mod's own edits ship as `.rmedit` files only (`configs\motions`: the package refuses anything else there).

> **Unverified:** the edited list is put in Chris's motion slot by the same path that gives split-screen players their own costume's moves; neither was seen in the game when this was written. In the game's own The Mercenaries the edit does not apply: only in Rogue Mercenaries runs.

#### As an archive mod (players without Rogue Mercenaries)

An animation mod in an outfit's archive is shared the way costume mods are: as its own mod, never as part of Rogue Mercenaries.

> **Careful:** your archive is a game file. Game files and anything from another game never go into Rogue Mercenaries' releases. Share this as a separate mod.

1. Lay out a ZIP the way the game reads the file:

```
Chris Hook and Straight swap/
  README.txt
  nativePC_MT/
    Image/
      Archive/
        uPl00ChrisNormal.arc
```

2. In `README.txt`, write:
   - what it does: Chris's Hook and Straight are swapped, in the BSAA outfit only;
   - install: back up the game's `nativePC_MT\Image\Archive\uPl00ChrisNormal.arc`, then copy the mod's file over it;
   - uninstall: put the backup back;
   - conflicts: any mod that replaces `uPl00ChrisNormal.arc`, costume mods for that outfit included, can't be used with it;
   - credits: FluffyQuack (ARCtool), the authors of the melee lists as named where you downloaded them, and grimrose if you used Grim's file.
3. Upload it as a new mod on [Nexus Mods for Resident Evil 5 Gold Edition](https://www.nexusmods.com/residentevil5goldedition). Mod pages there are `nexusmods.com/residentevil5goldedition/mods/<id>`. The `residentevil5` pages are another game.

The archive carries the rest of the BSAA outfit too, as RE5 costume mods do: each replaces a whole costume archive ([research\costume-mods.md](repo:research/costume-mods.md)). To share without any game file, use `mods\Motions` (above), or share the method: `swap_slots.py`, the ARCtool commands, and the hashes from steps 4 and 6, so each player swaps their own copy.

Other outfits carry their own `pl00action` (step 2). To cover Safari and S.T.A.R.S., repeat the walkthrough for `uPl00ChrisCos1.arc` and `uPl00ChrisCos2.arc`. For `Cos3` and `Cos4`, which carry the longer file, run `swap_slots.py` without slot numbers first and check that raw 10 and raw 18 show 86 and 110 frames.

> **Unverified:** whether the game would read a loose `pl00action.lmt` in the game folder, without the archive, was not checked. Ship the archive.

- [ ] The ZIP holds `nativePC_MT\Image\Archive\uPl00ChrisNormal.arc` and a README.
- [ ] The README says how to back up, install and uninstall, and names the conflicts.
- [ ] The credits name every tool and list you used.

## 13. Optional: bring a move in with the RE5 Workbench

The Workbench can turn another animation into an RE5 motion and show any RE5 motion on Chris in Blender. That is the way to new moves, not only swapped ones.

> **Careful:** animations converted from other games (RE6, Tekken 8 and others) are for your own copy of the game only. They never go into Rogue Mercenaries' releases, and you can't share them as your own work.

#### Set it up

1. In Blender (4.2 or newer; the Workbench guide was tested with 5.1.2), open Edit > Preferences > Add-ons > Install from Disk and pick `G:\Projects\re5mod\re5-tools\animation\RE5_Workbench_0_9_86.zip`. Enable **RE5 Animation Workbench**. Press **N** in the 3D View and open the **RE5** tab.
2. Make `G:\RE5Work\first-animation\stage2`. From the zip, copy `re5_animation_workbench\examples\Roll_RE5_TEST01.lmt` into it, and copy `re5-tools\animation\triple spin container - use as Shell.lmt` there too.
3. Import Chris's model and armature with Albam from your `original\uPl00ChrisNormal.arc`.

> **Unverified:** Albam's own buttons were not looked at for this walkthrough. The repo uses Albam only from scripts (`scripts\gun_pictures`). Its [GitHub page](https://github.com/Brachi/albam) explains the import.

#### Watch a motion on Chris

1. Set **What do you want to do?** to **Preview animations & hitboxes**.
2. Select Chris's mesh or armature, press **Load RE5 LMT onto selected character** and pick `Roll_RE5_TEST01.lmt` (one animation, a roll of 89 frames). Play the timeline.
3. Load your swapped `pl00action.lmt` the same way, from a copy outside the extracted folder. **Previous**, **Load animation** and **Next** step through it. Animation 1 is raw 10: after your swap it shows 110 frames.
4. **Remove preview / Restore original** clears the preview before you load the next one.

#### Convert a move

1. Set the task to **Convert an animation to RE5**.
2. Under **1. Source**, pick the source (a GLB, a glTF or an RE5 LMT) and its **Animation** number. **Inspect source file** lists the numbers.
3. Under **2. Trim and playback speed**, set **First frame**, **Last frame** (-1 is the end) and **Speed multiplier**.
4. Under **3. Target shell and export**, set **RE5 shell LMT** to the triple spin container, **Shell animation** to 1, and **Output LMT** to a file in `stage2`.
5. Press **Export converted RE5 animation**. You get an LMT with one animation. It keeps the shell's hit and sound events, which may not fit the new move. Fix them in **Edit attack timing & sounds**.
6. Preview the result on Chris as above.

For RE6 files, the collapsed **RE6 torso + legs converter** section combines the two parts with **Combine RE6 parts and convert to RE5**. It needs a native RE5 finger donor. The README in the zip describes each converter.

#### Getting it into the game

The Workbench writes `.lmt` files only. It does not put a motion into a slot of `pl00action` or rebuild archives. The research notes name Wilsonso's [LMT Tool v2.0](https://residentevilmodding.boards.net/thread/474/resident-evil-lmt-tool-wilsonso), which splits an `.lmt` into its parts and packs it back. The Workbench's README says its saves are laid out for that tool.

> **Unverified:** LMT Tool is not in `re5-tools`, and how it puts a one-animation LMT into a chosen slot was not read. Read its thread first. Then put the new `pl00action.lmt` into the archive as in step 8, and test as in steps 9 and 10.

A whole list the Workbench saved (frame, attack and sound, or camera edits of `pl00action.lmt`) needs no repack: put it into `mods\Motions\<name>\` as in step 12. A name like `pl00action_events.lmt` (its attack save's) is found too.

> **Tip:** to use one of Jill's melee moves on Chris, the Workbench's **Trim LMT animation (start / end)** task has **Facial animation cleanup** "for Jill melees used on Chris / other characters".

- [ ] The Workbench's RE5 tab shows in Blender.
- [ ] `Roll_RE5_TEST01.lmt` plays on Chris.
- [ ] Your converted move is in `stage2`, outside every extracted folder.
- [ ] You know converted moves from other games stay on your own PC.

## 14. Troubleshooting

Most problems show in `adapter.log`, in ARCtool's `log.txt`, or in the frame counts. Find what you see, then the row.

#### The game or the log

| What you see | Likely cause | What to do |
|---|---|---|
| No `dev redirect` line at all | `developer_mode` is off, or the command did not arrive as plain text | Check `adapter.json`, and send the command with `-Encoding Ascii`. |
| `dev redirect ... (NO SUCH FILE)` | The path after the tail is wrong | Fix the path and send it again. |
| No `uPl00ChrisNormal.arc read from` line | The archive was loaded before the redirect | Restart the game, send the redirect at the Play menu, then start the match. |
| `files: ... is missing; the game's own ... is read` | Your file moved after the redirect was set | Put it back, or send the redirect with the new path. |
| The log has `read from` your file but the moves are not swapped | Another outfit, a stage with its own `pl00action`, or the swap is missing | Play The Mercenaries as Chris in BSAA. Run `swap_slots.py` on the extracted file: raw 10 must show 110 frames. |
| A swapped move swings through enemies | The hitbox entry stays with the slot (step 7) | Look at it in the Workbench. For a first mod, accept it or pick two moves with similar reach. |
| The game crashes when the match loads or the move plays | A repack problem, or a broken slot | See below. |
| `motions: ... its name names no motion list ...` | The file in `mods\Motions` is not named as the game's list | Name it `pl00action.lmt`, or name the list in an `edit.json` (its `"lists"`). |
| `motions: ... is the game's own ... unchanged` | The file in `mods\Motions` is the game's list, not yours | Copy the swapped file, the one whose SHA-256 starts with `D7B550DA`. |
| `moves: ... another copy ... it stays as it is` | The costume's archive holds another copy of the list | Play the outfit you edited (BSAA), or edit that outfit's copy too. |
| No `motions: on:` line | The folder is not in `mods\Motions`, or the `.rmedit` could not be read | The `motions:` line before says why; a `.rmedit` from a newer version needs that version. |

#### A crash

1. Put the game's own file back, or send `redirect clear`, and check that the game runs.
2. Repack the folder once **without** the swap (run the swap again to undo it, then repack as in step 8) and test that. If that crashes too, the repack is the problem: check the flags in step 8 and the 79 entries.
3. If only the swapped file crashes, check `swap_slots.py`'s output: every line must show a nonzero pointer and a frame count.
4. The melee lists mark a few entries as crashing the game (Excella's 79, Josh's 90, Rebecca's 90). Don't use those for swaps.

#### The tools

| What you see | Likely cause | What to do |
|---|---|---|
| `motion_sheet.py`: `... not in uPl00ChrisNormal.arc` | A wrong name, or the archive is not the one you meant | Names have no extension: `pawn\pl\pl00\motion\pl00action`. |
| `ModuleNotFoundError: numpy` (or matplotlib) | Python's packages are missing | `python -m pip install numpy matplotlib` |
| `arc_extract.py` lists more than 79 entries | Something extra was saved in the extracted folder | Move it out, delete the archive and repack. |
| The Workbench's numbers don't match the table in step 1 | It counts filled slots from 1; the game uses raw slots | Animation 1 is raw 10 and Animation 9 is raw 18. Check the frame counts. |
| A Workbench error | Read its message | Press **Copy error details**, or open the Text Editor's **RE5 Workbench Log**. `ERROR_HELP.txt` in the zip has more help. |
| A Workbench button is not where its guide says | The guide describes 0.9.53; your zip is 0.9.86 | The zip's `README.md` lists each version's changes, newest first. |

Before you finish for the day:

- [ ] The game's `uPl00ChrisNormal.arc` has the hash you wrote down in step 3.
- [ ] You sent `redirect clear`, or closed the game.
- [ ] Nothing from `G:\RE5Work` is in the repo or in a Rogue Mercenaries package.
- [ ] You put your `profile.json` back, if you tested in a Rogue run.
