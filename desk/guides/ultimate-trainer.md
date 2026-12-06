---
title: Ultimate Trainer 2.0.1
summary: What clashes when a player runs the RE5 GE Ultimate Trainer beside Rogue Mercenaries, and how to handle such a report.
order: 6
group: Others' modding tools
---

# RE5 GE Ultimate Trainer 2.0.1

The RE5 GE Ultimate Trainer by Raz0r & Dante (Nexus, residentevil5goldedition mod 2) is a cheat program. Your download is in `re5-tools\fixes-trainers`, still packed as a `.7z`. It was checked statically on 2026-11-19, never run.

## When to use it

- A player's report mentions a trainer, or problems that look like frozen values (a timer that does not move, a stage that never changes, health that never drops).
- You want to reproduce such a report yourself. Only you run it: it asks for admin rights, and you approve that prompt.

## What the static check found

- It is an external program. It does not inject a DLL; it writes the game's memory from outside.
- It patches 137 places in the game's code. None of them is on, or inside a function with, any of the mod's hooks or signature checks (155 signature sites at the time).
- So its default fixes (model swap fix, Versus pause menu, camera fix, pathfinding fix, region lock) don't overwrite the mod.

## What clashes

The options a player ticks, which freeze or change what a run sets itself:

- the character swap with **Freeze Player**;
- freeze stage and freeze checkpoint;
- the Mercenaries timer, kill counter and score, and the Versus / No Mercy modes;
- health, invincibility and one-hit kill;
- inventory, ammo and RTE slots.

Its settings load when it starts, so an option saved once stays on.

## How to handle a report

1. Ask which trainer options were on, and for the logs. For a Discord report: `python tools/bugdesk/bugdesk.py fetch ID`.
2. Point the player to the known issue in `installer/README.txt`:

> Trainers: cheats that freeze or change the character, the stage, the Mercenaries timer, kills or score, health or the inventory fight the mod, which sets those itself during a run. Turn them off before a run (a trainer's saved settings come back when it starts), and use the mod's skins instead of a character swap.

## Gotchas

- The check covers version 2.0.1 only.

> **Unverified:** other trainers and other versions were never checked. Ask for the trainer's name and version, and treat it as unknown until you check it.

- No run has been played with the trainer on. The clash list comes from its options, not from a test.
- `research/re5-engine-map.md` mentions a different trainer, the 2021 one. Its addresses do not match this build and were used only as search seeds.
- The trainer's page says a man's model on a woman's character slot (or the reverse) breaks moves (`research/costume-mods.md`).
- It is someone else's tool: never package it.

## Source

- [installer README, the Trainers known issue](repo:installer/README.txt)
- [TASKS.md, the 0.2.3 entry](repo:TASKS.md)
- [Costume mods notes](repo:research/costume-mods.md)
- [Engine map, the 2021 trainer](repo:research/re5-engine-map.md)
- [The download's folder](repo:re5-tools/fixes-trainers)
- [re5-tools index](repo:re5-tools/README.txt)
