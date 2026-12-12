---
title: LMT lists and hitbox list
summary: Reference files that say which melee motion and which player hitbox offset is which.
order: 4
group: Others' modding tools
---

# LMT lists and hitbox list

Five reference files and folders in `re5-tools\animation` that name things the game only numbers: motions in the players', bosses' and guns' `.lmt` files, and the player's hitbox offsets. The first one to look in is `research/motion-lists.md`: Wilsonso's thread joined to the game's ids.

## When to use it

- Before you pick a melee motion for a special or a borrowed move. The research notes say motion names would let a special pick the right motion instead of guessing: Uroboros' "weird dash" was a motion picked by guess.
- With `scripts/motion_sheet.py`, to look at the motion you found before using it (the reverse-engineering skill: "Look before picking a borrowed motion").
- When a melee hit lands wrong and you need to know which hitbox is involved.

## How to open them

| File | What it is | How to open it |
|---|---|---|
| `Grims LMT File.zip` | grimrose's `grim.lmt`, built from `pl00action.lmt`, with every Mercenaries and Reunion melee move in one file; `Grim's LMT Animation List.pdf`; `Read Me!.txt` | Explorer opens the zip; any PDF reader |
| `Default melee LMT lists for all characters.rar` | which melee motion is which, per character | unpack it (below) |
| `Hitbox data list.txt` | the player's hitbox offsets and what each one is | any text editor |
| `triple spin container - use as Shell.lmt` | an LMT file (version 51 in its header) | in RE5 Workbench (its name says how to use it) |
| `Animation lmt List (Wayback)\` | Wilsonso's "Animation (.lmt) List" thread (invisionfree, 2011-2013), saved from the Wayback Machine 2026-12-12: page 1 and the last page as `.html`, `thread as text.txt`, and `lists.txt` (every list cut out, by `.lmt`) | a browser for the `.html` (unstyled offline), any text editor for the rest; the ids are in `research/motion-lists.md` |

The RAR holds eight lists:

| File | Character |
|---|---|
| `Chris pl00action.odt` | Chris |
| `Sheva pl01action.txt` | Sheva |
| `Jill pl02action.txt` | Jill |
| `Wesker pl03action.txt` | Wesker |
| `Josh pl04action (DLC).odt` | Josh |
| `Excella pl05action (DLC).txt` | Excella |
| `Barry pl06action (DLC).odt` | Barry |
| `Rebecca pl07action (DLC).txt` | Rebecca |

The `.odt` files are OpenDocument text (LibreOffice or Word). To unpack the RAR, use the repo's own unpacker (built by the normal build):

```
G:\Projects\re5mod\build\x64\Release\rm_unpack.exe "G:\Projects\re5mod\re5-tools\animation\Default melee LMT lists for all characters.rar" <folder>
```

`<folder>` is where the files go. It prints the number of files and exits 0 when it worked.

## What is in them

- **Grim's PDF** numbers 85 slots with a move name each (1 Hook, 2 Uppercut ... 85 Hammer Elbow). Its legend colours each slot by character: Chris, Sheva, Jill, Wesker, Excella, Rebecca, Barry, Josh, Majini Reaction. The colours are only in the PDF itself.
- **Hitbox data list.txt** goes from `0x010-2A0` (the hitboxes that take damage from enemies; "Set all to 0 for complete invincibility") to `0x550`. Examples: `0x2B0` Arm Front, `0x320`–`0x340` Finisher Front 1–3, `0x420`/`0x430` Knife Horizontal, `0x530` Dash. Several offsets mean different hitboxes for different characters (`0x360` is Leg Front for Sheva, Jill and Rebecca, and Help 1 for Excella).
- **Wilsonso's thread** (`research/motion-lists.md`, made by `scripts/motion_names.py`): Wesker's pl03action (118), the boss Wesker's em80 (98), Chris's pl00action (111, two posters) and the first 25 of pl00damage, Jill's pl02action (108), the boss Jill's em84atk (29) and em84act (37), em83dmg (28), the Executioner's em20 (43), the stun rod, the handgun and a few other guns. Each number has its motion id and frames. Pages 2-8 of the thread were never archived, so Sheva's list (promised there) is lost.
- **The shell LMT**: RE5 Workbench's **Convert an animation to RE5** asks for "a compatible RE5 shell LMT and shell animation". This file is one, by its name.

## Gotchas

> **Verified for Wilsonso's lists:** a list's number n is its n-th used slot, counted from 1 and skipping empty slots (each list's used-slot count equals the thread's count: 118, 98, 111, 108 ...). So "0x09 + number" for the player's action lists holds only up to the first gap (Wesker: number 20 is `0x1F`, not `0x1D`). `motion_sheet.py` uses the list's own hex index, the id's low byte.

> **Unverified:** whether Grim's slot 1 is motion index 0 or 1 in `grim.lmt`. Load `grim.lmt` in the Workbench and compare a few names before you trust a number.

> **Unverified:** the hitbox list does not say which file or structure its offsets point into. Check against RE5 Workbench's HIT editor before using an offset.

- Grim calls the LMT experimental. The research notes add that changed moves also need `.hit` edits.
- The repo's `re5-tools\README.txt` lists six characters for the RAR; it holds eight (Barry's and Chris's too).
- These are other people's files: read them, never package them.

## Source

- [The animation folder](repo:re5-tools/animation)
- [re5-tools index](repo:re5-tools/README.txt)
- [Modding tools notes](repo:research/re5-modding-tools.md)
- [Motion lists by name, with ids](repo:research/motion-lists.md)
- [motion_names.py](repo:scripts/motion_names.py)
- [rm_unpack source and usage](repo:tools/rm_unpack.cpp)
- [motion_sheet.py](repo:scripts/motion_sheet.py)
- [Workbench guide](repo:re5-tools/animation/RE5_Workbench_Features_and_Guide.md)
