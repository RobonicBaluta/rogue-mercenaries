# Rogue Mercenaries

A roguelite mod for **Resident Evil 5 Gold Edition (Steam, build 11465250, `re5dx9.exe` 1.0.0.129)**. Each run is three arenas, Mercenaries stages and campaign areas picked on a branching run map, and then a boss, with no game screens in between. Between arenas you take a reward (items, a weapon or Naira), shop with the run's Naira (at the game's own prices since 0.3.2m) and choose the next arena; perks are per-character traits unlocked only in the mod's menu, and a run banks permanent Credits for unlocks.

## 0.4.0l tester build

- **Online shop** — If your partner clears the arena while you are down, ON REVIVE shows the health you will have in the next arena. A confirmed heal updates the total immediately. Once it reaches full health, RESTOCK cannot sell you another heal.
- **Bonus Time** — Signs and sounds wait until you can pick up the hourglass. The marker and online pickup use the same location when a container opens.
- **Excella** — Install the full [Excella the Experimenter 1.1](https://www.nexusmods.com/residentevil5goldedition/mods/387) download. The game now looks for its voice folder when loading the costume so Excella can reply to her partner.

### Other tester features

**MOD SETTINGS > GAME** lets you set FIELD OF VIEW for walking and pickups and AIM VIEW for shoulder aim separately. Both offer ORIGINAL or 40° to 60° in 2° steps. Scopes and scripted views keep their own framing. COLOUR TINT offers ORIGINAL, SOFT and NEUTRAL.

**MOVE WHILE AIMING** lets you walk through aim, fire and reload in ranked and unranked Rogue and regular RE5 outside Versus. Use the movement keys or the stick opposite aim. Each PC has its own setting. Starting or continuing a ranked run with it on puts that run in WITH EM, even after switching it off and reloading the save. Start fresh with it off and no Enhanced Movement plugin for WITHOUT EM. Unranked runs stay off the boards.

**Short co-op** shows the first Naira gift after reconnecting, even if it arrives during reward selection. Try [a Short run in each role](desk/workshops/next-online-checks.md). The Merchant (RE4R) has seven sale replies and eight for insufficient Naira. PHASES LEFT counts down through the current phase. Four fenced entrances in Public Assembly now admit only small enemies.

**Group controls.** Use Tab or the right stick to inspect a lobby kit. In combat hold it and press Up to mark a target or Down for help. In inventory use Left or Right to select a recipient, Up to cycle ammo and Down to offer a round. Close inventory to settle it. In RUN, tap to switch players and hold with Left or Right to change tabs. On results, tap to inspect each player's contribution or hold with Up or Down to look back through earlier arenas.

For the **three- and four-player trial**, put everyone on 0.4.0l. With TEST BUILD on, choose ONLINE CO-OP > HOST for a fresh run. Use RB to invite up to three friends. Wait for everyone to join before pressing READY. The counter shows how many players joined. Each guest can cancel READY during the five-second countdown. Groups of three or four get a 24-slot team box. Daily lobbies stay at two. Saved groups need the original number of players in the original order. Hold RB or Shift while choosing QUICK JOIN to look for an open fourth seat. Trios and squads can call up to two helpers between them, one Sheva and one Jill. For AGAIN TOGETHER, everyone must agree. Group play still needs live testing, especially map changes and disconnects.

**Josh’s backup** uses the group update introduced in 0.4.0j. In a trio, Sheva uses RE5’s fourth player slot. The host controls Jill separately. With four human players the host controls both helpers separately. These extra fighters can move, shoot and reload without a player inventory. See [the playtest checklist](desk/workshops/three-and-four-player-experience-checks.md).

Try Chris's Hook on a hit and a miss, then check your equipped pose as the stage-clear tally opens.

## Status (2026-10-27)

| Area | State |
|---|---|
| Portable core (rules, economy, saves, telemetry) | 63 test cases pass on x64 and Win32; the 10,000-run simulation passes all invariants ([research/sim](research/sim/summary-2026-10-27.md)) |
| RE5 loader (`dinput8.dll` proxy) | Verified in game: loads, checks 13 engine signatures, exits cleanly |
| Combat hooks | Verified in game in The Mercenaries:<br>• real kills are attributed to the player<br>• incoming damage is modified (perk −5%)<br>• outgoing damage is modified (Sharpshooter stacks + weapon upgrade)<br>• death ends the run |
| Arena loop | Verified in game:<br>• each match is an arena<br>• the mod ends the match through the game's countdown when the kill target is met<br>• three arenas, then credits are banked and still there after a game restart |
| Overlay | HUD and run menu; digit/Enter hotkeys and mouse |
| Not yet tested | Story mode with the AI partner; Sheva and other characters in game; balance with real players |

Details:
- [research/capabilities.md](research/capabilities.md): what is verified and how.
- [research/re5-engine-map.md](research/re5-engine-map.md): engine addresses.
- [TASKS.md](TASKS.md): checklist with evidence.

## Build

Requires Visual Studio 2022 Build Tools (C++ x86/x64, Windows SDK) and Python 3 for one test.

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_core.ps1
```

This builds and tests x64 and Win32 and produces `build\win32\adapters\re5\Release\dinput8.dll`.

## Install / uninstall

The installer refuses to overwrite a `dinput8.dll` it did not install and records every file it creates. Close the game first.

```powershell
# install (adapter.test.json = developer menu + detailed logs, audio on)
powershell -ExecutionPolicy Bypass -File scripts\deploy.ps1 -Mode install -AdapterConfig configs\adapter.test.json
# remove exactly what was installed; also checks re5dx9.exe is unchanged
powershell -ExecutionPolicy Bypass -File scripts\deploy.ps1 -Mode uninstall
```

Installed files: `<game>\dinput8.dll` and `<game>\RogueMercenaries\` (`configs\*.json` and `adapter.json`). Your mod save and logs live in `%LOCALAPPDATA%\RogueMercenaries\`. The game's own save is never touched.

### Other mods beside it

What works beside Rogue Mercenaries and what clashes (a survey of the RE5 Gold Edition mods on Nexus, 2026-11-30):

- **Memory (suggested: the 4GB Patch)**: `re5dx9.exe` is a 32-bit program without the large-address-aware flag, so the game runs in 2 GB. Big costume mods on the campaign's maps can fill it and the game stops with "ERR08 : Memory overrun" (a tester's logs, 2026-12-02: a Direct3D allocation that failed, 0x0045B3F0). The community's [4GB Patch](https://ntcore.com/4gb-patch) by NTCore (not ours) sets that flag, with a backup of the exe, and the game gets 4 GB on 64-bit Windows. Rogue Mercenaries works either way (it knows the build by the exe's timestamp and size; the installer accepts the patched exe's hash too). Steam's file check undoes it. adapter.log says which: `memory: the game may use N MB (re5dx9.exe large address aware: yes/no)`.
- **Costume mods** work as skins: put the mod's zip in `RogueMercenaries\mods`; the SKINS screen lists the supported ones
  and where to get each (its MOD screen names the file on the mod page's Files tab, with its version: the table below). Installed into the game's own folders (by hand or by a mod manager) they work too, but then
  replace that costume everywhere.
- **Enemy and weapon reskins** (a Nemesis over the Gatling Majini, a Licker reskin, HD textures) only change looks: they
  work beside it.
- **RE5 Wardrobe** (Nexus 1284) and **MT Framework Extender** (Nexus 1277) each bring their own `dinput8.dll`, as this
  mod does, and only one of them can load. Do not install them over it.
- **Mercenaries map replacements** change an arena's ground: RE4 Castle over Experimental Facility (Nexus 1105), RE4
  Village over Ship Deck (1067), the RE1 Mansion over Ancient Ruins (1058). The mod's spawn points for those arenas
  (`configs\maps.json`) then stand in the wrong places, and enemies appear in walls or fall. Leave them out.
- **UI and text archives** (`GameResource_e`, `Msg2Resource_e`, `MerceResource`): some costume downloads also replace
  these, and they depend on the game's language and version (the February 2023 Steam update has its own). The mod's
  skins never read them.
- **Big archives and texture packs** may need the 4 GB patch on `re5dx9.exe`, as their pages say.
- **RE5 Photo Mode** (an `.asi`) works beside it since 0.3.3c: put `RE5.PhotoMode.asi`, `RE5.PhotoMode.ini` and its `nativePC_MT` folder
  into the game folder as its README says; this mod's `dinput8.dll` loads `.asi` files, so no ASI loader is needed. Photo
  Mode checks the first bytes of the game functions it hooks once the game runs and leaves out all its hooks when one
  differs ("Game signatures did not match."); three of them are this mod's hooks too (the camera view, the cockpit's rings
  check, the pause screen's move). With Photo Mode loaded those three wait until its log says it has checked (at most a
  minute), then go on after its own (`adapter.log`: `compat: ...`).

**Which file to get from each supported mod** (since 0.3.3c; the user, 2026-12-01: "people download the incorrect version of mods
sometimes, can we specify?"). A mod page often has several files (versions, a variant for another costume slot). A skin
still loads from another version of its file; a unique gun's look needs exactly the file below (it is found by its size).
Generated from `configs/characters.json` and `configs/weapons.json` (`mod.download`); "its main file" where the user's
download was renamed and its version is not known.

| Mod | The file to get (its page, Files tab) | Gives |
| --- | --- | --- |
| [Chris Western Gunslinger](https://www.nexusmods.com/residentevil5goldedition/mods/148) by A Knight | Chris Western Gunslinger, version 1.1.2 (1.0 works too) | Chris's Western Gunslinger |
| [Chris RE6 with other colors](https://www.nexusmods.com/residentevil5goldedition/mods/90) by Kalvin | Chris RE6, version 1.0.0 | Chris's RE6 |
| [Hound Wolf Squad Sheva](https://www.nexusmods.com/residentevil5goldedition/mods/1177) by Angeltitilxyz | its main file | Sheva's Hound Wolf Squad |
| [Sheva African National Defence Force](https://www.nexusmods.com/residentevil5goldedition/mods/49) by KalvinCK | NAtional Defence No camufle, version 2.0 | Sheva's Defence Force |
| [Jill HDR Casual](https://www.nexusmods.com/residentevil5goldedition/mods/135) | its main file | Jill's Classic |
| [Winter Outfit Rebecca](https://www.nexusmods.com/residentevil5goldedition/mods/690) by Angeltitilxyz | its main file | Rebecca's Winter |
| [Excella the Experimenter](https://www.nexusmods.com/residentevil5goldedition/mods/387) by TheGrimrose | Excella the Experimenter, version 1.1 | Excella's Experimenter |
| [Albert Wesker (RE4)](https://www.nexusmods.com/residentevil5goldedition/mods/1019) by izacky, kreed, Freyr95, Cixon64, DimensionalBoy, nealktorce | its main file | Albert's RE4 |
| [Leon Definitive Edition](https://www.nexusmods.com/residentevil5goldedition/mods/223) by kreed, izacky | Leon Definitive Edition by kreed, version 1.2 | Leon's Darkside Chronicles, Leon's Jacket |
| [Ada Bundle](https://www.nexusmods.com/residentevil5goldedition/mods/1091) by Cond3mned, Kreed, Nealktorce, Yumiko, Freyr95, Cixon | its main file | Ada's Agent, Ada's Assignment, Ada's Red Dress |
| [Ada Wong Damnation Inspired Outfit](https://www.nexusmods.com/residentevil5goldedition/mods/245) by IronSoul | Ada Wong Damnation - 0.5 over Sheva FairyTale, version 0.5 | Ada's Damnation |
| [HUNK RE2 Remake](https://www.nexusmods.com/residentevil5goldedition/mods/24) by Ricardo Somoza | HUNK RE2 Remake - Compatible With Fluffy Manager 5000 | HUNK's RE2 Remake |
| [Mr. Death and Lady Hunk](https://www.nexusmods.com/residentevil5goldedition/mods/616) by Ironsoul, Cond3mned, Deere, Yumiko, Izacky, Freyr95 | Mr. Death, version 1 | HUNK's Mr. Death |
| [Claire Redfield Degeneration](https://www.nexusmods.com/residentevil5goldedition/mods/73) by Stevebg23, Drawnyel | Claire Redfield Degeneration Costume, version 1.5 | Claire's Degeneration |
| [Claire Redfield Ultimate](https://www.nexusmods.com/residentevil5goldedition/mods/131) by Youmekko, IronSoul, JMM | Claire Over Jill, version 1 | Claire's Ultimate, Claire's Ultimate II |
| [Jack Krauser Reimagined](https://www.nexusmods.com/residentevil5goldedition/mods/112) by Knabsi, izacky, Alister | Jack Krauser Reimagined, version 1.05 | Jack's Face Paint |
| [Piers Nivans Pack](https://residentevilmodding.boards.net/thread/15434/piers-nivans-pack) by Yumiko, Wolfyyy, Kernelzilla, xZombieAlix | Piers Nivans Pack | Piers's Asia, Driver Blue, Driver Yellow, Driver Elza Walker, Injured, Retro |
| [Sherry RE6](https://residentevilmodding.boards.net/thread/11134/completed-sherry-asia-edonia-monitor) by -IronSoul- | Sherry over Jill [Asia + Multi Replacement]; Sherry over Jill [Edonia + Multi Replacement]; Sherry over Jill [Monitor + Multi Replacement]; Sherry over Jill [SchoolGirl Blue + Multi Replacement] | Sherry's Asia, Sherry's Edonia, Sherry's Monitor, Sherry's Schoolgirl |
| [RE4 VR Weapon Pack](https://www.nexusmods.com/residentevil5goldedition/mods/196) by kreed | RE4 VR Weapons Project, version 1.0 | Red9, Striker, Killer7, Blacktail, Chicago Typewriter, Matilda |
| [Super Weapon Pack And Sounds](https://www.nexusmods.com/residentevil5goldedition/mods/572) by Angeltitilxyz | Super Weapon Pack, version 1.0 | Broken Butterfly, Longshot, Thunderclap, SG-09 R, Revelations Handgun, Shorty |
| [REVELATIONS LEGENDARY WEAPONS PACK](https://www.nexusmods.com/residentevil5goldedition/mods/1206) by doguin23 | REVlegendary, version 1 | High Roller, Drake, Pale Rider, Muramasa |
| [MOD Weapon IMI desert Eagle and AWP Costume](https://www.nexusmods.com/residentevil5goldedition/mods/320) by Sumintomoto | AWP Csotume, version 1 | AWP |
| [M1911 Silenced](https://www.nexusmods.com/residentevil5goldedition/mods/109) by Knabsi | M1911-Silenced, version 1.0 | M1911 Silenced |
| [Cond3mned and verdugo7 Gun Pack](https://www.nexusmods.com/residentevil5goldedition/mods/772) by Cond3mned, Izacky, verdugo7 | Cond3mned and verdugo7 Gun Pack, version 1.0 | Laser Colt |

**Enhanced Movement and other `dinput8.dll` mods** (since 0.3.3c; the user, 2026-12-01: "with enhanced movement people still complain,
there has to be an easier way"): the release ZIP carries the mod twice more, as `plugins\RogueMercenaries.dll` and
`plugins\RogueMercenaries.asi`. Whichever `dinput8.dll` ends up in the game folder, Rogue Mercenaries runs: its own loads
the other mods from `plugins` and leaves those two out; Enhanced Movement's (a plugin loader), the QoL fix's or an ASI
loader's (RE5Fix's) loads Rogue Mercenaries from there. So Enhanced Movement installs as its own page says, before or after
this mod. Only one copy ever runs (a named mutex per process).

**Enhanced Movement in the mods folder** (the user, 2026-12-04: "how do I make it so people understand easily what to do
and that it works so I don't ask them to do something that will not solve their issues"; `plugin_mods.h`): one rule, its
download as it comes into `RogueMercenaries\mods\Enhanced Movement` (a drop folder with its note, `scripts/mod_folders.py`).
The mod unpacks it there; from the next start, `DllMain` starts `RE5EnhancedMovement.dll` from there (either way the mod
was loaded), and the game's opens of `nativePC_MT\pawn\pl\...` read that copy's motion files (a folder redirect; the game's
own when the copy lacks one). Its folder put into `plugins\` as it comes works too: a folder's own `plugins\` loads and the
scene's plugin loader (`ProductName` "Resident Evil 5 Plugin Loader", Enhanced Movement's `dinput8.dll`) is left out under
any name, since it would load `plugins\` again and ends the game when one fails. MOD SETTINGS has an ENHANCED MOVEMENT line
whenever something of it is there: RUNNING, or MOVES MISSING / RESTART THE GAME / COULD NOT START (error) / UNPACKING /
NOT UNPACKED / NOT INSTALLED (its loader or `.ini` alone), each with the one step that state needs; the main menu's MOD
SETTINGS shows "!" then. The log says `enhanced movement: runs from ...; its moves: N file(s), read from ...`.

**Enhanced Movement limited in runs** (desk `enhanced-movement`, the user's answers of 2026-12-23, `em_limits.h`): in every Rogue
run, solo and online, from the first arena to the end screen, its dodge, gun changes (fire rate, damage, range, reload), movement
and running speed changes and drone are off; moving while shooting stays, and the story, the game's own Mercenaries and its
menus keep all of it. Rogue finds EM's own switches by the shape of the code that uses them (3.5 and 4.0 read statically: the
gun stubs' master switch, the dodge defaults, the speed reads, the drone's F8), holds them for the run and puts the player's
values back after; EM's writes to `RE5EnhancedMovement.ini` during a run get the player's own values (its import of
`WritePrivateProfileStringW`), and for about 2 s after the run, when the file is checked once and a run's value found there
is put back to the player's. The MODS line says LIMITED IN RUNS (NEW VERSION for one Rogue was not checked with, NOT ALL
LIMITED when something was not found), the first arena with it shows one note, and the run's record carries
`enhanced_movement` for the boards' WITH EM side (an online run's saved part keeps it until it is banked).

**Enhanced Movement's own boards** (2026-12-24, the same workshop: "A board of their own: BOARDS gets a WITH EM / WITHOUT EM
filter, and each side ranks on its own", and "whatever I said in the questionnaire goes" for its follow-ups): LEADERBOARDS' LT
(Z on the keyboard) shows ALL, WITHOUT EM or WITH EM, and opens on the game's own side; a side counts its own places, a
person's best on that side, and ALL marks qualifying runs EM. An online pair is WITH EM when either PC's record
says so. The run's end, DAILY RUN's place and the boards from the run's end use the run's own side. The places that win
something (the day's first, top 3 and top 10, World First and the other record boards) come from each side on its own, and the
Discord bot's Monday card shows each side somebody played, a picture each.

**QOL Fixes in runs** (2026-12-24, the same workshop's "Off in runs" for QOL's game switches; the user sent its download, "RE5 QOL
261031.zip"): `QOL.dll` (which Enhanced Movement 4.0 shows the settings of) writes its changes into the game's code once, at the
game's start, as its QOL.ini says. In a ranked run Rogue puts the game's own code back where six of its switches changed it, and
QOL's back after the run (changed only while no stage is up: from START RUN with a RANKED pick, CONTINUE RUN or Rogue's online menus, before the
first arena): SkipDyingState, ProDyingBarOverride, DisableInventoryReloads, ExtraAICommands, RE4MercsScoring and
FourPlayerMercs (adapters/re5/src/qol_limits.h, 35 places; `scripts/qol_switch_sites.py` finds them again by running QOL's
startup in an emulator over the game's dump). Its fixes, look, controls and unlocks stay. A place that is neither QOL's nor the
game's (another mod's change there, another QOL version's) is left alone, and MOD SETTINGS > MODS says NOT ALL LIMITED (a new
version NEW VERSION). UNRANKED runs keep all of it. Three of its other changes are where Rogue changes the game too, and QOL's
bytes are the ones left there whichever starts first (read statically, not changed): the flamethrower's hand link
(`0x00BA51D6`, always; the same fix as Rogue's), the cockpit's life layout (`0x009F3C0D`, with TextFixes or HudIconFixes on: its
own layout in every mode, in place of Rogue's Gold-edition one for Mercenaries' rings) and the Organize screen's item table
(`0x00A02A23`, always: the picture lookup reads QOL's own copy of the table, so the run's gun pictures Rogue writes into the
game's may not show there; when QOL started first, the signature `itembox_picture_name` fails and Rogue leaves them out).

**UNRANKED runs** (2026-12-24, desk `offline-unranked-mode-for-mods`, a player's suggestion: "I would really like to play offline
rogue mercenaries with these mods"; the Unranked runs for mods workshop): RUN LENGTH has a RANKING row under ASCENSION (RANKED /
UNRANKED, left and right, the last pick kept in the profile), and DAILY RUN and STYLE RUN the same row under PLAY. An UNRANKED run
is fixed so from its start (CONTINUE RUN keeps it): Enhanced Movement and the other mods work as the player set them (none of its
limits), its record never goes in the outbox (no boards, no BOUNTY, no server achievements or events), and it pays Credits,
unlocks, STATISTICS and the achievements this PC counts as any run. An UNRANKED tag sits under the enemy counter all run and the
end screen's leaderboard chip says UNRANKED. Online the host's pick is the run's (the lobby's RANKING tile since 0.4.0a): its lobby publishes it
(`RogueMercenariesUnranked`), Browse Hosts and the lobby show it before anyone joins, each PC frees its own player's mods, and
each PC's saved part keeps it (a CONTINUE goes on UNRANKED). Ranked runs are as before.

**Project Bingo (RE4 Enemies)** (since 0.3.9c; Nexus 1326, by Cixon64, Toukii and iZacky; desk `project-bingo-re4-enemies`, the user's
answers of 2026-12-15): its own Zealots, Bella Sisters and Giant in our runs, from the player's own download in
`RogueMercenaries\mods\Enemies\Project Bingo`, never in our package. `bingo_plugin.cpp` starts its `re4_enemies.dll` from there
and answers its one path call with that folder, so nothing is copied into the game and the MT Framework Extender its page asks
for is not needed. El Gigante comes with the versions it knows, V2 "Build 177" and V3 (since 0.3.9g; `bingo_versions.h`,
and `scripts/bingo_offsets.py` reads a new one); with another version the mod runs without him.

In two-player online runs, both players need Project Bingo V3 for El Gigante. When the large parasite comes out on his back, approach him
from the front or rear until **CLIMB** appears. Press **F** on keyboard or **X** on an Xbox controller. Only the rider
gets **CUT**. Tap **V** or **X** repeatedly. To earn GIANT SLAYERS, let your partner take the next climb.

| What | Where | Numbers (`configs/economy.json` `project_bingo`) |
|---|---|---|
| Los Iluminados: every regular enemy a Zealot, now and then a wine-red Leader (KILL FIRST) | a fork's arena from arena 3, one per four arenas at most; Dr. Salvador, the Garrador or Verdugo may break in when found | Zealots x1.15 health, Leader x2; Zealots near him take 30% less; pays x1.5 |
| The Bella Sisters | both break in halfway, from threat level 3, not on the smallest maps | 4,000 health each; when one falls the other is 35% faster |
| El Gigante | a hard boss of arena 8, out on the Savanna (s109, no other arena uses it), beside Aheri and Jill; never in a short run (2026-12-16, the user's Things I've Noticed workshop) | 19,500 health there. Shots anywhere take 15% of it and about a minute of them brings him to his knees; then the parasites come out of his back, and climbing him with the knife takes 35%; the same again, and the second cut kills him. His bar stops at each mark (ticks at 85% and 35%) until he has been cut. A flash grenade or any explosion kills the parasites at once, and without one 1,000 of damage each does; a rocket takes him straight to the next mark. While his back is open, shots and the flame at the big plaga on it cut him too, up to that round's cut (a climb then takes only the rest; the last round's cut from the ground kills him). A climb missed: he gets up, and half as much shooting brings him down again. Since 0.3.9e he walks and is climbed anywhere on a map (Project Bingo's own AI took no place 1 km or more from a map's middle; the Savanna's fight is 2.4 km out) |
| Nightmare El Gigante | arena 8's Nightmare draw, once El Gigante was beaten as he is (the Nightmare El Gigante workshop, 2026-12-23); solo and split screen | two of them, and both have to fall: the second walks in once the first climb on the first is done ("The ground shakes again."), ash grey, with 60% of the health (11,700 at arena 8), one mark at half and one climb that ends him. While you climb one, the other stands where he is. Pays as every Nightmare; counts for Sweet Dreams |

MOD SETTINGS' PROJECT BINGO line says RUNNING or the one thing to do. The Zealots ask for the 4GB Patch on `re5dx9.exe` (their
files unpack to 136 MB, which a game limited to 2 GB has no room for); the Sisters and El Gigante come where the memory measured
just before has room, and an arena without it plays as it was. `adapter.json` `"test_project_bingo": true` puts the cult in arena
2, the Sisters in arena 3 and El Gigante at arena 4, the end of a short run; `"test_nightmare_gigante": true` makes him arena 4's
Nightmare, both giants (`rm/project_bingo.h`, `bingo_units.cpp`, `bingo_memory.h`, `bingo_cuts.h`;
how it was read: `research/re5-engine-map.md`).

### RE5 launcher console error on Windows

If a console says `res = 1, err = 0x0000007e` at startup, the original RE5 launcher can print a stale error after it starts the game. To bypass that launcher, open Steam → Resident Evil 5 → Properties → General → Launch Options and enter the **actual path to your `re5dx9.exe`**, in quotes, followed by ` %COMMAND%`. For example:

```text
"C:\Games\SteamLibrary\steamapps\common\Resident Evil 5\re5dx9.exe" %COMMAND%
```

Find your game folder using Steam → Manage → Browse local files. Save any existing launch options before changing them; other commands may need to be combined. Remove the line or restore the old options to undo the workaround. If the game itself fails after starting, collect the logs as well; this message alone does not explain that failure.

### Tester package (alpha)

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build_core.ps1
powershell -ExecutionPolicy Bypass -File scripts\package_release.ps1
```

This writes `dist\RogueMercenaries-<version>-installer.zip` (not released since 0.3.0: the user's own installs; the version is `kModVersion` in `adapters\re5\src\version.h`;
the script refuses a DLL of another version or a developer `adapter.json`). The ZIP holds one folder: `Install.bat`,
`Uninstall.bat`, `README.txt` (the tester's guide, from `installer\README.txt`), the scripts in `installer\`, the
files they install (`files\`), licenses and `SHA256SUMS.txt`; no game files, profile or logs. `Install.bat` finds
RE5 through Steam's library folders, checks `re5dx9.exe` against the supported build (asks before installing on
another), copies the game's save to `%LOCALAPPDATA%\RogueMercenaries\save-backups`, moves another mod's
`dinput8.dll` into `plugins\previous-dinput8.dll` (where the mod loads it; one an earlier version kept in
`RogueMercenaries\backup` moves there too), and records every file in `RogueMercenaries\install.json`. Running it again
replaces an earlier install. `Uninstall.bat` (in the package or in the game's `RogueMercenaries` folder) removes exactly
those files, puts the other `dinput8.dll` back, and asks before deleting progress and logs. A tester's progress starts
empty: the mod's profile lives in `%LOCALAPPDATA%`, which the package never ships or touches.

`-Manual` writes `RogueMercenaries-<version>[-unlocked].zip`, the release, with no script (a mod site's scan flagged the
installer's): the ZIP's root is the game folder (`dinput8.dll`, `RogueMercenaries\`, `plugins\`) and its README gives
by-hand steps. Its root also holds `modinfo.ini` for Fluffy Mod Manager (from the first package after 0.3.7e): the name with the version and
the kind (Tester, Plugin, Unlocked), the version, author (OsoLibertoso), description, Fluffy's Other > Misc category
and the Nexus page (mods/1274) as its homepage. Fluffy (3.084,
checked 2026-12-10 on a stand-in game folder) installs these ZIPs as they are, copies every file but `modinfo.ini`
unchanged, uninstalls cleanly and keeps a newer version's files when an older one is uninstalled. From 0.2.6 to 0.2.72 it was the one release; since 0.3.0 `-Plugin`'s `...-plugin.zip` is released beside it
(the user: "we go back to dual releases, but we will stop calling the other one manual"), for a player who keeps another
loader's `dinput8.dll` (the QoL fix). The
`dinput8.dll` is a plugin loader too (`adapters/re5/src/plugin_host.cpp`). As the game's `dinput8.dll` it loads, from its
`DllMain` (the other mods' own load time), every `.dll` and then every `.asi` of `plugins\`, then every `.asi` next to the
game, in name order, leaving out itself and any `RogueMercenaries.dll`/`.asi` (the old plugin download); the first plugin
that exports `DirectInput8Create` (another mod's `dinput8.dll`, e.g. an input fix wrapping the devices) gets the game's
DirectInput, and a call it makes back into this DLL goes to the next such plugin, after the last to the system's (no
loop; since 0.2.71 every one of them in turn). Enhanced Movement (Nexus 1142) is two parts: its `dinput8.dll` is only a
plugin loader (left out: this DLL is one), the mod is `plugins\RE5EnhancedMovement.dll` with its `.ini` (into `plugins\`), and
its motion files go into the game's `nativePC_MT` (a player, 2026-11-23, renamed its `dinput8.dll` into `plugins\` and had no
ENHANCED MOVEMENT options: that loads only its loader). Since 0.2.71 a `plugins\dinput8.dll` loads under its own name, each
folder in `plugins\` adds its `dinput8.dll` and `.asi` files (a mod as it comes), and a plugin's own DLLs beside it are
found (`LoadLibraryExW`, `LOAD_WITH_ALTERED_SEARCH_PATH`). Every package carries
`plugins\README.txt`. The log lists each plugin (`plugin ...: loaded` / `left out` / `NOT loaded (error ...)`).
`tools/plugin_host_test` checks it offline on a stand-in game folder with two dummy plugins
(`build\win32\tools\plugin_host_test\Release\rm_plugin_host_test.exe`, exit code 0 = pass).
`-Plugin` (released again since 0.3.0) writes `...-plugin.zip`, the same with the DLL as `plugins\RogueMercenaries.dll`, for
another loader's `plugins` folder (a player, 2026-11-18: "it's practically impossible to play RE5 without these input
fixes"). The DLL runs the mod however it is loaded (the game's `dinput8.dll`, a loader's `plugins` folder, an
ASI loader's `.asi`): it finds the game folder from the executable, says in its log how it was loaded, and only one copy
runs if two are present. `tools/plugin_loader` (built as `build\win32\tools\plugin_loader\Release\dinput8.dll`, never
shipped) is a test loader that does what those loaders are documented to do (`plugins\*.dll`, `*.asi`).

## Playing

1. Launch RE5 from Steam. Top right shows *Rogue Mercenaries – Play menu or F7* on the game's menus (MOD SETTINGS → TOP RIGHT TEXT: ALWAYS, MENUS ONLY, the default, or HIDDEN).
2. In the game's **Play** menu choose **ROGUE MERCENARIES**, the last row (Up from the first row gets there). It opens the mod's own menu, drawn by the game itself:
   - **START RUN**: Solo, a random arena (one of the eight Mercenaries stages or one of the campaign areas in `configs/maps.json`) and your character and skin are handed to the game's own menu script, so no setup screen appears; the screen fades to black and the match loads about 1.5 s later. The run starts with it. Once a longer run is open (see **The ladder** under step 4), START RUN first asks for the **RUN LENGTH**: each length with the boss it ends on; a locked one is red and says which boss opens it.
   - **DAILY RUN** (since 0.3.3c, 2026-11-30): one run a day, the same for everyone. The day (the UTC date) picks the character and one of the game's own outfits (until 27 December 2026 never a mod's, which not every player has; from 28 December, 0.4.0c and the Daily Run with Modded Characters workshop, the modded characters and the mods' outfits too, each character as likely: TODAY names the mod and its makers, GET <NAME>'S MOD gets a missing one and PLAY ANYWAY plays the day's character in that costume slot's own model on the same board, `economy.json` `daily.mods_from`; Wesker is left out, his outfits being secret unlocks), the length (Short twice as often as Long), the first arena and so the whole run map, whatever your profile has opened: a locked character or length is yours for that run. Since 2026-12-02 (the leaderboards plan, the user's pick "the day draws the perks too") the day also draws one perk a slot, Style, Supply and Support, among those for its character or for everyone (never its own trait, which it has anyway, nor two that exclude each other), played whatever you equipped or unlocked: the DAILY RUN screen lists them under TODAY'S PERKS (`economy.json` `daily.fixed_perks`; false plays your own perks for that character). One try a day: it counts once it starts (CONTINUE RUN goes on with it after a crash or a quit). Its score is its arenas' scores added up, the points of the arena it ended in too; the DAILY RUN screen shows today's, your best and the last days (since 0.3.9n, the Daily Run Menu workshop, three rows with a card each: PLAY TODAY'S RUN, TODAY once played with its place on today's board and tomorrow's run, FOR TWO and YOUR DAYS; NEW BEST, Y for today's board; `adapters/re5/src/daily_menu.h`), RUN RESULTS whether it is your best. A daily's boss arenas offer the easy and the hard bosses alike; its boss wins count for unlocks that ask for that boss but open nothing on the ladder. One player only. `economy.json` `daily`: `fixed_character` false lets you pick who, `retries` true plays it as often as you like (the best counts), `lengths`, `exclude`.
   - **Style missions** (2026-12-02, your Style Missions Workshop answers): in a style stage an ORDER card comes under the clock 10 seconds in and every 35 seconds after (30 seconds each, three a stage; since 0.3.5, they were 20 seconds and four): one of 17 missions, only ones you can do (Close and Personal, Sidearm, Mixed Arsenal, Chain Reaction, Untouchable, Big Game, Double Tap, Shatter, Elemental, Living Dangerously, Climb, Marksman, Ghost, Showboat with the taunt (R3 + L3), Knee Breaker, Full Combo, Fire in the Hole), their counts growing through the run. Done, the style gauge jumps a letter and you get 300 points times its multiplier, each in a row a quarter more (STREAK x1.25 up to x2); missed, you lose only the streak. Each player has their own. The stage's end shows MISSIONS: done of given and their points. The numbers and the list are in `configs/missions.json`; the card is the HUD's `mission` module.
   - **Bonus Time** (0.3.5b, the user's Hourglass Missions answers): the Mercenaries maps' own Bonus Time pickup. In a normal run it starts a BONUS TIME card: a mission of the list above (not Climb) with its own time (`seconds`, 35 to 60); both players' kills count, and a card never asks for more kills than there are enemies still to come. Done: a tenth of the arena's par on its score at the clear, twice a chest's Naira and the next reward a rarity better for the one who picked it up; missed, the next arena has 15 percent more enemies (once an arena); a new pickup replaces a card under way. In a style stage it adds 30 seconds; a mission done adds its `bonus` (5 to 20), a missed one takes 5; at most 45 seconds a stage, each second over that 50 points at the stage's end; a stage past 2:25 gets a fourth card, its counts x1.5 and its pay x2. The numbers are `bonus_time` in `configs/missions.json`. Since 0.3.9c (2026-12-15, your Hourglasses everywhere answers) every campaign map has them too, in solo and split screen: two an arena, from its start, at chest spots the chests leave free, somewhere new each time (the same for everyone in a daily), and one near your start in each boss arena. Within 15 metres a hourglass shows a sign, on the Mercenaries maps too. Since 2026-12-18 (your Hourglass pointer answers) it is a small gold hourglass and how far, once the fighting stops: no enemy (a boss too; a chicken isn't one) within 8 metres and no hit either way for 4 seconds (your grenades and bombs, an elite's blast or cloud too; time paused doesn't count); it fades in and out. While one is behind you an arrow at the edge of the screen points to it until it has stood on your screen with its mark; no signs while a card runs or one waits to start. MOD SETTINGS > HOURGLASS SIGNS: AFTER FIGHTS (all that), ALWAYS (the gold HOURGLASS tag and its arrow, in fights too, as before) or OFF. The numbers are `sign_...` in `bonus_time`. In a boss's or a champion's arena the card is one of four for a boss, and it starts once the boss is out: Pour It On (take 10% of its health in 20 s), Untouchable (20 s without a hit), Mixed Arsenal (hurt it with 3 different weapon types in 30 s; melee and grenades are one each) and Show Off (taunt within 10 metres of it, then 5 s without a hit). The stage's end has a BONUS TIME row: cards done and missed, and what they paid. With two players (2026-12-17, your Hourglasses online answers), split screen and online: an hourglass taken while a card runs waits for it (NEXT and its name under the card) and starts with its full time once that one is over, and one that never starts costs nothing; a card done makes the next reward better for both; only a hit on the one who took the hourglass fails Untouchable; and about one card in three is for two: Tag Team (one hurts an enemy, the other finishes it), In Step (a kill each within 3 seconds), Fair Share (4 kills each), High Five (both taunt within 5 metres and 3 seconds) and Double Trouble (a boss: each takes 5% of its health). Online both PCs have the same hourglasses, three on a campaign map: the first to take one has it and it goes on both, both screens show the same card, YOURS or YOUR PARTNER'S, the host's PC decides and counts, the pay and the penalty are the ones above, and Hourglass Hunter counts for both players; the partner leaving ends a card for free. Style and daily runs stay for one player.
   - **STYLE RUN** (since 0.3.3c, 2026-12-01, your design on the Content Roadmap): six stages of two minutes each, no time added and no bosses; the enemies keep coming until the clock runs out. The style gauge (D, C, B, A, S) fills with your kills: more for a kind of kill you did not just use (mix your guns, finish in melee), double for an elite or a big one; it drains by itself, faster the higher it is, and a hit costs a letter. Every kill pays its points times the gauge's multiplier (x1 at D to x3 at S). At the stage's end its points on its par give a rank, C to S+: the rank draws your box from a roulette of boxes (the better the rank, the fewer poor boxes on it), and S+ gives two or three Legendary boxes. The stage's end plays out first (since 2026-12-01, your Stage Clear Screen page): TIME UP, then what you did (kills, kills in melee, big ones, best chain, best letter, hits) counting up, the points each letter paid adding up, and the rank bar filling through C, B, A, S and S+ with a pause at each mark until your rank lands (a death takes the stage's rank away). Then your boxes open as a reel of loot, as a case does in Counter-Strike (your pick B on the Loot Box Workshop): the cards go by and slow onto the boxes' best reward, the rest of their loot listed under it. A press skips either animation; the next one goes on. A box holds three rewards of its tier (perks, guns, items, Naira), every one of them yours (the list says ALL YOURS and A takes everything); the shop follows, selling upgrades, refines, heals and items but no guns (a style run's guns come from its boxes) and no reroll (boxes are not rerolled); the last stage gives no box. Since 2026-12-01 the gauge climbs faster (45 a kill, three quarters for a kind just used, draining 3 to 10 a second) and S+ asks 150 percent of par. Dying as a stage ends (time up while you bleed out) no longer kills you on the next one: you arrive with half your health, as a fallen co-op partner does. A style run banks no Credits: you play for its rank (its points on the stages' par), and STYLE RUN keeps your best. One player only. `economy.json` `style` (the stages, their seconds, the gauge, the par, the wheels, the boxes).
   - **Wesker's calls** (since 0.3.5): in a style stage every new style letter, up or down, has Wesker say its word (Disappointing, Chriiis, Better, Arrogant, Saturation, his own lines from the game) while the word stamps onto the letter; a quick change cuts him off mid-word. The clips are in `RogueMercenaries\sounds\style` (D.wav to S.wav, 16-bit PCM WAV); a missing one only goes quiet.
   - **CHARACTERS**: pick who you play. You start with Chris and Sheva in their BSAA outfits; everyone and everything else is earned (see **Unlocks** below), whatever the game's own Mercenaries unlocks: the run starts the match with the costume directly. The characters are square portrait tiles with their short names under them (CHRIS, SHEVA, WESKER ...), the bust portraits the game's own character select uses (read from your game's files at runtime), larger or smaller with MOD SETTINGS > MENU TEXT; the D-pad or the mouse moves along them. The strip under them names the character under the cursor, its style trait and a tag: SELECTED, how many of its skins are open, LOCKED (a greyed tile with a padlock: the strip says what opens it and how far along you are, `2 of 5 done`) or GET THE MOD. RUN RESULTS names what a run unlocked. Choosing a character opens its **SKINS**, the same tiles with each skin's portrait and name: most skins are a *build*, a strong rule with a cost (see **Skin builds** below), named in the strip with what it does; a skin with special moves lists them under the tiles (MOVES: each one's icon, its buttons on your pad or keyboard and what it does; Midnight Wesker's dash, burst, Uroboros and the form's attacks). Choosing a skin takes you straight back to the menu you came from, where the CHARACTERS row shows your pick (from PERKS, back to PERKS; online, back to the lobby). Since 0.3.9m the first tile is **RANDOM** (the Random Character workshop, Men10doh_Mike's idea; `rm/random_pick.h`): each START RUN, STYLE RUN or DAILY that leaves the character to the menu draws one as the run starts, each character as likely, then any unlocked outfit with its build and the character's own three perks, never the same character twice in a row, with a reveal (a reel of faces, A skips); X on a character's tile leaves them out of the draw (an OUT tag, saved in the profile). Split screen: each player can pick it, never the other's costume slot; online the lobby draws at once. A RANDOM PICK chip at the run's end; ROLL THE DICE and WHEEL OF FORTUNE in ACHIEVEMENTS.
   - **PERKS**: three slots for the selected character, one per kind. *Style* defines how the character plays (Chris restocks a spray per arena, Sheva heals on kills); *Supply* is what a run starts with (grenade pouch, medkit, a shotgun for Chris); a Supply perk that hands over a gun names the gun the selected skin gets, one that skin can hold (S.T.A.R.S. Wesker's Hand Cannon is a Lightning Hawk, RE4 Wesker's own Lightning Hawk made Epic, Western Gunslinger Chris's Shotgun Licence an M93R, Classic Jill's Rapid Response an Ithaca M37), the SHOP lists each skin's, and the first arena shows what came for a few seconds; *Support* helps in bad situations (Second Wind, Last Stand below 30% health). Since 0.3.8c (the user's Easier perk picking workshop) PERKS is a screen of its own: the three slots and the skin's build as cards (badge, name, what it does in a line; an empty slot reads EMPTY and the cursor starts on it). A on a slot lists its perks, the owned ones first (the character's own before everyone's), then the ones to buy, dimmed, cheapest first; the worn one reads WEARING and the side panel shows the full text, IN PLACE OF the worn one, and the price or how many Credits you are short. A wears a perk and goes back, takes the worn one off, or buys and wears it in one press; NEW marks a perk bought or added since its slot was last opened. The Rogue menu's PERKS row names the three worn; the SHOP's perk strip, split screen (WHICH PLAYER) and the online lobby open the same screen. The style slot falls back to the character's own trait, and another style perk there takes its place: the trait (Claire's Biker Charge, Krauser's Mutated Arm, Wesker's Perfection and with it Midnight's Uroboros) is not played on top of it; a skin's own small trait comes with the skin whatever the slot holds, and a daily run's drawn perks keep the trait. The fourth card, the skin's build, opens SKINS, and a skin picked there comes back to PERKS.
   - **STATISTICS** (2026-12-02, the old CREDITS screen split; the user: "I need to separate statistics, credits ... and then shop"): your lifetime records (credits earned, runs completed and started, the best run, kills, S ratings, the bosses beaten by name, the character with the most completed runs), the best daily and style runs once played, and the last run (press it for its results). `adapters/re5/src/meta_menus.h` builds the three screens.
   - **ACHIEVEMENTS** (2026-12-10, the user's Achievements workshop https://claude.ai/artifact/NWFTUZG91zzd8Yzn3gWv5Z): its own row under STATISTICS ("N OF M", NEW after one is earned) opening tiles a tab each (LB/RB): CAREER (sixteen lifetime counts in five tiers, I and II bronze, III silver, IV gold, V platinum, each tier paying 100, 250, 500, 1,000 or 2,500 Credits, the next goal shown), FEATS (one run or arena; Hourglass Hunter counts maps: a BONUS TIME card finished on ten different ones), LADDER (the leaderboards: earned when the day or season closes, record boards at once, kept for good and counted each time), SECRETS (??? and a hint until earned), EVENTS (the holiday event's missions, Winter 2026 from 20 Dec to 6 Jan, each paying BOUNTY, all of them the WINTER 2026 title and badge; a missed event never comes back), CHARACTERS (five per character and a master title) and UNLOCKS (each character and outfit a challenge opens: OPEN, or how far along). Each tile is cast in its metal (bronze 10 points, silver 25, gold 50, platinum 100) and dark until earned; the strip under them says what it asks, its reward and how many players have it once ten count. One earned shows a card at the top for 4 s with the menu's sound, mid-fight too, then again on the stage clear (with ALMOST THERE, the nearest goal) and as a chip at the run's end. A pins up to three to your profile card (STATISTICS' ACHIEVEMENTS section), Y wears a title or badge only achievements give. The PC counts CAREER, FEATS, SECRETS and CHARACTERS (`configs/achievements.json`, `rm::achievements`, saved in the profile); the season server checks LADDER and EVENTS (`server/supabase/functions/_shared/achievements.ts`), and only those mark your name for other players: they alone count on the profile card others see and on an ACHIEVEMENTS board after SEASON and LIFETIME (your own total, STATISTICS', counts them all). The unlocked package lists them and earns none.
   - **DAILY FOR TWO** (0.3.9i, 2026-12-20, the Online: Next Moves workshop's D1 "pair"): ONLINE CO-OP's DAILY FOR TWO door (a row under RUN LENGTH until 0.4.0a) opens the lobby of today's daily for two at once. The day draws a second character (never the day's own), an outfit of the game's and perks for the partner's seat, the first map among those an online run starts on, and the length, at no Ascension; the solo daily's draw is unchanged. Each PC has one try a day, apart from the solo daily, and its own record on the DAILY RUN screen. Since 2026-12-24 (the Online leaderboards workshop) its run ranks on LEADERBOARDS' DAILY FOR TWO, the day's board for pairs (one try a pair, `runs.coop_day`), and on ONLINE.
   - **ONLINE CO-OP** (0.4.0a, the Online view workshop https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds, desk `online-view`, `doors_layout.h`, `online_lobby_run.h`; Steam invites from the Better join workshop https://claude.ai/artifact/7UfCpYkhniM568zURDoDYD, desk `better-join`, `online_invite.h`, `steam_invite.inc`): ways in only, as doors: the saved online run's banner (A continues, Y abandons), QUICK JOIN, BROWSE HOSTS and HOST big, DAILY FOR TWO and A FRIEND'S INVITE small, a test build's TEST BUILD and TESTS in a thin line. The run's settings are the host's tiles under the lobby's title (ARENA, LENGTH, ASCENSION up to the host's highest, RANKING, a test build's START AT), published as Steam lobby data; the guest's say THE HOST'S, and a change after the guest's READY takes it back and flashes CHANGED a » b for 5 s. HOST opens a public lobby, View (M) makes it FRIENDS ONLY (out of every search) while nobody has joined, RB invites either way. STARTING IN 5 once both are READY; REMOVE (RB, RB again within 4 s); each card shows the player's record (highest Ascension, runs, best arena); QUICK JOIN skips hosts above your Ascension; AGAIN TOGETHER (Y at an online run's end) sends both back to ONLINE CO-OP and the host's game opens a lobby only the partner's search finds. A friend's Steam invite (the mod's own LobbyInvite_t and GameLobbyJoinRequested_t callbacks; RE5's stock prompt off while Rogue invites can come) opens a box above the Rogue menu's main screen or ONLINE CO-OP (A JOIN, B NOT NOW: then 5 minutes on the A FRIEND'S INVITE door), a JOIN row on a solo arena's RUN card (it saves and leaves first) and only a note in an online run; Steam's JOIN GAME joins after 5 s and starts RE5 for a lobby.
   - **Voices** (0.3.9i, 2026-12-20, the Merchant and announcer workshop, after Mew's idea on the Discord): a Merchant speaks in the run's SHOP, the Back-Room Merchant and the online SHOP (a greeting, a buy, a refine, a sale, short of Naira, a goodbye), an announcer calls each arena's number, the combos of 10, 25, 50 and 100, the boss, the clear, an S or S+, the run won and the run over (not in style runs, which keep their own caller). The packs are in `configs/voices.json`, sold in the SHOP's VOICES tab: The Back-Room Courier and Tricell's PA from the start, The Stranger, The BSAA Quartermaster, The Arena Announcer and BSAA HQ for 150 Credits, The Merchant (RE4) for 250; since 0.3.9k The Duke (Resident Evil Village's) and The Merchant (RE4R) (the Resident Evil 4 remake's) for 150, from the user's own sound files on Rogue Desk's Voices view, and the Courier, The Stranger and The Arena Announcer turned off there (The Merchant (RE4) everyone's from the start meanwhile). `scripts/voices/make_voices.py` makes them with Kokoro-82M's own voices (no actor copied); `scripts/voices/re4_merchant.py` takes RE4's from the player's own Resident Evil 4 (2005). The game plays only the takes `configs/voices.json` lists, and skips what it has turned off: a pack (`"off": true`; a starter's names the one in its place, `"off": "stranger"`), a moment or a take (`"off_lines": ["combo", "greet/2"]`). MOD SETTINGS' SOUND tab sets each one's loudness.
   - **LEADERBOARDS** (0.3.4b; refined in 0.3.4h to the user's Leaderboards Refined canvas https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J): the online boards, one at a time: DAILY (today's, UTC), ONLINE (online runs for two), DAILY FOR TWO (today's, pairs only), SHORT, LONG, MARATHON and ENDLESS (solo runs), SPLIT SCREEN (two players on one PC), all by score, STYLE (by style points), one place a person with their best run (since 2026-12-24, the Online leaderboards workshop https://claude.ai/artifact/6nfPgj38P1dpLfbMhnbTUn: CO-OP split into ONLINE and SPLIT SCREEN; RT (C) picks a length on those two, ALL LENGTHS, SHORT, LONG, MARATHON or ENDLESS; an online record whose partner's never came shows at once with the partner named and becomes the pair's one row when it comes; one player in both seats is one row, BOTH SEATS; ONLINE CO-OP has a LEADERBOARDS door that opens on ONLINE; the same boards are on a web page, `/boards` on Rogue Launcher's server, `server/launcher/boards.mjs`, and on Rogue Desk's Boards tab; `board_view5`); LB and RB (Q and E) change the board, Y (F) the period (today, this week, all time), X (R) one character's runs. A table of everyone's best (the top ten and the places around yours: place, player with the Steam mark, score, arenas, time, kills, hits taken), the run under the cursor previewed (its bosses, hits, version, each arena's points) and your place (top percent, the points to the next place; R3 jumps to it). A opens a run: every arena beside your own best on that board, its perks and totals; LB and RB go through the board's runs, X hides your best, Y twice reports it. The run's end says where a run landed (its place, up from where you were, a new best, the players around you). Your finished runs go out from the menus (never in a match), one at a time, on a thread of their own with Windows' own HTTPS client (`adapters/re5/src/leaderboard_net.cpp`); on by default: the first time, a card above the Rogue menu offers your Steam name (read through the game's own Steam call) and says what is sent (your name, a random ID made on your PC, the mod version and the run: character, outfit, length, perks, each arena's score, time, kills and hits); runs go once you choose (keep the name, choose another, or send nothing). MOD SETTINGS has LEADERBOARDS ON/OFF and NAME (an on-screen keyboard; a real keyboard types into it). A run waits in the profile's outbox while you are offline; the unlocked package and runs with developer settings never post. Fair play (0.3.9d): an older save put back (a seal count kept outside the save) or a changed rule file (the 10 rule configs' hashes are made at build time, `rm/rule_files.h`) keeps a run off the boards, and START RUN's help says why; the server holds a run over the rules' ceilings or with the game's trainer marks for a look on Rogue Desk (Season > Fair play), and the game shows a card when a run is held, taken off or approved. The player file is `%LOCALAPPDATA%\RogueMercenaries\leaderboard.json` (its ID, the secret that proves the runs, the name). The service is `server/supabase` (its README). `core/runs/leaderboard.cpp`, `adapters/re5/src/board_menus.h` and `board_layout.h` hold the logic; `tests/test_leaderboard.cpp` and `tests/test_board_menus.cpp` check it, and `server/supabase/tests/receipt_from_core.json` is the record both the core's tests and the service's checks read.
   - **CREDITS**: the people whose work is in the mod: its makers (OsoLibertoso, MADE BY; MrPatriot, PORTRAITS: the skins' portraits, a `kind` in place of MADE BY) and the mod makers who let it include their work (`configs/credits.json`: `made_by`, `with_permission`), every costume and weapon mod it supports (from the content, a row per page: what it dresses or arms and by whom; press it to open its page), then the libraries, the fonts and the game (`thanks`). Only a Nexus Mods page, a modding forum thread or a GitHub page opens.
   - **WARDROBE** sits under PERKS. Use NAME CARD, GUNS, TAUNTS, VOICES & MUSIC and OUTFITS to change what you wear and hear. Preview a look on the lobby card, a teammate's HUD or a leaderboard row. Save up to three outfits. An owned item in SHOP opens its slot here.
   - **SHOP**: everything Credits buy, a tab each kind (GUNS, then the perks by slot: STYLE, SUPPLY, SUPPORT; LB and RB, or Q and E, change tabs), with your balance beside the title and each price; owned ones read OWNED, and one you can't afford yet says by how much. Perks can still be bought on PERKS too. Since 0.4.0c (the Credits Shop and Crate workshop, desk `shop`, `configs/crates.json`) the LOOKS tab after VOICES sells the Field Crate (5,000 Credits; OPEN 5 on X): looks only, a gun finish with its own pattern number and wear or a name look, in five rarities by the odds on its square; finishes wait in WARDROBE > GUNS (one worn per gun, a spare scraps for 1,250), and a Marathon win, a new CAREER tier and the week's first daily give a free one. LOOKS also sells six poses (7,500 or 10,000) and a Taunt Crate (7,500 Credits, 20 new taunts, no duplicates). Pick the pose for a stage clear in WARDROBE > TAUNTS. Every RE5 gun is in the pool; the M93R (150), stun rod (100), grenade launcher (350, its explosive rounds then turn up in the shop and rewards), rocket launcher (400, one rocket) and flamethrower (300) are bought here first (added 2026-11-04, not yet played), and since 2026-12-01 (your Loot Box Workshop picks) the Px4 (150), AK-74, Samurai Edge and SIG 556 (250 each), H&K PSG-1 (300), Dragunov SVD and Hydra (350 each), Jail Breaker (400), S&W M500 (450) and Gatling Gun (600) too. A locked gun never turns up in rewards, boxes or the shop; a character still starts with its own, and Heavy Metal's shops still sell his Gatling. The named and pack guns need no unlock. The flamethrower
     holds 100 fuel, which comes back by itself (2.5 a second once you stop firing for 1.5 s; there are no pumps here); held on
     an enemy it sets Majini burning (they die within seconds), keeps the Chainsaw Majini staggered, and burns the bigger
     ones and the dogs down more slowly. Its tank is only on your back while it is in your hands.
   - **The Rogue soundtracks** (2026-12-07, the user's Custom Soundtracks workshop: "We will make albums ... once you buy the album you can select it"): albums in `configs/music.json`, sold for Credits in the SHOP's MUSIC tab (the cover on the row, Y plays a 20-second taste of each song in turn) and switched on and off on the MUSIC screen (0.3.6f, the user's Music Menu answers: the View button, M on the keyboard, opens it from any Rogue screen, the run's SHOP and map, and MOD SETTINGS' MUSIC too): a cover each for MERCENARIES THEME, BATTLE THEMES, MERCENARIES REUNION (since 0.3.9l, with the Gold Edition's files: the Reunion theme in the arenas, Colors -Reunion Mix- in the menus, Dreamy Loops -Reunion Mix- in the shops, from the game's own files; on after the update until switched off) and every album, A switching one on or off (the last stays on) or buying a locked album, X a taste of each song, Y its songs; several on take turns at random, never one three times in a row (`rm::music::GroupTurns`). An album plays its songs everywhere: the arenas and boss arenas in the Mercenaries theme's place, the swap made only while that track is not playing (`adapters/re5/src/music.cpp`); a boss arena on an album with no boss song plays its battle songs. The menus play one album song at a time (the user's Music Overlaps answers, 2026-12-07: "One menu song throughout"): from a run's end through the stage screen, the Rogue menu and the title menu to the next run's first arena, through the mod's own player with the game's menu music faded under it, never restarting between menus; a shop song, a taste or the jukebox pauses it and it comes back where it was (`rm::music` menu turns, `mod.cpp`). MERCENARIES and BATTLE THEMES keep the game's own menu music. EVERYTHING mixes the albums' arena songs into the battle themes' turns. The MUSIC screen's Y is a jukebox for an owned album's songs (STATISTICS > MUSIC before 0.3.6f) (the mod's own player on an audio session of its own, the game's turned down under it: `music_player.cpp`, stb_vorbis). A card shows the album's cover, the song's name big, then from the album and by its composer for 4 s as an arena begins (the HUD's `nowplaying` module). The songs are the composer's masters converted by `python scripts/music_pack.py` (48 kHz stereo Ogg like the game's `.sngw`, evened to the battle themes' -19 LUFS) into `build/music/<album>/`; the masters (`core/music/`) are not in this repository. A closed beta's package has every album, a public one only an album marked `"public": true` (its composer said yes). The albums are made from folders: `core/music/<Album title>/` holds an album's songs (a song there plays wherever the album does; one in `arena/`, `boss/`, `menu/`, `shop/` or `character/<Name>/` there only: a character's songs join the arenas' turns in that character's runs, every costume of theirs; a song set to a map on Rogue Desk, `map:<id>`, plays there in place of the turns) and its cover picture; Rogue Desk's Albums page (`tools/bugdesk`) sets a song's places by hand (MENU, SHOP, BATTLE, BOSS, a character or a map, `"plays_from": "desk"`, kept by each sync) and puts `music.json` and the songs in the game; `music_pack.py` writes `configs/music.json` from them and keeps the composer, price, colour and loop points written there. The first album is Stanley Cooper's Goin' Rogue (2026-12-07; eleven songs since 0.3.9d: Open Fire (the menus), Comercial Break and Confort Shoppe (the shops), Patrols Reaper, Breaking In, Granade Burst Tech, Mutated Horizon, Chimerical Perfection (0.3.9d, added on the desk), Morpholical Ascense and Self-devouring Bio-Weapon, and Death Club Lazarus in Piers's runs); 0.3.6f's closed beta also has Resident Evil, Resident Evil 2 and Resident Evil 3: Nemesis, made on Rogue Desk, and 0.3.8b Resident Evil Code: Veronica X (twelve songs, The Opening in Claire's runs and Awesome Powers in Wesker's), and 0.3.9h's closed beta BLACKOUT PROTOCOL (six songs made on Rogue Desk, not public); the unlocked package owns them all. **Shop songs** (2026-12-07, the user's Shop Songs workshop): a song in an album's `shop/` folder plays in every shop (the run's SHOP and the ORGANIZE opened from it, the Back-Room Merchant and the pick he hands over, the online SHOP, and the Rogue menu's SHOP, where Y's taste takes over and the shop song comes back) through the mod's own player, while only the game's music fades out under it (the sound manager's BGM scale, `engine::SetMusicScale`): clicks, buys and voices stay. It carries on where the last visit left it, takes turns with the album's other shop songs at its end, starts from the top in a new run, and a line in the SHOP's header names it. An album without one, and MERCENARIES or BATTLE THEMES, leave the shops as they were (`rm::music::Pools::shop`, `ShopVisit`). Since 0.3.6f the shop song carries on onto the run's map, the "?" stops and their picks, and plays until the next arena loads; online through the vote and the wait for the partner (the run's safe zone, `rm::music::SafeZoneOf`).
   Every row of the main screen, the SHOP, STATISTICS, CREDITS and the run's results has its icon next to it. Since 0.3.3 every Rogue screen has its own look (Kijuju Heat: slanted umber panels, hazard stripes, titles in Anton over Barlow Condensed text, both shipped in `configs/fonts` under the SIL Open Font License, the icons as badges) and shows the game's own picture of every item (its item sheet, read from the player's game; the Samurai Edge, which has none there, gets one made from your M92F picture when the game runs: only the mod's own parts, a compensator and a star, come with the download).
   Esc goes back one screen; locked entries are red, like the game's own disabled rows. The main menu's **MOD SETTINGS** row opens the settings in tabs (2026-12-20; HUD, GAME, KEYS, SOUND, ONLINE, MODS, HELP: LB and RB, or a click on a name; since 0.3.9m, the Sound and keys workshop: SOUND sets MASTER, MUSIC VOLUME, EFFECTS, CHARACTER VOICES, AMBIENCE, MENU SOUNDS, STYLE VOICE and CUES, OFF or 1 to 10 under RE5's OPTIONS, the music dipping under the voices, and KEYS rebinds the mod's keys and combos, checked against each other and the player's own RE5 keys, `rm/sound_mix.h`, `rm/key_binds.h`): the fight's HUD (ROGUE, the mod's own health ring, ammo and enemy counter, or RE5, the game's) and its size, sniper aim behavior, where new guns go in the bag (GUNS GO TO, 2026-12-20: AUTO, the cells your hand reaches, the D-pad's 2, 4, 6 and 8 on a controller and 1 to 4 on a keyboard, by what you pressed last; CONTROLLER, KEYBOARD, or OFF, the game's first empty cell; the bag a run starts with is laid out the same way), the menus' text size, the arenas' music and the top right line (TOP RIGHT TEXT, 2026-12-06: ALWAYS; MENUS ONLY, the default, shows it on the title screen and the game's menus and takes it off while a character is on screen; HIDDEN; F7 and the Play menu row work whatever it says); those settings are saved under `%LOCALAPPDATA%\RogueMercenaries\menu_settings.json`.
3. Every run starts with one gun: the game's Mercenaries loadout is cut down to the weapon in your hands, its ammo and the knife when the first arena starts (for most costumes that is the pistol; Sheva keeps her VZ61); a skin with a gun of its own starts with the character's pistol in hand beside that gun instead, never with the gun of the costume it wears (Western Gunslinger Chris: his M92F and M29, not Safari Chris's M3), a skin's own handgun is its pistol (Agent Ada's Px4), and a skin that hands over its own rounds for that pistol starts with that count (Darkside Chronicles Leon's 50), and your Supply perks then add their items and weapons (a weapon arrives with a full magazine and is one of the run's guns like any other: its level and stats, upgrades, refines and the build's elements). A run never starts with two guns of one kind: a Supply perk's gun of the starting gun's kind takes its place, in your hands, rare, or epic when your build favours that kind (Sheva's VZ61 and Close Support's VZ61: her VZ61 becomes the rare one). A gun the build cannot use comes as a usable one of its kind, or not at all. Everything else comes from rewards and the shop, which can offer any gun of `configs/weapons.json`: during a run every stage loads all of their models along with yours (about 20 MB), and what you buy comes with you to the next stage. The game's grid has nine slots; the number keys 1 to 4 pick its first four cells. (`configs/loadouts.json` still holds the item catalog and an optional point-budget roll, off by default.)
   *Without the menu row:* press **F7** on the game's menus: the Rogue menu opens on the Play menu, at once or when you get there (since 2026-12-09; the old F7 window is left for developer mode, and for a game in Japanese, Chinese or Russian, whose Play menu has no Rogue row). Set `"direct_start": false` in `adapter.json` to go through the game's own setup screens yourself.
4. The run starts with the match. There is no clock and no score: the Mercenaries countdown, score and combo panels stay off screen for the whole run, and the game can no longer end the match by itself (the countdown is held underneath and its 150-kill limit is off), so the kill target decides the arena. In the clock's place the same big orange digits count the *enemies left*; the arena number is on the left and your Naira on the right, in the game's font. Since 0.2.6 a solo run also has a small **ARENA INTEL** panel in the top right corner: the time (against the arena's par time), kills, damage dealt (and per second), damage taken, Naira, keys, credits, the kill chain, in a boss arena the boss's health and phase, and the rating so far; the Naira and keys move from the top line into it (`"info_panel": false` in `adapter.json` turns it off). Since 0.3.2o the panel is a set of modules (the arena strip, the score line, the kills line, a rank badge shown only on a new rank, the boss bar, the Uroboros Virus meter, the special rings, the gun's card, messages), each placed, sized and switched on or off by `configs/hud.json` (made on the page "HUD Builder"). Since 0.3.3 they wear the menus' look. Since 0.2.7 every arena plays another of the game's battle tracks (the `b_bgm` streams, the Gold Edition's too) in place of the Mercenaries theme, which comes round once in each round of them; the swap is made between matches, once the last track has given way (`"music_rotation": false` keeps the theme), and the arena's time no longer runs while the game is paused. (`"merc_hud": true` in `adapter.json` shows the game's clock and score again, and the count moves into the label.) The mod spawns the arena's enemies itself (`configs/maps.json`: the spawn points and enemy types each stage uses in the original game): the game's own waves stay off for the whole run, up to 12 enemies are alive at once, and the arena ends when exactly its kill target has died, however they died. Enemies are spawned the way the game's own Mercenaries spawns them (weapons, plagas and looks as surveyed per stage) and already know where you are, so they come for you from the start. Enemies get harder as the run goes on: the first arena has only Majini with bare hands or small blades, at most 6 at once and no special enemies; later arenas add axes, torches, bows and handguns, then dynamite, stun rods, shotguns and the big special enemies (a Licker, the Executioner), and the hardest routes machine guns, rocket launchers, gatlings and the chainsaw, up to 12 at once (`economy.json` `enemy_threat`; the arena line in `adapter.log` names its level). Each stage's special enemies join once a quarter of the arena is dead: one at a time from threat level 3, one more at level 4. From the second arena on, each arena also brings *guests*: enemies of another stage, planned when the run starts (`economy.json` `run_rosters`): one more kind of Majini (two from threat level 3) and, from level 3, another stage's special enemy, never more than five kinds in one arena (six at level 3, seven at level 4), and preferably kinds you have not met yet on the way there. A Reaper comes once an arena at most (`enemy_threat` `max_per_arena`). Only those load with the stage. NEXT ROUTE says where they come from when the help line has room, and the arena's name on screen is followed by "WITH ENEMIES FROM ...". **Dogs** (the Adjule, 800 health; in no Mercenaries stage) run with the Majini of The Bridge and the Ship Deck from threat level 2, come to every arena as guests from level 3, and are picked one and a half times as often at level 3 and two and a half times at level 4, at most 3 of them alive at once (4 with two players; `enemy_threat` `class_weight_by_level`, `run_rosters` `always_from_level`, their roster entries' `max_alive`). The first enemies come 3 s after an arena starts. Since 0.2.71 the fat Majini (uEm13), the tribal big Majini (uEm24), the Gatling Majini (uEm23) and the megaphone Majini (uEm21) spawn with their health from the game's own Mercenaries set data (`economy.json` `enemy_health`), not a Majini's 1000. (`"director": false` in `adapter.json` brings back the game's own waves.) From the third arena on, at threat level 3 or more, about one arena in three has a big one **break in**: once half of its enemies are dead, a heavyweight from another stage (the Chainsaw Majini, the Executioner Majini, the Hooded Executioner, the Gatling Majini or the Big Man Majini) arrives under a banner, `CHAINSAW MAJINI BREAKS IN`, with its champion's health; it is one of the arena's kills (`economy.json` `break_ins`; solo and split screen). From the second arena on, some forks of NEXT ROUTE offer a **champion fight** ("Champion fight, the ..."): the stage's heavyweight alone with its boss bar, calling in four Majini at two thirds and one third of its health; it pays half again as much and opens no boss (`champions` `route_chance`; never two in a row, never where a boss is).
   **The ladder** (`economy.json` `ladder`): the first run is 4 arenas and ends on the Uroboros. Beat him and the next short run ends on a choice in the last NEXT ROUTE: the Uroboros again, U-8 or Popokarimu. Beat U-8 or Popokarimu and the 8-arena run opens: arena 4 is the 4-arena run's boss (your pick), arena 8 Uroboros Mkono, then Uroboros Mkono, Uroboros Aheri or Jill (at 1.3 times their health). Beat Aheri or Jill and the 12-arena run opens: bosses on arenas 4, 8 and 12, the last Uroboros Wesker on the Volcano (at 1.5 times his health). A 12-arena run that took the alternate boss on arena 4 and on arena 8 goes on to a 13th arena against Midnight Wesker; otherwise it ends on arena 12 (the user, 2026-11-08: "you get 1 on 4 one on 8 and one on 12, except if you take both alternate routes, then you get 13th stage"). Each boss has its own length's health wherever it is fought. **Endless** (RUN LENGTH's last row) opens once you beat an 8-arena run: no last arena, the run ends when you fall; a boss every 4 arenas, the bosses of the run lengths you have opened in turn (the 4-arena run's choices, the 8's, the 12's, then Midnight Wesker once you have won the 13th arena), 25 percent more health each time round; past the 13th arena (0.3.6) each boss arena draws its bosses at random among every one you have opened, three to choose from at arena 16, two at 20, then one (`scramble_after`, `scramble_choices`), each with its own length's health; a boss whose health would pass the game's 32767 has 32767 and takes your damage divided by how far past it was (`ladder.boss_hp_cap`), so its scaling keeps counting; rewards and refines come as in a 12-arena run, and a boss beaten there counts for what it unlocks, not for the ladder (`economy.json` `ladder.endless`). The boss names are the game's own (its Library: Uroboros Mkono is the flamethrower room's, Uroboros Aheri Excella's on the ship; before 2026-11-19 the mod had them the other way round and called U-8 a giant Uroboros). From the fifth arena on every arena brings 2 more enemies, hits 8 percent harder and takes 5 percent more to kill than the one before. RUN RESULTS says what a boss win opened. Your profile keeps which bosses you beat (`stats.bosses_beaten`).

   **Nightmares** (0.3.9d, 2026-12-17, the user's Boss Alternative workshop https://claude.ai/artifact/6J56GRnUe4pR9QsgNJAEgo: "you only get 2 options 1 is simple boss ... or the elite variant"; `economy.json` `nightmare`, `rm/nightmare.h`): every boss arena offers two different bosses of its length, each as likely, on two posters at the route screen (picture, what it does, pays and leads to; Y shows the full run map). Once that arena has been won (a hard boss beaten counts), one of the two is the **NIGHTMARE** (a red skull node on the run map): Jill with a violet clone (75% of her health and hits; both must fall, the one left 35% faster), two Popokarimu (the second at 60%), U-8 with Lickers that drop in two at a time, 40 s after it comes and 40 s after each pair fell (a line warns 5 s before; they drop ammo, their pounce never finishes you, and any still out drop dead with U-8; the Nightmare U-8 rework workshop, 2026-12-28), Aheri with armed Majini on the deck (each death half a shop bundle of ammo), Uroboros Wesker transformed from the start, up once more and enraged every 30 s; the Uroboros and Uroboros Mkono get a mutator (Swift, Burning, Vampiric, Escort, Last Stand, Hunter). Arena 4's Nightmare opens 8-arena runs, arena 8's 12-arena runs; arena 12 offers Uroboros Wesker as himself and as his Nightmare. A Nightmare beaten pays an Epic-or-better reward, Naira x1.5, a key and a pick of three run-only perks (on the run's last arena the run's Credits x1.5 instead), and each has an achievement (Sweet Dreams for all seven, the title Nightmare Hunter). Endless: the same two every 4 arenas, a mutator more past 13, the Nightmare alone from 24. The daily draws the same for everyone. El Gigante (Project Bingo) is in arena 8's draw, simple only. `adapter.json` `"test_nightmare_u8": true` makes U-8 arena 4's Nightmare whatever was beaten. Solo and split screen, and since 0.3.9n online runs with bosses too (the Online: the same run as solo workshop's o-nightmare: the second boss, the crew and the mutators on both PCs, banked on each); a run saved before 0.3.9d keeps its map and bosses.

   **Ascension** (0.3.6f, the user's Ascension Workshop, 2026-12-07: "yeah make it 15"; `economy.json` `ascension`, `core/runs/ascension.cpp`): beating Uroboros Wesker opens level 1, picked on RUN LENGTH's top row (OFF to the highest open); a 12-arena run won at the highest level opens the next, and each character keeps the highest level it won (A<n> on its CHARACTERS tile). Each level adds one debuff to those below it: Thin wallet, Short on herbs, Elites from the start, Dear shop, Hard hitters, Crowded, Slim pickings, Higher threat, Thick hides, Enraged bosses (30% more health, 4 of the last arena's enemies called in at 66% and 33%), Cursed start (leave or die before clearing an arena and the next Ascension run has the same curse), Marked arenas, Swift (regular enemies 15% faster), Rusty locks, Empty start. A level pays 10% more Credits; the leaderboards rank score x (1 + 0.1 level) with an ASC column (`board_view2`). Online co-op plays at the host's level; daily and style runs have none. The unlocked package has all 15 open.

   The red marks beside **PHASES LEFT** under a boss or champion's health bar include the current phase.
   A three-phase fight starts with three red marks. One goes dark each time the next phase starts.

   **Boss music** (since 0.3.3c): a boss's arena plays the track the campaign plays for that boss, from the stage's own music table (the
   Uroboros and Uroboros Mkono `s_bgm001`, Popokarimu `s_bgm004`, U-8 `s_bgm013`, Jill `s_bgm014`, Uroboros Aheri `s_bgm016`,
   Wesker `s_bgm017`, Uroboros Wesker `s_bgm018`; `maps.json` boss `music`); the other arenas keep the battle tracks' turns.
   Only a 2-channel track can take the Mercenaries theme's place: `s_bgm001`, `s_bgm016`, `s_bgm017` and `s_bgm018` are
   6-channel, and in 0.3.3c they crashed the game as their arena began (fixed 2026-12-01), so Uroboros, Uroboros Mkono,
   Uroboros Aheri, Wesker and Uroboros Wesker play the battle tracks' turns; Popokarimu, U-8 and Jill keep their own.
   **The bosses**: the Uroboros (Furnace Facility) and U-8 (Experimental Facility) as before; Popokarimu, the flier of the Mining Area (12000 health, it walks, flies, dives and strikes); Jill in her battle suit in the Monarch Room (15000 since 0.2.6: she dashes, rolls and fires her SMGs from any distance and in faster bursts, kicks, sweeps and slides at you up close, sweeps her fire at range, only an explosion makes her flinch, she rolls aside when you hold your aim on her, and she comes down from the balcony when you are below); Wesker in the Hangar (8500): he shrugs off most shots and is open while he winds up an attack; his knife-hand grab, an instant kill in the story, becomes a kick in a run. Since 0.2.6 he has two second winds: at zero health he kneels as if beaten, then gets up with his health back and calls in Majini, two Executioners and a Chainsaw Majini; the second time two Executioners and an Uroboros Mkono; the third time he staggers instead of dying (his death is a story scene). Uroboros Wesker on the Volcano (8000 health; 9000 until 0.3.0d): his whole body takes gunfire in a run (in the story only his open core does), 60 percent of it outside the core (half before); he rages every minute and throws in his ground slam and javelins; his arm dance, whose hit flung players off the platform, is cut the moment he begins it (`"arm_dance": 0` in his maps.json tuning); at zero health he reels at his core and takes his second form with his health back, the drill grab, Tornado and the rest of his moves (his drill grab takes a third of your health, never your last point); at zero again he reels in his last fall. Uroboros Mkono in the Uroboros Research Facility (10000): it waits in its room where the story sets it (the HUD says FIND UROBOROS MKONO) and comes out once you are within 15 m (or after 90 s); it walks, runs, beats you down, punches and grabs; in the story its health refills every moment, in a run gunfire wears it down (80 a pistol hit, 200 on a weak spot) and at zero it dies with its own death. The grabs of both Uroboros end in a kill if you do not break free: in a run you are let go after 4 s (Chris's Iron Grip lets go at once). Every boss falls for 3 s before the arena's screens.
   The last arena is a boss: the Uroboros in the Furnace Facility, U-8 in the Experimental Facility or Popokarimu in the Mining Area, alone, with its health in the big digits (in percent) and its name under them; it dies to gunfire (the Uroboros' glowing weak spots take more; 15000 health, its own) and the run is complete. U-8 comes 8 s after the arena begins, counted down on screen. The Uroboros is where the story puts it: the HUD says FIND UROBOROS, it appears when you walk into its room (or after 2 minutes), roars, and fights with its own moves: both slams, near and far grabs, running at you, staggering when you hit its arms and head. If you leave its room and it loses sight of you, it goes under the floor and comes up closer. Campaign areas always start you at the same spot (the game would pick one of the area's entrances at random).
   **Supply crates** (2026-12-10, the user's Ammo on Bosses workshop: "A way to get ammo, like reloading a weapon when you have no ammo on bosses or something"; `economy.json` `supply_crates`, `adapters/re5/src/supply_crates.h`): run dry in a boss arena (every gun that takes rounds empty and none of their rounds in your case; the rocket launcher, the knife and the longbow don't count, and a gun with infinite ammo means you're never dry) and 2 s later a supply crate drops at one of the map's free chest spots a walk away (6 to 30 m where the map has one): a time statue, marked on your screen in gold with its distance (SUPPLY 14 M), an arrow at the edge when it is behind you. Nothing else tells you that you're dry. Break it up close (the knife does) and stand still for 3 s while the SUPPLY bar fills: you get rounds for one of the guns you carry, drawn at random, by its class (10 handgun, 30 SMG, 20 machine gun, 4 shells, 3 rifle, 2 magnum, 1 launcher round). A crate needs a free cell in your case (dry with a full case: none comes); rounds that no longer fit when you take it go to the run's storage, and the toast says so. A step away, a hit or going down cancels it, you get nothing, and the crate stands again where it was; broken from afar (a shot), it stands again too. One crate each at a time, another whenever you run dry again. Sheva's Scavenger takes one in half the time. **Supply Line**, a rare perk only a "?" stop gives, brings the crates to every arena. Solo and split screen (each player's own crate on their half; only its owner can take it, a partner breaking it puts it back); online since 2026-12-19, each PC its own player's (the partner sees it in blue with its owner's name). **A boss arena's crate** (0.4.0b, the Better Resupply on Bosses workshop https://claude.ai/artifact/77NqmqfxHk2GfK2FTcGbEo, MrPatriot's suggestion; `supply_crates.boss`): in bosses, Nightmares, champion fights, Endless's bosses and the finale it comes once you are running low (what your guns and case hold is worth less than a quarter of a crate), drops at the free chest spot 6 to 20 m from you that is farthest from the boss, and holds a handgun stack's worth for the gun drawn (50 handgun, 100 SMG or machine gun, 20 shells, 17 rifle, 5 magnum, 3 launcher rounds); Sheva's Scavenger crates hold 1.5 times. Supply Line's crates in normal arenas keep the amounts above.
   Arenas are also campaign areas (Kijuju's streets and slums, the marsh village, the port, caves and ruins, the facility, the freighter, Spencer's mansion, Desperate Escape's last platform; the volcano is Uroboros Wesker's, the Uroboros Research Facility Uroboros Mkono's; each with the game's own area name, from its save screen, and "(Campaign)" where a Mercenaries stage has the same name): the area loads in place of a Mercenaries stage, starting where the story enters it but without its cutscenes or story enemies, and the director spawns a similar stage's Mercenaries enemies at the area's own AI waypoints around you. The story's camera zones are off in a run, so no scripted camera takes the view from you. `"campaign_arenas": false` keeps runs on the Mercenaries stages.

   **Map pack 1, Desperate Escape** (0.3.9c, 2026-12-15, from MrPatriot's and Mew's suggestions on the Discord, thank you both; the New Maps and Arenas workshop https://claude.ai/artifact/RcnVdm2V4EWnLNV52kntPn): four fights of the DLC as arenas of their own, the Loading Yard and the Burning Yard (s702), The Gorge and the Floodlight Yard (s703), solo, split screen and online. Each is one yard of a long area: a `maps.json` entry of its own (key 712-715, `loads` the stage it loads, `area` its bounds), written by `scripts/yard_maps.py`. A player who leaves the yard has three seconds to turn round (LEAVING THE YARD, BACK IN 3 and a bar) or is put back where they last stood in it. The usual mix of enemies fights there, no rocket turrets. THE BUTCHER is at home at the Floodlight Yard (`home_of`; `economy.json` `champions.home_chance`): a fork with that map offers him there more often than another fork its champion.

   **Map pack 2, Lost in Nightmares** (0.3.9c, 2026-12-15, the same workshop): the **Estate Hall** (key 716: the mansion's great hall alone, both floors and its stairs, the doors shut; `loads` s700, and Spencer Mansion keeps the whole house) and **The Sewers** (s705, the level of the spiked presses, which are out of the way). The usual mix of enemies, and in offline runs Lost in Nightmares' own Executioner with the anchor, at home in The Sewers (THE HANGMAN, `home_of`). **His grab** can be got out of: press A (F on the keyboard) again and again while he holds you (BREAK FREE and a bar; `economy.json` `anchor_grab`: 12 presses, about 2.5 to 4 seconds by difficulty) and he is thrown off for half of your full health, never your last point; too slow and he kills, as the game has it. A partner can still free you. Solo and split screen; online has no such Executioner yet.

   **Map pack 3, the marsh and the oil field** (2026-12-17, from MrPatriot's suggestions on the Discord, thank you; the Map Pack 3 workshop https://claude.ai/artifact/NgbGyLSUNxSenRNCJAcNaB): four places of Chapter 3 as arenas of their own, solo, split screen and online. The **Stilt Village** (key 212) and the **Palisade Village** (key 213) are two of the marsh's hut villages (both `loads` s200, each with its own edge), the **Oil Refinery** (s207) and the **Oil Field Dock** (s209) are whole stages. In the Stilt Village about one Majini in three starts in the water and climbs up (`maps.json` `water`: its places, its classes, its share), never a dog; where two of them in one arena cannot find the way up, the rest of that arena comes on foot (online they already stand in the water: the game's own message to the other PC has no word for crouching under it). The Refinery's burning pipes stay cold and its way through open, and only nine enemies fight there at once, with two players too (`narrow`; a big one breaking in comes on top); the Dock's gate is open from the start, so it is one arena. The story's own guests (Josh, Irving) stay out of every run. THE GIANT is at home in the Palisade Village, THE WOODSMAN at the Refinery, THE BRUTE with his dogs at the Dock. The two villages can come in fog, the other two at night.

   **Fan-made maps** (2026-12-15, built but held back: off in every package until you name the version that brings them, the same workshop: "each one its own arena beside the stage it replaces, spawn points from its own files"): a Nexus map made over a Mercenaries stage (its file is `s400.arc` to `s407.arc`), put as it was downloaded into `mods\Maps`, is an arena of its own in offline runs; the stage it was made over stays as it is. When the game starts, `core/encounters/fan_maps.cpp` reads its walk mesh and what its maker placed: the maker's own enemy places become spawn points, the floor near them the rest, with chests; its enemies are those of the Mercenaries stage whose Majini the maker used. The game reads the maker's file only while an arena plays there, and reads a stage again when two maps in a row share its name (`stage_files.h`). Seven downloads (eight maps) are known by name (`economy.json` `fan_maps`): The Alleyway (1072), RE4 Castle (1105), RE4 Village by Day (1067), Spencers Garden (1146), Raccoon City Cemetery (1063), RE4 Cabin (1224) and the two of Night Terror (765); any other plays under its own name. The RE4 ones are Los Iluminados' home with Project Bingo. The maker is named as the arena starts, at the run's end and in CREDITS; nothing of theirs is in the package. Without the 4GB Patch only the lighter ones fit (The Alleyway, RE4 Castle and Night Terror Town of these); MOD SETTINGS' FAN MAPS line says which were found and which wait for it. Never online, in a daily run or a style run. Of what its maker left lying there a map keeps at most 12 grenades and 14 herbs, spread over it, and its hourglasses; no ammo, no sprays, no guns (2026-12-16, the user's Things I've Noticed workshop; `fan_maps.floor_items`, `floor_pickups.h`). The menus show a picture of each known map (`configs/fan_maps`, our own renders) with its maker's name in the corner, and for any other its floor plan, drawn from its own walk mesh (`floor_plan.h`).

   **No guns on the maps** (2026-12-16, the user: "there should be no weapons on maps"): in a run no map has a gun or a launcher lying on its floor or in its crates, the game's own Ship Deck (three rocket launchers and a grenade launcher) included, online too. Ammo, herbs and grenades of the game's own maps stay, and so does what crates and enemies drop. The game's own Mercenaries, outside a run, is as it was.

   **Night and fog** (0.3.9c, 2026-12-15, the New Maps and Arenas workshop: "the same Village at night, the Port in fog"; `economy.json` `map_looks`): an arena under an open sky is now and then fought at night or in thick fog (2 in 5 of those maps: Public Assembly, Village, the Checkpoint, The Bridge, Shanty Town, The Port, the campaign's Village and Drilling Facilities; fog on the Ship Decks, the Prison and map pack 3's two villages too, night on its Oil Refinery and Oil Field Dock). Only the light and the fog change; the enemies, the rewards and the map's turn in the run stay. The run map shows a **NIGHT** or **FOG** tag on its picture and the route's line says it. Solo, split screen and online (the host's run names it, both PCs show it); a daily run's are the same for everyone. Boss arenas and "?" stops keep their own light. The mod changes what the game's own light areas hand each view (`adapters/re5/src/scene_look.cpp`), so no file of the game is touched. Since 0.3.9f (2026-12-18, desk visibility-during-night, the user: "night mode for maps would work 100 times better if you just changed the skybox by the one in the night terror mod or in the Desperate Escape DLC") a night arena has Desperate Escape's night sky: its dark storm clouds are drawn in memory over each of the map's own sky pictures, with the map's horizon (roofs, trees, sea) darkened under them, read from the player's own `s702.arc` (`configs/look_skies.json`: 25 sky pictures on the 10 night maps; `adapters/re5/src/night_sky.cpp`; nothing of Capcom's ships, and a game without that archive keeps each map's own sky), given back as the look goes. The night is lighter too: light 0.7 (was 0.5), no floor under the shade's darkness, more colour, and a thin blue fog from 5 m to 120 m (at most 0.45).
5. When the target is reached the world pauses and the mod's own screens appear in the game's menu font (no overlay):
   - **ARENA N CLEARED** plays the arena's end (since 2026-12-01): the time, kills, best chain, hits taken, Naira and Credits counting up, the score adding up from its kill points and its Untouched, Quick and Finisher bonuses, and the rank bar filling through C, B, A, S and S+ to the rank it gave (a death keeps it at C); **Enter** skips it, then continues;
   - **CHOOSE A REWARD** lists the offers (items go straight into your inventory; if nothing fits you get the item's value in Naira); a reroll row appears when you hold a token. Since 2026-12-01 the arena's rank sets a floor (economy.json `rewards.rank`): after an S+ one choice is Epic or better (Legendary one time in three) and no gun or Naira is Common, after an S one is Rare or better, after an A one Uncommon or better; after a B or a C none is Legendary. Online, where the rewards reaching you are items and Naira, the floor and the caps work on the Naira. The title says what the rank gave (`CHOOSE A REWARD   S+: ONE EPIC OR BETTER`);
   - **SHOP** lists heal, a reward reroll (a token for the reward choice after an arena; not in the shop before the run's last arena, which has no reward after it), an upgrade for a weapon you hold (its help says what its level adds now and after), a weapon you don't have yet, and items (grenades, sprays, green, red and mixed herbs, ammo bundles) with their prices, coloured by rarity; bought weapons and items go straight into your inventory (a purchase that does not fit is refunded). **NEW STOCK** draws every offer again, a fresh weapon upgrade among them, for 1,500 Naira, 1,000 more each time at the same shop (Clubbin' Sheva's free one comes first). **ORGANIZE INVENTORY** opens the game's own Organize/Buy screen with the run in it: your nine cells as the first grid, under your character's name (the second grid, a partner's, stays empty), your Naira as the game's money (one for one) and the run's storage. Move, combine and sell items (a sale pays half the SHOP's price in Naira); what you put in the storage leaves your grid, so its cell is free for a purchase. Buying and the game's own upgrades stay in the SHOP: during a run the screen's cursor skips **Buy** and an **Upgrade** goes back to the grid. **Esc** then **Enter** ("A punto") returns to the SHOP. Your campaign save is not changed: its data is copied before the screen opens and written back when it closes. Where the screen cannot load, the row shows the mod's own nine cells instead (pick one, then another, to swap them; `"native_item_box": false` in `adapter.json` always uses them). The layout is kept on the next stage. The Px4 and the Samurai Edge, guns the campaign never stocks, have their pictures there too (the Samurai Edge shows the M92F's, its base gun). The last row leaves;
   - **NEXT ROUTE** lists the arenas the run map leads to next (before the last one: the bosses, e.g. `UROBOROS   BOSS`), with their tier (tier 2 in amber, tier 3 in red); the line below names the route (enemy count, rewards, a curse when it carries one) and the arenas that choice leads on to, so a pick also decides what can follow. The pick ends the match, skips the game's results screen and restarts in that arena with your inventory and health carried over (anything the new arena's grid has no room for waits in the storage of **ORGANIZE INVENTORY**, and the screen says so; a gun that went there stays named on the SHOP's top line and its ORGANIZE row until you open it, and a gun offered while your grid is full says `TO STORAGE`); the top line names the arena and route as it begins (set `"stage_per_arena": false` in `adapter.json` to stay on one map).
     No map comes twice on a run's map until every other that fits has come, and the last run's maps go to the back of the line (2026-12-15). A map of a new pack comes first until you have fought there once (one on each step of the map, so a run can pass by each), and carries a gold **NEW** tag there, and NEW MAP on its line, until your first win on it. A daily run's map is the same for everyone, so it keeps none of this; online the line is the host's and the tag each player's own.
   - **"?" stops** (2026-12-02, the user's Run Events Workshop answers): about one layer in four of the run map, from the second on, has a "?" in place of one of its arenas (never two layers in a row, never a boss's layer; the daily run's are the same for everyone; none in style runs; online runs have 16 of the 21 since 0.3.9i). Taking it shows a short scene over the map's picture and three choices, their chances in words (likely, maybe, a long shot) and their costs in Naira. It is that layer's stop: no arena, no score. A choice can give Naira, items, ammo, a pick (a better one, guns, a free refine, one of three run-only perks), a perk or a curse for the rest of the run, or change the next arena (more enemies paying double, a big one breaking in at its start (named as you choose: "The Executioner is coming."; before a boss arena it comes with the boss as an elite), an easier one, Sheva joining you, a supply drop, a bounty contract, the Quartermaster's Bet: no ammo drops in it, every round you keep paid at its clear, 40 Naira or, with no herbs either, 100); a fight turns the stop into its own arena on that map (a 90-second elite ambush, the map's champion; Chela's Dream, after the first boss: 60 seconds of Reapers in The Mines, three at once, five with two players); Wesker's Test puts your guns away for the next arena (the knife and a flash grenade every 15 seconds, its prize Wesker's Approval: a melee kill reloads the gun in your hands) or keeps you to handguns for 8,000 Naira, solo and split screen only. Irving's Loan lends 10,000 Naira (or 5,000) and wants 15,000 (or 7,500) back three arenas later: the shop after the third takes it before you buy anything; short of it, every Naira you have goes and his men break into your next two arenas (the run map's top line counts it down; he only comes when three arenas are sure to follow before the run's last, so his shop always comes; solo only). The Signal Flare (over the Missile Area's picture): light it and the stop is its own arena on the Missile Area with the flare burning in a gold ring at its centre: 45 seconds in the ring (either player's; the clock waits while nobody is in it) bring a chopper's crate, one pick of three: a refine of your best gun, Field Medkit (a quarter more max health for the run and a full heal the first time you are hurt) or a rare item; throw it and run, and the crate lands at a chest spot of your next arena with an elite standing guard, its pick after that arena's reward once someone breaks it open; keep it, and the Majini that come out in your next arena's first 5 seconds are blinded for 5 seconds; solo and split screen only. The Executioner's Promise (Public Assembly) is a fight with the map's Executioner: take the bet and his 12 men come at him (as many at once as the arena allows, the rest after them) while he cannot be hurt; when the last one falls so does his health, to one hit, and he pays 9,000 Naira and an Epic pick; go for him alone and nobody helps him but he has twice the health (45 Credits and a Legendary pick); slip away and he breaks into your next arena (with its boss if it is a boss's); solo and split screen only. The 21 stops and their numbers are in `configs/stops.json`. A stop's perks (`run_only` in perks.json) are never listed or sold: Blood Money, Last Breath, Clean Hands, Hot Streak, Thick Skin, Brawler, Executioner, Uroboros Strain, Black Card (a quarter off in the shop), Supply Line (rare: supply crates in every arena) and, since 0.3.8e, MrPatriot's Lazy Killer (kills up to 6 s apart keep the chain), The Merchant (selling pays three quarters of the shop's price), Dog Whisperer (x1.5 on dogs, Bui Kichwa and Kipepeo) and Unionized (x1.5 on bosses and champions); online only the last two; the Signal Flare's crate alone gives Field Medkit. Its curses come from deals and bad luck: Frailty (every 1,000 damage your guns deal costs half a percent of your health, down to a last sliver; it never kills you by itself), Dull Blades (one gun type deals 30 percent less), Empty Pockets (every 100 damage your guns deal costs 10 Naira, as long as you have any), Marked (a big one breaks into every arena) and Shaky Hands (no critical hits). Two players vote, as for NEXT ROUTE.
   Arrow keys move and **Enter** confirms. **Mod Settings → Menu Text** changes the size throughout the Rogue menus. The `native_match_ui` setting chooses the combat HUD. Every character's HUD (its health and weapon rings, the inventory, the scope, the map) is on the right of the screen, where the game puts everyone's but Sheva's costumes (and the characters that wear them: Krauser, Ada, Claire) (`hud_right`, on by default; split screen keeps the game's sides). Each arena places three **chests** (six for Jill's BSAA outfit) at the game's time-bonus statue locations. Shoot one or press the action key near it to collect Naira and a possible item or gun. The HUD shows what you received.
6. After the boss there is no reward to choose (nothing is left to use it on): **ARENA N CLEARED**'s **Enter** goes to a **RUN COMPLETE** screen with the credits you banked; leaving it ends the match. If you die instead, the game shows its own "Has muerto" and the mod answers its *Continue?* with No by itself (Yes would restart the stage as plain Mercenaries). Either way the game's Mercenaries results and its record save are skipped (quitting a run from the pause menu too), so a run never writes to the game's save, and the game goes back to its Play menu, where the mod menu opens by itself on the run's results: **RUN COMPLETE** or **RUN OVER** with your character's portrait, the arenas cleared (or where you fell), kills, time, Naira earned, the credits banked, a new best run, any character or skin the run unlocked, and each arena with its rating. **Enter** or **Esc** goes on to the mod's main screen; **STATISTICS → LAST RUN** shows them again until the game closes. Character perks (for example Chris's *Pocket Grenades*: a hand grenade every four kills) trigger during the arenas; a grant that does not fit shows "inventory full".
7. **Ways out of a stuck arena** (2026-12-09, the user's Smaller Improvements workshop):
   - The game's pause screen (START, Esc) has one more row under its own: **ROGUE: RUN** (END CO-OP's unused page, its labels lent for the row). It opens the **RUN card**, which **F7** opens too in an arena: **MOVE ME** puts you on the nearest spawn point with no enemy on it; **END THIS ARENA** opens after a minute with no kill (it counts down) and ends the arena with enemies standing: the kills pay, there is no clear bonus and no clear supplies, the rating is a C, and a boss arena ended this way leaves the boss not beaten; **SAVE AND LEAVE** leaves the match and keeps the run for CONTINUE RUN; **ABANDON RUN** (hold A for a second) ends the run, banking what it earned; **MAKE A BUG REPORT** writes the ZIP of MOD SETTINGS' row; **YOUR GUNS AND BONUSES** lists them. Online and outside an arena its rows are locked.
   - **STUCK?** When 90 s pass with enemies left and no kill, spawn or damage (2 minutes with a boss nobody hits), a card at the bottom offers the way out: hold **Y** (F) to be moved, hold **X** (R) to end the arena. It goes after 10 s or as soon as anything moves. Not online and not on style stages.
   - **Quits keep the run.** A quit or a crash keeps the run wherever it happens, from the first arena on and on every screen between two arenas: CONTINUE RUN goes back to that arena, or to the screen you left with the same offers. Only ABANDON RUN ends a run. Since 0.3.9d (fair play, desk `cheaters`) a fight left mid-arena (QUIT, RETRY, SAVE AND LEAVE, Alt+F4, the Task Manager) comes back with the health and ammo of the leave, no Untouched bonus, nothing from its start (a supply drop, a perk's gift) given twice, and the arena marked REDONE on the run's end and the boards; only a real crash (the mod's crash file or the game's fatal error) gives the fight back as it began.

While the menu is open the game receives no input. The mouse works too, and so do the arrow keys with Space.

About the Play menu row:
- it appears only with Latin-alphabet game languages; with Japanese, Chinese or Russian text use F7;
- point at it with the mouse and click, or reach it with the keyboard or a gamepad;
- set `"native_menu": false` in `adapter.json` to turn it off.

The mouse works on the mod's own screens (the mod menu, and the reward, SHOP, NEXT ROUTE and ORGANIZE screens in a run): pointing at a row moves the cursor there, a click chooses it, the right button goes back and the wheel scrolls a long list. While a screen is up in a match, the game gets no mouse (no camera turn, no shot under it).

### Two players (split screen)

New in 0.2.0-alpha.28, made playable for both players in alpha.29 and alpha.30, its menus per player in alpha.31 (ROADMAP M10; played with two controllers on 2026-11-18). The Play menu's **PLAYERS** row switches between 1 and **2, SPLIT SCREEN**; with two, **PLAYER 1** and **PLAYER 2** take the place of CHARACTERS: since 2026-12-09 either opens one CHARACTERS screen where both pick at once, each with their own pad (player 1's cursor orange, player 2's blue, each player's skins and READY on their own card under the tiles; with one controller X switches player), and **PERKS** asks which player first. An outfit that would share the other player's costume slot while one of them is a mod's is red there, with the reason: the slot is one file of the game. **START RUN** goes through the game's own split-screen mode, the match with player 1 on the top half and player 2 on the bottom. When two controllers are connected, the game's READY lobby is skipped: the controller that confirms **START RUN** becomes player 1, and the other becomes player 2. If the keyboard confirms it, the keyboard remains player 1 and a controller takes player 2. If the input is not identified, the mod falls back to XInput order. With fewer controllers the lobby appears as before (player 2 joins with **START** on their controller, both press **Ready**). Player 1 can use the keyboard.
- Each player is a seat of the run with their own character, skin build, perks, weapons, inventory, stats and health; Naira, keys, chests, the run map and route are shared. Hits, kills, damage and heals count for the player who made or took them.
- An arena has 2 times the enemies, 1.5 times as many alive at once (since 2026-12-20, split screen and online alike: the
  Fewer Enemies Online workshop, "a fifth fewer"; 2.5 and 1.8 from 2026-12-10, what the simulator says would match playing
  alone; 2 and 1.5 from 2026-12-01, 1.5 and 1.3 before), and a boss 1.6 times the health (`economy.json` `coop`). A narrow
  map (Oil Refinery) keeps its own cap at once.
- The pads come from the controller that confirms START RUN when the automatic lobby skip is used, or from the game's lobby (player 2's START, player 1's Ready, or the keyboard). Each skin special is on its player's own pad (LB with RB; Wesker's others with LB too), its rings on that player's half; the run's shared texts (arena, Naira, keys, notices such as PLAYER 2 IS DOWN) show once at the top, as in solo; each half has its own enemies-left count, under the game's counter.
- Dying (crawling) is not down: the other player can help them up the game's way. A player who dies is down: the game would end the match for both (and freeze the other player, their weapon rings and their inventory), the mod holds that back while the other player stands, who plays on as before. The fallen player lies there until the next arena, which they start with half their health; the run ends when both are down, and the game goes back to its Play menu with RUN OVER.
- **Online, while down** (0.3.9p, the Drone view workshop https://claude.ai/artifact/GyW3FZptj8p3McLpKxk5MP, desk `drone-view`, `drone_view.h`): a player down until the next arena watches from about 3 m behind and a little above the partner (the right stick or the mouse turns the camera round them, and it swings back 2 s after), or with Y (F) flies a drone over the arena (half a metre to 20 m up, stopping at walls and roofs; RT/LT or Space/Ctrl up and down, LB or Shift faster). A (E, a left click) pings the enemy in the middle, or the spot, once every 2 s: the partner sees a red mark with its distance for 5 s and hears the last-enemy cue. A strip at the bottom says WATCHING <NAME>, the enemies left and the buttons; the skill rings are hidden meanwhile. MOD SETTINGS > KEYS: SWITCH CAMERA, PING, DRONE UP, DRONE DOWN and DRONE FASTER. A new message (RMD1, protocol 26): both PCs need 0.3.9p. Split screen and solo keep the game's own camera. Since 0.4.0a (Discord "Spectator Mode is on Drugs", ec1cdba8) the drone's box is the online arena's own map plus both players (it took the last solo run's), its walls are the seen mesh's, not the walk mesh's invisible ones, and the mouse turns it a third as fast.
- A chest is the nearest player's. The enemies are shared evenly (since 0.2.6): each one the director spawns goes to the standing player who has fewer of them, the other's turn when even, at a spawn point near that player and not right next to the other, and starts out after that player. Before, a whole wave could come around one player while the other had none.
- Since 0.2.7 each player's rewards and SHOP leave out the guns, perks and items the other was offered, while anything else is left (the heal, the reroll and an upgrade of your own gun aside).
- Every character from a mod has its own name on the weapon rings, in the inventory and in ORGANIZE, in the game's style, while a run plays it: Leon and HUNK where the game says Chris, Ada, Krauser and Claire where it says Sheva (since 0.2.6 for Leon and Ada); Claire's Ultimate skins and Sherry where it says Jill, and Piers where it says Wesker (their pictures since 0.3.3b: the game draws those two names from its item picture sheet). Two players on one base character keep the game's name.
- Between arenas each player has their own screens at once (since 0.2.6): both halves use the overlay so player 1's and player 2's screens stay visible, including the inventory grid; each player uses their own controller (the keyboard works player 1's). A player who is done sees WAITING FOR PLAYER 2 (or 1). Without a controller for player 2 the screens take turns as before, in the top half. **NEXT ROUTE** is a vote: the same pick goes; different picks, one of the two at random, with a notice. **ORGANIZE INVENTORY** shows the mod's nine cells as a three-by-three grid for each player (the game's Organize/Buy screen in a split match is its two-panel co-op one): pick one, then another, to swap them, or send the picked one **TO THE STORAGE** or **SELL** it (half its SHOP price, to the shared Naira; a sold gun leaves that player's run). The storage is the run's, both players': its items are listed under the cells; pick one, then a cell, to take it into the grid (a gun keeps the rounds it went in with; a gun the player already holds stays there). The stage change carries each player's inventory and health. After a split-screen match the game comes back to its lobby; the mod skips it from the second arena on.
- Each player's flamethrower fires its element's recoloured stream, its hits and arcs theirs; each player's sniper scope is on their own pad (the right stick's click while aiming; a gun model scoped by one player is scoped for both while both hold it, the game keeping one record per model).
- **CONTINUE RUN** goes on with a two-player run too: the resume point saved between arenas keeps both players (the core's seats, player 2's carried inventory, health and costume). Continuing shows the game's lobby again (the pads are learned there), player 2 joins with START, both ready, and the arena that was left starts again with each player's items (since 2026-12-09 a run left between two arenas goes back to that screen instead, with the same offers).

### Charms

A charm is an item that takes a cell of your grid and works while you carry it. It comes with its perk
or skin when the run starts and has its own picture and name; drop or store it and its rule stops until you carry it
again. **Fidelity Card** (Clubbin' Sheva's Night Shopper): every third chest a weapon, rare or better. **Uroboros
Virus** (Wesker's Perfection): kill stacks, lost on a hit; at 30 Midnight Wesker becomes Uroboros (below). **Grapple
Gun** (Ada's): no grab holds her, and the special button flips her clear. Each stands for a treasure the run never hands
out, so the game shows the charm's picture (`configs/charms`) and name in its place while a run lasts, on every copy of
the game's item picture sheet that is loaded (the match's grid and ORGANIZE's can be different ones). The info panel
counts the Virus's stacks like ammo (`VIRUS 17 / 30`, its bar filling; `ready` when Midnight can transform), and the top
line does where the panel does not show (co-op, the panel off).

**Uroboros.** Midnight Wesker with the Virus at 30 stacks: hold LB and press L3 (C on the keyboard) and he turns into
Uroboros Wesker; his third ring counts the Virus until then and turns red once it is full. Since 0.3.3a turning spends the
Virus (no cooldown; no stacks while it lasts). Everyone else holds still for 4 s while the camera turns around him: he drops
to a knee (the boss Wesker's kneel), then he is the boss himself: his model becomes Uroboros Wesker's body (the boss's
own, `em8200`), the boss's tentacle mass (`em8c00`) grows from his shoulder, wraps him, rises and comes down, and where
it lands a blast throws everyone within 6 m (1500 each). For 25 s he takes no damage, does not even flinch, and breaks
out of every grab; his guns are out of sight. His buttons change with him, and the HUD shows them (the time left, each
move's name, button, key and recharge): hold LB and press **A** for the lash (the mass thrown ahead: everyone within 7.5 m
ahead of him, and anyone close, 1400), **X** for the javelin (speared 15 m ahead in a narrow line, 2100 to each as it
reaches them), **B** for the ground slam (the mass down on the floor: everyone within 6.5 m, 1680) or **Y** for the
tornado (the boss's own: the mass swept along the floor around him, five sweeps of 600 within 5 m, the last throwing
them); **RB** surges (the mass drags him 6 m where he aims, 600 to everyone on the way), **R3** erupts (the wrap and
burst again: 1500 within 6 m) and **L3** ends it early (each whole second that was left comes back as a stack); keys 1
to 4 for the four attacks, Q, X and C for the other three. Each has its own recharge (the lash none, the javelin 2 s,
the slam 3, the tornado 10, the surge 2, the eruption 8), counted from when its move ends. An attack started within
0.6 s of the last one's end is a chain: the second 15 percent more, the third 30, the fourth and on 50 (a surge keeps
the count); a press in the last half second of a move goes as it ends; every attack first turns him to where the camera
looks. Each plays the boss's own effects for that attack. A hit lands with weight: the enemies it reaches hold
their pose for a split second and his own swing stops for a shorter one, the controller rumbles, and a slam,
javelin or blast shows the hand grenade's explosion on the first ones it reached. The arm stays on his shoulder the
way the boss's does: seven of its joints follow his. In its last 2.2 s the mass folds in and he rises as himself,
still untouchable. The body and arm are the boss's files from the player's own game, loaded with the stages of a run
whose Midnight Wesker carries the Virus (online when either player is him: the other player sees him change and fight,
his copy dressed and moved by that machine); the body and arm play the boss's paired motions (each attack's pair read
from the boss's code). Without them in memory (the Virus picked up during the arena) he keeps his own body and his
attacks land without the mass. Its numbers are the charm's `transform` in `configs/perks.json`.

### The pouches

**Grenade Pouch**: hand grenades hit 50 percent harder and their blast reaches 2 m further (half its biggest hit).
**Flash Pouch**: a flash grenade also stuns the masked Majini near the ones it stuns, and each stun plays once more as it
ends. **Fire Pouch**: an incendiary grenade's hits burn like the Incendiary element. **Ammo Belt**: every ammo stack 50
percent larger, the arena's first stacks too (it used to be 20 percent, and only stacks made later grew).

### Style perks

The PERKS menu's first slot is the character's way of playing: one free trait each, and more to buy with Credits. Most
of the newer ones are a rule with a cost. Written 2026-11-04 and waiting for a playtest (all but the defaults).

| Character | Perk | What it does | Cost |
|---|---|---|---|
| Chris | B.S.A.A. Veteran | Clearing an arena restocks a first aid spray. | free, the default |
| Chris | Pocket Grenades | Every 4 kills put a hand grenade in your pocket. | 120 credits |
| Chris | Boulder Puncher | Melee hits deal two and a half times the damage, handguns 25 percent less. | 150 credits |
| Chris | Iron Grip | Throws off whatever grabs him at once (Majini, the big axe men, chainsaws, the Village's creature, the Uroboros; not the Wesker bosses' blows), but every heal is 25 percent smaller. | 200 credits |
| Sheva | Field Training | Each kill heals 2 percent of max health. | free, the default |
| Sheva | Flash Tactics | Every 3 kills hand you a flash grenade. | 120 credits |
| Sheva | Scavenger | A kill refills a third of the gun in her hands by a 30 percent chance, with a card for each refill since 0.3.9b (what she picks up stays what it is). With every gun empty and no rounds for any of them, rounds for the gun in her hands come by themselves: 10 handgun rounds after 6 s, 30 SMG rounds after 8 s, 20 machine gun rounds after 10 s, 4 shells after 12 s, 3 rifle rounds after 15 s, 2 magnum rounds after 18 s, 1 launcher round after 25 s. She takes supply crates twice as fast (1.5 s), and since 0.4.0b a boss arena's crate holds 1.5 times as much for her. | 150 credits |
| Sheva | Sharpshooter | Rifles hit 35 percent harder, rifle rounds stack twice as high. Machine guns 20 percent less. | 150 credits |
| Jill | Battle Instinct | 15 percent of hits are critical and deal double damage. | free, the default |
| Jill | Weapon Expert | Handguns hit 30 percent harder, handgun rounds stack twice as high. Shotguns 20 percent less. | 150 credits |
| Jill | Finisher | Shots deal 60 percent more to enemies under a third of their health, 10 percent less otherwise. | 150 credits |
| Albert | Perfection (epic) | Wesker. He carries the Uroboros Virus, a charm: while it is in his grid, every kill adds a stack, up to 30. Each stack gives 1 percent more damage, 0.7 percent less damage taken, 0.3 percent more critical chance and 0.5 percent more speed (at 30 what 10 gave before). A hit he takes clears them. Midnight Wesker at 30 becomes Uroboros (Charms). (It was Firestarter: every 5 kills an incendiary grenade.) | free, the default |
| Albert | Superior Being | Wesker. He takes 30 percent less damage, but heals are half as strong. | 200 credits |
| Albert | Predator | Wesker. Each kill within 5 seconds of the last adds 10 percent damage, up to 50. 85 percent health. | 180 credits |
| Josh | Squad Tactics | Every kill gives 100 extra Naira, and every 8 kills a hand grenade. His hand grenades are cluster grenades: four more grenades fly out of each blast and land 2.5 to 4 m around it one after another (since 0.3.3b; they went off where it stood before), each half the blast's biggest hit to the enemies within 2.5 m. They never hurt a player. | free, the default |
| Josh | Field Commander | Every arena clear hands him a hand grenade and a flash grenade. 20 percent fewer supplies. | 150 credits |
| Josh | Point Man | Machine guns hit 25 percent harder, their rounds stack 50 percent higher. No magnums offered. | 150 credits |
| Barry | Demolition Man | Every 5 kills hand you a grenade, and an arena clear two more. | free, the default |
| Barry | Magnum Specialist | Magnums hit 30 percent harder, magnum rounds stack twice as high. Machine guns 25 percent less. | 150 credits |
| Barry | Trap Setter | Every 4 kills hand him a proximity bomb. | 150 credits |
| Rebecca | Combat Medic | Each kill heals 2 percent of max health, an arena clear restocks a spray. | free, the default |
| Rebecca | Chemist | Green herbs she picks up become mixed herbs. Every heal is 20 percent smaller. | 180 credits |
| Rebecca | Steady Nerves | Rifles hit 30 percent harder, shotguns 20 percent less. | 120 credits |
| Excella | Executive Bonus | 800 extra Naira for every arena cleared. | free, the default |
| Excella | Hostile Takeover | Every melee kill pays 100 Naira, but guns deal 15 percent less. | 150 credits |
| Excella | Golden Parachute | Once per arena she survives a lethal hit with 25 percent health. 20 percent fewer supplies. | 200 credits |

### Skin builds

Every skin except Chris's and Sheva's BSAA outfits plays by its own rule. The first seven were checked in game;
the others are written and wait for a playtest (2026-11-03).

| Character | Skin | Build | What it does |
|---|---|---|---|
| Chris | Safari | Mine Layer | Grenades (hand, incendiary, flash) become proximity bombs wherever they come from: picked up, a chest, a reward, the shop (which lists the bomb) and perks; ammo and the rest stay. Bombs stack to 10 (each slot's own maximum is raised too), hit 50 percent harder, and enemies within 2.5 m of one a bomb hit take 60 percent of its biggest hit. A bomb every 8 of his kills; a bomb's kill is his (its Naira, its streak). His guns deal 25 percent less (kicks and the knife as they were); explosions (a hit by no character: bombs, grenades, barrels, rockets, dynamite) hurt him half. Health x1.25. |
| Chris | S.T.A.R.S. | Field Kit | A first aid spray on every arena clear. |
| Chris | Warrior | Brute Force | Only shotguns, handguns and magnums are offered; they hit 25 percent harder. |
| Chris | Heavy Metal | Heavy Gunner | Starts with the pistol only; every shop sells the Gatling gun for 10,000 Naira until he has it (no unlock); ammo stacks three times as high. |
| Sheva | Clubbin' | Night Shopper | 200 Naira more to start, Naira x1.2; one free NEW STOCK at every shop. Her Fidelity Card, a charm: while it is in her grid, every third chest she opens holds a weapon, rare or better. |
| Sheva | Tribal | Hunter | Starts with her longbow and 20 arrows (10 more per arena clear); arrows hit 50 percent harder; each kill heals 1.5 percent of her health. |
| Sheva | Business | Expense Account | Better rarities in rewards, shop and chests; SMGs hit 30 percent harder and upgrade without limit. |
| Sheva | Fairy Tale | Enchanted Arms | A legendary M3 that upgrades without limit. |
| Jill | BSAA | Locksmith | Opens every chest without a key; every arena places three more chests (six). |
| Jill | Battle Suit | Twin Fury | Four moves with her two SMGs (since 0.3.8e), each its own button and charge: Spin (LB+RB, Q; a pip every 5 kills, four for three full turns firing all around), Sweep (LB+R3, X; 20 s, a kill 1 s sooner), Slide (LB+L3, C; two charges, each back in 12 s, full every arena), Stream (LB+B, V; straight ahead, two of the Spin's pips). Hold LB first: A, B, RB and the stick clicks pressed without it are the game's as always. Bullets from the barrels, the enemies hit reel (no flash of the mod's), nothing stops a move or grabs her; on a boss each use takes up to a share of its health (Spin a fifth, Sweep and Stream a twelfth, Slide a sixteenth, since 0.3.9a); online the moves hit as a cone. |
| Josh | BSAA | Call for Backup | Special: Sheva joins as a computer partner for the rest of the arena, once every two arenas: the game's own partner, who follows you, fights, heals herself and revives you when you are bleeding out. Her kills count as yours, and ammo the game drops for her guns is yours: you pick it up as ammo for the gun in your hands. If Sheva is already out (the other Josh's call online, or a stop's radio partner), the call brings Jill (BSAA) beside whoever called instead (since 0.3.9o, the Two Joshes workshop, and really since 0.3.9p: 0.3.9o asked the game for Jill's costume 1, uPl02JillCos2, the Battle Suit no run loads; the Backup ring reads SHEVA, then SHEVA + JILL; online the host's refusals reach the guest's screen too, YOUR PARTNER'S BACKUP CAN'T COME); if nobody can come (not loaded, no free slot), the charge is kept: BACKUP CAN'T COME ... CHARGE KEPT. |
| Barry | S.T.A.R.S. | Old Reliable | An S and W M29 that upgrades without limit; health x1.5. |
| Rebecca | S.T.A.R.S. | Field Surgeon | Heals x1.3. A big heal (at least 60 percent of her health: a spray, a mixed herb) makes her untouchable for 4 s and 30 percent stronger for 12 s. |
| Excella | Dress | Ambition | Every melee kill raises one stat for the rest of the run, up to its cap: damage (to +90 percent), defence (to +63), health (to +90), critical chance (to +27), movement speed (to +54), healing (to +45) or Naira (to +20). Every stat is full after 54 melee kills on a short run, 142 on a long one and 249 on a marathon, so each gain is bigger on a shorter run. |
| Wesker | Midnight | Uroboros Speed | Hold LB: RB a dash, or a lunge at an enemy ahead (below); R3 the burst; L3 at 30 Virus Uroboros (Charms). Untouchable while they act. 70 percent of his health. |
| Wesker | S.T.A.R.S. | Iron Fist | Melee hits three times as hard. Only his own Samurai Edge, Lightning Hawk and Hydra can be bought or used. |
| Wesker | RE4 (mod) | Mastermind | Starts with a rare Lightning Hawk. Magnums hit 30 percent harder, melee twice as hard. Only his own Samurai Edge, Lightning Hawk and Hydra. |

**Unlocks.** Lifetime progress, kept in your profile. A character's first skin comes with the character.

| Character or skin | How it opens |
|---|---|
| Jill | Complete a run as Chris |
| Josh | Complete a run as Sheva |
| Barry | Kill 500 enemies in total |
| Rebecca | Clear 5 arenas without taking damage |
| Excella | Earn 1500 credits in total |
| Leon (needs his mod) | Beat Uroboros Mkono |
| Wesker | Secret: his two skins open with bosses of the ladder, and he with the first of them |
| Chris: Safari, Warrior | Complete 2, 5 runs as Chris |
| Chris: S.T.A.R.S. | Earn an S rating in 3 arenas |
| Chris: Heavy Metal | Kill 1500 enemies in total |
| Sheva: Clubbin', Fairy Tale | Complete 2, 5 runs as Sheva |
| Sheva: Tribal | Kill 250 enemies in total |
| Sheva: Business | Earn 750 credits in total |
| Sheva: Hound Wolf Squad (mod) | Clear 8 arenas in one run |
| Jill: Battle Suit | Complete a run as Jill |
| Jill: Classic (mod) | Beat U-8 |
| Excella: Experimenter (mod) | Complete 3 runs as Excella |
| Leon: Jacket (mod) | Complete 3 runs as Leon |
| Wesker: RE4 (mod) | Complete 3 runs as Wesker |
| Ada Wong (mod) | Beat Jill |
| Ada: Assignment, Red Dress (mod) | Complete 2, 4 runs as Ada |
| HUNK (mod) | Kill 1000 enemies in total |
| HUNK: Mr. Death (mod) | Complete 3 runs as HUNK |
| Claire Redfield (mod) | Complete 3 runs as Chris |
| Claire: Ultimate, Ultimate II (mod) | Complete 2, 4 runs as Claire |
| Jack Krauser (mod) | Beat Uroboros Aheri |
| Piers Nivans (mod) | Complete 5 runs as Chris |
| Sherry Birkin (mod) | Kill 1000 enemies in total |
| Sherry: Edonia, Monitor, Schoolgirl (mod) | Complete 2, 4, 6 runs as Sherry |
| Chris: Western Gunslinger, RE6 (mod) | Complete 4, 5 runs as Chris |
| Sheva: Defence Force, Ada: Damnation (mod) | With their character |

**Mod skins (optional).** Some skins wear a costume mod made by someone else, from its creator's page on Nexus Mods.
None of it comes with ROGUE MERCENARIES: every mod skin, and every character made only of mod skins, carries a MOD chip
on its picture; without the mod the game plays as always, and SKINS lists the skin in red,
saying whose mod it is; pressing it opens its MOD screen (since 0.2.71): OPEN ITS PAGE (get it there, and endorse it), OPEN ITS FOLDER (its
own folder in the mods folder, made for its download)
and CHECK AGAIN, with what is still missing; a skin or character still locked opens it too, so the mod is ready when it
opens. Put the download into `Resident Evil 5\RogueMercenaries\mods` as it is (a `.zip`, `.7z` or `.rar` in the mods
folder or a supported mod's drop folder is unpacked into a folder of its name with Windows' own `tar`, since 0.2.71),
or extract it yourself anywhere below `mods`; a costume
already installed into the game's `nativePC_MT` (a mod manager's install) is found too. Since 0.2.72 a `.zip` is unpacked by
the mod itself where Windows' `tar` is missing (Proton on a Steam Deck has none: `rm::ExtractZip`, each entry CRC-checked,
the archive refused whole for an entry leaving its folder; `.7z` and `.rar` still need `tar`), a same-named archive (`ARC\0`)
at another size is taken as another version of the mod when no file has the listed size and no other skin takes it, and
SKINS and CHARACTERS show a found mod's own picture while its skin or character is still locked. The skin can then be worn, with its
own build, and SKINS shows its portrait: since 2026-12-07 the package brings one for every costume mod's skin (in
`configs/portraits`, as `<skin id>.png`): MrPatriot's 512 square busts on transparency for 28 of them, the user's render
for Ada's Agent and a cut from its Nexus preview for Claire's Degeneration; a picture of that name in the mod's own folder
is shown first. The game keeps each as DXT5, as it does its own busts (256 KB of its memory each, not 1 MB). The mod's
files are read from that folder only while you wear its skin: nothing
in the game's own folders is changed, the original outfit keeps its look, and deleting the folder removes the mod.
Use this folder, not a mod manager: one that installs the mod into the game replaces the original outfit everywhere.

| Character | Skin | Mod (creator) | Build | What it does |
|---|---|---|---|---|
| Excella | Experimenter | [Excella the Experimenter](https://www.nexusmods.com/residentevil5goldedition/mods/387) (TheGrimrose) | Field Trials | Every arena all her guns carry one random element (the arena's name is followed by it). Every shop offers a refine, at half price. Health x0.8. |
| Jill | Classic | [Jill HDR Casual](https://www.nexusmods.com/residentevil5goldedition/mods/135) | Last Escape | RE3's two signatures. Her special is the **Perfect Dodge**: pressed as an enemy within 3 m swings at her, she dodges clear (untouchable, no reaction), everyone within 4.5 m freezes for 1.5 s and her next 3 shots crit; with no blow coming it is a plain dodge, every 4 s. She carries the **Reloading Tool**, a charm: every 8 kills it mixes two grenade launcher rounds, flame, acid and freeze in turn (the game's own rounds). Starts with the grenade launcher; handguns, shotguns and launchers are hers. Health x0.9. The mod comes in four variants (gear or not, gloves or not): keep the one you like in the mods folder (with several, the first by folder name is worn). |
| Sheva | Hound Wolf Squad | [Hound Wolf Squad Sheva](https://www.nexusmods.com/residentevil5goldedition/mods/1177) (Angeltitilxyz) | Scorched Earth | Starts with a pistol in hand (not her costume's M3) and a rare flamethrower, whose fuel comes back 50 percent faster. Her flamethrower and launchers are Incendiary; her other guns keep the element they rolled. Supplies x0.75. |

| Wesker | RE4 | [RE4 Wesker Reimagined](https://www.nexusmods.com/residentevil5goldedition/mods/1019) (izacky, kreed, Freyr95, Cixon64, DimensionalBoy, nealktorce) | Mastermind | RE4's Mercenaries Wesker: starts with a rare Lightning Hawk (his silenced magnum), magnums hit 30 percent harder and his melee twice as hard. It wears S.T.A.R.S. Wesker's slot (that outfit keeps its look), so only his own Samurai Edge, Lightning Hawk and Hydra are for him. Unzip all of it: his new voice lines too. |
| Ada | Damnation | [Ada Wong Damnation Inspired Outfit](https://www.nexusmods.com/residentevil5goldedition/mods/245) (IronSoul) | Femme Fatale | Melee hits twice as hard and a melee kill heals 5 percent; a pistol in hand. Health x0.85. Over Fairy Tale Sheva's slot, with her own voice lines (unzip all of it). |
| Chris | Western Gunslinger | [Chris Western Gunslinger](https://www.nexusmods.com/residentevil5goldedition/mods/148) (A Knight) | High Noon | A level 2 S and W M29 and 12 rounds; only handguns and magnums are his, and a headshot with one gives its round back. Over Safari Chris's slot (version 1.1.2 or 1.0). |
| Chris | RE6 | [Chris RE6 with other colors](https://www.nexusmods.com/residentevil5goldedition/mods/90) (Kalvin) | Alpha Team | An Uncommon SIG 556 and 60 rounds, machine guns 25 percent harder, a hand grenade every arena clear; handguns 20 percent less. Over S.T.A.R.S. Chris's slot. |
| Sheva | Defence Force | [Sheva African National Defence Force](https://www.nexusmods.com/residentevil5goldedition/mods/49) (KalvinCK) | Home Guard | An Uncommon AK-74 and 60 rounds, machine-gun rounds stack 50 percent higher; handguns 20 percent less. Over BSAA Sheva's slot: its file without camouflage. |

Only the costume file of a mod is used: the Excella mod's other files (her weapons, items, menus and music) are not.

**Ada Wong** (a character of her own, from the [Ada Bundle](https://www.nexusmods.com/residentevil5goldedition/mods/1091)
by Cond3mned, Kreed, Nealktorce, Yumiko, Freyr95 and Cixon). Unzip all of it (her voice lines and its Px4 file too).
She wears Sheva's Default, Clubbin and Tribal slots (those outfits stay Sheva's) and moves like Sheva. The mod's Px4
file is the game's Px4 (the same model, sounds and effects) with new hand movements for it: while she is played her
Px4 is held its way. The mod says its hair is off in two of the outfits. Without the mod CHARACTERS lists her
in red, and pressing her opens the mod's page; it has no preview, so since 0.2.72 the package brings her three pictures
(`configs/portraits`: Agent the user's render, Assignment and Red Dress MrPatriot's) and SKINS and CHARACTERS show them
once the mod is found; a picture
put in the mod's folder as `ada_agent.png`, `ada_assignment.png` or `ada_red_dress.png` (a square bust; transparency is
kept) is shown in its place. Her own perks: **Butterfly**
(her trait: shots deal 30 percent more to enemies under half their health), **Grapple Gun** (a charm: while it is in her
grid she slips every grab, and the special button flips her clear of the nearest enemy, staggering those she leaves for
350; a melee kill pays 1 supply; no heal penalty any more), **Double Agent** (10 more supplies an arena, 15 percent more
damage taken), **Assassin** (15 percent of hits critical for two and a half times, 85 percent health), and the
supply **Machine Pistol** (a VZ61 and 60 rounds; the longbow until 0.2.72). Her skins: **Agent** (Intel Network: her Px4, a free NEW STOCK and
better rarities in every shop, handguns 25 percent harder, Naira x0.85), **Assignment** (a rare MP5, machine guns
and rifles 25 percent harder, health x0.9) and **Red Dress** (Separate Ways: a rare PSG-1, rifles 40 percent harder,
a rifle headshot gives its round back; every pickup was ammo for the gun in hand until 0.3.0c, a rare longbow and bows
until 0.2.72).

**Leon S. Kennedy** (a character of his own, from [Leon Definitive Edition](https://www.nexusmods.com/residentevil5goldedition/mods/223)
by kreed and izacky). Unzip all of it, its *Main Files* too (his voice lines): without them he cannot be picked. He
wears Chris's two outfits' slots (the outfits themselves stay Chris's) and moves like Chris; without the mod CHARACTERS
lists him in red, and pressing him opens the mod's page. His own perks: **Roundhouse** (his trait: for 4 s after a melee
hit his shots deal 40 percent more), **Suplex** (melee hits twice as hard, every melee kill pays 1 supply, rifles 25
percent less), **Agent Training** (20 percent of hits critical for double damage, heals 25 percent smaller), and the
supply **Matilda** (an M93R and 30 rounds). His skins: **Darkside Chronicles** (Lucky Rookie: once per arena he survives
a lethal hit at 30 percent health, handguns 25 percent harder, health x0.85) and **Jacket** (Best Customer: every shop
has a refine at half price and a free NEW STOCK, better rarities, supplies x0.8).

**Skins round 1** (since 0.3.3b; the picks on the Skin Workshop): four more characters of their own, each
from its mod, each moving like the character whose costume slot it wears. Without the mod CHARACTERS lists them in red
and pressing one opens the mod's page; their SKINS pictures come once the mods have been looked at.

- **HUNK** ([HUNK RE2 Remake](https://www.nexusmods.com/residentevil5goldedition/mods/24) by Ricardo Somoza, over S.T.A.R.S. Chris; [Mr. Death and Lady Hunk](https://www.nexusmods.com/residentevil5goldedition/mods/616) by
  Ironsoul and others, its Mr. Death or its retexture over Warrior Chris, with its voice lines). Pistol: the M92F. Trait
  **Neck Snap**: a melee hit on an enemy (no boss) under half its health kills it; heals 25 percent smaller. Perks:
  **Sole Survivor** (once an arena a lethal hit leaves him at 10 percent; Naira x0.8), **Umbrella Cleaner** (a hand grenade
  every 6 kills, a cluster grenade: four grenades fly out of its blast and land 2.5 to 4 m around it one after another,
  from about half a second after it, each going off with the hand grenade's own explosion and hurting every enemy within
  2.5 m; guns 10 percent less) and the supply **Umbrella Ordnance** (a rocket launcher
  that is back at every arena; it stays with Fourth Survivor's MP5). Skins: **RE2 Remake** (Fourth Survivor: an MP5 and 90 rounds alone, one kill in four refills a third of it and a card shows it since 0.3.9b,
  health x0.9) and **Mr. Death** (Grim Reaper: every melee kill adds damage, defence, health or crit for the run, to a cap;
  the arena's kill chain pays a hand grenade at 5, a green herb at 10, two incendiary grenades at 15, a first aid spray at
  20 and three hand grenades at 30; heals x0.75).
- **Claire Redfield** ([Claire Redfield Degeneration](https://www.nexusmods.com/residentevil5goldedition/mods/73) by Stevebg23 and Drawnyel, over BSAA Sheva;
  [Claire Redfield Ultimate](https://www.nexusmods.com/residentevil5goldedition/mods/131) by Youmekko, its two looks a Mercenaries costume loads, over BSAA Jill and Battle
  Suit Jill, with her voice). Pistol: the M92F. Trait **Raccoon City Biker** (her rework, the playtesters' pick): her
  special, **Biker Charge**, rides her 7 m forward as on her motorbike, untouchable while it lasts; everyone in her path
  takes 300 and is knocked down (a boss only hit); every 10 seconds. Half her shotgun hits push a Majini back. Perks:
  **Redfield Grit** (her first trait: under a third of her health her shots deal 40 percent more), **Survivor Kit** (a
  green herb and 15 handgun rounds every arena clear), **Escape Artist** (no grab holds her, chests without keys; Naira
  x0.8) and the supply **Grenadier** (a grenade launcher and 3 explosive rounds). Skins, each with a twist on her charge:
  **Degeneration** (Harvardville: a level 2 M92F, handguns 30 percent harder and their rounds stacking twice as high,
  shotguns 20 percent less; each kill brings her charge a second sooner), **Ultimate** (Rockfort Island: a grenade
  launcher whose hits burn, a flame round every 8 kills, health x0.9; her charge sets those it hits burning) and
  **Ultimate II** (Shotgun Rush: an Ithaca M37 and 12 shells, shotguns 30 percent harder, a shotgun kill gives a shell
  back half the time, handguns 20 percent less; after a charge her next 3 shots are critical). She moves like Sheva in
  Degeneration and like Jill in the other two.
- **Jack Krauser** ([Jack Krauser Reimagined](https://www.nexusmods.com/residentevil5goldedition/mods/112) by Knabsi, its face paint and beret version over Tribal
  Sheva, with his knife and his bow over the longbow and his own sounds; unzip all of it). Pistol: the H&K P8. Trait
  **Mutated Arm**: his special, a lunging thrust of his arm (the boss Wesker's) that drives him 8 m ahead (shorter before a
  wall), 2500 to everyone he reaches on the way and everyone ahead as it lands, untouchable and unflinching while it plays,
  every 30 seconds, with no blast or flash on the enemies it hits (since 0.3.9n); its kills are melee kills, so they give arrows (*+N ARROWS* on screen). Perks: **Knife Master**
  (melee three times as hard, 2 more arrows a melee kill), **Plaga Hunter** (a bow headshot gives the arrow back, arrows 30
  percent harder, heals x0.8) and the supply **Spare Quiver** (35 arrows to start, up to 60, 4 more every clear). Skin
  **Face Paint**
  (Soldier of Fortune: his longbow with **20 arrows**, at most 40, and a laser sight as the guns have; 50 Naira a kill, the shop 20 percent cheaper; health
  x0.9). His bow uses an arrow a shot (the game's longbow never runs out: its weapon record says so, and the mod turns that
  off while he plays, every other player's bow keeping its endless arrows); a melee kill gives 1 back, his arm's kills
  too, and every arena clear 6. *ARROWS n OF 40* shows above his special's ring. Online too: his kills are counted on the
  host, which tells the guest's game what they earned.
- **Piers Nivans** (the [Piers Nivans Pack](https://residentevilmodding.boards.net/thread/15434/piers-nivans-pack) by Yumiko and Wolfyyy, with Kernelzilla's
  and xZombieAlix's looks, over Barry, with his voice lines; since 0.3.4g, before it Super Piers over S.T.A.R.S. Wesker). Pistol: the Samurai Edge. Trait **Overcharge**: every 10 kills his next gun hit is a bolt through
  everything in its line (1500 each, 30 m). Perks: **Marksman** (a rifle headshot gives its round back, rifles 30 percent
  harder, machine guns 20 percent less), **Mutation** (every gun hit carries Shock, melee three times as hard, heals half
  as strong) and the supply **Sniper Kit** (an S75 and 10 rounds). Six skins, the pack's looks (**Asia**; **Driver Blue**,
  **Driver Yellow**, **Driver Elza Walker**, **Injured** and **Retro** after 2 to 6 runs as him), all Anti-Materiel: a rare PSG-1
  and 20 rounds alone, a dash as his special, health x0.9. His ring says PIERS.
- **Sherry Birkin** ([Sherry (RE6)](https://residentevilmodding.boards.net/thread/11134/completed-sherry-asia-edonia-monitor) by
  -IronSoul-, on the RE5 modding forum: four downloads, Asia, Edonia, Monitor and SchoolGirl Blue, each over all four of
  Jill's outfits;
  the MOD screen opens a Nexus Mods page or a thread of that forum, nothing else). Pistol: the Px4. Moves like Jill.
  Trait **Regeneration**: 5 seconds without a hit, her health comes back by itself, 2 percent a second, up to 60 percent
  (80 until 0.4.0c); heals half as strong. Her skill **G-Virus Surge** (reworked in 0.4.0c, the user: "she's basically
  inmortal") fills with 10 kills (a kick counts two); for 10 s each kill heals her 10 percent and no hit makes her flinch
  (Lv 2: each kill adds a second, up to 16; Lv 3: 15 percent a kill and her kicks floor all but bosses). Perks: **G-Virus**
  (once an arena she gets up from a lethal hit at 25 percent with her surge full; health x0.8; since 0.4.0c two get-up
  perks no longer add up, for anyone: one get-up an arena, the better one), **DSO Agent** (15 percent of hits critical for double damage, handgun rounds stack twice as high) and the supply
  **Stun Rod**. Skins: **Asia** over BSAA Jill (Field Agent: a level 2 Px4 and 50 rounds, handguns 25 percent harder,
  health x0.9), **Edonia** over Battle Suit Jill (Edonia Breakout: an Uncommon MP5 and 60 rounds, machine guns 20 percent
  harder, a flash grenade every clear), **Monitor** over BSAA Jill (Under Watch: heals 30 percent stronger, a spray or
  mixed herb makes her untouchable for 3 seconds, health x0.9) and **Schoolgirl** over Battle Suit Jill (Hall Pass: a flash
  grenade every 4 kills, her flashes stun masked Majini too and last 3 seconds longer, guns 10 percent less).

Their portraits come with this package (`configs/portraits`): MrPatriot's for HUNK's two, Piers's six, Western
Gunslinger, Claire's Ultimate and Ultimate II, Krauser and Sherry's four (2026-12-07; before, crops of each download's
screenshot or of its mod page's preview), and a cut from its Nexus preview (by Stevebg23 and Drawnyel) for Claire's
Degeneration. As with every mod skin, a picture shows once its mod is found; until then the skin shows the outfit it
stands in for.

**Keys.** Chests need a key (Jill's BSAA outfit excepted). A kill of a Majini drops one 8 percent of the time; you
hold up to 9 and the HUD's right side shows how many. A chest opened without a key says *LOCKED* and stands again at
the same spot a moment later.

**Specials** (Twin Fury, Call for Backup, Uroboros Speed): press **Q** on the keyboard, or **LB and RB together** on a
controller; a build's second special (Wesker's burst) is **X**, or **LB held with R3** (both sticks before 0.3.3a);
Midnight Wesker's Uroboros is **C** or **LB with L3**, and while he is Uroboros **1** to **4** or LB with **A**, **X**,
**B**, **Y** too. While a build with specials fights, those keys and buttons are the mod's: the game does not see them,
and a controller combo's first button waits a tenth of a second for the other before it reaches the game (a quarter
second for Wesker's: LB alone held a moment still brings out the knife, and a second button pressed later still makes
the move). A ring at the bottom left shows each special's icon and name with the binding under it (three or four sit two by two, the first two on top, since 0.3.9f; the virus meter moves up over them): a dark sweep and the
seconds left while it recovers (from when its move ends; *NEXT ARENA* for Josh), gold and pulsing when a press will work,
green while its move plays; a refused press says why (READY IN 2 S, VIRUS 22/30).
In solo and online play the skill rings move up while RE5 shows a pickup on the left. If the item appears on the right,
the Rogue health ring moves up instead. Walk away or take the item and the rings return. Change the bindings in
`RogueMercenaries\adapter.json`: `"special_key_scancode": 16`, `"special2_key_scancode": 45` and
`"special3_key_scancode": 46` (DirectInput scan codes; 16 is Q, 45 is X, 46 is C, which is not checked against the game's
own keys), `"special_pad": ["LB", "RB"]`, `"special2_pad": ["LB", "RS"]` and `"special3_pad": ["LB", "LS"]` (buttons held
together: A, B, X, Y, LB, RB, BACK, START, LS, RS; XInput pads and, through the names in the game's own `config.ini`
`[JOYPAD]`, DirectInput pads, where LT and RT work too), and for his Uroboros attacks `"form_keys": [2, 3, 4, 5]` and
`"form_pads": [["LB", "A"], ["LB", "X"], ["LB", "B"], ["LB", "Y"]]`. Battle Suit Jill's Twin Fury (since 0.3.8e)
has four moves: the third special is C or LB with L3, the fourth V or LB with B (`"special4_key_scancode": 47`,
`"special4_pad": ["LB", "B"]`); its bullets leave the barrels of her two SMGs (online the moves hit as a cone), and
a move's end reloads her gun from the rounds she carries. Its kills count as yours.

**Taunts.** Set up to four in WARDROBE > TAUNTS. Each character has OWN TAUNT for free.
Tap **L3 + R3** or **T** to play the top slot. Hold for half a second and choose with the D-pad or **1–4**.
Your partner sees the taunt online. Within 4 m of an enemy, a taunt refreshes your chain and adds a second
to a Style stage once every 12 seconds. The keyboard binding is `"taunt_key_scancode": 20` in adapter.json.
Choose a stage clear pose separately or let RANDOM FROM MY SET pick one each time.

**Weapons.** Switching guns during an arena shows a card at the bottom right for a few seconds: the gun, its rarity
and level, its damage factor, what its level adds, and its traits.

**Weapon rarity.** A gun's rarity sets how many bonuses it rolls and how big they are: Uncommon one, Rare two,
Epic and Legendary three, each rarity's bigger than the one below (a Legendary's twice the base roll). A gun carries
one **element** from **Epic** on, evolved from **Legendary** on; an **Exotic** one (cyan) has four bonuses, its evolved
element and one **legendary effect**. A gun found or bought at Epic or above comes with its element (the better ones
turn up less often: Incendiary and Toxic 30 in 100, Shock 20, Cryo 13, Explosive 7). A gun you **refine to Epic** asks
you to choose: two elements, drawn the same way, or **RANDOM ELEMENT**, any of the five, each as likely (the rare ones
too), and final. The choice comes right after the reward or the purchase; a chest's refine asks after the arena. Refined
to **Legendary**, its element evolves:

| Element | What it does | Evolved (Legendary) |
|---|---|---|
| Incendiary | Hits set the enemy on fire: a quarter of the hit's damage every second for 3 s. | **Inferno**: 35 percent for 5 s, and the fire spreads to the enemies within 3 m. |
| Shock | One hit in four stuns the enemy and arcs to two more within 5 m for 60 percent of the hit. | **Storm**: two hits in five, arcs to four within 8 m for the full hit. |
| Cryo | One hit in ten freezes the enemy for 3 s. A frozen Majini dies to the next hit (the game's own shatter); other enemies take 50 percent more while frozen. A frozen one that dies shatters: 40 percent of its health (up to 1200) to everyone within 3 m. | **Absolute Zero**: one hit in five freezes for 4 s; the shatter (50 percent, up to 1500, 3.5 m) freezes those it hits for 3 s. |
| Explosive | Kills blow up: half the victim's health (up to 1500) to everyone within 3.5 m, who are thrown. | **Chain Reaction**: 60 percent (up to 1800) within 4.5 m, and an enemy the blast kills blows up too (two links). |
| Toxic | Hits poison the enemy for 5 s, 12 percent of the hit every second; a poisoned one takes 25 percent more from everything. | **Plague**: 15 percent for 6 s, and a poisoned enemy that dies, however, poisons everyone within 4 m (3 percent of its health a second). |

The **flamethrower** carries its elements in the flame: Shock arcs from the nearest enemy in it every 0.6 s (0.35 s
evolved), Cryo freezes an enemy after 2 s in the flame (1.2 s evolved), Toxic poisons and Incendiary burns everything
in it. A Shock flamethrower fires sparks (the stun rod's) instead of a flame: everything within 5 m ahead takes 300
damage a second, scaled like the flamethrower's hits, and is stunned. The other elements still fire the flame until
an effect is picked for them. An element's look in place of the flame keeps the flame's own sound (`"flame_stream_sound":
false` in `adapter.json` takes it away). A Cryo freeze holds every enemy that can react still for its seconds: the
Majini play the game's own freeze (the pose and the ice), the others (the big Majini, the chainsaw men, the dogs...) are
held in their pose by the mod. The flame's ticks roll the gun's critical chance like a shot (a crit doubles that
tick's damage), so crit affixes count on it.

Since 0.2.7 the flame's damage is the mod's whatever its element: 300 a second (times the gun's multiplier) to
everything in its cone, the boss and big enemies by their bones (U-8, its legs and its spawns; Uroboros Aheri's cores,
her main core and her body through her own hit check, her slimes too), and it counts on the panel. Incendiary's flame
burns at its own damage a second until one and a half times it is dealt (Inferno 1.25, up to 2.5), Toxic's adds a
poison stack once a second (6 percent of the flame's damage, up to 10; Plague 8 percent) that lasts until the enemy
dies, and Plague's victims let out a green cloud (the incendiary grenade's fire, recoloured). Burns and poison hurt
bosses too and end when one goes down for its next phase; Jill, Wesker and Uroboros Wesker flinch when the flame
takes 5 percent of their health within 4 s. Online (since 0.4.0e) both players' flames are the mod's: the host deals its own and the
guest's (the guest's PC sends what is in its flame), each by its own gun's level, rarity, refine, perks and element. Since 0.2.71 the "recharge flamethrower" prompt no longer takes the gun in
a run's match: the game's charge mode (`0x00BA5470`, the story's pump) is kept off, as the mod refills the fuel.

**Levels of the guns the game gives none** (since 0.2.7, `weapons.json` `per_level`; the SHOP's upgrade line says
them). Each level above 1, besides the usual damage: the **Px4** and **Samurai Edge** 2.5 percent crit, a 10 percent
chance that a headshot gives its round back, 5 Naira a kill and 2 rounds more in the magazine; the **Gatling** up
to 6 percent more damage over 4 s of firing, a 1 percent stagger and 2 percent crit; the **longbow** 15 percent of the
hit to the enemy behind the target and an exploding arrow every 6th hit at level 2 (one fewer a level); the **stun
rod** its stun to one more enemy within 4 m, 0.5 s longer, and stunned enemies take 5 percent more from everything;
the **grenade launcher** a 5 percent free round, a blast 0.5 m wider, a 5 percent burn or poison and a round more; the
**rocket launcher** a blast 0.75 m wider and a second rocket an arena at level 3, a third at level 5 (each 2 s after
the last is gone); the **flamethrower** 20 percent more fuel, a 25 percent faster refill and 1.25 m more reach (10 m
at level 5). The game has no capacity levels for these guns: their bonus rounds are the mod's (the gun's maximum is
raised, the inventory's reload fills it, after the game's own reload the rest comes from the stock).

**The mod's own effects.** The elements are colour coded with effects the mod makes from the game's own: the
flamethrower's flame recoloured cyan for Cryo, green for Toxic and violet for Shock, and its small flame in those
colours (orange for fire) on the enemies an element reaches, with `"element_lights": true` (off by default: enemies
change colour instead); Shock's hits keep the stun rod's sparks. A Cryo, Toxic or
Shock flamethrower fires its coloured flame instead of the fire one, and what it reaches takes that element (frozen,
poisoned, stunned) instead of catching fire, 300 damage a second within 5 m ahead, scaled like its hits. The mod
builds them at start from your own game files (`uWp21.arc`, `coreEff.arc`, read only) into
`%LOCALAPPDATA%\RogueMercenaries\generated\rmEffects.arc` (about 17 MB), and a run's loads bring it. Nothing of the
game's is changed. `"custom_effects": false` in `adapter.json` turns them off (the game's own looks only). The
coloured flame is drawn at 60 percent of the fire one's size (`"flame_stream_scale"`), without the fire's second
effect (`"flame_stream_companion": true` brings it).

**Lightning.** Shock's jumps are drawn as lightning between the enemies it reaches (a chain for the evolved
Storm), and a Shock flamethrower throws bolts from the gun to the nearest enemy in its flame. They are drawn over the
picture where the game's camera shows those enemies, so a wall between does not hide them. `"element_arcs": false` in
`adapter.json` turns them off.

**Element guns look the part.** A gun with an element shows it:
- **Its picture** in the inventory, the weapon rings and ORGANIZE takes the element's colour, with the element's badge in
  its top right corner: a flame, a bolt, a snowflake, a blast or a drop. An evolved element gets a stronger colour and a
  glowing badge.
- **The gun's model** takes the colour too.

The colour is mixed into the game's own picture and textures in memory, so their detail stays, and they go back to the
game's when the run ends. Nothing on disk changes. In `adapter.json`, `"gun_looks"` turns each part off (`"pictures"`,
`"models"`: false) and sets how strong it is: `"picture_tint"` 0.45, `"model_tint"` 0.3 and `"evolved_extra"` 0.15,
each from 0 to 1. (An effect on the gun in hand was tried and taken out: it hid too much.)

**Enemies show their status by colour.** An enemy turns orange while it burns, icy blue while it is frozen and green
while it is poisoned, and goes back to its own colours the moment that ends. An elite keeps a faint tint of its element.
The effects that used to play on affected enemies (the small coloured flames, the elites' glow) are off: they hid too
much and some outlasted the status. `"enemy_tints": false` in `adapter.json` turns the colours off, and
`"element_lights": true` brings those effects back. Shock's lightning, the elites' warnings and the poison clouds stay.

**Picking the elements' looks (the effect gallery).** In an arena, press **Numpad \*** to turn the gallery on or
off. Every 3 seconds the next effect in memory plays on the nearest enemy, its name at the top of the screen.
**Numpad +** and **Numpad -** step to the next or the previous one at once, **Numpad 0** holds the one shown (it plays
again every 3 seconds). **Numpad 1** to **5** make the one shown the look of an element: **1** Incendiary, **2**
Shock, **3** Cryo, **4** Toxic, **5** Explosive (for Shock, Cryo and Toxic also what the flamethrower fires in place of
its flame). It takes effect at once and is kept in `%LOCALAPPDATA%\RogueMercenaries\element_looks.json` for every
later game; delete that file to go back to the defaults. The game's effects carry their own colours, so a colour is
picked by picking an effect of that colour (an icy one for Cryo, a green one for Toxic). `"effect_gallery": true` in
`adapter.json` starts it on.

Town Majini (men and women), village and soldier Majini play the game's own reactions to these (on fire, frozen, acid,
the flash stun, blown away, the head burst); other enemies take the damage alone, and a boss takes 15 to 20 percent more
damage from the gun instead of a status. A head your shot bursts is always a kill (one in the head-burst death with
health left loses the rest). A Majini that grows a Plaga out of its neck is the game's own: it fights on and counts as a
kill when the Plaga dies (0.3.0b killed it as the Plaga came out). Legendary effects (an Exotic gun's): **Executioner Rounds** (finishes off any enemy below 20 percent
health; a boss takes double damage there), **Bottomless** (kills
refill the magazine), **Overkill** (damage past a kill hits the nearest enemy within 6 m), **Last Word** (the last
round of a magazine kills any enemy; a boss takes triple damage), **Bloodthirst** (kills heal 3 percent of your
health). Dragons Breath and Chain Lightning are Inferno and Storm now.

**Named guns** (since 0.3.3c, 2026-11-30, `weapons.json` `named`): a Legendary gun with its own name and a trait of its own, rarely a
reward choice and mostly after a boss (half the time) or a route champion (about a third); never sold in the shop, never
offered for a gun you already hold, and not online yet (`economy.json` `rewards.named`). **Red9** (M92F: its shots go
through one enemy into the next, at 60 percent), **Broken Butterfly** (S&W M29: every hit knocks a regular enemy down),
**Striker** (Jail Breaker: 8 more shells, a kill loads one back), **Killer7** (Lightning Hawk: a headshot kills any
regular enemy), **Blacktail** (H&K P8: each kill heals 3 percent of your health), **Chicago Typewriter** (AK-74: never
runs out, 25 percent less damage), **Longshot** (PSG-1: its round goes through everyone in line) and **Thunderclap**
(grenade launcher: every blast lets out four bomblets). The first six are RE4's guns' names. They refine to Exotic as
any Legendary does.

**Unique guns' looks and the weapon pack** (2026-12-01, your picks on the Weapon Workshop): a unique gun can wear a weapon
mod's model. Its base gun's archive is read from that mod in `RogueMercenaries\mods` while your run holds the unique (from the
next arena's load on), and the game's own guns are never changed. The eight above wear one when its mod is in the mods folder,
and come without it too, in their base gun's look. Eleven more come only with their mod, each with stats of its own: **Matilda**
(M93R: 12 more rounds, a kill loads two back), **High Roller** (AK-74: 150 more Naira a kill, 10 percent harder), **Drake**
(Hydra: knocks down, half of each blast carries into two more), **Pale Rider** (S&W M500: finishes off any enemy below 20 percent
health, a kill loads a round back), **Muramasa** (S75: damage past a kill cuts into the nearest enemy, 15 percent more crits),
**AWP** (Dragunov: a headshot kills any regular enemy, 25 percent harder), **SG-09 R** (M92F: 20 percent more crits, each half
again as hard, 5 more rounds), **Revelations Handgun** (H&K P8: a kill refills its magazine), **Shorty** (Ithaca M37: knocks
down, 40 percent harder), **M1911 Silenced** (SIG P226: the last round of a magazine kills any enemy, 4 more rounds) and
**Laser Colt** (SIG P226: 60 percent more damage to enemies under half health, 10 percent more crits, 3 more rounds). Without
a mod you just have fewer guns; nothing else changes. The looks come from these mods on Nexus Mods (Resident Evil 5 Gold Edition), with thanks to
their authors: RE4 VR Weapon Pack by kreed (196: Red9, Blacktail, Striker, Killer7, Chicago Typewriter, Matilda), Super Weapon Pack And Sounds by
Angeltitilxyz (572: Broken Butterfly, Longshot, Thunderclap, SG-09 R, Revelations Handgun, Shorty),
REVELATIONS LEGENDARY WEAPONS PACK by doguin23 (1206: High Roller, Drake, Pale Rider,
Muramasa), MOD Weapon IMI desert Eagle and AWP Costume by Sumintomoto (320: AWP), M1911 Silenced by Knabsi (109) and
Cond3mned and verdugo7 Gun Pack by Cond3mned, Izacky and verdugo7 (772: Laser Colt). Each is
found by its archive's name and size (`weapons.json` `named` `mod`); `adapter.log` says which were found (`mods: weapon looks:`).

**Each mod gun's own picture** (2026-12-01): while its mod is found, a mod gun shows a picture of its own in the reward,
shop and style box lists, the reel, the gun card and the match's own inventory (its base gun's cut there, in its element's
colours). The RE4 VR and REVelations packs bring their own item pictures: the game takes their cut of the gun from your copy
of the pack. The other ten are renders of their mods' models in the manner of the game's own item pictures (`configs/guns`,
made with Albam in Blender: `scripts/gun_pictures`). A named
Grenade Launcher (Thunderclap) keeps its picture whatever rounds it holds, the loaded round's shell in its corner (since 0.3.9b).

**The mods folder** (2026-12-01) comes with a folder for each supported download, a note in each saying which page and which
file to get: `mods\Skins\<name>` for a costume, `mods\Weapons\<name>` for a gun pack, `mods\Enemies\<name>` for an
enemy mod, `mods\Maps\<name>` for a fan-made map, and `HOW TO ADD MODS.txt` listing them
all (`scripts/mod_folders.py` writes them from the content's `drop_folder`). Either drop the download in its folder as it
is or extract it there yourself. The game unpacks a `.zip`, `.rar` or `.7z` there (only a `.zip` on a Steam Deck) and
finds manually extracted files below `mods`. A skin's MOD screen opens its own folder (OPEN ITS FOLDER); press CHECK AGAIN
after adding or extracting files.

**Your own guns** (2026-12-01, the Next Plan's Part 2, step 1): `mods\Custom\<folder>` holds a gun of your own, a model made
in Blender with the Albam add-on on one of the game's guns: a `gun.json` (its name, base gun, description, author and the
stats of a named gun), the archive exported from Blender (matched by name, not size, so a new export just works) and an
optional `picture.png` (102 x 102). It joins the named guns as the game starts (a gun file the content refuses is left out
and logged, `custom guns:`), its archive read in place of its base gun's while a run holds it. For now only the Tester's
TEST WEAPON hands it (marked YOURS); where it drops in runs comes later. `mods\Custom\README.txt` has the details.

**Your own animation edits** (2026-12-13, the Next Improvements workshop's A3: "The mods folder takes your edited motion
lists. The mod ships only what you changed and builds the file from the player's own game at start"): an edited motion list
(`.lmt`, from the RE5 Animation Workbench, a slot swap or any tool) put in `mods\Motions\<name>\`, named as the game's list
(`pl00action.lmt`, `pl00action_events.lmt`) or named in an `edit.json`, is made at start into `<name>.rmedit`: the bytes
that differ from the game's own copy of that list (`rm/motion_edits.h`: copies of the game's bytes by offset, the rest
added), with the copy it was made from and the list it makes named by size and SHA-256. Chris's Hook and Straight swapped
is 130 bytes, 2 of them the edit's own. Share the folder without the `.lmt`; the mod's own edits ship in `configs\motions`
(`.rmedit` and `edit.json` only; the package refuses anything else there). In a run, each player whose costume archive
holds the copy an edit was made from gets the edited list beside it (the own-motion-lists path: `pawn\pl\rm\m<hash>\`,
loaded with the stage, put in their motion slot), checked byte for byte; another copy (Warrior's longer `pl00action`, a
costume mod's own melee) stays as it is and the log says so. Only the game's own lists can be bases: an edit mostly of
bytes of its own (a costume mod's list, another character's named as this one) is left out when made and when read.
Character skills that play a slot of an edited list play the edit. Each PC puts the edits it has on every player it
shows, the online partner too. `build\x64\Release\rm_motionedit.exe` makes, applies and shows an edit by hand. The log's lines
start `motions:` and `moves:`; `mods\Motions\README.txt` has the details.

**New enemies** (2026-12-14, the New Enemies workshop's answers of 2026-12-13; offline runs, and online too since 0.3.9n
(the same run as solo workshop's X: both PCs load and show them; Kijuju looks and Ascension's BOW elites and packs stay
offline); the daily run keeps the enemies as they were): from arena 2 a Majini's head can burst into a plaga (economy.json `plagas`: Cephalo
from arena 2, Duvalia from threat 2, Kipepeo and Bui Kichwa from 3; never in arena 1 or a boss arena), and named
variants come (`variants`: the Shield Majini, the Bomber whose death is half a volatile's blast, the bigger, slower
Brute, the fast Runner, the Leech healed by its hits). The Town maps put one of Kijuju Town's own Majini looks in each
(maps.json `look`); Lost in Nightmares' Executioner fights at Spencer Mansion and, with the Giant Majini, can break into
deeper arenas. Champions carry a title (THE BUTCHER, THE WARDEN...), grow from arena 2 and bring more adds with the
threat; a route's champion is a champion boss: its title and affixes (from arenas 6 and 10) under its boss bar, its adds
and 4 s INVULNERABLE after each chunk of its health, ENRAGED and faster under a third, an Epic floor on its reward.
Ascension's bands: from 6 Licker packs (three at a time), BOW elites, common Kipepeo, a champion affix and the mods
folder's heavyweights; from 11 a heavyweight in every arena and two affixes (the ASCENSION box lists them). **Enemy
mods**: ten Nexus enemy mods (Nemesis 577, the Regenerator 1018, Verdugo 1013, Garrador 1099, Lisa Trevor 1002, William
Birkin 553, Dr. Salvador 709, Ustanak 879, the Requiem Licker 906, the Shrieker 897) each have a folder in `mods\Enemies`
(economy.json `enemy_mods`, `drop_folder`): the download there fights as an enemy of its own, its archives read in place
of the game's only in the arena where it plays, its maker on its break-in banner and in the run end's MOD ENEMIES; MOD
SETTINGS' ENEMY MODS line counts those found. A kind met for the first time shows NEW in a toast with how it fights (the
profile keeps them); flash grenades drop three times as often from threat 3.

**Refining** raises a gun one rarity: it keeps everything it has, its bonuses grow to the new rarity's size, and it
gains what that rarity adds (its help line lists it). A reward's or the shop's refine is for any of your guns that can
still go up, each as likely (NEW STOCK can bring another), so every gun gets its chances. A refine is one of the reward
choices now and then (about one arena in seven), and always after an arena rated A or S; the shop sells one now and then (40 supplies to reach
Uncommon, up to 240 for Exotic); and one chest in about sixteen refines the gun in your hands. Legendary is the top
until you beat U-8: from then on a Legendary refines to Exotic (the run results say so).

**Wesker's special** picks its move, and its ring shows which one the button would make: **LUNGE**, his
long-range melee, at an enemy up to 10 m away in a wide cone ahead that is reeling from a hit (shot in
the head, a knee, a stagger): he turns to face it the way the game turns characters and closes in at
Uroboros speed, ending in front of it, facing it, while it still reels. The screen says *MELEE*: the
game's own melee button finishes it with his own melee move. (Should he end up not facing it, he
strikes it for 650 instead and a Majini is blown away.) Or at an enemy lined up within 12 m: hit for
300 and left reeling from a head hit, the state the game's melee prompt follows (*MELEE* again); 2.4 s
to recover once he has arrived. Else **DASH** (7 m ahead, 200 damage and a stagger to everyone he runs
through; 2 s once it ends). Both play the boss Wesker's own moves (his shift's stop, his knee), on the
partner's screen too since 0.3.3a; without his files, his own forward dodge. His second special,
**BURST** (X or LB with R3): 350 damage to everyone within 3.5 m on his level, a Majini is blown away,
a red ring spreads on the floor (on both screens online) and the screen says how many it knocked down;
the boss's Hurricane Kick plays it. It recharges in 5 s. Midnight's gold pip refills in 6 s.
When ready, he dodges a blow, shot or grab and answers every third dodge with a Successive Kick.
At level 3, a ready Burst follows his dodge. Every move is checked against the
level with the game's own collision query, the one its dodges use: he stops short of walls and lands
on a floor within a step of his own, or he does not move. Specials only work while he is on his feet
and in control: not while grabbed, hit, down, using an item, in a story action, with the game paused
or in a menu. The game's pause stops their clocks too (since 2026-12-08): every special's recharge, a move
under way, the Uroboros form's length, untouchable and heal-buff windows, Regeneration, the flamethrower's
refuel, burns and poison on enemies, the chain, the clean streak, missions and the Bonus Time card.

**Stuck enemies.** An enemy is moved only where no player can see it: not near a player with no wall
between, and not inside any game camera's view (each split-screen half has its own), so turning the
camera never shows one vanish. One that has not moved for 30 s while far from every player is moved to
a point within reach, but only while the fight is quiet (nothing died for 20 s), one at a time and some
seconds apart; a boss after 8 s. The spot it stood at is not used again that arena (doors the story
opens, ledges). One of the last three, when nothing has died for 25 s and it is far, comes nearer the
same way. The very last enemy, when nothing has hurt it for 20 s and it is more than 15 m away (8 m on
another floor; or 40 s and more than 10 m away), is pulled once to a point nearer you but at least 12 m
away. If it is still that far and unhurt 20 s later, it is finished and the arena ends; and one nothing
has hurt for 60 s is finished wherever it is. (Before alpha.32 idle enemies were moved after 12 s,
which a player saw as enemies teleporting all over the map.)

## What still needs a human

Already verified in game by automation (2026-10-27):
- the combat hooks (T1);
- the three-arena loop (T2);
- death, unlocks, diagnostics export and crash recovery.

Automated aiming is blind, so these still need a person:
1. **Feel and balance:** play one normal run (default content: 20–38 kills per arena) with Chris. Say whether the kill targets and the reward pacing feel right.
2. **Sheva:** start a run as Sheva in Mercenaries and clear one arena.
3. **Story mode (optional):** start a chapter, then F7 → Start run → **Begin arena now (dev, any mode)**. Requires `developer_mode`, e.g. install with `adapter.test.json`. Do a few kills, and check that only *your* kills count, not Sheva's.

Install with `adapter.test.json` to get the developer section and detailed logs. Afterwards send F7 → Developer → **Export diagnostics** (`%LOCALAPPDATA%\RogueMercenaries\rogue-mercenaries-diagnostics.zip`) and a sentence on how it felt.

## Developer automation

`scripts\smoke.ps1` runs an unattended check. It installs the mod, launches the game through Steam (muted, in the background), captures frames from inside the game, then closes and uninstalls. `scripts\game_config.ps1 -Mode test|restore` switches the game to a small windowed mode and back. See [TESTING.md](TESTING.md).

## Project layout

```
core/        portable roguelite rules (no game code)      tests/       Catch2 tests
configs/     perks, weapons, characters, routes, economy,  simulation/  rm_sim (10k-run balance)
             icons (scripts/make_icons.py draws them)
adapters/re5 dinput8.dll: hooks, overlay, mod glue        scripts/     build/deploy/smoke/RE tools
research/    capability ledger, engine map, sim reports    third_party/ MinHook, Dear ImGui, nlohmann/json, Catch2
```
