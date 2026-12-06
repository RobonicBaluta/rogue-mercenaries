---
title: MOD SETTINGS
summary: The Rogue menu's settings page - sniper aim, menu text size, leaderboards, music - and the ENHANCED MOVEMENT line that says whether that mod runs.
order: 3
group: In-game dev tools
---

# MOD SETTINGS

**MOD SETTINGS** is a row of the Rogue menu (in the game's Play menu, **ROGUE MERCENARIES**). It holds the player settings that change in game, and one line that tells whether Enhanced Movement runs. This is also the page players read when you help them.

## When to use it

- A player asks how to change sniper aim, the menu text size, the music or their leaderboard name.
- A player has trouble with Enhanced Movement: ask what its line here says before you suggest anything.
- You want to check your own settings after an install.

## How to run it

Open the Rogue menu and pick **MOD SETTINGS**. Each row changes when you press it.

| Row | Values | What it does |
|---|---|---|
| **SNIPER AIM** | SHOULDER / VANILLA SCOPE | Shoulder: snipers aim over the shoulder; Z (player 1) or a click of RS while aiming opens the scope. Vanilla: the game's own scope |
| **MENU TEXT** | STANDARD / LARGE / EXTRA LARGE | The text size of all Rogue menus on this device (and the HUD strips) |
| **LEADERBOARDS** | ON / OFF | Whether your finished runs go to the online leaderboards |
| **NAME** | your name | Opens **YOUR NAME ON THE BOARDS**, an on-screen keyboard; a real keyboard types into it too |
| **MUSIC** | BATTLE THEMES / MERCENARIES | Each arena plays one of the game's battle themes, or the Mercenaries theme only |
| **ENHANCED MOVEMENT** | see below | Shown only when something of Enhanced Movement is there. It only tells; pressing it does nothing |
| **BACK** | | Back to the Rogue menu |

### The ENHANCED MOVEMENT line

When it needs something, the main menu's MOD SETTINGS row shows a "!" too.

| It says | What it means and the one thing to do |
|---|---|
| RUNNING | It runs with Rogue Mercenaries. Its own page is in the game's OPTIONS menu |
| MOVES MISSING | It runs, but its moves are missing. Put its whole download into `mods\Enhanced Movement` |
| TURNED ITSELF OFF | It started, then turned itself off: another mod had changed game code it needs. Send its `RE5EnhancedMovement.log` and the `adapter.log` |
| RESTART THE GAME | It is there now. Restart the game to start it |
| COULD NOT START | It is there but did not start (the line may give an error number). Send the `adapter.log` |
| UNPACKING | Its download is being unpacked. Then restart the game |
| NOT UNPACKED | Its download could not be unpacked. Extract it into `mods\Enhanced Movement` yourself |
| NOT INSTALLED | Only part of it is here, not the mod itself. Put its whole download into `mods\Enhanced Movement` |

The log has the same in lines that start with `enhanced movement:`.

## What it makes and where

- **SNIPER AIM**, **MENU TEXT** and **MUSIC** save at once to `%LOCALAPPDATA%\RogueMercenaries\menu_settings.json` (`sniper_normal_aim`, `split_menu_text_size`, `music_rotation`).
- **LEADERBOARDS** and **NAME** save to the leaderboard player file, `%LOCALAPPDATA%\RogueMercenaries\leaderboard.json`.

## Gotchas

- `menu_settings.json` wins over the same keys in `adapter.json`. A broken `menu_settings.json` is ignored, and adapter.json's values and the defaults stay.
- **LEADERBOARDS** and **NAME** are locked when the leaderboards did not load. On the unlocked package, **LEADERBOARDS** is locked: it never sends runs.
- The scope key is Z by default. `scope_key_scancode` in adapter.json moves it.
- If the file cannot be written, the log says `menu settings: could not save ...`.
- Enhanced Movement goes into `RogueMercenaries\mods\Enhanced Movement` as it comes. The mod starts it from there at the next game start.

## Source

- [The MOD SETTINGS screen in mod.cpp](repo:adapters/re5/src/mod.cpp)
- [plugin_mods.h (the Enhanced Movement line)](repo:adapters/re5/src/plugin_mods.h)
- [settings.cpp (menu_settings.json)](repo:adapters/re5/src/settings.cpp)
- [Player README](repo:installer/README.txt)
