# Testing Strategy

## Current test status

The portable core (`rm_core`) has an automated Catch2 suite (`rm_tests`, 63 test cases) and a headless simulator (`rm_sim`); both build and pass on x64 and Win32 (see Commands). These results say nothing about in-game behaviour on their own. In-game behaviour is verified separately with adapter logs, JSONL telemetry and in-process frame captures from the installed game (`research/capabilities.md` lists the evidence per capability; runs are stored under `build/runs/`).

## Core automated tests

Build a headless test runner with no RE5 dependency. Cover:

- Seeded RNG reproducibility and generator versioning.
- Reward candidates, rarity tables and route generation for fixed seeds.
- Perk eligibility, activation triggers, stacking, exclusions and character restrictions.
- Character and skill unlock conditions.
- Currency invariants, failed purchases, repeat transaction IDs and no negative balance.
- Fresh-run reset versus profile persistence.
- Save/load, schema migration, truncated/invalid JSON and recovery from a backup/empty profile.
- Encounter phase transitions, finite enemy budgets, arena completion and death/failure flow.
- Weapon modifiers and caps against extreme additive/multiplicative combinations.

Use a maintained C++ test framework if one is available; otherwise use a small self-contained test executable until dependency review. Test code can use Catch2 or GoogleTest after licensing, version, architecture and dependency acquisition are recorded.

## Headless simulation

Run at least 10,000 distinct seeds and report run count, invalid encounters, average supplies, credits/run, perk appearance rates, rarity distribution, max/percentile damage multipliers, zero/negative balance checks and progression IDs that are never reachable. Fix or explain any invalid state before calling the simulation acceptable.

Local co-op: `rm_sim --players 2` plays each run with two players (the core's seats; the model in
`research/sim/coop-2026-11-24.md`). CTest runs 300 long runs of each (`rm_sim_solo`, `rm_sim_coop`):
both must end with every invariant passing.

## Adapter tests

Use a fake adapter to exercise event ordering and absent capabilities. Adapter tests must verify that unknown health/enemy counts remain unknown, repeated observations do not double-award rewards, and failed engine commands do not commit core state.

## Runtime validation

Keep game tests short and isolate one capability at a time:

1. Capture baseline hash/build and verify project proxy file is not already present.
2. Build x86 DLL and inspect PE architecture/exports.
3. Stage a diagnostic proxy only after checking name conflicts; keep a record of every created file.
4. Launch the game and verify an initialization log, menu, input and clean exit. If no log/menu, collect crash evidence and remove staged files.
5. Test a harmless overlay; then player/health; damage; outgoing damage; kills; counts; and round reset as separate cases.
6. Compare baseline and modified gameplay with the same stage/weapon/enemy setup. Keep the test executable identity attached to each log.
7. After each test remove only project-created files and launch without them once to verify rollback.

Do not infer a runtime result from a successful compiler exit, static signature match or simulator result. Screenshots/logs and reproducible in-game observations are required for runtime claims.

## Telemetry and diagnostics

JSONL should record UTC time, mod version, adapter version, executable build/hash, run ID, arena, event name and event-specific fields. Log initialization, hook verification, state transitions, damage, kills, perk/economy events, run results, exceptions and errors. Avoid per-frame logging. Diagnostic export should package current logs, sanitized configs, version/build summary and relevant crash information into ZIP; exclude saves unless explicitly needed, game files, usernames and unrelated personal data.

## Human verification package

When visual/gameplay evidence cannot be automated, prepare a build and give the user one focused test with exact installation, launch, reproduction, expected result, telemetry check, rollback and diagnostic-export commands. The first expected request should be a few-minute loader or combat test, not an open-ended play session.

### M8 playtest log lines

From M8's second batch the user plays and the fixes come from `%LOCALAPPDATA%\RogueMercenaries\logs\adapter.log`
(and the JSONL telemetry next to it). What each build writes there:

| Build | Lines |
|---|---|
| any special | `special: N controller buttons named by the game's config.ini` at start; `special: <kind> used at x y z facing fx fz`; `special: <kind> over (done / arena over): N pulses, N hits` |
| Mine Layer | `world: picked up XXXX, given as 010A (the build's drops)`; `build: item 010A stacks to 10` |
| Heavy Gunner | `build: item 02xx stacks to N (was M)` for the ammo |
| Field Surgeon | `build heal: A -> B` and `(big heal: buffs)` |
| Ambition, Iron Fist | `kill counted: ... (melee)`; `build: melee kill, <stat> +0.0N (N gains)`; with a debug log, `outgoing ... (<weapon>, melee)` |
| keys | `keys: a key dropped, N held`; `keys: chest locked (no key), it comes back`; `keys: locked chest back at x y z` |
| Locksmith | `chests: 6 of 6 placed for arena N` (three more than the others' `3 of 3`) |
| ORGANIZE result | after the screen closes: `organize: XXXX cell N xA -> xB` (a stack as the screen left it) and `organize: XXXX xN left cell N (not there in the layout)` (moved to the storage); the next `itembox: the run is in the screen (... grid ...)` must match the last `the run's grid from the screen` |
| enemies moved | `director: <class> stuck N s ... moved to ...` only out of the player's sight; one in sight: `director: <class> still N s at x y z, N m from the player, in his sight; left there` |
| the Uroboros | `boss drive: uEm40 actions walk N, near grab N (of N), far grab N`; `boss drive: uEm40 had no target; the player is its target now`; `boss drive: uEm40 near grab (action N) at N m` / `far grab`; `boss drive: uEm40 cEm40ActWalk -> cEm40ActNearCatch, N m from the player, N degrees off` (its actions besides walking and standing); the 5 s `director: boss uEm40 at ...` lines should show the distance falling |
| Twin Fury hits | `special: dual_smg over (done): N pulses, N hits, N staggered, N twin gun shots` (`over (the sweep is over)` when the borrowed sweep played) |
| Twin Fury's two SMGs (Jill Battle Suit) | `twin guns: XXXXXXXX YYYYYYYY in her hands (Twin Fury)` once the hold runs; `twin guns: put away (the sweep is over)` at the end; none when `uWp76` is missing (the capability `twinGuns`). Developer mode, the first shots: `twin guns: gun N shot from X Y Z (her feet at X Y Z)`, about 1 to 1.5 m above her feet and a hand's reach to her side (her bones 11 and 6, capability `jointPosition`) |
| A run goes on after a quit or a crash | at each stage change `resume point: ok`; a match left: `run: arena N's match was left without the mod (...); the run is suspended (CONTINUE RUN)`; at launch `interrupted run run_NNNN kept: CONTINUE RUN goes on with it`; CONTINUE RUN: `resume: N carried records, N in the storage, health N`, `resume: run run_NNNN goes on at arena N on stage N`, then `stage change: arena N started on stage N` and the carried items (`scripts/test_resume.sh`) |
| The ladder (run lengths) | at a run's start `ladder: short run, 4 arenas; bosses beaten: none` (later `boss:uEm40, short:easy`, ...), then one `run map: arena N:` line per arena, the last one the boss alone (`103 ...`) until its length's easy boss is beaten, then `103 ... | 304 ...`; the 8-arena run from its fifth arena: the arena line's budget 3 more each arena; in the JSONL telemetry a boss win adds `"source":"ladder","trigger":"boss_beaten","key":"short:easy"` |
| A boss arena (Jill, Popokarimu, Wesker) | `director: boss uEm84 (Jill) spawned, health 6000` then `director: boss health 2000/2000 -> 6000`; every change of the boss's and the player's action: `watch: uEm84 hp N/N action N cEm84Act...` and `watch: player action N cPlAction_...` (a black screen or a stuck move: the last lines before it); its death: `enemy ... died (...): counted`, then `boss fall: uEm81 cEm80ActShrink (action 104) ...` (Wesker, or one killed without a hit) or `boss fall: uEm84 fell by itself (cEm84ActDieNormal)`, and `phase arena_active -> arena_results` 3 s later |
| What does not fit goes to the storage | `shop: item 0108 x2 -> 0 stacked, 0 new slot(s), 2 did not fit` then `inventory: 0108 x2 did not fit; kept in the run's storage (ORGANIZE)` (a gun: `shop: weapon NNNN created with N rounds -> no slot` then the same with its rounds); no refund; the shop's header ends `FLASH GRENADE IN STORAGE`; the next ORGANIZE shows it in the storage (`itembox: stash (N): 0108 x2 ...`) |
| No save from a run | at start `autopilot: save file write hook queued (no save while a run is on)`; in a run's match `save: the game's save file write held while a run is on`, 30 s after it `... allowed again`; a write the game tried meanwhile `save: the game's save write skipped (a run is on); savedata.bin stays as it was`. The file's hash must not change |
| A run's match quit or restarted from the pause menu | `run: arena N's match was left without the mod (the pause menu's quit?); the run is abandoned` (or `started over ... retry?`), then `run ended (abandoned)` and the run's results at the Play menu; the next START RUN starts a new run |
| Dead ends learned (any map, the Port above all) | `director: uEmNN stuck at X Y Z; no enemy goes within 4 m of it this match (N such spots)` before its move; fewer `stuck ... moved to` lines from the same spots, and the moves land near the player's height |
| An enemy that cannot be moved | `director: uEmNN is back at X Y Z after its move (N)` when a move did not take; with three or fewer left, after two: `director: uEmNN cannot be moved (back at X Y Z after 2 moves), N m from the player, N left; finished so the arena can end`, then its death line |
| Run start, the character's guns | `inventory: stripped to the pistol PPPP (in hand HHHH, N record(s) removed)`; with a knife in hand `(in hand 0123, no gun, ...)` and the pistol kept or `, pistol created` (S.T.A.R.S. Wesker keeps his Samurai Edge `0129`) |
| Wesker's moves | `special: boss motion pawn\em\em80\motion\em80 20` (the dash's arrival), `... 24` (the lunge's knee), `... C9` (the burst's kick), each `N of N body tracks ...` then `boss motion NN done: N frames in N s` |
| last arena | `phase arena_results -> run_complete` (no `reward_selection` after the boss) |
| bosses | the Uroboros: `boss drive: uEm40 actions walk N, near grab N (of N), far grab N (lookup N, N actions)` with ids found (not -1), then `near grab (action N)` lines; U-8 (uEm43): no `director: uEm43 stuck ... moved to` lines (only its own `cEm43ActShift`) |
| Heavy Metal | every shop lists the Gatling gun (`0115`) at 100 supplies until it is bought |
| quitting a run | from the pause menu: `autopilot: the match's quit state begins (run match 1, ..., Mercenaries phase N)` then `a run's match quits; Mercenaries phase N cleared`; `savedata.bin` must not change (a quit on 2026-11-04 wrote it) |
| Grab immunity (Chris's Iron Grip, Ada's Grapple Gun) | `grab immunity: cEm10ActNeckHang_PL by uEm10: thrown off (cEm10ActDmgFlyoff)`; the chainsaw: `... by uEm22: thrown off (cEm22ActDmgStaggers), the player let go (his action 0)`; an unknown hold: `a hold the mod does not know; left to the game`; `GRAB BROKEN` on the screen |
| Move speed (Excella's kills, a cryo elite's chill) | `move speed: arena N, x1.23 (bonus +0.230), running R units/s over 8.0 s` once an arena: R with a bonus above the same line's R without one (the run's motion plays faster) |
| Enemies' colours (any element gun, the flamethrower, an elite) | `enemy tints: uEm10 XXXXXXXX burn on N of M materials (the game's first: 1.00 1.00 1.00 1.00)`: the enemy orange while it burns (icy blue frozen, green poisoned), its own colours the moment it ends; an elite faintly its element's. No small flames or glows on them. If the game's first colour is not about 1 1 1 1, tell me: the colour may mean something else |
| U-8's grab in co-op (2026-11-29) | In a two-player run, let U-8 grab one player without a grenade in hand: they die, and U-8 moves again a few seconds later instead of standing still. `boss: uEm43 held uPl... N s in cEm43ActCatchKill (health 0); cEm43ActWait, it fights on` |
| U-8 and a grenade (Jill, Wesker or anyone but Chris and Sheva, 2026-11-29) | Carry a hand grenade, knock U-8 down and walk up to its open mouth: the throw plays and U-8 takes the blast. `u8 grenade: uPl02Jill (player 1) at U-8's mouth with N hand grenade(s): thrown (U-8's own grenade start)` and `u8 grenade: ... hand grenades N -> N-1` |
| The UI rework (2026-11-29): Naira and the buttons | Every amount reads ₦ and the number (HUD, shop, rewards, chests, toasts), never a box or "?"; every footer shows Xbox buttons (A green, B red, X blue, Y yellow, LB/RB), A and B swapped if the game's confirm is B. `overlay: menu font georgia.ttf, button letters ..., the Naira sign from times.ttf (menus) and arial.ttf (the rest)` (on the Deck maybe `drawn by the mod for N font(s) without it`) |
| The UI rework: SHOP | Tiles four to a row under a category tab row; LB/RB jump between categories; an upgrade tile shows LV 2 > 3; Price and You keep under the description; X restocks and Y organizes from any tile; the D-pad and the mouse walk the tiles. |
| The UI rework: REWARD and NEXT ROUTE | Rewards as rows with an icon tile, kind and rarity, X rerolls. NEXT ROUTE is the run's map: your road with ratings, YOU ARE HERE, the choices lit; up/down (and the mouse) pick a choice; its picture and details below. |
| The UI rework: the arena HUD | One player: the box's head says ARENA N OF M, the enemies LEFT and the rating; time and chain are full rows with bars; ₦ before the Naira; messages appear as framed strips under the box; no separate "Arena N  N enemies left" window. |
| Online start without a press (2026-11-29) | Online, between arenas: no A press needed; STARTING ARENA shows the next arena's picture, name, a ring and a tip, then the arena. `online: the stage's intro shots skipped` |
| Online specials (2026-11-29) | Online, Midnight Wesker on either machine (then swap): Q / LB+RB dashes (an enemy ahead: the lunge), X / LS+RS bursts; enemies hit react and die on both screens (none standing at zero), the kills count for you. Host's log: `special: dash ...`, `online combat: kill ... (a special)`; guest: `online specials: use N (dash) sent`, `the host applied up to use N`, and on the host `online specials: seat 1 use N (dash): ... applied`. Kills raise VIRUS on the panel (`charms: seat N carries uroboros_virus (online ...)`), a hit clears it; at 30 the burst button becomes Uroboros: no damage taken for 25 s, the strikes land. Negative control: BSAA Chris: no `online specials:` uses. |
| Online run length (2026-11-29, M11b B1) | Host: ONLINE CO-OP > RUN LENGTH, pick 8 ARENAS (open once a 4-arena run's hard boss is beaten); the ROGUE LOBBY shows `RUN   8 ARENAS`. The run goes past arena 4 (a regular arena, no boss route), and after arena 8 both get RUN COMPLETE and bank as a completed run. Host log: `online run: length long, no boss arenas online yet`. |
| The menus' new look, Kijuju Heat (2026-11-29) | Play menu > ROGUE MERCENARIES and its screens, a run's results, reward, shop, ORGANIZE, NEXT ROUTE, the online lobby: umber panels with a slanted left top and right bottom, orange and dark hazard stripes along the panel's top, the title in Anton (tall condensed), rows as slanted slabs, the cursor's row orange with dark words, rows rising in when a screen opens, the cursor's slab sliding in when it moves, the footer's buttons inside the panel (not on its slanted corner). Icons are hexagon badges. Log: `overlay: menu font BarlowCondensed-SemiBold.ttf, titles Anton-Regular.ttf, button letters BarlowCondensed-Bold.ttf` (on the Deck the same). |
| Online champion fights (2026-11-29, M11b B8's stand-in) | Both adapter.json: `"online_more_enemies": true`. An online SHORT run: arena 4 is a champion fight (the vote reads "Champion fight, the ..."): the stage's heavyweight alone, its boss bar under the counter on both screens with three PHASE pips and a `Champion: ...` toast; at two thirds and one third of its health four Majini come; when it dies any Majini left die with it and the run completes. Logs (host): `online combat: champion uEm20 (Executioner Majini) ticket=N, health 19200`, `online combat: champion health 8000/8000 -> 19200`, `online combat: the champion at 12000/19200 calls 4 adds`, `online combat: the champion fell; its 2 adds go with it`; both: `online combat: champion fight, the Executioner Majini`. |
| Elements online (2026-11-30, M11b B6) | Both on this build, online. Either player with an elemental gun (a gun refined to Epic with Incendiary or Toxic: every hit burns or poisons; Winter Rebecca's handguns and rifles: Cryo, a chill on about one hit in ten): its hits burn, chill, arc or blast on the host as offline, and an enemy a burn or poison kills counts as that player's kill (their kills on the results). On the host's screen the fire and frost show; the guest's screen shows the damage and deaths only. Logs (host): `elements: burn (incendiary) on uEm10 ...: ..., online seat 1`, then `online combat: kill ticket=N seat=1 remaining=N (a special)` for a burn's kill. |
| Continue an online run together (2026-11-30, M11b B9) | Both machines on this build. An online run of 8 arenas: after arena 1's vote and map travel, the guest quits the game. The host's stop screen: "The run is saved: CONTINUE ONLINE RUN picks it up". On both, ONLINE CO-OP shows CONTINUE ONLINE RUN first (ARENA 2). Host: CONTINUE ONLINE RUN, then RB in the lobby to invite. Partner: CONTINUE ONLINE RUN and accept the Steam invite. Both lobbies: SAVED RUN ARENA 2, CHARACTER and PERKS locked, the same characters as before. READY on both: arena 2 starts on the voted map, each player with their own items and health and the team box as they were, the HUD ARENA 2 / 8. A friend without that save in a continued lobby: READY waits ("The host goes on with a saved run that is not yours"). ABANDON SAVED RUN banks it instead. Logs: host `online lobby: goes on with the saved run N`, `online resume: the saved run N goes on at arena 2 on <map> (budget N)`; both `online resume: this player's saved items go back on (N cells)`; guest `online resume: the host's lobby goes on with this player's saved run N`; abandoned `online resume: the saved run was abandoned and banked (N credits)`. |
| Better starts (2026-11-30) | START RUN as Business Sheva: an Uncommon VZ61 at level 2 alone, 80 rounds; Warrior Chris: an Uncommon Ithaca M37 and 20 shells alone; Clubbin' Sheva and Jacket Leon: 200 Naira more from the start; BSAA Josh: an Uncommon level 2 SIG 556 and 80 rounds; Midnight Wesker and DSC Leon: their handgun at level 2 and 50 rounds; Winter Rebecca: an Uncommon PSG-1 and 20 rounds. The build's summary on the CHARACTERS screen says the same. |
| Online team box (2026-11-29, M11b B5) | Online, a shop between arenas, both machines on this build: player 1 ORGANIZE, pick handgun ammo, PUT IN TEAM BOX; the ammo leaves player 1's grid (toast `In the team box: ...`) and the TEAM BOX row under the grid lists it on both screens. Player 2 takes it (select the row with nothing picked): it lands in player 2's grid, gone from the box on both. Both press the same entry at once: one gets it, the other reads "Your partner took it first." A gun picked has no PUT IN TEAM BOX. Logs (host): `online box: seat=0 put 0201 x30 (cell 2) in the team box, entry 1`, `online box: seat=1 takes entry 1 (0201 x30) out of the team box`, `online intermission: seat=1 request=N accepted`. |
| ORGANIZE stays still on a pick (2026-11-29) | A run's shop > ORGANIZE: pick an item, put it back, pick another, move it. The header changes (MOVE <item> TO) but the panel and the cells do not rise in again; only the cursor's slab slides. The same online (CHOOSE A DESTINATION), and in PERKS when buying one (the credits change, the screen stays). Opening another screen still rises in. |
| Charm pictures made from your own game (2026-11-29) | A run with Midnight Wesker's Uroboros Virus perk, the Grapple Gun perk and Classic Jill (Reloading Tool): in the match's inventory and in ORGANIZE the virus is a vial of black and violet liquid with black tendrils, the grapple gun an M93R with a hook on a cable, the reloading tool three grenade rounds fanned over a small press; never a scarab or another treasure. Log: `gun looks: the picture at ... shows uroboros_virus.png (made from the player's pictures)`, in the menus `menus: uroboros_virus.png made from the player's own item pictures` when no sheet is loaded. |
| The game's own item pictures in the menus (2026-11-29) | The shop's tiles, rewards, ORGANIZE's cells and storage, the online shop and organizer, CREDITS' gun list show RE5's own pictures of each item (guns, ammo boxes, sprays, herbs, grenades); an element gun its tinted picture with its badge; the flamethrower and the Samurai Edge their own pictures (not the Gatling's, not the M92F's), in the game's ORGANIZE too. Log: in a match `menus: item pictures from the game's loaded sheet`; in the Play menu `portraits: the menus' copy of the item picture sheet read (1024x1760)`. |
| The arena HUD in the new look (2026-11-29) | Solo arena, today's layout: the strip a slanted dark slab with an orange edge, the score in Anton, a new rank as a slanted badge in its colour (its share under it), the weapon card with the gun's picture and its name in Anton, the specials' rings orange when ready. |
| Online selling (2026-11-29, M11b B5) | Online, a shop between arenas, either machine: ORGANIZE, pick an item, SELL (its price beside it; a gun shows "+"). The item leaves your grid, the toast says "Sold <name>", the shared Naira goes up on both screens. Then sell something as the guest. Host log: `online shop: seat=N sold XXXX xN (cell N) for N Naira`; the seller's: `online shop: XXXX xN taken out of cell N after its sale`. |
| Online combining (2026-11-29) | Online ORGANIZE: a green herb onto a green herb (a mix), two part stacks of rounds together, rounds onto their gun. The hint reads "Combine the two." and the cells change as offline. Log: `organize: XXXX + XXXX -> XXXX (made)` or `organize: XXXX xN put together with cell N`. A full grid with two stacked herbs: "No free cell for the mix". |
| The guest sees the run length (2026-11-29, M11b B1) | Host: RUN LENGTH 8 ARENAS before hosting. The guest's ROGUE LOBBY card row reads `RUN   8 ARENAS`; in the arenas both HUD strips read `ARENA 1 / 8`, `ARENA 2 / 8`... (ENDLESS: no total). |
| More enemy classes online (2026-11-29, M11b B7, the user's pick `test`) | Both adapter.json: `"online_more_enemies": true`. An online run on each of the five maps: the other regular classes (not only the town Majini) appear on both screens, move, take hits and die on both. Note any enemy seen on one machine only. |
| Online boss probe (2026-11-29, M11b B8, developer) | Both adapter.json: `"online_boss_probe": 506` (Wesker; 309 Jill, 103 Uroboros); the host also `"developer_mode": true`. Online arena: the host opens the overlay's online test panel, "Host: spawn boss probe (Wesker)". Both logs: `resources: online boss probe uEm81 ...` at the stage's load, then `online boss probe: host ...` and, if it reached the guest, `online boss probe: guest first sees its Wesker` with its position, health and action every 2 s. Shoot it from both sides and note what each screen shows. |
| HUD modules (2026-11-29, the page "HUD Builder") | Solo arena: the top left strip (ARENA 3 / 12, time with its par bar, Naira, keys for a character who needs them), the score line under it (the last kill's points fading, CHAIN while a chain runs, CLEAN while unhit), a thin bar to the next rank, the kills line. The rank badge (top right) only on a new rank, then gone; RE5's own ARENA text no longer at the top left. Wesker with the Uroboros Virus: its meter over the special rings. A boss arena: a red bar and phase pips under the game's counter. Switch guns: the card above the health ring for 4 s. Log: `hud: layout from ...\hud.json (0 values kept at refined A's)`. |
| Map pictures (2026-11-29, the page "Map Pictures") | The run map, NEXT ROUTE rows and the loading card: each map shows the picture chosen on the page (Public Assembly and its campaign area: the chapter 1-1 end scene; Volcano: the lava; Spencer Mansion: the mansion at night). Log: `portraits: map pictures for 32 maps (0 left out)`, then `portraits: ... loaded for stage N`; no `not read from`. |
| No reroll before the last arena (2026-11-29) | The shop before a run's last arena (arena 4 of 4, 8 of 8, 12 of 12 without the finale) sells no REROLL; earlier shops, endless runs and the shop before arena 12 when the finale follows still do. |
| Online lobby and travel (2026-11-29) | Online as host: pick Rebecca (or Barry, Josh, Excella), READY: no crash (`online lobby: seat 0's costume slot 17 has no Mercenaries record`). READY before the guest joins: the guest sees your character (`costume slot N sent again to the partner`). Clear an arena, both vote (the host last too): both travel (`online map: host captured equipment`; if not, `online map: host cannot capture ... <why>` says why). In a Rogue screen online your character stays still (`online menu: the player's controls held`). ORGANIZE: rounds onto their gun load it. Wesker's dash online: his own dodge on the other screen. |
| Online more enemies (2026-11-29, a switch) | Host's adapter.json: `"online_more_enemies": true`. Online on Public Assembly or The Mines: Majini variants and the big ones come too, on both screens, their kills counted. Host's log: `online combat: more enemies on ...`, `online combat: spawned ... uEm11 (more enemies)`; any `is not in memory on this stage` names a class the stage lacks. If the guest's screen misses an enemy the host has, that class does not replicate: say which. |
| Online guns (2026-11-29) | Online, in the shop's GUNS tab: a gun you do not carry (with its picture); buy it: it lands in a free cell of your grid with a full magazine, both machines see the Naira go down. A weapon reward online: the gun in your grid. With a full grid: the purchase is refused before the Naira goes ("does not fit"); a weapon reward is paid as Naira. Logs: `online intermission: seat=N request=N accepted`, the buyer's `online shop: ...` lines; no `grant ... is unsupported`. |
| Online upgrades (2026-11-29) | Online, in the shop: an UPGRADES tile for one of your guns ("UPGRADE M92F", "LV 1 > 2"); buy it: BOUGHT, the Naira goes down for both, your gun's magazine grows and fills (capacity, reload). Host: `online shop: seat=N bought "Upgrade ..."`; the buyer: `online upgrades: 0101 raised by 1`. A REFINE tile: buy it; when the gun reaches an element, CHOOSE AN ELEMENT shows two elements and RANDOM; pick one: `online element: seat=N's <gun> gets <element>`. |
| Score box (2026-11-29) | Solo and online: the arena box shows the score big, "+450 x1.6" after each kill, five letter boxes lighting C to S+, the next mark and what it takes, CHAIN and CLEAN chips; online both players see the same score. Split screen: SCORE and the next letter in the team strip, each player's CLEAN in theirs. |
| Score climb (2026-11-29) | In an arena: the box's SCORE climbs with each kill, the head's letter lights C, B, A, S, S+ as the marks pass, CLEAN rises every 10 s without a hit and drops to 0 on a hit; the clear's message says the score and the bonuses (Untouched, Quick, Finisher). rm_events.jsonl's arena_completed has score, score_par, plus, bonus_*. |
| Online travel (2026-11-29) | Online: vote, the next arena loads within seconds of the results (no 95 s wait). `online return: results screen at 10, back pressed (game work +0x18 = 6)`, then RE5's lobby (`online entry: screen=4 state=0->1`) and the match. |
| Online vote map and charms (2026-11-29) | Online vote: the map shows the arenas played with their letters, YOU ARE HERE and the choices with their pictures. Wesker's Uroboros Virus shows its own picture and name online, not a scarab. |
| Online start with a gun perk (2026-11-29) | Online with a supply perk that gives a gun (Wesker's Hand Cannon, Chris's shotgun): the arena starts and the gun is in the grid with a full magazine. `online startup: seat 1 starts with 011B too (a fresh gun, 5 rounds)`, then `guest snapshot revision 1 accepted`; a refusal names its reason (`seat N's starting inventory refused: ...`). |
| Online return after a stop (2026-11-29) | Stop an online arena (the guest leaves): both machines land on ONLINE CO-OP. `online return: RE5's lobby is up ...; the host leaves it first` / `the guest waits for the host`; never 3 minutes of black (after 25 s: `the game's own screen is shown`). |
| Co-op stage change with a player down (2026-11-29) | In split screen let one player die, clear the arena: no dying sound as the next arena loads. `audio: a co-op match ends with a player down; the game's sound is muted until the next arena runs`, then `audio: the game's sound is back (the next arena runs)`. |
| Keyboard prompts (2026-11-29) | Use the keyboard in the shop: the footer and tiles show keys (Enter, Esc, R, F, Q/E); R restocks, F organizes, Q/E change tabs; touch the pad and the Xbox buttons come back. `match ui: the prompts follow the keyboard now` |
| Split screen's vote (2026-11-29) | Split screen: the first player out of the shop waits; then one map fills the top, gold and blue cursors, each half shows its player's arena; the mouse clicks arenas on the big map. `split screen: the vote's map on the whole screen` |
| The UI rework: the Rogue lobby (online) | The arena's banner with its chips, your card (bust, character, skin, perks with rarity, CHOOSING/READY) and the partner's (their state; their character once READY); A CHARACTER, X PERKS, Y READY, B LEAVE, RB INVITE (private host alone); the mouse clicks the bar's buttons. |
| Uroboros, his own body (Midnight Wesker with the virus, the test DLL over 0.3.0d; take the virus before the arena you transform in) | The stage's load lists `uEm82` and `uEm8c` (with the run's loads). Pressing the burst at 30: `uroboros: uPl03WeskerCos1 transforms ... his Uroboros body and arm ready, the kneel`; `special: boss motion pawn\em\em82\motion\em82atk 01: N of M body tracks ...`; `uroboros: his body on (em8200): joints 133 -> 94, materials N -> M; the arm XXXXXXXX on his root, 7 of 7 joints linked to his (lists in slots a and b, its wait playing); K guns out of sight` (fewer than 7 linked: the arm hangs loose) (a `NO`, `REFUSED`, `not made` or `stays himself`: tell me the line); `uroboros: the arm after 1 s: motion 0200..0300, frame F of T` (the frame moving: it animates); `uroboros: the blast (600): ...` as the mass comes down. In game: he kneels as Wesker, becomes Uroboros Wesker (black body, the tentacle mass on his right shoulder), the mass wraps him, rises and slams; no gun in sight. The strike button: `uroboros: strike 1, the lash`, then `the lash lands (700): ...` about 1 s in (the mass thrown ahead); the next press `the slam`, `the slam lands (840)` as it hits the floor; the third `the javelin`, `the javelin lands (1050)` (a line 15 m ahead); no `no boss move for uroboros_...` lines. It lasts 25 s and comes back 30 s after it ends. 2.2 s before the end: `the mass folds in, he rises`, `uroboros: his own body back (its end): yes, joints 133; the arm taken away`; his guns back. Watch for: the arm floating away from his shoulder, the arm frozen, the game closing at the swap (the last log line says where) |
| Uroboros (Midnight Wesker, Perfection, 30 kills without a hit) | The info panel's VIRUS cell counts 1..30 and says `ready`; the burst ring reads UROBOROS. Pressing it: `uroboros: uPl03WeskerCos1 transforms at 30 stacks for 12.0 s [...]: its scene 2.4 s, N enemies held, the boss Wesker's kneel, the camera turns around him`, `held: uEm10 XXXXXXXX still (Uroboros's scene) for 2.4 s, 3 layers` lines, `uroboros: N of his 57 materials wear the crust (M not their model's own)` and `uroboros: N of his materials dark` (0: tell me); the scene's motions `special: boss motion 72 / 73 / 75 done` (no 20: the dash is gone), `uroboros: the scene over after 2.4 s (the camera's view built N times)` (0: the camera hook is not reached), `uroboros: the blast (600): ...`. In game: the enemies freeze, the camera circles him, he kneels and darkens, the blast throws those near. Then 12 s: hits do nothing and he does not flinch; a grab breaks (`grab immunity: ...`); the dash button lashes (`uroboros: strike (700, his kick): ...`, red lashes on screen); 1.8 s before its end `uroboros: the virus leaves him (his stagger and recovery)`, `uroboros: N of N materials have their own maps again`, then `uroboros: over after 12.0 s`; a strike (`special: boss motion C8 done`) leaves him facing the way he struck. The burst button bursts during the 120 s after |
| Dogs (a run from the second arena, The Bridge or the Ship Deck, threat 3 or 4 arenas) | `director: uEm30 is placed with cSetInfoEm30 (enemy fields yes, Majini fields no)`, then dogs come and hunt you (run, bark, bite); from threat level 3 the arena line names `uEm30` among its guests on every map. Never more than 3 dogs alive at once in solo (4 with two players). If a dog stands still, spawns under the floor or the stage hangs, tell me the map |
| Classic Jill (Last Escape) | Her special ring reads PERFECT DODGE. Pressed as a Majini swings: `special: perfect dodge (uEm10 in cEm10ActAtk...) dodged, N held, 3 sure crits`, PERFECT DODGE 3 SURE CRITS on screen, the enemies near her stand still 1.5 s, no hit lands and she does not flinch; her next shots crit. With no blow coming: `special: dodge (no blow coming)`. The Reloading Tool in her grid (its picture: three round boxes on a press); every 8 kills two flame, then acid, then freeze rounds in her grid; they load into the launcher and fire |
| Scavenger, Separate Ways | Scavenger: herbs stay herbs; now and then a kill `build: a kill refills XXXX N -> M of K`. Ada's Red Dress: pickups stay what they are; a rifle headshot `level perks: a psg1 headshot on uEm10 (...), its round back` |
| Uroboros Wesker (Volcano) | His health bar starts at 8000 (times the run's length: 12000 on a 12-arena run); body hits count for 60 percent. The timed specials alternate `cEm82AtkGroundHitStart` and `cEm82AtkJavelinThrow`; if he begins his arm dance himself, `boss tuning: Uroboros Wesker's arm dance (cEm82AtkArmDancing) cut, his wait instead`, and no hit throws you across the arena |
| Plagas (any Majini headshots) | `head burst: uEm10 XXXXXXXX grows its Plaga (N health): it fights on, counted when that dies`; the Plaga form fights; one kill (`enemy ... died ... counted`) when it dies, none when it comes out |
| Cryo flamethrower | 2 s in the flame: `elements: freeze (... (flamethrower)) on uEmNN ...`; a Majini plays the game's freeze, any other enemy `held: uEmNN XXXXXXXX still (frozen, no ice of its own) for 3.0 s`; it stands still, blue. The flame's sound plays while firing and stops when you let go (if it keeps playing after, tell me) |
| The Drilling Facilities' boat | A jump down logs `jump down: player 1 from X Y Z on campaign_s204`; at the boat `jump down: refused within 15 m of 28544 -92638` and NO WAY DOWN HERE; anywhere a jump down that holds you 6 s: `jump down: player 1 held ...; moved to ...`. If people still get stuck there, the `jump down: ... from` line before it says where |
| A charm's picture in the grid | `gun looks: N copies of the picture sheet loaded`, then `the picture at 102,1122 of XXXXXXXX shows uroboros_virus.png` for each copy: the Virus in the match's grid, not a treasure |
| Charms (Clubbin' Sheva, Wesker's Perfection, Ada's Grapple Gun) | at the first arena `charm:fidelity_card: item 0419 x1 -> ...` (or `charm 0419 came in cell N, outside the grid; moved to cell M`), `charms: item 0419 is named Fidelity Card`, `gun looks: the picture at 204,1020 shows fidelity_card.png`, `charms: seat 0 carries fidelity_card`; a third chest's notice starts `FIDELITY CARD`; Perfection's stacks and their loss are telemetry `perk_triggered` (`kill_stack`, `stacks_lost`). In the grid: the card, the vial, the grappling gun pictures with their names |
| Ada's flip (the Grapple Gun charm in her grid, the special button) | `special: flip dodged, away from uEm10: ...` with the enemies struck; untouchable while it plays. Without the charm in the grid: the special is refused (`needs its charm in the grid`) |
| Grenades (Grenade Pouch, Squad Tactics, Fire Pouch, Flash Pouch) | `grenades: a hand grenade's hit on uEm10, N damage x1.50`, `grenade_blast: a blast hit N, 2.0 m wider reached M more ..., 4 bomblets`, `grenades: a bomblet went off, N enemies within 2.5 m took D`; `grenades: an incendiary grenade sets uEm10 burning`; `flash pouch: seat 0 threw a flash grenade`, `flash pouch: it went off by uEm10; N more stunned (the masked)`, `... stun plays again` |
| Scavenger's rounds, Ammo Belt | every gun and their rounds empty: after the wait `scavenger: every gun dry; 10 of 0201 for the m92f`, the notice `SCAVENGED   10 ROUNDS`; with Ammo Belt the arena's first handgun stack reads 75 (was 50) |
| A supply gun of the starting gun's kind (Leon's Matilda, Sheva's Close Support, Ada's Machine Pistol on Assignment) | `inventory: m93r takes the place of 0102 ...`, then `inventory: 0102 went; the hands hold m93r (cell N)`; Sheva's VZ61 just becomes rare (telemetry `perk_triggered` `starting_gun`) |
| Female Majini's reactions (Public Assembly, any element or the flamethrower) | `elements: uEm11 reactions: DmgFire=... DeadHeadExplosion=...` once (every number not -1); then they burn, freeze, stagger and fly like the men |
| A burst head is a kill (headshots, crits) | `head burst: uEm10 XXXXXXXX began cEm10ActDmgAppearPlaga (N health) after the player's hit: dies instead, its head-burst death started` when the game would have grown a Plaga; `head burst: ... in cEm10ActDeadHeadExplosion with N health left: taken` when a burst head kept health. No Majini walks on after its head bursts |
| Element guns' looks (a gun with an element: Excella's Field Trials gives every gun one, or refine one to Epic) | at the start `gun looks: 40 gun pictures in id\jpn\cockpit\cp05_360_nomip_bm, 40 model folders`; in a match `gun looks: the picture sheet found (pool 1)`, `gun looks: the picture at 408,0 shows incendiary` (the M92F's; its colour and badge in the inventory, the rings and ORGANIZE), `gun looks: pawn\wp\wp02\model\wp0200_BM (9 levels) shows incendiary` (the gun's model in that colour); no effect on the gun in hand (taken out); after the run `gun looks: the picture at 408,0 is the game's again`, `... is the game's again` for the model. Not expected: `the picture sheet is not the 1024x1760 DXT5 expected`, `left alone` |
| Scavenger, Chemist | at the arena's start `world: drops: the game's own, ammo and recovery items as ammo for the gun in hand` / `, swaps 0301->0309 0305->0309`; on a pickup `world: picked up 0305, given as 0203 (ammo for the gun in hand)` / `given as 0309 (a perk's swap)` |
| stack perks | `build: item 0204 stacks to N (was M)` (Sharpshooter rifle, Weapon Expert handgun, Point Man machine gun, Magnum Specialist magnum rounds) |
| new weapons | from a reward or the shop `shop: weapon 011E created ...` (M93R), `0122` stun rod, `0125` grenade launcher, `010D` rocket launcher, `0121` flamethrower; in ORGANIZE `itembox pictures: 0121 gets item_135` (the flamethrower takes the Gatling's picture); a missing model would end the game with `Failed open file ... wpNN00.mod` |
| Twin Fury, Backup | `enemy XXXXXXXX died (health reached zero): counted, N remain (by the special)` |
| health | `build: maximum health A -> B (xM)` |
| specials refused | `special: slot N pressed while <action or paused / the item screen / a mod screen / down>; not used` |
| enemy stagger states | `enemy states: uEm10 cEm10ActDmgHead after a hit (a lunge's stagger)` (once per class and state) |
| item screen | `hud: item screen flag 0 -> 1` when the in-match inventory opens (if the hypothesis holds) |
| carried items | `carried: item XXXX was used up, removed` before `carried: item XXXX xN -> ...`; `inventory: XXXX xN did not fit after the stage change; kept in the run's storage (ORGANIZE)` |
| Organize pictures | `itembox pictures: 011F gets item_13e and its model`; `... the run's guns in the screen's item table: ok`; `... the screen's item table restored: ok` after it closes |
| Wesker's turn | `special: turn to A done; facing B now (on target)`; `special: lunge reached uEm10 (cEm10ActDmg...), facing it: the game's melee finishes it` |
| computer partner | `partner: slot 2 uPl04JoshCos1 control 1, N m from the player, action ..., hp ..., items: 0101 x1 ...` (any second player, every 5 s) |
| Josh's backup (E22) | `extras queued: ... uPl01ShebaNormal` on every stage of a Josh run; `partner: uPl01ShebaNormal (character 1, costume 0) added in slot 1 ... (backup)`; `special: backup used: uPl01ShebaNormal joins for the arena`; `partner: the save's player entries put back: ok`; `partner: N m away ...; moved beside the player`; every 3 s `partner: N m from the player (player at ..., hp N, action), her action, hp`; hits `enemy_hit ... player=1 local=0 ... by=uPl01ShebaNormal`; at the stage change `partner: match over; game work's slot 1 put back`; when she cannot be added: `partner: not added (backup): ...` and the covering fire |
| code fixes | `code fix: a Majini's bomb death takes Reunion's effect (Excella's finisher): applied` at start |
| missing model | `game fatal error (the game shows it and exits): Failed open file. ...\pawn\wp\wpNN\model\wpNN00.mod`: an archive no list loaded; add its item to the run's preloads |
| specials input | `special: lunge ... [XInput pad]` / `[keyboard]` / `[DirectInput pad]`: the device that triggered it |
| Wesker's dodge | `special: dodge running as cPlAction_pl_act_avoid_front`; `special: the dodge never started (...)`; `special: dodge still running after 1.5 s (...); back to relax` |
| burst | `special: burst: reacts killed ... [device]` |
| stuck enemies | `director: uEm10 stuck 12 s at x y z, N m from the player; moved to x y z (copies)`; `one of the last, quiet` |
| Organize guard | `itembox guard: on (no Buy, no Upgrade)`; `itembox guard: Buy refused` / `Upgrade refused` |
| shop | `shop: new stock (N supplies)` |
| Wesker's moves | `special: dash X of 5.0 m (clear (flags F) / wall at Y m (flags F)[, floor at N percent])[, hits: killed reacts ...]`; `special: lunge X m (uEm10 at N m, ...)` then `special: lunge strikes uEm10: reacts`; `special: burst (N enemies on him): reacts ...`; `special: yaw ... does not match his facing` if the facing write is skipped |
| quitting a run | `autopilot: a run's match quits; Mercenaries phase N cleared (no save screen, no save)` |
| enemy threat | `arena N: <MAP>   <ROUTE> (stage S, enemy threat L)`; the director's spawn lines show each class and weapon (`arm 70150`: the weapon class uWp50, graded in `economy.json` `enemy_threat` `weapons`) |
| kills not by the player | `enemy_hit ... killed=1 by=<class>` |
| borrowed boss moves | `resources: list 4 (enemies) extras queued: ... uEm84` (Jill) or `uEm80` (Wesker); `special: boss motion pawn\em\em84\motion\em84atk 0A: N of M body tracks and N of M in all reach uPl02JillCos2's joints, 91 frames (slot 15)`; while it plays the player's action is `cPlAction_pl_act_test`; `special: boss motion 0A done: 91 frames in X s at speed 2.0`; `special: boss move dual_smg over (done) after X s, step 2 of 2, N m from where it began; back to relax`; `special: the hold ran after N requests, X s` when it took more than one; a hit with no reaction during it: `special: a no-reaction hit (cPlAction_pl_act_setEventAct_wait) during dual_smg step N; the hold is asked for again`, then `special: the hold is back after a no-reaction hit, X s`; when not: `special: no boss move for <move> (<why>)`, `special: boss move <move> over (the hold never started: <action>, N requests)` |
| elements (rarity remake) | `elements: uEm10 reactions: DmgFire=134 DmgIce=135 DmgSulfate=136 DmgFlash=137 DmgFlyoff=115 DmgYoroke=124 DeadHeadExplosion=149` (a class's reactions, once); `elements: burn (Incendiary) on uEm10 <unit>: 0 damage, 50 per second for 3.0 s, 0 range, 1 reached, its own reaction` (the first 12 of each kind per match: burn, poison, freeze, shock, arc, ignite_around, execute, explode, shatter, overkill, refill); the kills they cause: `enemy <unit> died (health reached zero): counted, N remain (by the special)`; with `probe_hits` the first 40 hits: `hit: m92f, magazine N left, x1.00, N procs[, frozen]` |
| refines | `chest N: CHEST   ...   M92F REFINED TO EPIC`; telemetry `weapon_refined` (source reward, shop, chest, dev) |
| mod skins | `mods: <game>\RogueMercenaries\mods: sheva_hound_wolf missing uPl01ShebaCos4.arc; excella_experimenter installed;` (at start and on SKINS); `mods: excella_experimenter wears its mod (1 files read from the mods folder)`; `files: ...\uPl05ExcellaNormal.arc read from ...\mods\...`; `mods: opening https://www.nexusmods.com/... (ok)`; with dev `openlog on`, `files: the game opens ...` |
| boss arena | `director: boss uEm40 at x y z, N m from the player (N m above), cEm40Act...` every 5 s; `director: uEm40 stuck 8 s at ...; moved to ...` when it stops closing in |
| specials while dying | `special: slot N pressed while dying; not used` |
| start move | `match start: the player is not placed yet (0 0 0); moving to the map's start later`; `warp: N places hold the unit's position ..., more than a unit has; not moved` |
| run-planned guests (M3.3) | `run map: arena N: 204 dockside_push +uEm14 +uEm32 -> 0 1` (each node's guests); at a stage change `resources: stage S brings the run's guests: uEm14 uEm32` and `resources: list 4 (enemies) extras queued: ... uEm14 uEm32 uEm0d ...`; `arena N: <MAP>   <ROUTE> (stage S, enemy threat L, guests uEm14 from 4, uEm32 from 4)`; `director: uEm14 (arm 7016D, ...)` spawn lines for them; a guest whose archive did not load: `director: uEm14 is not loaded on this stage; not spawned, dropped for this arena`; telemetry `arena_started` `guests` |

## M9 test matrix

Every character x host (Windows, Proton on the Steam Deck) x run length (4, 8, 12 arenas; endless
apart) as a full run, with co-op and the plugin loader as extra columns; soak (the longest runs and
play session) and saves (where each profile load came from). It is filled from the mod's own
telemetry, so playing is all it takes:

    python scripts/test_matrix.py                      the PC's logs
    python scripts/test_matrix.py C:\deck-logs=proton  more folders (the Deck's AppData\Local\RogueMercenaries\logs copied over)
    python scripts/test_matrix.py --since 2026-11-24   only recent runs

From the release after 0.3.0 every run_started says where it ran: `host` (windows or proton, with `host_version`),
`loader` (dinput8: the game's dinput8.dll; plugin: another loader's), `plugins` (the other mods
it loaded), `unlocked`, and `mod_version` is the release's (it was the core library's 0.1.0-dev);
older runs take the host named after the folder. A cell is `Ndone` (N runs finished), `aN` (the
best arena, none finished) or `-`. The list at the end is every cell with no full run yet.
Save corruption is covered by the core tests (`tests/test_persistence.cpp`: checksum, the .bak
kept only while valid, the .tmp rename, a corrupt file set aside); the matrix shows any load
that came from the backup or had errors.

## Commands

Run from the repository root in PowerShell. CMake/CTest are not on PATH; the scripts locate the
Visual Studio copy. For manual commands set
`$cmake = "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"`
and `$ctest` to `ctest.exe` in the same folder.

- Configure + build + test both architectures (x64 -> `build\x64`, Win32 -> `build\win32`; exits non-zero on any failure):
  `powershell -ExecutionPolicy Bypass -File scripts\build_core.ps1`
  Options: `-CoreOnly` (only `rm_core`, `rm_tests`, `rm_sim`; skips `adapters\re5`), `-Config Debug`, `-SkipX64`, `-SkipWin32`.
- Manual configure/build (one architecture):
  `& $cmake -S . -B build\x64 -G "Visual Studio 17 2022" -A x64` then `& $cmake --build build\x64 --config Release --parallel`
  (Win32: `-B build\win32 -A Win32`). CMake options: `RM_BUILD_TESTS` (ON), `RM_BUILD_SIM` (ON), `RM_WARNINGS_AS_ERRORS` (ON).
- Automated tests via CTest (14 entries: one per tag, an untagged safety net, the ZIP fixture and the Python `zipfile` reader):
  `& $ctest --test-dir build\x64 -C Release --output-on-failure` (same for `build\win32`).
  Last result (2026-10-27): `100% tests passed, 0 tests failed out of 14` on both x64 and Win32.
- Catch2 directly: `build\x64\Release\rm_tests.exe` (all; last result `All tests passed (120272 assertions in 63 test cases)` on x64 and Win32),
  or by tag, e.g. `build\win32\Release\rm_tests.exe "[persistence]"`. Tags: rng, content, perks, weapons, economy, shop, rewards, routes, run, persistence, telemetry, zip.
- Independent ZIP check (also run by CTest): `python -I tests\check_zip.py build\x64\test_output\stored.zip build\x64\test_output\diagnostics.zip`.
- Simulator (10,000 runs, deterministic; identical output from the x64 and Win32 builds):
  `build\x64\Release\rm_sim.exe --runs 10000 --seed 1 --config configs --out build/sim --date 2026-10-27 --log-runs 3`
  Writes `build\sim\summary.json`, `build\sim\summary.md` and (with `--log-runs N`) `build\sim\sim_events.jsonl` for the first N runs.
  Exit code 0 = all invariants pass, 1 = an invariant failed, 2 = usage/config error.
  Other options: `--capabilities all|none|<comma list>` (e.g. drop `heal` to check capability gating), `--policy mix|random|greedy|safe`.
  Publish: `Copy-Item build\sim\summary.md research\sim\summary-<date>.md` (current: `research/sim/summary-2026-10-27.md`).
- Content validation only: any `rm_tests "[content]"` run loads `configs/` and fails with the loader's error list if the data is invalid
  (it also checks that every perk the menus list names an icon whose `configs/icons/<icon>.png` exists).
- Menu icons: `python scripts/make_icons.py [--sheet]` redraws `configs/icons/*.png` (`--sheet`: `build/icons_sheet.png` for review).
- Runtime (RE5, game must be closed first; all scripts restore what they change):
  - Switch the game to 1280x720 windowed + VSync for tests / restore the player's config:
    `scripts\game_config.ps1 -Mode test` / `-Mode restore` (original kept in `build\backup\config.ini.original`).
  - Install / uninstall with a manifest (never overwrites foreign files, checks the exe hash):
    `scripts\deploy.ps1 -Mode install -AdapterConfig configs\adapter.test.json [-ConfigDir <content>] [-FromZip dist\RogueMercenaries-<version>.zip]`, `-Mode uninstall`, `-Mode status`.
  - Unattended smoke run (Steam launch, muted, background; logs + in-process frame captures to `build\runs\<stamp>-<label>\`):
    `scripts\smoke.ps1 -Dll build\win32\adapters\re5\Release\dinput8.dll -AdapterConfig configs\adapter.dev.json -Seconds 30 -CaptureAt "10,20"`.
    With `dev.ui_demo: true` the mod walks a scripted run (sandbox profile) through every panel for UI captures.
  - Interactive control (needs an otherwise idle PC: sends input to the game): `scripts\gamectl.ps1 -Action launch|keys|capture|close|reap|status`;
    `-Keys` accepts key names, `down=`/`up=` holds, mouse buttons and `move=dx/dy`.
  - Full automated run with real kills (Mercenaries Solo, Public Assembly, Chris; small-budget test content):
    `bash scripts/autoplay_run.sh build/testcontent configs/adapter.autoplay.json 3 [rounds]`
    (`adapter.autoplay.json`: invulnerable, x4 outgoing damage; never ship it). Optional `PRE_COMMAND="unlock perk <id>"`.
    Safety gate: the script aborts without further input if the game does not enter The Mercenaries (mode 0 -> 2).
  - Director and HUD checks from the Play menu (game started with `bash build/restart_to_play_menu.sh configs/adapter.director.json`;
    each saves and restores the profile and closes the game): `STAGE=<n> bash scripts/test_director.sh` (enemies come, arena clears at
    its budget), `STAGE=<n> bash scripts/test_hud.sh` (no clock or score in arena 1, the screens between and arena 2; the kill cap
    no longer ends the match; captures in `build/runs/<stamp>-hud/`), `bash scripts/test_preload.sh` and `bash scripts/test_weapon.sh`
    (a foreign enemy and a gun outside the loadout, preloaded, spawned, created, equipped and fired), `STAGE=<n> bash scripts/test_shopgun.sh`
    (a gun bought in the shop is carried to the next stage and fired there), `bash scripts/test_chest.sh` (a placed chest opens when shot),
    `STAGE=<n> bash scripts/test_chests.sh` (a run blocks the stage's statues and places its own chests in arenas 1 and 2);
    `bash scripts/test_twinguns.sh` (E16 spike, Jill Battle Suit: dev `twinguns`, `twinfire N`, `twinguns off`; the log's
    `dev twinguns: gun N ... attached`, `dev twinfire N: N shots fired`, and `enemy_hit ...` lines for the shots;
    `SPECIAL=1 [DEVSPECIAL=1] [USES=n] [NOGUNS=1]`: Twin Fury itself n times, with or without the guns);
    surveys: `STAGE=<n> bash scripts/survey_objects.sh`, `bash scripts/survey_chests.sh` (all stages, writes `research/chest_survey.json`).
  - Campaign areas (M5): `NUMBER=<n> bash scripts/test_stage.sh` (does stage n load and keep running), `bash scripts/survey_campaign.sh`
    (several stages: captures, own spawns, objects), `NUMBER=<n> bash scripts/dump_stage_sets.sh` (set records), `python scripts/campaign_maps.py <n>...`
    (director maps from the AI waypoints), `NUMBER=<n> bash scripts/test_campaign_arena.sh` (a director arena there); `python scripts/arc_extract.py <arc> [type...]`.
    `STAGES=".." bash scripts/vet_campaign.sh` (start views and player positions of candidate stages), `bash scripts/check_campaign_arenas.sh`
    (a director arena on every campaign map), `bash scripts/test_rotation.sh` (a run from a campaign area to a Mercenaries stage), `NUMBER=<n> CLASS=uEmNN [EXTRAS=..] [FIRE=n SETHP=n] bash scripts/test_boss_spawn.sh` (a boss candidate in an
    area: spawn, health, gunfire, death; `configs/adapter.boss.json` logs every hit), `bash scripts/test_run_map.sh` (a whole run
    through the run map: each stage change must load the chosen node's arena), `bash scripts/test_native_shop.sh` (M7.1: the game's
    Organize/Buy screen from the SHOP with the run in it, a reload upgrade on the M92F, its slot levels after the screen and in
    arena 2; backs up `savedata.bin` to `build/backups/` and prints its hash before and after, which must match),
    `[COSTUMES="3 6 .."] [NEXTMAP=<key>] bash scripts/test_native_shop_roster.sh` (the same screen with each character: restarts the game
    per costume slot, opens and closes the screen untouched, prints the grid before, after and in arena 2 and whether the first aid
    spray's archive is loaded there; same save backup and hash check),
    `[SKINS="chris_warrior .."] bash scripts/test_builds.sh` (M8: each skin's build in a run of its own, with
    `configs/adapter.builds.json` (debug log with every hit's breakdown, invulnerable): the inventory at the start, three shots
    at an enemy of a class the stage loaded, the rewards and the shop, Clubbin's free NEW STOCK; same save backup and hash check),
    `MODE=die|finish bash scripts/test_run_results.sh` (M7.3: the end of a run; `die` with `configs/adapter.mortal.json` lets the
    director's enemies kill the player in arena 1, `finish` clears every arena; the game must go back to its Play menu by itself
    with the mod menu open on RUN RESULTS, which is captured with the main screen and CREDITS; same save backup and hash check),
    `NUMBER=<stage> CLASS=uEmNN [LETHAL=1] [TARGET=1] bash scripts/test_boss_hits.sh` (a unit pinned in the line of fire at
    seven sides and shot: hits per side, with health 1 its death; a Majini, `CLASS=uEm10 HOLDHP=30000`, is the control),
    `STAGE=<boss map> CLASS=uEmNN bash scripts/test_boss_arena.sh` (a boss map's arena end to end: spawn, health, hits, a
    killing shot, its fall, the screens), `STAGE=<boss map> CLASS=uEmNN [CONFIG=configs/adapter.mortal.json] bash
    scripts/test_boss_idle.sh` (the boss left to fight the player, captures every 5 s),
    `[STAGE=<n>] [CLASSES="..."] [FIRE_MS=3500] [GUN=0121] [EFFECTS=none] bash scripts/test_flamethrower.sh` (a gun held on one
    class after another: hits, each class's health and actions, the gun's state; `gamectl` holds a button with `lclick:<ms>`,
    `lclick+<ms>` is a tap and a wait; a few classes at a time, or some are not loaded and their spawns refused),
    `COSTUME=<n> MODDIR=<a mod's nativePC_MT> FILES="<archives>" [CONTROL=1] bash scripts/test_skin_mod.sh` (a costume read
    from a mod's folder in a plain match, captured; CONTROL=1 without it), `[OPEN=1] bash scripts/test_mod_skins.sh` (supported
    mods as a player meets them: one mod unzipped into RogueMercenaries\mods, SKINS with the other one missing, a run in the
    original outfit and then in the mod's, the game's files hash-checked),
    `[STAGE=<n>] [CLASS=uEmNN] [REACTIONS="DmgFire ..."] bash scripts/test_reactions.sh` (an enemy class's own reactions
    started by the mod, each captured: which play, which the class lacks; never list `DeadArmyBurn`, it ends the game),
    `[STAGE=503] [CASES="burn freeze shock toxic blast exotic"] bash scripts/test_elements.sh` (the rarity remake: the gun in
    hand made each case's gun with dev `gun`, a Majini brought into the line of fire and shot; the elements' lines counted,
    frames captured; then dev `refine`),
    `[PART=1|2] bash scripts/test_ladder.sh` (the ladder: part 1, no boss beaten, a short run
    straight from START RUN through its Uroboros to RUN COMPLETE, the profile must then hold `short:easy`; part 2, the short hard boss
    beaten (`scripts/profile_edit.py` rewrites the profile with a valid checksum), START RUN must open RUN LENGTH and its second row
    start an 8-arena run; the profile is restored, the save checked), `bash scripts/test_resume.sh` (a run goes on after a quit and a crash),
    `NUMBER=<n> bash scripts/test_grab_hang.sh` (enemies left to grab the player), `bash scripts/check_campaign_starts.sh` (each campaign map
    as a later arena: where the player starts, do the enemies close in), `bash scripts/survey_stage_preloads.sh` (what each
    Mercenaries stage loads for its enemies: `research/stage_preloads.json`, read by `campaign_maps.py`). `DLL=<path>` makes
    `build/restart_to_play_menu.sh` deploy a fixed build.
  - Diagnostics: the log records the game's own fatal errors with the game code on the stack (`game fatal error (the game shows it and exits): ...`,
    `game fatal error: stack code: ...`); with `developer_mode` a hang watchdog logs where the main thread is when frames stop for 4 s.
  - Developer test aids in `adapter.json` -> `dev`: `invulnerable`, `outgoing_multiplier`, `incoming_multiplier`, `grant_perks`, `probe_hits`, `mute_audio`, `ui_demo`;
    `<data>\dev.command` accepts `force_complete`, `kill <n>` (synthetic player kills), `grant <perk id>` (adds a
    perk to the active run), `unlock perk|weapon <id>`, `dumpinv`, `give <hex item> <count>`, `arm <stage> <costume>`,
    `spawn <class> [weapon hex] [count] [distance]` (an enemy next to the player; refused when the stage did not load
    the class, which would stop the game with "Failed open file ... emXXXX_low.mod"), `rogue` (the mod menu opens by itself at
    the next Play menu: tests press Enter only after "opened on screen 0 by itself", never blind keys on the Play menu, whose
    row 0 starts the campaign), `select <skin id>` (the character and skin the next START RUN plays), `plactions` (research:
    pointers in the player object to player action objects), `nativespawns off|on`, `enemies` (live enemy list), `enemyhp <n>` (every live enemy's health down to n), `warp x y z` (moves the player), `uipreload <archive>...` (screen archives load with the next stages), `itembox [run] [poke <hex offset> <value> ...]` (opens the game's Organize/Buy screen with the save data copied and restored on close; `run` puts the run in it as the SHOP's ORGANIZE row does; needs `ShopResource`, which a run loads with every stage, or `uipreload ShopResource` and a new match), `dumpinv` (the inventory slots with their addresses and raw words, upgrade levels at `+0x20`), `savedump [hex bytes]` (the in-memory save data to `savedump.bin`), `where` (the player's position and its copies in the player object), `killall` (every live enemy dies through the game's own damage call), `abandon` (ends the run; the match goes on as plain Mercenaries), `survey on|off` (logs every native spawn for `scripts/survey_spawns.py`), `chest` (one chest, as a pickup would), `die`, `timeup`, `merchud on|off` (the game's clock and score during a run), `merckills <n>` (sets the game's kill counter; 150 used to end a match), `preload <classes, hex player item ids, hex enemy weapon ids>|clear` (extra archives with the next loads), `loadlists` (the loader's lists), `archive <name>` (loaded or not), `quiet on|off` (no director refills, native spawns blocked), `supplies <n>`, `cell <from> <to>` (moves a grid cell like ORGANIZE), `placechest [distance] [seconds]` (a chest statue in front of the player), `stage <n>` (the next matches load stage number n, e.g. a campaign area; -1 off), `nextmap <key>` (the run's next arena: Mercenaries index or campaign stage number), `fataltest` (the game's fatal error handler: its message must reach the log), `setdump` (every set record of the stage and the player position), `survey on|off` also logs every object and item the stage creates, `buy <kind>`, `itemnames`, `sethp <hp>`, `pause 1|0` (the world-pause request bit), `gomenu` (research: the results screen's return-to-menu call, no effect mid-match), `fadein [frames]`, `scene <hex id>` and the
    memory-probe commands listed in `adapters/re5/src/mod.cpp` (developer mode only, logged).
- Diagnostic export: in game F7 -> Developer -> Export diagnostics writes `%LOCALAPPDATA%\RogueMercenaries\rogue-mercenaries-diagnostics.zip`
  (verified in game 2026-10-27; core API `rm::ExportDiagnostics`).
- Release package: `scripts\package_release.ps1` → `dist\RogueMercenaries-<version>.zip` (DLL, configs, README, licenses, SHA256SUMS).
