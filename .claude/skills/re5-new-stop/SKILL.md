---
name: re5-new-stop
description: Add one new "?" stop to Rogue Mercenaries' run map (configs/stops.json), from its desk card to the stop working in a run - its scene and choices, a new fight kind or outcome when it needs one, the loader's checks, the save, the online pool, its tests and its TESTING row. Use whenever a stop card (stop-...) is built, and when a stop's text, choices or numbers change.
---

# Adding one "?" stop

The user's process for stops (the Next Improvements workshop, 2026-12-10): "next "?" but original designs, one by one, we
don't want batch entries anymore". Each kept stop is its own desk card (`stop-<name>`) with the user's decisions on it;
build one, hand it over to test, then the next. The design doc is `research/run-stops-design.md`.

## The path a stop takes

| Step | Where |
|---|---|
| Its words and numbers | `configs/stops.json` (appended at the end: see "Order" below) |
| Parsed and checked | `core/content/content_loader.cpp`: `ParseStopMods` (the `next` fields), `ParseStopOutcome`, `ParseStops`, and the cross-check pass after loading (perks, curses, maps, a swarm's class) |
| Its structs | `core/include/rm/stops.h`: `StopArenaMods` (what it puts on the next arena or its own fight), `StopOutcome`, `StopChoice`, `StopDef` |
| Placed on the map | `MarkStops` (`core/runs/stops.cpp`): never layer 0, a boss layer or a champion node; `layer_chance`, `min_gap` |
| Drawn when reached | `DrawStop` in `ChooseRoute` (`run_controller.cpp`): by weight, not met yet this run, `after_bosses` passed |
| A choice | `RunController::ChooseStop` and `ApplyStopOutcome`: Naira, items, perks, curses, picks (`BuildStopPick`), and `next` merged into `run_.stop_next` |
| A fight | `ChooseStop`'s fight branch (the node takes `next.map` if set), then `BeginArena` reads `stopMods`: `ambush`, `champion`, `swarm`; `CompleteArena` pays `fight_win` (`"stop_fight"`) |
| Saved | `core/runs/run_resume.cpp`: `StopModsToJson` / `StopModsFromJson` (every new `StopArenaMods` field goes in both) |
| On screen | `mod.cpp` `ScreenId::MatchStop` (header = title, help = scene, a row per choice, icons), `DriveStops` (hurt, ammo, items, notices), `StopFightCard` (the fight's loading card), the time-limited HUD clock (`ArenaTimeLeft`) |
| Online | `StopOnlineGap` leaves out any stop with a fight, a partner, a supply drop, a break-in, a melee contract, more than 3 reward choices or a solo-only perk or curse. The wire names a stop by its position in stops.json plus 1 (`online_intermission_run.h`) |

## Steps

1. Read the card (`bugdesk.py roadmap stop-<name>`): the decided choices and dials are the spec. Quote them in the
   stops.json entry's numbers, not your own.
2. Write the entry in `configs/stops.json`, **appended at the end** of `stops` (the online wire's index is the position:
   inserting in the middle renumbers every stop after it for a partner on the older build).
   - `id` (short, lowercase), `kind` (a label only), `title`, `scene`, optional `weight` and `after_bosses`, 1 to 3
     `choices`.
   - Labels: letters, digits, spaces and `, . -` only (the game's menu font; `tests/test_stops.cpp` checks it). Titles,
     scenes and result texts go through `Plain()` (`mod.cpp`): apostrophes are dropped, `%` `+N` `-N` `:` `/` spelled
     out. Write them so that still reads well ("Chela's Dream" shows as CHELAS DREAM).
   - At least one choice without a fight (`tests/test_run_map.cpp` plays the first open non-fight choice).
   - A fight needs its `fight_win` (its prize text at least). A `chance` under 1 needs `odds` in words.
3. Reuse what exists before adding code: Naira, items, heal or hurt, perks (`random` + rarity), curses, picks
   (`reward`, `perk_offer`, `refine`, `gun`), `next` changes (`enemy_mult`, `kill_naira_mult`, `reward_mult`,
   `break_in_start`, `easier`, `partner`, `supply_drop`, contracts), fights (`ambush`, `champion`, `swarm` with
   `swarm_class`, `swarm_alive`, `time_limit`, `map`).
4. A new mechanic: a field in `StopArenaMods` or `StopOutcome` (with a comment quoting the user), its parsing and range
   check in the loader (and in `CheckKeys`' list), its merge in `ApplyStopOutcome`, its save in `run_resume.cpp`, its
   effect where the arena or the run reads it, and an `ArenaStarted` event field when it changes an arena. Make it general
   enough for the next stop (a swarm of any class, not "Reapers mode").
5. Tests (`tests/test_stops.cpp`, Catch2), with a negative control (re5-build-test):
   - the shipped file's count (it pins how many stops there are) and the new stop's own rules: drawn only when it should
     be, each choice's effect on `stop_next`, the arena `BeginArena` makes (roster, caps, time), the prize, a save and
     load in the middle;
   - `tests/test_online_stops.cpp` lists every stop as in or out of the online pool: add the new id to the right set.
6. Docs: a TESTING.md row (what to do in game and the log lines that prove it), the stops count in TESTING.md's Nexus
   numbers (`scripts/nexus_counts.py` counts the file), README's stops paragraph if it lists them.
7. Build and test (re5-build-test, the second read when it touches more than one file), land through the gate, install
   (re5-pc-test-install), then `bugdesk.py work stop-<name> testing ... --test ...`. A check the user can do: how to meet
   the stop quickly (a developer config or a seed is not something they have; say "it shows up on a "?" after the first
   boss" and what each choice should do), and the log line for each.

## Online

A stop with a fight stays out of online runs (`StopOnlineGap`), and the log says so ("online stop: ... left out").
Making a stop work online is its own card: both PCs must apply the outcome (re5-online-check).
