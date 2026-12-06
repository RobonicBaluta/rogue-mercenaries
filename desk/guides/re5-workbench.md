---
title: RE5 Animation Workbench
summary: Blender add-on to preview and edit RE5 animations (LMT), hitboxes, attack timing, cameras and melee sounds.
order: 3
group: Others' modding tools
---

# RE5 Animation Workbench

bigcoagulatedgravydg's Blender add-on for RE5 animations. It previews and edits `.lmt` animations, `.hit` hitboxes, attack timing (`.atk`/`.atkindex`), cameras and sound assignments. It also converts RE6, Tekken and some other animations into RE5. Your zip is 0.9.86 (needs Blender 4.2 or newer). Its guide describes 0.9.53, tested with Blender 5.1.2.

## When to use it

- Before melee or borrowed-move work: see what a motion looks like and where its hit windows are. The research notes list this as the thing to read "before any melee work".
- To find which hitbox entry of a `.hit` file is which, or how long a move is.
- To try another game's animation in RE5 on your own machine. That never ships.

## How to run it

1. In Blender, install the ZIP through the add-on preferences, enable **RE5 Animation Workbench**, then open the **RE5** tab in the 3D View sidebar (press **N** if it is hidden).
2. For a character preview, import the RE5 model and armature with **Albam** first. Albam 0.5.0 is in your Blender 5.1 at `G:\Blender` on the main PC. The second PC had no `G:\Blender` on 2026-12-06. File-only edits, such as frame counts, need no model.
3. Pick a task under **What do you want to do?**:
   - **Preview animations & hitboxes**
   - **Edit an RE5 LMT**
   - **Convert an animation to RE5**
   - **Edit a camera**
   - **Edit attack timing & sounds**
   - **Advanced / legacy tools**

Common jobs, from its guide:

| Job | Steps |
|---|---|
| Watch a move | select the mesh or armature, choose the LMT and animation, **Load RE5 LMT onto selected character**, play the timeline |
| Trim a move | **Edit an RE5 LMT**, **Load LMT for frame editing**, set **End frame (1-based)** or **Remove beginning frames**, **Save LMT with all frame edits** |
| Look at hitboxes | open the `.hit`, select an entry, **Attach to animated character**; **Save edited HIT file** saves |
| Copy a hitbox | under **Replace from another HIT** open the donor, pick its entry, **Replace selected hitbox from donor** |
| Edit a camera | **Load move + camera on selected character**, adjust, **Save LMT with camera edits** |
| Hear the sounds | **Sound preview and assignment**, **Open ARC sound banks**, **Use selected sound bank**, tick **Play sounds with animation** |
| Convert a move | pick the source and its number, an RE5 shell LMT and shell animation, an output name, then export |

## What it makes and where

You choose each output file name. From its "What gets saved?" table:

| Operation | Output |
|---|---|
| Frame edits, attack/sound save, camera save | a full LMT |
| HIT save | a HIT file with all staged hitbox edits |
| ATK + ATKINDEX save | two event files, no LMT |
| Conversion or combined clips | a one-animation LMT |
| RE6 batch conversion | separate LMTs and a report |

## Gotchas

- It does not install anything into RE5 or rebuild archives. Putting a file back into an `.arc` is a separate step (see the ARCtool guide).
- Its animation lists start at **1** and skip empty slots. The repo's `scripts/motion_sheet.py` uses the list's own hex index (the motion id's low byte). Don't mix the two numbers up.
- Save attack and sound edits before you switch to another animation. They are not queued across animations.
- Most save buttons leave out Blender pose edits. Only **Export edited selected rig** keeps them.
- Hitbox labels are guidance: the same entry can mean something else for another character.
- A conversion can keep the shell's attack and sound events, which may not fit the new move.
- Blender previews don't prove anything in game. The guide asks for in-game tests.
- The repo's `scripts/motion_sheet.py` reads LMT v51 tracks after the Workbench's notes, so the two agree on the format.

> **Unverified:** the guide covers 0.9.53 and your zip is 0.9.86. Some button names changed between versions (0.9.34's notes say **Load LMT for duration editing**). The `README.md` inside the zip lists each version's changes, newest first. Check it when a button is not where the guide says.

## Source

- [Workbench guide](repo:re5-tools/animation/RE5_Workbench_Features_and_Guide.md)
- [Workbench zip](repo:re5-tools/animation/RE5_Workbench_0_9_86.zip) (`README.md`, `WORKFLOW_START_HERE.txt`, `ERROR_HELP.txt` inside)
- [Modding tools notes](repo:research/re5-modding-tools.md)
- [motion_sheet.py](repo:scripts/motion_sheet.py)
- [re5-tools index](repo:re5-tools/README.txt)
