---
title: Motion sheets
summary: Draw a motion list's motions as stick figures on a model's skeleton, to pick a motion before borrowing it.
order: 3
group: Game data
---

# Motion sheets

`scripts/motion_sheet.py` draws stick-figure contact sheets of RE5 motions on a model's skeleton. Each motion gets a side row and a front row, a few frames across. An arm model, such as Uroboros Wesker's tentacle arm, can be drawn in red over the body.

## When to use it

- Before the mod borrows a motion (a boss move for a player, say): look at it first.
- You want to know which index in a motion list is which move.

## How to run it

From the repo root:

```
python scripts/motion_sheet.py ARC MODEL LIST BODY[:ARM][,BODY[:ARM]...] OUT.png [frames-per-motion] [ARM_MODEL ARM_LIST]
```

| Argument | What it is |
|---|---|
| `ARC` | An archive's file name in the game's `nativePC_MT\Image\Archive` folder, such as `uEm82.arc` |
| `MODEL` | The model's path inside it, such as `pawn\\em\\em82\\model\\em8200` |
| `LIST` | The motion list's path inside it |
| `BODY[:ARM],...` | The motions to draw, as hex indices of the list (the motion id's low byte). `:ARM` adds an arm motion from the arm's list |
| `OUT.png` | The picture to write |
| `frames-per-motion` | Columns per motion, default 6 |
| `ARM_MODEL ARM_LIST` | The arm's model and list. They are always read from `uEm8c.arc` |

The script's own example:

```
python scripts/motion_sheet.py uEm82.arc "pawn\\em\\em82\\model\\em8200" "pawn\\em\\em82\\motion\\em82atk" 4:8,8:28 sheet.png 6 "pawn\\em\\em8c\\model\\em8c00" "pawn\\em\\em8c\\motion\\em8c_atk"
```

Use `arc_extract.py ARCHIVE` to list the paths. Models are type `58a15856`, motion lists `76820d81`.

## What it makes and where

One PNG at the path you gave. Each cell is titled with its view, the motion's index (and the arm's), and the frame. The title names the list and model. The body is blue, the arm red.

## Gotchas

- The game folder is fixed in the script: `G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive`.
- It reads LMT version 51 motion lists. Motions run at 60 frames a second.
- It needs `numpy` and `matplotlib`.
- A path that is not in the archive stops it with `<name> not in <arc>`.
- An index with no motion leaves its row empty.
- The arm's joints follow the game's link to the body (joints 1, 2, 5, 6, 10, 11, 12 to the body's 1, 2, 5, 237, 10, 11, 12).
- The pose is the clips' own (`scripts/workshop_pictures/lmt_read.py`): the model's bone map and the legs' IK, so the feet stand on their targets. To see a move on the real model, make a clip instead ([Move clips](#guides/move-clips)).

## Source

- [motion_sheet.py](repo:scripts/motion_sheet.py)
- [re5-reverse-engineering skill](repo:.claude/skills/re5-reverse-engineering/SKILL.md)
- [Engine map ("Uroboros Wesker on the player")](repo:research/re5-engine-map.md)
