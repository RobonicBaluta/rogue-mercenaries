---
title: Move clips
summary: A looping clip of a move on the character's own model, rendered in Blender from your game files, for the desk and workshop pages.
order: 3
group: Game data
---

# Move clips

`scripts/move_clip.py` renders an RE5 motion on a character's real model: Albam loads the model from your game's archive into Blender, the motion's own tracks pose it frame by frame, and Blender writes a short looping MP4 with a poster picture. The desk's **Roadmap → Moves** view plays every clip made on this PC.

## When to use it

- A workshop asks which move a skill or a character should use: show the moves, not stick figures.
- Before the mod borrows a motion (a boss move for a player): see it on the player's own model, and see what the fit says.
- You want to know what a slot of a motion list looks like (`--slots` lists them with their names).

## How to run it

From the repo root:

```
python scripts/move_clip.py CHARACTER MOTION [MOTION...] [options]
```

| Argument | What it is |
|---|---|
| `CHARACTER` | `chris`, `sheva`, `jill`, `wesker`, `josh`, `excella`, `barry`, `rebecca`, `midnight-wesker`, `boss-wesker`, `uroboros-wesker`, `boss-jill`, or an archive's file name |
| `MOTION` | A slot of the character's list in hex (`0x0a`), or a name from `research/motion-lists.md` (`"Cobra Strike"`). Several motions play one after another in one clip, each starting where the last one ended |
| `--slots` | Lists the list's used slots: frames, the fit on the model, the name |
| `--list ARC@LIST` | A list from another archive: a borrowed motion (`--list uEm80.arc@em80`) |
| `--model ARC@MODEL` | Another model: a skin, an enemy |
| `--arm LIST:SLOT` | Uroboros Wesker's tentacle arm (`uEm8c.arc`), linked to his body as the game links it |
| `--frames A-B` | Only these frames of each motion (60 a second) |
| `--in-place` | No travel: the move stays on its spot |
| `--yaw DEG`, `--elev DEG` | The camera: 35 degrees right of the front and 10 above by default; 90 is the side, 180 the back |
| `--size PX`, `--wide` | 480 square by default; `--wide` makes it 16:9 at that height |
| `--step N` | 2 renders 30 frames a second; 1 renders all 60 |
| `--poster FRAME` | The poster's frame (default: the middle) |
| `--name TAG`, `--title TEXT` | The files' name and what the desk calls it |
| `--sheet` | Also a contact sheet of six stills beside it, to check a clip without playing it |

Examples:

```
python scripts/move_clip.py wesker "Panther Fang"
python scripts/move_clip.py wesker 0x16 0x17 0x18 --wide
python scripts/move_clip.py uroboros-wesker 0x04 --arm em8c_atk:0x08
python scripts/move_clip.py wesker 0x4b --list uEm80.arc@em80
python scripts/move_clip.py --slots jill
```

## What it makes and where

Three files in `build/moves`, named after the character, the list and the slots:

- `TAG.mp4`: the clip (H.264, about 50 to 200 KB). On a page, `<video src="img/TAG.mp4" poster="img/TAG.jpg" autoplay muted loop playsinline>` loops it.
- `TAG.jpg`: its poster, one frame.
- `TAG.json`: what it shows (model, list, slots, names, frames, the fit, the camera) and the command that made it.

A clip takes 5 to 20 seconds. The console says the file, its size, the fit and how far the feet missed their targets.

## On the desk

**Roadmap → Moves** lists the clips, newest first. Each card plays while it is on screen, says the list, slots and length, and has **Copy command** (make it again or change it) and **Remove**. A card links straight to one with `#roadmap/moves/TAG`.

## Gotchas

- The clips are your game files rendered: they stay on this PC and your private pages. `build/` is not in git and never in a package.
- It needs Blender 5.1 with Albam (`G:\Blender\blender.exe`; `RM_BLENDER` names another) and the game's archives (`RM_RE5_ARCHIVES` names another folder).
- The camera follows the character when a move travels more than 1.5 m, and the floor's faint half-metre grid shows the travel.
- A borrowed motion under 95% fit gets a warning: the game refuses those moves, and the clip tears where joints are missing.
- No gun in the hands: the model is the character alone.
- The legs are IK, as the game's motions store them: the toes carry ground targets. A foot that misses its target by a few centimetres (the console says how far) is the motion's own reach.

## Source

- [move_clip.py](repo:scripts/move_clip.py)
- [move_clip_blender.py](repo:scripts/workshop_pictures/move_clip_blender.py) (the Blender side)
- [lmt_read.py](repo:scripts/workshop_pictures/lmt_read.py) (the reader: archives, skeletons, motions, the legs' IK)
- [check_lmt_read.py](repo:tests/check_lmt_read.py)
- [Engine map ("Motions")](repo:research/re5-engine-map.md)
