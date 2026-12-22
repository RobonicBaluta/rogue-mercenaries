---
title: MOD SETTINGS
summary: The Rogue menu's settings page, in tabs (HUD, GAME, SOUND, ONLINE, MODS, HELP) - the HUD and its size, menu text, sniper aim, music, voices, leaderboards, a bug report - and the ENHANCED MOVEMENT line that says whether that mod runs.
order: 3
group: In-game dev tools
---

# MOD SETTINGS

**MOD SETTINGS** is a row of the Rogue menu (in the game's Play menu, **ROGUE MERCENARIES**). It holds the player settings that change in game, and one line that tells whether Enhanced Movement runs. This is also the page players read when you help them.

## When to use it

- A player asks how to change sniper aim, the menu text size, the music or their leaderboard name.
- A player reports a bug: ask them for **MAKE A BUG REPORT**'s ZIP.
- A player has trouble with Enhanced Movement: ask what its line here says before you suggest anything.
- You want to check your own settings after an install.

## How to run it

Open the Rogue menu and pick **MOD SETTINGS**. Its rows are in tabs (since 2026-12-20): **LB** and **RB** (Q and E, or a click on a tab's name) open the next one, up and down go through the rows of the one that shows, B goes back. A row with a value shows it between arrows (`◀ LARGE ▶`, since 2026-12-09): left and right (the D-pad, the arrow keys, or a click on an arrow) change it, A steps to the next one, and the row's help lists every value. Each goes round.

| Tab | Row | Values | What it does |
|---|---|---|---|
| **HUD** | **HUD** | ROGUE / RE5 | Who draws your health, your ammo, your partner's health and the enemy counter in a run: the mod (your health as a number and what its maximum is worth, `1,200 / 1,500` and `x1.5`) or Resident Evil 5. The inventory grid and the button prompts are always the game's. Locked on RE5 when the mod's ring can't run on this game |
| | **HUD SIZE** | STANDARD / LARGE / EXTRA LARGE | How large everything the mod draws in a fight is. Until you set it, it is what MENU TEXT is |
| | **MENU TEXT** | STANDARD / LARGE / EXTRA LARGE | The text size of all Rogue menus on this device |
| | **TOP RIGHT TEXT** | ALWAYS / MENUS ONLY / HIDDEN | The *Rogue Mercenaries* tag at the top right (MENUS ONLY, the default, takes it off while a character is on screen) |
| **GAME** | **SNIPER AIM** | SHOULDER / VANILLA SCOPE | Shoulder: snipers aim over the shoulder; Z (player 1) or a click of RS while aiming opens the scope. Vanilla: the game's own scope |
| | **HIT SHAKE** | ON / OFF | Uroboros Wesker's big hits shake the camera and flash where they land |
| | **HOURGLASS SIGNS** | AFTER FIGHTS / ALWAYS / OFF | When the sign over a Bonus Time hourglass shows |
| **SOUND** | **MUSIC** | how many are on | Opens the **MUSIC** screen: the battle themes, the Mercenaries theme and the albums, each on or off |
| | **MERCHANT VOICE**, **ANNOUNCER** | OFF, 1 to 10 | How loud the two voices are; a step lets the voice say a line |
| **ONLINE** | **NAME** | your name | Opens **YOUR NAME ON THE BOARDS**, an on-screen keyboard; a real keyboard types into it too |
| | **LEADERBOARDS** | ON / OFF | Whether your finished runs go to the online leaderboards |
| | **DISCORD LOBBIES** | WITH MY NAME / WITHOUT MY NAME / OFF / ASK ME | Whether the public lobbies you host are posted on the mod's Discord |
| | **SEASON TAG**, **STEAM LINK** | | The Season Shop's: copies your tag; opens the link to your Steam account |
| **MODS** | **ENHANCED MOVEMENT**, **PROJECT BINGO**, **ENEMY MODS**, **FAN MAPS** | see below | Each shows only when something of it is there (none of them: no MODS tab). They only tell; pressing them does nothing |
| **HELP** | **MAKE A BUG REPORT** | | Puts the logs, the settings and the profile in one ZIP and opens its folder (see below) |
| | **ONLINE LOGS** | ASK / ALWAYS / OFF | Whether the logs of online tries may go to the mod's developer (a test build has SEND LOGS, SEND LOGS NOW and TEST GUIDE here instead) |

A new row: give it a key and a place in `settings_tabs.h`, build it in mod.cpp's MOD SETTINGS screen, and say what it does by that key (`StepModSetting` for a value).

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

- **SNIPER AIM**, **MENU TEXT**, **MUSIC**, **HUD** and **HUD SIZE** save at once to `%LOCALAPPDATA%\RogueMercenaries\menu_settings.json` (`sniper_normal_aim`, `split_menu_text_size`, `music_rotation`, `hud`: `rogue` or `re5`, `hud_size`: 0 to 2).
- **LEADERBOARDS** and **NAME** save to the leaderboard player file, `%LOCALAPPDATA%\RogueMercenaries\leaderboard.json`.
- **MAKE A BUG REPORT** writes `%LOCALAPPDATA%\RogueMercenariesogue-mercenaries-bug-report.zip` (the logs, the mod's configs, `menu_settings.json` and the profile with its saved run, plus the mod and adapter versions) and opens Explorer on it. A new report replaces the last one. The RUN card (the game's pause screen, **ROGUE: RUN**, or F7 in an arena) has the same row; there the folder does not open, and the message says where the ZIP is.

## Gotchas

- `menu_settings.json` wins over the same keys in `adapter.json`. A broken `menu_settings.json` is ignored, and adapter.json's values and the defaults stay.
- **LEADERBOARDS** and **NAME** are locked when the leaderboards did not load. On the unlocked package, **LEADERBOARDS** is locked: it never sends runs.
- Where each part of the HUD sits is in `configs/hud.json` (the HUD Builder page's layout). Its `quiet` (true) keeps the time, the score and the details away until something happens; the RUN card's **THIS ARENA** has them all. `health`, `partner_health`, `counter` and `perks` are the mod's own fight HUD: `health` or `counter` switched off there brings the game's own back.
- The scope key is Z by default. `scope_key_scancode` in adapter.json moves it.
- The keyboard's taunt key is T (RE5's own taunt is a pad's L3 + R3 alone). `taunt_key_scancode` in adapter.json moves it; 0 turns it off.
- If the file cannot be written, the log says `menu settings: could not save ...`.
- Enhanced Movement goes into `RogueMercenaries\mods\Enhanced Movement` as it comes. The mod starts it from there at the next game start.

## Source

- [The MOD SETTINGS screen in mod.cpp](repo:adapters/re5/src/mod.cpp)
- [settings_tabs.h (the tabs and what is in each)](repo:adapters/re5/src/settings_tabs.h)
- [plugin_mods.h (the Enhanced Movement line)](repo:adapters/re5/src/plugin_mods.h)
- [settings.cpp (menu_settings.json)](repo:adapters/re5/src/settings.cpp)
- [Player README](repo:installer/README.txt)
