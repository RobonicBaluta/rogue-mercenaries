---
title: Tester character
summary: A hidden character for trying guns, levels, elements, bosses and maps; turned on with "test_character" in adapter.json.
order: 2
group: In-game dev tools
---

# Tester character

The Tester is a character that only your developer install lists. His one skin, Test Kit, starts with the flamethrower alone. His special opens a **TESTER** screen where you pick the gun in your hands, its level and its element. Use him to try weapons, your own custom guns, bosses and maps.

## When to use it

- You want to see a gun, a named gun or one of your own guns in game.
- You want to try an element or its evolution on a gun.
- You want to look at a boss or a map without building a run for it.

## How to run it

### Turn it on

Add this line to the installed `RogueMercenaries\adapter.json` (in the game folder):

```
"test_character": true,
```

Packages never carry it. Your PC's adapter.json already has it. The log then says `the tester's characters are listed (adapter.json test_character)`.

### Play him

1. In the Rogue menu, **CHARACTERS**: pick **Tester** (last in the list), skin **Test Kit**. It uses Heavy Metal Chris's slot.
2. Start a run. You hold the flamethrower; the pistol is gone.
3. Press the special: **Q** on the keyboard, or **LB + RB** on a pad. The **TESTER** screen opens:
   - **WEAPON**: the gun in your hands. Pick from the **TEST WEAPON** list. Named guns say NAMED, your own guns YOURS, the current one NOW. The run keeps that gun alone, with some of its ammo.
   - **LEVEL**: as if upgraded that far in the shop.
   - **ELEMENT**: none, the five elements or their evolutions.

### Your own guns

To try a custom gun from `mods\Custom\`, open **TESTER**, then **TEST WEAPON**, and pick the gun marked YOURS. Its model loads from the next arena on. `installer/custom_guns_readme.txt` says how to make one.

## What it makes and where

Nothing is written. The Tester's data is in `configs/characters.json` (`"tester_only": true`), made by `scripts/write_perks.py`.

## Gotchas

- A gun marked "Not loaded in this match" cannot be picked yet. Its model is not in memory on this map.
- A named gun's look shows from the next arena.
- Runs with the Tester never go to the online leaderboards (nor do invulnerable runs or a damage multiplier).
- The flamethrower's fuel is not infinite. The mod tells the flame is firing by its fuel going down, and it refills by itself.
- The special's keys come from `special_key_scancode` and `special_pad` in adapter.json if you changed them.

## Source

- [settings.h](repo:adapters/re5/src/settings.h)
- [settings.cpp](repo:adapters/re5/src/settings.cpp)
- [The TESTER screens in mod.cpp](repo:adapters/re5/src/mod.cpp)
- [write_perks.py](repo:scripts/write_perks.py)
- [characters.json](repo:configs/characters.json)
- [custom_guns_readme.txt](repo:installer/custom_guns_readme.txt)
