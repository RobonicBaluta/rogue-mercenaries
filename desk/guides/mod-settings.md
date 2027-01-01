---
title: MOD SETTINGS
summary: The Rogue menu's settings page, in tabs (HUD, GAME, KEYS, SOUND, ONLINE, MODS, HELP) - the HUD and its size, menu text, sniper aim, the mod's keys and combos, every sound's volume, music, voices, leaderboards, a bug report - and the ENHANCED MOVEMENT line that says whether that mod runs.
order: 3
group: In-game dev tools
---

# MOD SETTINGS

**MOD SETTINGS** is a row of the Rogue menu (in the game's Play menu, **ROGUE MERCENARIES**). It holds the player settings that change in game, and one line that tells whether Enhanced Movement runs. This is also the page players read when you help them.

## When to use it

- A player asks how to change sniper aim, the menu text size, a key, a sound's volume, the music or their leaderboard name.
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
| **GAME** | **FIELD OF VIEW** | ORIGINAL or 40° to 60° | Choose the vertical angle for walking and picking up items in steps of two degrees. Higher angles show more. ORIGINAL follows RE5's camera. Applies in both ranked and unranked Rogue |
| | **AIM VIEW** | ORIGINAL or 40° to 60° | Choose the vertical angle for shoulder aim independently. Scopes and scripted cameras keep their framing |
| | **COLOUR TINT** | ORIGINAL / SOFT / NEUTRAL | Soften the stage's green cast or balance its colour channels. This also applies in Rogue. The HUD, weather and bonus filters keep their colours |
| | **MOVE WHILE AIMING** | OFF / ON | Walk while aiming, shooting and reloading in Rogue (ranked and unranked) and regular RE5, except Versus. Use the movement keys or the stick opposite aim. Each PC chooses separately. ON puts ranked runs in **WITH EM**. EM means the Enhanced Movement plugin handles walking |
| | **SNIPER AIM** | SHOULDER / VANILLA SCOPE | Shoulder: snipers aim over the shoulder; Z (player 1) or a click of RS while aiming opens the scope. Vanilla: the game's own scope |
| | **HIT SHAKE** | ON / OFF | Uroboros Wesker's big hits shake the camera and flash where they land |
| | **HOURGLASS SIGNS** | AFTER FIGHTS / ALWAYS / OFF | When the sign over a Bonus Time hourglass shows |
| **KEYS** | **SKILL**, **SECOND SPECIAL**, **THIRD SPECIAL**, **FOURTH SPECIAL**, **FORM ATTACK 1** to **4**, **TAUNT**, **SNIPER SCOPE**, **RUN CARD** | a key, and a combo | A, then the new key or mouse button (wheel click, mouse 4, mouse 5) takes it; B or Esc keeps the old one. X picks the controller's combo: LB with RB, R3, L3, A, B, X or Y (TAUNT's L3 + R3, the scope's R3 and the RUN card's START are fixed). Another of the mod's keys there swaps; one of RE5's asks KEEP IT or PICK ANOTHER. Esc, Enter, Alt, the Windows keys and Print Screen can't be picked |
| | **RESET KEYS** | | Every key and combo as the mod came (Q X C V, 1 to 4, T, Z, F7; LB + RB, R3, L3, B and A X B Y). It asks first |
| **SOUND** | **MASTER** | OFF, 1 to 10 | Every sound of the game and the mod, on top of each row below |
| | **MUSIC** | how many are on | Opens the **MUSIC** screen: the battle themes, the Mercenaries theme and the albums, each on or off |
| | **MUSIC VOLUME** | OFF, 1 to 10 | The game's music and the mod's songs, on top of RE5's music volume in OPTIONS |
| | **EFFECTS**, **CHARACTER VOICES**, **AMBIENCE**, **MENU SOUNDS** | OFF, 1 to 10 | Each of RE5's other sound kinds alone, on top of its sound effects volume in OPTIONS. A step plays a sample of it (the menus' own click for MENU SOUNDS) |
| | **MERCHANT VOICE**, **ANNOUNCER** | OFF, 1 to 10 | How loud the two voices are; a step lets the voice say a line |
| | **STYLE VOICE** | OFF, 1 to 10 | Wesker's D-to-S calls in Style Run |
| | **CUES** | OFF, 1 to 10 | A short low tone signals a ready skill. Listen for a drum hit at the last enemy, a glass chink at an hourglass and an Uroboros roar when a curse lands |
| | **RESET SOUND** | | Every SOUND row as the mod came. It asks first |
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
| STARTING | Enhanced Movement is checking the game. Its page appears in RE5's OPTIONS once the checks finish successfully |
| LIMITED IN RUNS | It runs. In a ranked Rogue run its dodge, its gun changes (fire rate, damage, range, reload), its movement and running speed changes and its drone (F8) are off; moving while shooting stays. An UNRANKED run (RUN LENGTH's RANKING row, since 2026-12-24) keeps all of it, and its record never goes to the boards. Its own page is in the game's OPTIONS menu. After the run, in the story and in the game's own Mercenaries, all of it is back |
| NEW VERSION | A version of it Rogue was not checked with. Rogue still finds and limits it in runs; when something of it could not be found, the help names it and the line has "!": ask for the `adapter.log` |
| NOT ALL LIMITED | A version Rogue was checked with, but something of it (its dodge, gun changes, speed or drone) could not be found this time, so a run cannot turn that off; the help names it. Ask for the `adapter.log` |
| RUNNING | It runs with Rogue Mercenaries (shown until its code is read, the first moment of the game). Its own page is in the game's OPTIONS menu |
| MOVES MISSING | It runs, but its moves are missing. Put its whole download into `mods\Enhanced Movement` |
| TURNED ITSELF OFF | It started, then turned itself off: another mod had changed game code it needs. Send its `RE5EnhancedMovement.log` and the `adapter.log` |
| RESTART THE GAME | It is there now. Restart the game to start it |
| COULD NOT START | It is there but did not start (the line may give an error number). Send the `adapter.log` |
| UNPACKING | Its download is being unpacked. Then restart the game |
| NOT UNPACKED | Its download could not be unpacked. Extract it into `mods\Enhanced Movement` yourself |
| NOT INSTALLED | Only part of it is here, not the mod itself. Put its whole download into `mods\Enhanced Movement` |

The log has the same in lines that start with `enhanced movement:`.

**Walking and ranked runs.** Starting or continuing a run with ON puts it in WITH EM, even if you leave during setup. Switching OFF later keeps that run in WITH EM, even after saving and continuing. Start fresh with OFF and no Enhanced Movement plugin to play in WITHOUT EM. A co-op pair goes in WITH EM when either player reports it. Unranked runs stay off the boards.

**Enhanced Movement in runs** (the Enhanced Movement in runs workshop, 2026-12-23). In every Rogue run, solo and online (each PC limits its own player), from the first arena to the end screen: its dodge, gun changes, speed changes and drone are off, and the game's own dodges and Josh's PERFECT DODGE are untouched. Rogue holds EM's own switches during the run and puts the player's values back after; EM's settings file never keeps Rogue's values (EM's saves during the run and for about 2 s after get the player's own, then the file is checked once and put right if needed). A value picked in EM's page during a run that is the run's own (a speed set back to 100, the dodge turned off) cannot be told from Rogue's: the value from before the run comes back, so change those outside a run. The first arena with it shows one note (again after a new version of it). A run with Enhanced Movement in the game says so in its record (`enhanced_movement`) for the boards' WITH EM side; it posts and pays as any run. LEADERBOARDS' LT (Z on the keyboard) shows ALL, WITHOUT EM or WITH EM (each side its own places; it opens on the game's own side), and the places that win something come from each side on its own. QOL Fixes' game switches are held off in ranked runs too (below). The log's lines: `enhanced movement: limits: ...` (what was found) and `enhanced movement: in run: ...` (each run).

**QOL Fixes in runs** (2026-12-24, the same workshop: QOL's game switches "Off in runs"). `QOL.dll` writes its changes into the game's code once, at the game's start, as its `QOL.ini` says. In a ranked run (from START RUN, CONTINUE RUN or Rogue's online menus, before its first arena, to the menus after its last: the game's code is never changed while a stage is up) Rogue puts the game's own code back where six of its switches changed it, and QOL's back after the run: SkipDyingState (skipping the dying state outside the story), ProDyingBarOverride (the Professional dying time), DisableInventoryReloads, ExtraAICommands (the extra partner orders), RE4MercsScoring and FourPlayerMercs. Its fixes, look, controls and unlocks stay; UNRANKED runs keep all of it. The first arena where something was turned off shows one note (again after a new version of it or other switches on). MOD SETTINGS > MODS has a **QOL FIXES** line while `QOL.dll` is in the game:

| It says | What it means |
|---|---|
| LIMITED IN RUNS | The version Rogue was checked with (26/10/31). The help names the switches on in its `QOL.ini`, off in ranked runs (during a run, the ones it turned off) |
| NEW VERSION | A version Rogue was not checked with: still turned off where its changes look like the checked one's. With a "!", something of it could not be: the help names it; ask for the `adapter.log` |
| NOT ALL LIMITED | ("!") A switch's place in the game holds something that is neither QOL's nor the game's (another mod changed it): that switch stays as `QOL.ini` says, in runs too; the help names it. Ask for the `adapter.log` |
| NOT LIMITED | ("!") `QOL.dll` could not be read: nothing of it is limited. Ask for the `adapter.log` |

The log's lines start with `qol:` (`qol: in run: its switches: ...` and `holds ... off for the run` at each run's start, `the run is over` at its end).

### The KEYS tab's checks

Each key is checked against the player's own RE5 keys (OPTIONS > KEYBOARD/MOUSE SETTINGS, read from the game; RE5's defaults when they can't be read, and the row says so) and against the mod's other keys. A row whose key RE5 also has shows a "!" and says which of RE5's actions has it. The mod's defaults already share keys with RE5's defaults: **Q** (RE5's LOCATE PARTNER), **X** (TAUNT), **C** (QUICK TURN), **V** (PARTNER ACTION) and **T** (QUICK SLASH); those show on the tab but not as a "!" on the Rogue menu's MOD SETTINGS row, which shows one only for a key picked on the tab and kept. The form's 1 to 4 are SHARED with RE5's equipment slots on purpose (the bag's keys while transformed).

The RUN card (the game's pause screen, **ROGUE: RUN**, or the RUN CARD key in an arena) has a **SOUND** row too: the SOUND tab's levels in the fight, online and offline (each PC's own).

## What it makes and where

- **SNIPER AIM**, **MENU TEXT**, **MUSIC**, **HUD** and **HUD SIZE** save at once to `%LOCALAPPDATA%\RogueMercenaries\menu_settings.json` (`sniper_normal_aim`, `split_menu_text_size`, `music_rotation`, `hud`: `rogue` or `re5`, `hud_size`: 0 to 2).
- The SOUND rows save there too (`sound_master`, `sound_music`, `sound_effects`, `sound_voices`, `sound_ambience`, `sound_menu`, `sound_style`, `sound_cues`: 0 to 10), and the KEYS tab's keys and combos changed there (`keys`: DirectInput scan codes, 0x102 to 0x104 the mouse's wheel click, 4 and 5; `pads`: the button with LB). The others stay adapter.json's.
- **LEADERBOARDS** and **NAME** save to the leaderboard player file, `%LOCALAPPDATA%\RogueMercenaries\leaderboard.json`.
- **MAKE A BUG REPORT** writes `%LOCALAPPDATA%\RogueMercenariesogue-mercenaries-bug-report.zip` (the logs, the mod's configs, `menu_settings.json` and the profile with its saved run, plus the mod and adapter versions) and opens Explorer on it. A new report replaces the last one. The RUN card (the game's pause screen, **ROGUE: RUN**, or F7 in an arena) has the same row; there the folder does not open, and the message says where the ZIP is.

## Gotchas

- `menu_settings.json` wins over the same keys in `adapter.json`. A broken `menu_settings.json` is ignored, and adapter.json's values and the defaults stay.
- **LEADERBOARDS** and **NAME** are locked when the leaderboards did not load. On the unlocked package, **LEADERBOARDS** is locked: it never sends runs.
- Where each part of the HUD sits is in `configs/hud.json` (the HUD Builder page's layout). Its `quiet` (true) keeps the time, the score and the details away until something happens; the RUN card's **THIS ARENA** has them all. `health`, `partner_health`, `counter` and `perks` are the mod's own fight HUD: `health` or `counter` switched off there brings the game's own back.
- The scope key is Z by default. The KEYS tab moves it (`scope_key_scancode` in adapter.json too).
- The keyboard's taunt key is T by default. RE5's own keyboard taunt is **X** and its QUICK SLASH is **T** (OPTIONS > KEYBOARD/MOUSE SETTINGS), so T does both until one of them moves: the KEYS tab says so on the row.
- The SOUND tab's EFFECTS, CHARACTER VOICES, AMBIENCE and MENU SOUNDS need the known game (Steam's): on another copy they are locked and stay as OPTIONS has them.
- While the game is behind other windows the mod's songs, voices and cues go quiet, as the game's own sounds do.
- If the file cannot be written, the log says `menu settings: could not save ...`.
- Enhanced Movement goes into `RogueMercenaries\mods\Enhanced Movement` as it comes. The mod starts it from there at the next game start.

## Source

- [The MOD SETTINGS screen in mod.cpp](repo:adapters/re5/src/mod.cpp)
- [settings_tabs.h (the tabs and what is in each)](repo:adapters/re5/src/settings_tabs.h)
- [plugin_mods.h (the Enhanced Movement line)](repo:adapters/re5/src/plugin_mods.h)
- [settings.cpp (menu_settings.json)](repo:adapters/re5/src/settings.cpp)
- [Player README](repo:installer/README.txt)
