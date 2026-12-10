# ROGUE MERCENARIES: road to a shippable game mode

This is the plan from the current prototype (a run layered on top of The Mercenaries) to a
real game mode that the mod owns end to end. It is the to-do list for every following
session: work top to bottom, one item at a time, each closed only by its "done when" test in
game. `TASKS.md` keeps the evidence; `research/re5-engine-map.md` keeps the addresses.

Written 2026-11-01 from the user's direction: *no extra time in the map, no time running
down, spawn exactly the enemies we want regardless of the arena, new arenas, bosses, custom
menus with icons, character and skin previews, a custom organize/buy screen, chests, a
smooth flow, gameplay-changing perks, skins with bonuses and builds. Mercenaries is only a
means; a fully homemade mode is fine. This has to ship.*

## 1. The product that ships

- **Title**: a ROGUE MERCENARIES entry in the Play menu opening the mod's own menus:
  characters and skins with a preview (model or portrait), perks with icons in three slots
  (style, supply, support), meta currency, unlocks, records.
- **A run**: a sequence of arenas (Mercenaries maps and campaign areas), chosen in the NEXT
  ROUTE menu, ending in a boss. No countdown, no score, no Mercenaries results.
- **An arena**: the mod's director spawns exactly the enemies the arena defines (types,
  counts, waves, positions), counts every death (any cause) and places chests. Health,
  inventory and layout carry over.
- **Between arenas**: the game's own Organize/Buy screen (or one indistinguishable from it):
  buy, sell, upgrade, rearrange; rewards in chests and in that screen.
- **Character identity**: perks change how a character plays (grab immunity with a cost,
  items from kills, low-health behaviour); skins carry small percentage bonuses and enable
  builds; supply perks set the starting kit.
- **Shipping**: one zip, install/uninstall that restores the game exactly, settings,
  a crash report, a tested build list.

## 2. Where the prototype stands

Works and verified in game (keep): native Play-menu entry and mod menus; direct start into a
match with any stage and costume; one run per match with the countdown held; stage change
between arenas without the results screen; inventory control (strip to one gun, create items
and loaded models only, discard with the model, carry-over with layout); native in-match
screens in the game's font (results, rewards, shop with rarity colours, organize, route, run
complete); chests placed by the mod at the map's chest positions; perks in three slots per character; all
characters and skins.

Hacked (replace): the Mercenaries countdown still runs underneath (held, off screen); the
Mercenaries spawner decides what spawns; kills are counted from hooks and a death detector;
weapons/enemies are limited to what the stage loaded; the arena ends through the game's
time-up; the shop and route are list screens.

Missing: campaign areas, bosses, custom icons and
previews, the native organize/buy screen. (All four have since been done, M5 to M7.)

## 3. Architecture: the Rogue mode layer

The mod becomes a mode that only borrows the engine's scene, player and rendering. Its
parts, each a module in `adapters/re5` driven by data in `configs/`:

| Part | Owns | Engine pieces it drives |
|---|---|---|
| **Flow** | title → run → arena → between → arena … → boss → end | title-flow hooks (done), scene requests, fader |
| **Host** | loading an arena's map and placing the player | Mercenaries setup script (done); campaign area jump (to research) |
| **Director** | which enemies exist, where, when; the kill count | `sEnemy::Create` + `cSetInfoEmXX` (found), death events |
| **Resources** | models and textures an arena, a weapon or a boss needs | `sResource` / `rArchive` / `sLoadMan`, path formats (found) |
| **Inventory** | kit, items, weapons, layout, carry-over | done (record API, create, clear) |
| **UI** | menus, HUD, between-arena screens, icons, previews | game text routine (done), game sprites/layouts (to research) |
| **Content** | arenas, waves, bosses, perks, skins, loot | JSON in `configs/`, validated by the core |

The portable core (`core/`) keeps the rules (run state, perks, economy, loot, arena and
wave definitions) and stays unit-tested; the adapter only translates them into engine calls.

**Host strategy.** Start every new system on the Mercenaries host (it already loads, starts
and changes stages reliably), then add campaign areas as a second host once area loading is
proven. A Mercenaries arena with the spawner disabled, the HUD replaced and the director in
charge *is* the homemade mode; the campaign host adds maps and bosses. If a host fights us
(scripts, HUD), the fix is to suppress that piece, not to give up the host.

## 4. Engine capabilities: what we know and how to get the rest

Each line is a research spike with a concrete starting point and a test that closes it.

| # | Capability | Known today | Approach | Done when |
|---|---|---|---|---|
| E1 ✔ | Spawn any enemy at a point (proven 2026-11-01: dev `spawn uEm10 70100 2 0` created two Majini at the player, who attacked at once; the game scored and counted them like its own) | `sEnemy::Create(dti, group, mode, flag)` `0x007AF550` → `0x007F4BA0` (DTI `newInstance`, unit group registration); descriptors `cSetInfoEmXX` (e.g. `cSetInfoEm10` vtable `0x01049C94`) are reflected objects (`0x00422C00` registers `mbArmed`, `mArmId` …) applied to a unit by vtable slot 10 (`0x00CC70E0` → base `0x00CCDD20`: position, rotation, weapon, AI flags) | dev command: create a uEm10 next to the player with a filled descriptor; then a list of types | a Majini of a chosen weapon type appears at a chosen point and fights normally; its death is reported |
| E2 | Turn off the native spawner | Mercenaries spawns from its stage set data | find the Mercenaries generator (callers of `sEnemy::Create`'s vtable slot, set-file processing, `cActEvEmSet` for campaign) and gate it | a Mercenaries map stays empty until the director spawns |
| E3 ✔ | Load models on demand (done 2026-11-02: the loader's area lists, `research/re5-engine-map.md` "Resources"; every gun of the content and the stage's roster load with each stage of a run) | formats `%s\em\em%02x\em%02x%02x`, `%s\wp\wp%02x\wp%02x%02x`, `%s\stage\s%03d\s%3d%02x`; classes `sResource`, `rArchive`, `rArchivePack`, `sLoadMan`; creating an unloaded weapon or screen freezes the game | find the function that formats the em/wp paths and the request it makes; call it for extra types during the arena's loading screen; wait for completion | the shop sells a gun outside the costume's loadout and it can be fired; an enemy type foreign to the map spawns |
| E4 ✔ | No timer, no score (done 2026-11-02: the clock is the cockpit HUD's timer draw `0x009F0390`, the score/combo panels the Mercenaries HUD's draw `0x00A1E580`; both skipped in a run, the 150-kill cap held off) | the countdown is held (`0x00717850`), bonuses suppressed (`0x0071CBF0`) | with E2 done, stop the HUD instead: kill `uIdMerce00` or keep it from being created; or use the campaign host (no countdown) | no clock or score on screen in a run; nothing ends the match except the mod |
| E5 | Count kills exactly | hooks + death detector + "all deaths count" | the director tracks its own units: a death = its unit dead or removed | counter equals spawned-and-dead across explosions, fire, falls, flash on plagas |
| E6 ✔ | Campaign areas as arenas (done 2026-11-02 for s503: `research/re5-engine-map.md` "Stages and areas") | `cScenarioArg_AreaJump` (vtable `0x010497E4`), `cStageInfo`, `sBioArea`; stage numbers s1xx–s6xx | trace the campaign's area jump and chapter start; load one area directly from the menu, skip scripts and cutscenes, place the player | a run's arena takes place in a campaign area with director spawns and no story script |
| E7 | The game's Organize/Buy screen | `uIdItemBox00` (vtable `0x00FA60A8`, `0x00A07980`) opens only in the chapter flow (`0x00BF22A0`); creating screens outside their context freezes | open it in its own context: between arenas as a chapter-style transition (campaign host) or by reproducing what the chapter flow loads first (its layout/texture set) before creating it; map supplies to the screen's gold | buy, sell, upgrade and rearrange in the game's own screen between two arenas |
| E8 ✔ | Custom icons and sprites (done 2026-11-03 by the fallback: PNGs in `RogueMercenaries\configs\icons` drawn by the overlay next to the rows; `TASKS.md` M7.2) | menus draw the game's text; `sLayoutSpr`, `rLayout`, `rLayoutSpr`, `cSprite` children in screens | load our own textures (an `.arc` in `nativePC` loaded through `sResource`) and draw them with the game's sprite routine; fallback: draw textured quads in the D3D9 present hook, styled like the game | perk icons visible next to the perk rows in the PERKS screen |
| E9 ✔ | Character/skin preview (done 2026-11-03: the game's own select busts, read from its archives at runtime and drawn by the overlay; `TASKS.md` M7.2) | the game's character select (`uIdStartUp22`) shows the model for a costume slot | host the preview in that screen with our selection driving it; fallback: portraits as E8 textures | choosing a skin shows its model or portrait |
| E10 ✔ | World objects: chests (done 2026-11-02; exits dropped, see M4.2: `research/re5-engine-map.md` "World objects") | pickups are `uOm08xx` (descriptors at `0x00EF0CA0`…), time-bonus action `0x00AD9130` | same path as E1 for objects (find the om manager's create and `cSetInfoOm…` descriptors, `cSetInfoOmArea`) | the director places a chest and an exit object where the arena says |
| E11 ✔ | Bosses (done 2026-11-02 for the Uroboros uEm40: `research/re5-engine-map.md` "Bosses") | boss classes and their setup descriptors exist (`cSetInfoEm4x/6x/8x…`) | per boss: spawn through E1 with E3 resources in a fitting arena; script dependencies listed per boss | one boss fight as the last arena of a run |
| E12 | Perk mechanics | kills, damage, heal, items done; missing grab, move speed, weapon category damage | grab: the `cEm…PlEvent_Catch`/`_PL` actions (refuse or shorten a grab); move speed: player motion rate field; weapon category: equipped record id → category (done) | each mechanic used by a perk works in game |

## 5. The to-do list

Milestones in order. Inside a milestone, items go top to bottom. Each item ends with a
"done when" check in game and an entry in `TASKS.md`.

### M1 — The director (enemies under our control)
1. ~~E1 spike: spawn one uEm10 with a descriptor next to the player (dev command `spawn`).~~ Done 2026-11-01. The Mercenaries spawner calls the same path from `0x007AF6E0` (callers `0x00C2A880`, `0x00C2AA80`, `0x00C2E070`): the gate for E2.
2. ~~Spawn table~~ First version done 2026-11-01 from the survey (`scripts/survey_spawns.sh`,
   `research/spawn_survey.json`): the classes and weapon ids each stage spawns itself, and
   the descriptor class for each (own `cSetInfoEm..`, or `cSetInfoEm10` for Majini variants).
3. ~~E2: switch off the Mercenaries spawner in runs.~~ Gate done 2026-11-01 (`director.cpp`, dev `nativespawns off`); on automatically for a run's whole match on a stage listed in `maps.json`.
4. ~~Core: `maps.json` and `rm::Director`~~ Done 2026-11-01: spawn points, roster with
   weights, weapon ids and minimum tier, max alive; keeps up to max alive, refills until the
   route's enemy budget is dead, prefers points away from the player, backs off from points
   that fail. Explicit scripted waves (counts and timing per wave) come with M6 for boss arenas.
5. ~~Adapter director~~ Done 2026-11-01: spawns what the core asks, gives each unit its own
   id, reports kills from both kill paths (E5).
6. ~~Arena end by the director~~ Done 2026-11-01: the arena clears when exactly its budget has died.
7. ~~Enemies as the game spawns them~~ Done 2026-11-01: native descriptor template (they hunt the
   player from the start), surveyed profiles (weapons, plagas), each stage's special enemies one at a time.

### M2 — No timer, no score
1. ~~E4: remove the countdown and score from the screen and every path that ends the match.~~ Done 2026-11-02:
   no clock, score or combo on screen for the whole run; the countdown stays held and the game's
   150-kill cap is held off, so only the mod (or the player's death) ends a run's match.
2. ~~Replace the status line with a small HUD in the game's style (arena, wave, kills left).~~ Done 2026-11-02:
   the clock's own big orange digits count the enemies left, with the arena where the score was and the
   supplies where the combo was. Waves come with M6 (the director refills continuously until then).

### M3 — Resources
1. ~~E3 spike: preload one enemy type and one weapon during an arena's loading.~~ Done 2026-11-02: queued
   into the loader's lists right before the game commits them; uEm11 spawned in the Village and the
   L.Hawk was created, equipped and fired there (Chris's loadout has neither).
2. ~~Preload list per arena (enemies of its waves, the run's weapons); the shop and chests may then
   offer any gun.~~ Done 2026-11-02: every gun of `weapons.json` (19, about 20 MB) and the armed stage's
   roster with its weapons go with every load of a run; rewards, the shop and chests offer any loaded
   gun, purchases carry over and fire on the next stage; the director never spawns a class whose
   archive is not loaded.
3. Run-planned rosters (user, 2026-11-03): enemies of every kind across a run, not only the
   zone's own, but planned so a stage never loads every type. Today an arena's classes are its
   map's fixed roster (`maps.json`; campaign areas borrow a similar Mercenaries stage's), preloaded
   with that stage. Plan: when the run map is generated, each node gets its roster drawn from a
   run-wide pool (variety across the run, harder classes at higher tiers, a cap on classes per
   arena); every stage load preloads exactly its node's classes and their weapons (E3, proven for
   uEm11 in the Village). Each pool class is vetted on foreign stages first: classes that need their
   own stage's setup (special plaga types, the big special enemies, dogs and birds that need open
   ground) stay with their stage or are left out. Done when a run's arenas each show their planned,
   partly foreign classes, with no fatal error and no class spawned that the stage did not load.
   Coded 2026-11-03, not yet played (`TASKS.md` M3.3): `economy.json` `run_rosters`, `rm::PlanRunRosters`.
   From the second arena on (the first arena's stage loads before the run exists) each node of the
   run map gets one normal guest and, where its threat level lets specials in, one special, from the
   14 classes of the Mercenaries rosters, within 5 classes per arena, preferring classes not yet
   fielded on the paths into the node. Off their home stage only some were seen in game (uEm11 in
   the Village, the chainsaw Majini uEm22 on s503; the campaign areas borrow these rosters, but no
   per-class record of them exists), so the user's playtest is the vetting: a class that misbehaves
   leaves `guests`.
4. Enemy threat (user, 2026-11-03: "easy at start and harder as it goes"; the first arena had stun-rod
   soldiers and a Licker). Coded 2026-11-03, not yet played: every spawn variant has a threat level, the
   higher of its class's and its weapon's (1 bare hands and small blades, 2 big blades, fire, bows and
   handguns, 3 explosives, stun rods, shotguns and the big specials, 4 machine guns, rockets, gatlings,
   the chainsaw). Weapons are graded from their archives' hit effects (`scripts/write_threats.py`,
   `research/re5-engine-map.md`). The first arena is level 1, later arenas their route's tier plus one
   (so 1, then 2 or 3, then 3 or 4); the director fields only variants at or under the level, keeps
   6/8/10/12 alive at once, and lets specials in from level 3 (one more per level above); the run map
   only puts a map on a node when it can field enemies at that level (the soldier maps, Experimental
   Facility and Underground Facility, wait for level 3). Tuning in `economy.json` `enemy_threat`.

### M4 — World objects
1. ~~E10: chests placed by the arena data (no more reliance on time bonuses).~~ Done 2026-11-02: the
   mod creates the time-bonus statue itself (uOm0100 through sObjModel, as the stage's set spawn does);
   in a run the stage's own statues stay off and each arena places `chests.per_arena` (3) of the map's
   chest positions (`maps.json` `chests`, where the game puts its statues).
2. ~~Exits as objects: walking into one picks the next arena (in-world route choice).~~ Dropped
   2026-11-02 by the user: tried as larger exit statues to break after the shop (one per route,
   the HUD naming the nearest), which was awkward to reach and aim at and not fun; the route
   stays the NEXT ROUTE menu. The attempt is not in the code.

### M5 — Arenas beyond Mercenaries
1. ~~E6 spike: load one campaign area directly with the player placed and scripts off.~~ Done 2026-11-02:
   the Mercenaries host loads any stage number in place of its own (`host.cpp`, dev `stage <n>`); the
   area starts at its own player start with no story script; s503 (ship deck) ran a director arena from
   its AI waypoints (`scripts/campaign_maps.py`) and cleared at its budget.
2. ~~Arena catalogue: Mercenaries maps + selected campaign areas with spawn points and chest positions.~~
   Done 2026-11-02: 17 campaign areas vetted in game and listed in `maps.json`, 16 of them in the run
   rotation (AI waypoints around the area's start, chests, the roster of a similar Mercenaries stage
   and everything that stage and the area load for their enemies); runs pick from the 8 Mercenaries
   stages and those areas for every arena (`"campaign_arenas": false` to keep to Mercenaries). The
   fatal error seen on campaign areas (`Failed open file ... wp6f00.mod`) was a weapon model the area
   never loaded; fixed by those preloads.
3. ~~Run map: branching arenas with difficulty tiers.~~ Done 2026-11-02: a run's arenas are a map
   generated when it starts (`rm::GenerateRunMap`): the starting arena, then three per layer, each a
   real arena with a route; every node leads to two neighbours whose tiers differ, tiers rise with
   depth. NEXT ROUTE offers the next nodes by arena name and tier, with the route, rewards, curse
   and the arenas each leads to; the stage change loads the chosen node's arena.

### M6 — Bosses
1. ~~E11 spike on one boss; boss arena as the last step of a run.~~ Done 2026-11-02: eleven boss
   candidates spawned in their home areas (`scripts/test_boss_spawn.sh`); the Uroboros (uEm40) in
   s103 hunts the player, takes gunfire and dies with the game's own death sequence. `maps.json`
   boss maps (`"boss": {class, name, hp}`) end every run: the director spawns the boss alone, the
   arena clears when it dies, the HUD's digits show its health. Runs are three arenas and the boss.
2. More bosses as content allows. Second boss 2026-11-02: U-8 (uEm43) in s304's capsule
   dome; runs end on one of the two (the last NEXT ROUTE offers both). Campaign arenas start where
   their map says (the game picks an area's entrance at random; the adapter moves the player). Open:
   Wesker and Uroboros Wesker (alive at zero health: their deaths are scripted), uEm44 and uEm60 (need
   their story setup), the uEm46 and uEm52 oddities.

### M7 — Between arenas and menus that look native
1. E7: the game's Organize/Buy screen between arenas (fallback: our screens with E8 sprites).
   Spike 2026-11-02: the screen opens and closes in a Mercenaries match once its archive
   (`ShopResource`) loads with the stage (dev `uipreload ShopResource`, `itembox`); it shows the
   campaign save's inventories, storage and treasures, so the run's state must stand in for them.
   Done for Chris (2026-11-02): the SHOP's ORGANIZE row opens it with the run swapped into the
   save data (grid, supplies as money, a run stash as the storage) and the campaign data written
   back on close; moves, sells, buys and gun upgrades work, and upgrades are the game's own (slot
   levels, kept on the gun for the run). Every character checked (2026-11-02, one costume each):
   their run in the first grid, labelled with their name; a supply perk's first aid spray no longer
   ends the next stage (every item the content hands out preloads). Open: treasures; upgrades
   checked on the M92F only.
2. ~~E8: perk icons in the PERKS screen; E9: character and skin previews.~~ Done 2026-11-03.
3. ~~Title menus with icons and previews; results of a run.~~ Done 2026-11-03: icons on the main screen
   and CREDITS; at a run's end (boss beaten or death) the game's Mercenaries results, its game-over
   choice and their save writes are skipped, the game returns to its Play menu and the mod menu opens
   on RUN RESULTS (also CREDITS → LAST RUN).

### M8 — Builds
Direction (user, 2026-11-03): every skin is its own build, a strong rule with a cost, replacing the
small percentage traits. Requested builds:

| Skin | Build | Needs |
|---|---|---|
| Chris Safari | every drop is a mine (proximity bomb), mines stack to 10 | E13 stack size, E14 drops, item id |
| Chris S.T.A.R.S. | a first aid spray on every arena clear | done in content (`item_on_arena_clear`) |
| Chris Warrior | rewards only shotguns, pistols and magnums; more damage with them | B1 offer filter, B2 category damage |
| Chris Heavy Metal | can unlock the Gatling gun; ammo stacks far past the normal size | E13, item and model of the Gatling |
| Sheva Clubbin' | extra supplies; one free shop reroll per stage | B3 supplies, B4 shop reroll |
| Sheva Tribal | her bow | the costume's longbow kept at the run's start, arrows in the loot |
| Sheva Business | better loot rarity and shop offers; SMGs stronger, past the normal maximum | B5 rarity, B2, B6 uncapped levels |
| Sheva Fairy Tale | starts with a legendary weapon that upgrades without limit | B6, B7 starting weapon |
| Jill BSAA | opens chests without keys; everyone else needs a key from a Majini kill | B8 keys, E15 chest lock |
| Jill Battle Suit | a button combo fires a dual SMG attack, with a cooldown | E16 input combo, E17 attack |
| Wesker Midnight | his special movement (the boss dash), with a big drawback | E16, E18 dash |
| Wesker S.T.A.R.S. | very strong melee; can only use his pistol, magnums and the Hydra (others offered but cannot be bought) | E19 melee detection, B1 |
| Barry | starts with a magnum that upgrades past the maximum; more health | B6, B7, E20 max health |
| Rebecca | heals work better; sprays and mixed herbs add invulnerability and short buffs | E21 heal detection, B9 timed buffs |
| Josh | a button combo calls a computer ally for the stage, once every two stages | E16, E22 AI partner |
| Excella | every melee kill adds a random stat for the rest of the run | E19, B10 run stats |

Core work (B, unit-tested): B1 weapon filters per skin (offered at all, or offered but not
buyable), B2 damage by weapon category and by melee, B3 supplies multiplier, B4 free shop rerolls
per stage, B5 rarity shift, B6 weapon instances without a level cap, B7 a skin's starting weapon
(rarity, cap), B8 keys (drop chance per kill of a Majini class, a key per chest, an exempt skin),
B9 timed buffs (invulnerability, damage), B10 run stats (damage, defence, health, speed, crit).

Engine work (E, each closed in game): E12 the original M8 mechanics (grab immunity with a cost,
move speed); E13 a stack's maximum per item; E14 the items enemies drop, replaced at creation;
E15 a chest that stays shut without a key; E16 button combos from the game's input; E17 the dual
SMG attack (the boss Jill's gun actions `cEm80ActAtkGun*` are not player actions: emulated with
the game's damage call and the SMG's fire unless a player action can be borrowed); E18 the dash
(the boss classes' `cEm84ActDash` likewise; emulated with the player warp, a short invulnerability
and the cost); E19 melee hits (the player's current `cPlAction_pl_act_attack_*` action at the hit);
E20 max health (`engine::SetHealth` writes it); E21 which healing item was used (the inventory count
that dropped with the health rise); E22 a computer ally (`cPlIntelNpcThink` is the campaign
partner's brain: research spike, may not be possible in a Mercenaries match).

Progress 2026-11-03: B1 to B7 and E20 done; Warrior, S.T.A.R.S. Chris, Clubbin', Business, Fairy
Tale, S.T.A.R.S. Wesker (weapons; his melee waits for E19) and Barry play their builds (`TASKS.md`).
E13's stack sizes are coded, not yet used.

Second batch 2026-11-03, coded and not yet run in game (from here on the user playtests and the
fixes come from the logs and their reports): B8 to B10 and every remaining build. E13 used by
Safari (mines to 10) and Heavy Metal (ammo x3). E14 done at the pickup instead of at creation
(`uPlayer` pick-up: an ammo, recovery or grenade item becomes the build's item). E15: a chest opened
without a key is placed again where it stood. E16: the combo read from the hooked keyboard, XInput
and DirectInput (the game's `[JOYPAD]` names). E17 emulated (damage pulses in a cone through
`uCharacter::SubHp`), E18 emulated (the player warp over 0.18 s with core invulnerability). E19:
the action at `uPlayer+0x10F8` at the hit. E21 by the amount `uPlayer::AddHp` gets (60 percent of
the maximum or more is a big heal), not by the item. E22 lead (2026-11-03): the Port stage (s204) made
Josh (`uPl04JoshCos1`, player slot 2, control 1) in a Mercenaries match, so the engine can run a
computer player there; nothing in s204's set data creates him and the area load's player flags
(game work `+0x478`) are not set by the stage, so the source is still unknown, and the `partner:` log
lines will say whether he follows and fights. Until then Josh's backup is a stand-in
(covering fire on the nearest enemy for the arena) until a real ally can be spawned. The special's
cooldown HUD is an overlay ring at the bottom left.

First playtest (2026-11-03): Midnight's dash dealt no damage and sometimes passed through walls; the user asked for his
long-range melee and more attacks. From the game's own code (`research/re5-engine-map.md`, "Character actions and
collision"): every move is now checked with the collision query the game's dodges use, and enemies take the game's
own reactions through their ChangeAction. Wesker's special picks a burst, a lunge (his long-range melee: the Majini
is left in the head-hit state the melee prompt follows) or a dash. Next for E17/E18: starting the player's own
actions (attack_*, avoid_*) the same way, once a playtest shows the enemy reactions work. Port (s204) started the
player on the story's boat, whose climb to the ledge is a two-person move: the start is now the ledge. A run quit
from the pause menu wrote the game's save: the match's quit state now finds the Mercenaries phase cleared.

Second playtest (2026-11-03, TASKS.md "round 2"): the collision query needs its world in ECX (a thiscall); the special's buttons are the mod's while a build with specials fights; Wesker's burst has its own button (a build's special_2); his dash and lunge play the game's forward dodge (E18 partly: an animation over the emulated move); stuck enemies are moved to reachable points; the boss waits 8 s with its own health; the Organize screen keeps Buy and Upgrade out of a run; the SHOP sells NEW STOCK.

Fourth playtest (2026-11-03, TASKS.md "Playtest 4"): E17 and E18 take the bosses' own animations. The engine plays a motion list from another unit's archive on the player (the Uroboros' archive carries Chris's grab motions the same way), and every player model shares one skeleton: the boss Jill's WideFire plays on Jill Battle Suit (her readying and the sweep, her shots landing during the sweep), the boss Wesker's dash-strike, knee and kick on Midnight Wesker's dash, lunge and burst (research/re5-engine-map.md "Motions"). Open: her second gun in the left hand (the boss holds two weapon units; spawning and attaching one to the player is the next step if the motions work).

E22 done (2026-11-03, verified in game by the mod's own test, `scripts/test_partner.sh`): Josh's Call for Backup adds Sheva as a computer partner with the game's own add-player (the call the Port stage makes for its Josh). She follows, fights, reloads, heals herself and revives a dying Josh; her kills count; her death does not end the match; the next stage loads as before. The covering fire stays as the fallback when she cannot be added.

Balance pass, round 1 (2026-11-03, `research/sim/balance-2026-11-03.md`): `rm_sim` plays every skin's build and calibrates with `--hit-scale`; eight changes narrowed the builds' completion in the model from 4-98 percent to 19-93 percent (heal on kill down for Sheva and Rebecca, Field Surgeon x1.3, Jill's crit up, a small heal on kill for Tribal Sheva, more health for Midnight and Safari, three more chests per arena for Locksmith: six, seen in game). The model cannot judge Excella, Heavy Metal and Josh; playtests decide from here.

Sixth playtest (2026-11-04, TASKS.md "Playtest 6"): Wesker's moves now play the boss Wesker's own motions by their actions (his shift's stop as the dash arrives, the shift knee for the lunge), Twin Fury's hits stagger and its kills blow Majini away, the Organize screen's result is applied cell by cell, enemies are never moved in the player's sight, the Uroboros is driven (target, turn, its own grabs) since it has no state machine here, and the last arena offers no reward. Open: Jill's second SMG and real bullets (the boss's two guns are units of her own that her code fires; E16).

Style perks, round 2 (2026-11-04, TASKS.md): sixteen character perks with a rule and a cost, built from what the builds already do (a menu perk's `build` adds into the run's), plus pickup swaps, drops as ammo for the gun in hand and Majini grabs broken; and the rest of RE5's guns (M93R, stun rod, grenade and rocket launchers, flamethrower) in CREDITS. Not yet played.

Order: B1 to B7 with the builds that need no engine work (Warrior, Clubbin', Business, Fairy Tale,
S.T.A.R.S. Chris, Barry), then E19/E20/E21 (Wesker S.T.A.R.S., Excella, Rebecca), E13/E14 and item
ids (Safari, Heavy Metal, Tribal), B8/E15 (keys, Jill BSAA), then E16 with E17/E18/E22 (Battle
Suit, Midnight, Josh). E12 joins where a build uses it (speed for Excella's stats). Balance pass
with `rm_sim` at the end.

### M9 — Ship
1. Install/uninstall and settings checked on a clean copy; crash report export.
2. Test matrix: every character × host type × a full run, soak runs, save corruption.
3. Release notes, version, zip.

### M10 — Local co-op (split screen)
2026-11-17, the user: "lo siguiente es hacer que el juego pueda funcionar en local-coop, haz un plan
para ello!", then "si, a todo, empieza!" (two controllers at hand; the design below accepted).

The game has split screen of its own: Capcom's 2023 Steam patch (the one that removed Games for
Windows Live) restored local split-screen co-op, and its Mercenaries MODE SELECT has SOLO, DUO
(online), SPLIT SCREEN and NO MERCY (game work `+0x5CC` 0/1/2; split screen is the title-flow
script `0x00BF8070`). sCamera has 8 viewports, the add-player call is known (E22), and the
Organize/Buy screen has a panel per player. So a run is played in the game's own split-screen
match, not in a split screen of the mod's.

Design (accepted): each player picks a character, skin and build with their own controller; perks,
rewards, health and inventory are each player's (each picks a reward in their half of the screen);
supplies are one shared pool, a purchase goes to the buyer's inventory; a downed player can be
revived by the other (the game's own dying state), the run ends only when both are down, and a
fallen player comes back in the next arena with half health; about 1.5 times the enemies and 1.6
times the bosses' health (tuned with `rm_sim`); two mod skins on the same base slot are refused
(one file per slot); a run counts for both players' characters in the one profile.

1. ~~F0, research (decides the rest).~~ Done 2026-11-17 (`research/re5-engine-map.md`, "Split-screen
   Mercenaries"): the game's split screen runs a Mercenaries match. MODE SELECT's SPLIT SCREEN
   (mode 2) goes to STAGE SELECT, then uIdStartUp24, a two-panel lobby where a pad's START joins
   player 2 and each player readies (the keyboard is player 1); the match has two human players
   (sPlayer slots 0 and 1, control 0) and two viewports, player 1 on the top half and player 2 on
   the bottom; the keyboard drives player 1 and the pad player 2; nothing waited on a network.
   One player at 0 health ends the match for both ("You Are Dead"), so the run's rule (the run
   ends when both are down) is the mod's to make (F6). Tests drive player 2 with a virtual pad
   (dev `pad`, `mercenaries split`, `coopwatch`, `saveguard`). Open: a character taken twice, a
   dying player revived.
2. ~~F1, core for two players (no game, tests).~~ Done 2026-11-17 (`tests/test_coop.cpp`): seats.
   RunState's per-player fields (PlayerSeat: character, skin, build, loadout, perks, weapons,
   stats, specials, buffs, rewards, shop, kill records, health, heal requests, item grants) hold
   the active seat's; the others wait in `RunState::seats` and `RunController::ActivateSeat` /
   `SeatScope` swap them in, so every existing rule works for either player. `AddSeat` (before the
   first arena, gated as StartRun, two players at most, two outfits of one costume slot refused
   when one is a mod's); a seat's supply transactions are its own; the shop once every seat chose
   its reward, the route once every seat left its shop; a seat down (OnPlayerDied) is back next
   arena (`ConsumeRevivedSeats`), the run fails when all are down; `economy.json` "coop" scales the
   arena budget (1.5) and boss health (1.6); events carry "seat"; a run counts for every seat's
   character; alpha.30: a co-op run's resume point keeps every seat ("seats", "seats_down"; the
   top level is player 1's; the format's version unchanged, a solo point reads as before). Left for F6:
   `rm_sim` co-op runs.
3. ~~F2, starting a co-op run.~~ Done 2026-11-17 (verified in game, a virtual pad as player 2):
   the Play menu's PLAYERS row (1 / 2, SPLIT SCREEN) and PLAYER 2 screen (every open outfit; one
   that would share player 1's costume slot with a mod's is refused); START RUN arms MODE SELECT
   with SPLIT SCREEN, the stage, both costumes, and leaves the game's lobby on screen, where
   player 2 joins with START and both ready; at the match player 2 joins the run (AddSeat, the
   match's slot-1 class); both outfits' mod files are redirected. After a split-screen match the
   game comes back to its lobby with both players in: later arenas answer it there (stage,
   costumes and the first lobby's fields written, the lobby skipped).
4. F3, the adapter per player. Done in part 2026-11-17 (verified in game): `SeatTurn` makes a
   player's turn (the core's seat, the adapter's per-player state, `LocalPlayer()` answering that
   player's unit through engine::ActingPlayerScope); the combat hooks take any human player; hits,
   kills, damage and heals act for their player; each player gets the loadout, the build's health,
   item grants, gun levels, the stage change's carried inventory and health. alpha.29 (2026-11-17): the pads learned in
   the lobby, player 2's specials on their pad, the specials', moves', weapon card's and
   flamethrower's adapter state per player (LateSeat), chests to the nearest player, the
   director around each standing player, dying not counted as down. alpha.30: the
   flamethrower's element look, stream hits and arcs per player (each player's stream look in
   hooks_combat, found by the unit that fires); the sniper scope per player (each player's
   button and aim; the game's weapon records are per gun model, so a model scoped by one is
   scoped for both while both hold it); CONTINUE RUN of a co-op run (the lobby again, the pads
   learned there, player 2's carried inventory, health and costume from the resume point).
5. F4, screens for two. Done in part 2026-11-17 (verified in game): between arenas the reward and
   shop screens take turns (UiSeat: "PLAYER 2" in the header), each player's choice and purchases
   theirs. alpha.29: the screens laid out in the top half (the game's text routine
   draws in the top view only), an element choice goes to its player, ORGANIZE is the mod's
   grid for the player whose turn it is (the native screen is the two-panel co-op one in a split
   match). alpha.30: selling and the run's storage in that screen (TO THE STORAGE, SELL, the
   storage's items listed to take out; the storage is shared).
   alpha.31 (2026-11-18): the menus per player after the user's two-controller session ("selecting
   the character and skin for the 2nd player is counter intuitive and a bit weird"): PLAYER 1 and
   PLAYER 2 open the same CHARACTERS and SKINS screens (MenuPlayerScope puts player 2's choice in
   the menu's selection for the call), PERKS asks whose, clashing outfits red on either side.
6. F5, HUD and drawing per viewport. Done 2026-11-17 (alpha.29): the HUD texts on player 2's half
   (the overlay; the game's routine is clipped to the top view), each player's special rings and
   weapon card on their half, the element arcs in every view's region.
   Was: the overlay's notices and the element arcs projected with
   each view's camera and clipped to its half.
7. F6, director and balance. Done in part 2026-11-17 (verified in game): the budget (x1.5, 30
   enemies for 20) and boss health scaling; a player at zero health is down while the other stands:
   the death camera (0x0076D9F0) and the game over flag (cleared at the match's game-over check
   0x00719F10, whoever set it) are held while a human player has health, the fallen lies there,
   the run counts them down and the next arena brings them back with half their health. Both down
   seen in game 2026-11-21 (the run ends, RUN OVER). `rm_sim --players 2` (2026-11-24,
   `research/sim/coop-2026-11-24.md`): in the model co-op is far easier (marathon 94 against 42
   percent); about 2.5 times the enemies and 1.8 times as many at once would match solo: the user's call.
8. F7, progress and telemetry for both players: unlocks, run counts, events tagged by player. Done:
   every event of a co-op run carries its player's `seat`, a completed run counts for both players'
   characters (`runs_completed_as`), unlocks are the one profile's (the design).
9. F8, ship: README co-op section, tests, version and both packages; the user's two-controller
   playtest.

### M11 — Online co-op (O0 in progress)
2026-11-24, the user's item 14: "Online co-op: Check and make a plan". On 2026-11-25, O0 static
tracing located the native custom-message path and added a developer-only ping probe; it compiles,
and the user/tester ran it in a network session. Their reports show bidirectional delivery (PC sent
17/received 2; tester sent 2/received 17). Both clients had independent Rogue runs active with
different maps, so the gameplay portion did not test synchronized runs. The tester's latest log
ends at 10:00:50 without a crash stack; two earlier access violations are from a separate process.
Partner distance changed in both captures, so a continuous movement lock is not shown. The tester
had `RE5EnhancedMovement.dll`, which the PC did not. No enemy replication result was recorded. Both
logs report a `gameover_draw` signature mismatch at `0x00A01120`, so that game-over hook needs
investigation. A compatibility identity now hashes the shared gameplay
JSON (excluding per-machine adapter settings and presentation files); the tester panel and exported
diagnostics expose mod version, adapter version, and that hash. The peer handshake and mismatch
handling remain unimplemented. In developer mode, Rogue Mercenaries **ONLINE CO-OP TEST** now has
**HOST** and **JOIN** choices. They open native Duo and select the matching native Host/Join row
before handing session setup and the lobby to RE5. Once a network match starts, the diagnostic ping
sends automatically. ZIP export now triggers from both confirmed ping directions and retries export
errors up to three times. The refreshed `0.3.1c-online-test` package is installed on the PC only; its
menu handoff and export retry still need a fresh in-game check.
This test exposed that the code had used runtime `gameWork+0x58` as the online selection; online
guards now read the actual Solo/Duo/Split selection at `gameWork+0x5CC` and log both values.
`mode=2` alone does not identify split-screen.
The between-arena menu flow is specified in
`research/online-menu-flow.md`; `match_ui` now keeps the world live for results/reward/shop/route
screens when the game reports Mercenaries online mode. This changes presentation only; O1 still
needs a working host/session handshake and menu-choice synchronization.

**What the game has.** Mercenaries MODE SELECT row 1, DUO, is the online mode: uIdStartUp25 "NETWORK"
(Online, Host game / Join game), then the lobby screens uIdStartUp26..28 (research/re5-engine-map.md,
"Split-screen Mercenaries"). Since the 2023 patch its online play is Steam's, through the game's own
classes (their names are in its debug strings): `NetworkSessionManagerSteam` (create, list and join
lobbies, lobby data, members, the host connecting each member, custom messages: MatchSession,
SessionChat, TerminateSession, JoinAns, MemberInfo, `processCustomMessage`), `NetworkPeerSteam` (the P2P
session to each peer), `NetworkMultipleUdpSteam` (`send`, `receive`), on `sNetwork` and
`sNetworkLibraryWindows`. Replicated units: `cNetPlayer`, `cNetEnemy`, `cNetEm`, `cNetEmc`. Every
native enemy's set data has `mIsForNet` 1, and the mod's director spawns set it too. The game calls
Steam matchmaking through its own resolved interfaces. Ghidra tracing found lobby creation with
public/private slot metadata, lobby inquiry and QoS callbacks, joining, invite callbacks, and lobby
entry. The remaining session-front-end task is to reach these flows without showing the vanilla
Mercenaries setup menus.

**New front-end requirement (2026-11-25).** The user wants Rogue Mercenaries to own the entire
process until the ready lobby: quick join, a host list, public hosting, and private parties. The
first pass may start ordinary Mercenaries after the lobby; a Rogue run is not required yet. The Play
menu now has an initial Rogue-owned front end and guarded calls into RE5's host/search/join helpers.
Search results are generic rows; invite handling and the title-flow/ready-lobby handoff remain
unfinished and unverified. Do not package this slice as ready to test. Implementation details and
traced entry points are in [`research/online-menu-flow.md`](research/online-menu-flow.md).

**What a run needs online.** One run on two machines, each with its own mod and profile:
1. The host's RunController is the run: seed, run map, arenas, the director, supplies, chests, the
   bosses. The guest's mod mirrors it from the host's messages and sends only its player's choices
   (reward, purchases, route vote, specials).
2. Enemies: the host's director spawns them. If the game replicates them to the guest (`cNetEnemy`),
   kills and damage stay the game's; if not, the guest would have to make copies from messages: far
   harder and likely to drift. This decides how big M11 is.
3. The mod's own effects (elements and procs, specials, Twin Fury, mines, elites, the flamethrower
   streams): damage on the host; looks on both from messages.
4. Between arenas: the mod's screens pause the world, which an online match cannot do. Each player's
   screens would run in a cleared arena (no enemies) without the pause.
5. Stage changes: the mod moves a running match to the next stage. Online, the host's change has to
   take the guest along, and Mercenaries online is one stage a match. The riskiest part.
6. A channel for the mod's messages: the game's custom messages or its UDP send with message kinds
   of the mod's own. Joining checks that both run the same mod version and content (a hash of the
   configs); a mismatch is refused with a message.
7. Each player keeps their own profile (credits, unlocks) on their own machine.

**Shared gameplay path.** Online Co-op is a way to enter the same Rogue run. The
Rogue menu supplies the explicit host intent and RE5 supplies the Steam session
and actors. The host creates one `RunController` with seats for both players.
Rules, content rolls, equipment and intermission state come from that controller.
The network adapter binds peer slots to those seats and applies each player's
inventory and health changes on their own device. The host never treats a remote
replica as a locally controlled split-screen player.

- Starting equipment uses the native weapon in hand and `SwapStartingWeapon`,
  as in local Rogue. The same keep rule handles the weapon, its ammo and the
  knife. Only a build that calls for a pistol requests a switch.
- The host reports tracked kills once to the same controller. Damage modifiers
  need a verified native hit authority and deduplication before they can consume
  perk or weapon state. Owner effects need a command and readback, including
  items earned before the reward screen.
- The controller can run its normal rewards, shop and route choice and continue
  into the selected next map without re-rolling either player. The native
  transition still needs both clients to carry their inventory and health, load
  that map and acknowledge a new arena inside the same run. Keep the run ID
  across matches and refresh the native actor binding for every arena.

**Steps, each with its check:**
- O0, research (Ghidra, then two machines): find the send and receive calls and the peer's id; a plain
  DUO match with the mod passive (no run), logging what replicates; one director spawn on the host.
  Check: a mod message goes from the PC to the Deck and back, and a Majini spawned by the host is
  seen and killed on both.
- O0.5, Rogue session front end: replace the normal Mercenaries setup route with Rogue-owned quick
  join, browse, public host, and private party screens; use the game's Steam lobby backend and hand
  off only at the ready lobby. Check on two Steam accounts that each route reaches the same lobby
  and that private sessions are invite-only.
- O1, joining: the mod's run starts from the game's lobby; versions and content compared.
- O2, one arena: the host's director, the guest mirroring kills, health and supplies; no rewards yet.
- O3, between arenas: rewards and the shop per player without the pause, the route vote.
- O4, stage changes online (it may need the game's own match restart, both players reloading).
- O5, the mod's effects, the bosses and the elites online.
- O6, ship: README, a two-machine soak run, both packages.

**Needs:** two machines (the PC and the Deck) and two Steam accounts that own RE5. **Size:** large,
  and O0 decides it (point 2 above). The user has directed us to proceed with O0.5, the
  Rogue-managed lobby front end, while keeping Rogue run synchronization gated on the later O1/O2
  checks. Until those checks pass, no Rogue run flow waits on a network.

Static transport trace, addresses, diagnostic command, and the volunteer-session checklist are in
[`research/online-coop.md`](research/online-coop.md). The O0 kind-15 diagnostic ping has been
observed in both directions; online gameplay sync is still unverified.

### M11b — Online: the road to a stable release (plan of 2026-11-28)

The user, 2026-11-28: "we got a stable online version that can be accessed from friends and also from online without region
limit"; "make a todo about the online, make a plan and start executing it"; "making sure the online mode works the same way
as the offline one". A survey of the code that day (50 gaps, file and line each) found one root cause behind most of them:
an online match never starts the run's own RunController on either machine; the run lives in the host's `HostSession`
(online_run_session.h) on an empty profile, and every in-match system that asks `HasActiveRun()` (perks and affixes on hits,
incoming damage, builds, specials, elements, elites, gun levels, enemy health, kill effects) does nothing online. Today an
online run is BSAA Chris and BSAA Sheva, the town Majini (uEm10) only, five maps, items and Naira as rewards, a consumables
shop, moving cells, chests and keys, the route vote and travel; it ends at the fourth arena's boss ("ONLINE TEST COMPLETE").

Each step is done when its check passes; the ones marked (2) need two machines (the PC and the Deck, or a friend).

**A. Stability: a run that does not end on small faults**
- [x] A1 (2026-11-28: SpawnSetbacks; an unannounced enemy dies on the host, its ticket goes back; 6 in 30 s still end it) A refused spawn or a failed announcement skips that enemy and goes on (offline's way), not the run's end
  (online_stage_engine_combat.inc 296-311). Check: unit test of the combat state; a forced refusal in a dev run.
- [x] A2 (2026-11-29: the shop's refunded and the shop goes on; the chest already paid its sale value; a reward that
  wrote nothing is paid as Naira; 2026-11-30: a guest's refusal with nothing written goes on, the exchange's commands
  going past a refusal, the reward paid as Naira and a purchase refunded; a write stopped part way still ends it)
  Deliveries (shop 30 s, reward, chest 5 s) retry and roll back instead of ending the stage; a stage that must stop
  says why and banks the run. Check: unit tests of the delivery state machines with a dropped acknowledgement.
- [~] A3 Stuck enemies rescued and the last ones marked online, as offline. The markers are in (2026-11-28: the host's count on
  both machines, every live enemy of the match); the rescue too (2026-11-29: the host's combat moves one stuck far from both
  players out of both players' sight through HostSession::Relocate, the session director's own points, and pulls then
  finishes the very last unhurt one, LastEnemyStep, as offline; the host's camera and the guest's facing count as sight).
  Check (2): an unreachable Majini is moved, the last one found or finished.
- [x] A4 (2026-11-28: the DLL's bytes in the identity; dev multipliers off in an online arena) The compatibility tag carries the DLL's own hash, not only the version string (test builds keep "0.3.2l"), and the
  per-machine damage multipliers stay off online. Check: unit test of the tag; two different DLLs refuse each other.
- [~] A5 The slowdown after two rounds ("both characters stop working like you can barely move"): read the `online hold:`
  and `online sample:` lines of the next run and fix its cause. Check (2): five arenas without it. 2026-11-30: the 29 and
  30 Nov sessions' logs (PC and Deck, up to arena 3) show none: about 64 frames a second on the PC, 60 to 98 on the Deck,
  motion at the game's speeds (Wesker's moves aside), the start's hold released in 1 to 2 s, no input block; the samples
  had only each machine's own player, so they now take every player of the match (the partner's copy too) and the link
  (the guest's readiness heard, the host's heartbeat's age). 2026-12-06: the 17:12-17:39 session (PC host, Deck guest,
  test DLL D0B5EA77; the user: "I got even further") played six arenas (Public Assembly, Caves, Civilian Checkpoint,
  Ship Deck, The Bridge, The Mines) with none of it: the PC 320 frames per 5 s in every arena, the Deck 300 to 570,
  layer speeds 1.00 (1.11 only in reloads, 9 samples on each machine), each start's hold released in 1 to 2 s, every
  Rogue screen's control hold released on both, the guest still running 19.5 m in 5 s in arena 6, the mod's cost flat
  at about 0.4 ms a frame. The check passes by the logs; it waits on the user's word. One 1.3 s freeze on the host only
  (arena 5, 17:35:25.9, one director spawn's look set up, 1 of 380), not seen again.
- [~] A6 Disconnects and quits: the run banks for both, the survivor gets a clear screen and the way back. 2026-11-29: a
  stopped arena banked already (SettleOnlineProfile) but left the player in RE5's own Mercenaries, its enemies spawning
  (the PC's 0.3.2m test); now the stop shows its reason and "The run is banked. Back to the online menu in N s", then ends
  the native match the cleared run's way and opens ONLINE CO-OP (a team wipe keeps the native defeat). Check (2).
- [~] A7 (2026-12-10, the Online: The Next Level workshop, N4 "repair"; 6d1f3cd, not seen in game) Starts that never stop:
  5 of the 9 Dec testers' 8 runs stopped 2 s into arena 1 on a bag difference. The host's copy wins; a refused write is
  tried once more with the closest bag the game takes, a bag changed after its acknowledgement is set back once, the player
  gets one line and both logs `online start repair:`; a start stops only when a bag cannot be read or no write was taken,
  naming the side. Every character, skin and supply perk starts through the real check in a unit test (672 starts); Claire's
  Grenadier starts now; Gunslinger + Shotgun Licence and Leon + Matilda start with their own grid. Check (2): Krauser with
  Spare Quiver as the guest, Claire with Grenadier, Sheva with Close Support.

**B. The same run as offline**
- [~] B1 (2026-11-29: the host's ONLINE CO-OP has RUN LENGTH, the open lengths as START RUN lists them, shown in the ROGUE
  LOBBY; online runs are made without bosses (RunControllerOptions::bosses false: no boss layers, no finale, the pool's
  boss maps left out), so a length is that many regular arenas of the five online stages and endless grows by regular
  arenas; the run completes after its last arena and banks as completed; the guest sees it: the host's lobby publishes
  it, the guest's lobby reads RUN 8 ARENAS and both HUD strips ARENA 3 / 8)
  The run's length chosen online (Short, Long, Marathon, Endless), banked by its own length. Check: unit tests.
- [~] B2 (2026-11-29: the run opens with the host's bosses beaten, online_run::OnlineRunProfile; the guest's banking
  is its own already) The host's real profile for the run (its unlocks: elites, Exotic refines, hard bosses, the finale); the guest's own
  profile for its own banking. Check: unit test of the session's profile.
- [~] B3 (2026-11-28, first step: the damage authority is the host, from the 26 Nov PC logs: the guest's hits run through the
  host's hook with local=0 and the host's health counts. So the host's hook now takes each player hit's attacker's run
  multiplier from the host session, seat 0 its own, seat 1 the other player's; guns known only where the host can read the
  attacker's equipped record; 2026-11-29 incoming damage: the host's seat from the session, the guest's from the host's
  heartbeat (rm::IncomingProfile), heals the same way; 2026-11-30: both seats' procs applied on the host (B6), the
  guest's big heal sent to the host's seat 1 so its window counts there; 2026-11-30: the gun levels' hit effects online,
  LevelPerksOnHitIn on the host for both seats' hits from the session's seat runs, their effects on the host's enemies and
  their kills credited to the seat, a headshot's round back only to the host's own player; and a guest's melee kills
  counted as melee on the host; 2026-11-30: the guest's round back from a headshot, a pistol level's or its build's,
  rolled on the host and sent by gun in the heartbeat to its magazine) The run's RunController active on both machines for their own player: the guest runs its player's perks, build,
  outgoing and incoming multipliers locally, the host stays the authority for the run's state (seeded from the host's
  messages). Check (2): a perk's damage seen in both logs, no double application (the damage authority question, research
  online-coop.md, answered first).
- [~] B4 Every character and skin online (not only BSAA Chris and Sheva): the startup grid and the actor binding per costume.
  Code done 2026-11-29 (online_character_pick.h): the owner picks from its menu choice and costume as offline, claims
  that character and skin like its perks, and the host checks the claim against the peer's actor class.
  2026-11-29: the Rogue lobby's READY wears the costume on the player's own seat (game work +0x600 + 4 * seat) and sends
  it the way RE5's lobby does (autopilot::WearLobbyCostume); it had gone to seat 0, so the guest stayed Sheva.
  Check (2): Jill, Wesker, a mod skin.
- [~] B5 (2026-11-29, first step: upgrades and refines in the online shop, the refined gun's element choice, each gun's
  SHOP steps on its owner's record; second step: guns in the shop and as rewards, a new record with a full magazine; third:
  selling (Kind::Sell, the host prices and pays the shared Naira, the seller takes the item out) and combining in
  ORGANIZE; fourth, the user's pick: one shared TEAM BOX in ORGANIZE (Kind::Store and Kind::Take, sixteen entries in the
  host's session, in both seats' views, ammo, healing items and grenades; a take is delivered as a purchase and goes back
  in the box if it is not)) The full shop online: weapon upgrades and refines (the inventory writes allow the level bytes), guns, selling,
  storage, combining, the gun in the hands; weapon rewards and starting guns. Check: unit tests of the messages; (2) a gun
  bought, upgraded and sold.
- [~] B6 (2026-11-29, first step: the specials and the charms' stacks and transformation on both machines: the host's on
  its session's seat 0, the guest's on a shadow run of its own selection with its hits sent to the host, "RMP1"; 2026-11-30,
  second step: both seats' element procs applied on the host, their deaths credited to the seat; their looks host-only;
  third step: elites and mini-bosses online, made by the host's session once its profile opens them (online_elites),
  driven by its arena and listed in its heartbeat for the guest's copies: their looks, the tag, the threats to each player
  on its own machine; a vampiric hit on the guest heals the host's) Specials,
  elements and procs, elites and mini-bosses online (their effects played on both, damage on the host). Check (2).
- [~] B7 (2026-11-29, first step: adapter.json "online_more_enemies" lets the host's director spawn the five maps' other
  regular classes; off by default until each is seen on both machines; 2026-11-30: or the host's F7 panel, until the game closes;
  2026-12-09: on for every host, the user having seen executioners, the chainsaw Majini and elites online in the test builds;
  bosses and champion fights stay with test builds and adapter.json "online_bosses") More enemies than uEm10: each class replicated and
  checked on both machines, the enemy_health table applied. Check (2): every class of the five maps.
- [~] B8 (2026-11-29, the user's pick: real bosses once the probe shows them on both machines, champion fights at arenas
  4/8/12 until then: done in code with online_more_enemies, EconomyConfig::Champions, RunControllerOptions::champions, the
  arena heartbeat's champion block for both boss bars; first step: a developer probe, adapter.json "online_boss_probe": a boss arena's stage key on both
  machines loads that boss with every online stage (2026-11-30: or the host's F7 panel picks it, and its lobby carries it to the guest, RogueMercenariesBossProbe), the host's online test panel spawns it 4 m ahead announced as the
  Majini are (dynamic network placement), and both logs follow it every 2 s: whether the guest gets it, moves and takes
  hits as on the host) Bosses and the finale online: the boss arena every 4 arenas, its phases and adds, the run completed and banked with
  its bonus and the bosses beaten. Check (2): a Short run completed online. 2026-11-29: the bosses' arenas are campaign
  stages and online sessions load only the five Duo stages, so the first step is a boss class spawned and replicated on
  a Duo stage (after B7's classes), or campaign co-op sessions. 2026-12-06: the user's two-machine session (17:12-17:39,
  six arenas, test DLL D0B5EA77) had the probe off (no `boss probe` line on either machine: it needed the F7 panel
  before hosting). Now the probe rides the champion fight: with a probe the host's online run fights its boss where the
  bosses would be (RunControllerOptions::boss_champion, HostSession::SetBossChampion: his own health times the boss
  multipliers, the champion's adds at 2/3 and 1/3 from the classes the arena can make, both players' bar with its own
  kind 0xFF, NEXT ROUTE's "Boss fight, Wesker"), and developer_mode without "online_boss_probe" probes 506 (Wesker), so
  an ordinary online run hosted on the PC tests it at arena 4. Next, once he is seen on both machines: his phases'
  own adds and downs, then his arena (506 rides the Duo replay as the campaign areas do).
  2026-12-09 (the Online: What's Next workshop, q-bosses "first", N1 "own"; d996a3a, not seen in game): real bosses on
  their own stages at arenas 4 and 8 (Uroboros, U-8, Popokarimu, Uroboros Mkono: online_bosses.h), riding the Duo replay as
  the campaign areas do; Aheri, Jill, Uroboros Wesker and Wesker stay champion fights; a boss the guest's PC does not see
  moving in 15 s becomes a Big Man champion fight; bosses beaten banked for both. With online more enemies (test builds'
  TEST BUILD row) and campaign arenas. Next: arena 12's bosses.
  2026-12-10 (the Online: The Next Level workshop, bosses "next"; d70017e, not seen in game): Jill online at arena 8 beside
  Mkono (the host tunes her as solo, the guest's copy cannot be rescued, both PCs run her fall); Aheri, Uroboros Wesker and
  Wesker stay champion fights; a developer config's online runs play the real bosses, the Wesker probe only when adapter.json
  names `online_boss_probe`.
- [~] B11 (2026-12-09, the same workshop: q-wayout "next", N2 "agree"; q-stops "next", N3 "vote"; 37fae70, not seen in
  game) The RUN card and STUCK? online: MOVE ME alone, END THIS ARENA and SAVE AND LEAVE agreed by the partner (hold A,
  20 s), ABANDON RUN locked; "?" stops online: one vote each per choice, a split drawn, the host settles, 8 of 15 events.
- [~] B12 (2026-12-09, T1 "beta", T2 "upload", T3 "auto", T4 "card"; 66ad8d6, 806b085, 4f89bba) Testing by the server's
  testers: closed betas are test builds (TEST BUILD row: bosses, more enemy types, champion fights), each online session's
  and crash's logs uploaded on their own to the desk's TESTER LOGS, the TESTS row's marks with them.
  2026-12-10 (the Online: The Next Level workshop, T5 "ingame", T6 "desk"; e8a997f, not seen in game): a strip at the top of
  a tester build's online arenas names the step for that moment (LB+Y worked, LB+X didn't; MOD SETTINGS > TEST GUIDE hides
  it), the shop's TESTS tab lists the steps just played, and `test proof:` log lines let the desk mark a check PROVED BY LOGS
  or FAILED IN LOGS (desk/check_guide.json; a tester's DIDN'T wins).
- [~] B9 (2026-11-30: layers 1 to 3 in code: the save at each map travel, the kept run, ABANDON, CONTINUE ONLINE RUN
  for both with the lobby's check, the resumed startup; not played) Resume: an online run's save point on the host,
  CONTINUE for both. Check (2).
  2026-11-30, the user: "maybe a way to continue playing the same run together after someone dropped instead of
  playing alone" (in place of the board's `solo`). The plan, in layers:
  1. Core and session: HostSession::SaveResume between arenas (the route chosen: RunController::SaveResumePoint on the
     session's private profile, the team box in the session's own part) and HostSession::Resume (Start's checks, then
     RunController::ResumeRun with both seats and BeginArena on the planned map).
  2. Profile: OnlineRunCheckpoint keeps the run's first epoch (its bank id) and gains `host`, `partner`, `resume` (the
     host's save) and `own` (each player's own part: its grid at map travel, its skin, the next arena); written at each
     map travel, kept when an arena stops (A6 settles only a run that cannot go on), cleared by banking.
  3. Adapter: ONLINE CO-OP shows CONTINUE ONLINE RUN (and ABANDON, which banks) on both machines; the host's lobby
     publishes the run's id and loads its next arena; a guest whose checkpoint has that id joins as its saved character;
     the startup restores the session (Resume) and each player's grid from its own part; earnings go on in the same
     checkpoint, banked once at the run's end.
  2026-12-10 (the Online: The Next Level workshop, N5 "press"; a978825, not seen in game): one-press rejoin. After a stop
  that keeps the run (arena 2 on) both games go back to ONLINE CO-OP by themselves: the host's hosts the saved run again,
  the partner's searches for it up to 5 minutes (WAITING FOR <HOST>, then REJOIN <HOST>'S RUN: A), both lobbies go READY
  by themselves; CONTINUE ONLINE RUN starts the same. Not invite-only (research/online-coop.md "The Next Level").

- [~] B10 (2026-12-06, the Next Plan's p1.online_campaign "next", the desk's online-campaign) Campaign areas online. No
  campaign co-op session after all: a campaign area rides a Duo match as offline runs' do. The route vote's replay gives
  the setup the carrier row (Public Assembly's) and both machines' setup hook (host.cpp) loads the area's stage number in
  its place; a saved run going on at one does the same for the first match (the guest reads it from the host's lobby, up to
  three digits now). Keys are the run's own map keys (online_maps.h: Duo rows, campaign stage numbers); packets carry
  one byte (WireCode: chapter * 32 + area). The host's routes go to online_maps::RoutePool: the five Duo stages, then the
  campaign areas in rotation that are not a boss's, have the Town Majini (with online_more_enemies any regular roster),
  and are not The Port (its own Josh, slot 2). Both machines preload the area (archives, roster, ladders, hidden objects),
  put their own player at its start (the guest at start2), turn its camera zones and s100's story checks off, and refuse
  its no_jump_down places. Check (2): a run through two campaign areas on both machines.

**C. Sessions: friends and the whole world**
- [x] C1 Worldwide search: Rogue's searches use Steam's worldwide distance (online_sessions.cpp). Check (2): a host in
  another region found.
- [~] C2 Private party: the invite's capability check (-2 on the Deck, 0.3.2k) fixed, the invite wait clear. 2026-11-29:
  the -2 is the host's seat answer (0x0078F540 -> 0x00787840): a joiner gets only a free seat of its own kind (game work
  +0x630, 1 public, 2 private) and the private host's game seats had stayed public; RequestHostDetour makes them private
  too. Check (2): the Deck joins from a PC invite.
- [~] C3 (2026-11-30, first step: RE5's rows and their QoS read statically; each row's fields logged when a search settles;
  2026-12-06, built from the user's two-machine session: RE5's rows hold no connection value for a Rogue search (the
  Deck's `row 1 "SUPER HOT": ... level 0 value 0.000`, `0 records`), so each row is matched to its Steam lobby by RE5's own
  lobby value `Name` and shows what that host published there: its arena, its pick (`RogueMercenariesWear`) and its place
  on Steam's relay network (`RogueMercenariesPing`), from which the guest's Steam estimates the ping, no packet sent.
  Quick Join takes the lowest ping. The same session showed HUNK Mr. Death and Leon as Chris on each other's screen: each
  player's pick now crosses in the lobby before the arena loads and the partner's mod skin loads on both machines) Quick
  Join ranks by ping; Browse Hosts shows the host's map, character and ping. Check (2).
  2026-12-10 (the 9 Dec tester logs; 9c2c8bc, not seen in game): none of those lobby values had ever been published:
  CurrentLobby read the network facade, not the Steam session manager at its +0x38, so a HUNK guest stayed Chris S.T.A.R.S.
  in arena 1 and got his ammo all run. Now the pick and the name cross; online pickups give ammo for the player's own guns.
  Browse Hosts as the workshop drew it is its own card (browse-hosts-as-the-workshop-drew-it).
- [~] C4 (2026-11-29: CHARACTER and PERKS rows in; CONTINUE and length with B1/B9; 2026-11-30: READY can be taken back,
  UNREADY, until the arena starts, RE5's own ready with it) The online menu has the same rows as
  the solo one (continue, character, perks, length). Check: menu tests.
- [~] C5 (2026-12-10, the Online: The Next Level page's decision "a joiner without the mod gets refused"; 5c12a5f, not seen
  in game) Each Rogue lobby says hello once a second; the host's start waits for the partner's, and a joiner with none in
  6 s gets NO ROGUE MOD. Check (2): a Rogue partner still starts; a PC without the mod is refused.

**D. Ship**
- [~] D1 (2026-11-29: the Nexus kit's description has the online section and its "early test" disclaimer; the README's
  online section rewritten for the next version, the same disclaimer, RUN LENGTH; the in-game "ONLINE TEST COMPLETE"
  screen only at a boss route, which online runs no longer have) The "test" wording gone; README and Nexus text for
  online; both packages.
- [ ] D2 A soak run: a Long run online on two machines, then one with a friend abroad.

Order: A first (a stable run), B1 and B2, then B3 (it unlocks B5 and B6), then B7 and B8; C alongside; D last.

The user's decisions (2026-11-29, the Online Co-op Decisions page https://claude.ai/artifact/B4Bra23UaSJ3DWyLrbqQcx):
bosses: real bosses online once the B8 probe shows them working on both machines, champion fights at arenas 4/8/12
until then; storage: one shared team box; length: the host chooses, the guest sees it; a player who drops out: the
one left plays on alone; campaign co-op: later; more enemy classes: the user tests online_more_enemies next.

### Shared interface for solo, couch and online

**Design proposal, 2026-11-26.** Enter through RE5's Play menu and give every Rogue screen a recognizable place in the run. A player who learned to buy, equip and vote on the couch should know how to do those things on the Deck. The first playable milestone is one whole intermission in each mode.

| Player task | Solo | Couch co-op | Online co-op |
| --- | --- | --- | --- |
| Start or continue | Start with the last valid setup. Show Continue when there is a resumable run. | Show each character and their pad. The initiating controller owns P1 and the second player joins on their own pad. | Offer Host, Browse, Quick Join and Private Party. Show the selected arena beside Host. Show the partner joining and the game starting. Keep native ready-up automatic and use Steam for invitations. |
| Fight | Keep the native health, ammo and sightline clear. Show the arena and remaining enemies in the Rogue HUD. | Anchor combat prompts and actor-specific HUD elements inside each player's viewport. | Use the same HUD on each device. Only show connection status when it explains a delay or interruption. |
| Collect and spend | Show the clear summary, choose a reward, then open Shop with Inventory one action away. | Both players can make choices independently. Label each inventory with character and seat. Show the shared supplies balance in both views. | Give each player a full view of their character. Show a purchase as pending until the host accepts it and the owner confirms delivery. Keep other players' stock changes from moving the local cursor unexpectedly. |
| Choose the route and finish | Choosing a route advances the run. A resumable exit and a completed run have distinct outcomes. | Each player votes once. Show votes, explain how a split vote is resolved, then show the chosen route. | Present the same vote and wait for the host's result. Distinguish partner shopping, next arena loading, player death, disconnect and the current online boss limit. Offer the appropriate exit or retry. |

**Visual direction.** Keep RE5's title wheel, character busts, equipment art, ivory lettering, dark textured panels and amber selection. Use a character portrait in setup and a larger item image where someone is comparing gear. Keep combat decoration sparse. Give selected, equipped, unaffordable and pending states distinct outlines, symbols or words. Use a readable mixed-case face for descriptions and a display face for headings, with fonts available on Windows and Proton and the glyphs needed for localized names. Use the game's existing navigation sounds and a separate purchase confirmation after delivery. Keep navigation responsive during transitions.

**The shop is the reference screen.** The header identifies the character and labels shared Supplies. Stock shows icon, name and price. The focused item's detail shows its effect or quantity and the resulting balance. Inventory opens the same spatial 3×3 grid in all modes. Mark the equipped weapon and the item being moved. Confirm picks up or places, Back cancels the move before leaving, and returning to Shop restores focus. Preserve the actions each mode supports, including solo item-box features. For a rejected purchase, keep the item selected and explain what changed. The full-width layout can show stock and details beside the grid. A couch half or large-text layout switches between Shop and Inventory and reserves space for the focused detail. Each controller keeps its own selection.

**0.3.2f playtest status.** Rogue uses the same menu renderer for setup, connecting, results, rewards, the shop, inventory and arena voting. Each player can read results, buy consumables repeatedly and vote on their own time. The host settles purchases against the shared balance and waits for both votes before travel. The online route pool includes Public Assembly and The Mines. The next PC and Deck playtest should keep one player on results while the other buys two bundles, rearranges inventory and votes. Then agree on a different map and check both inventories after travel. The fourth arena's boss remains outside the online test.

**0.3.2g playtest status.** Online host and guest read the same run wallet, keyring, clock, grade and clear report. Personal combat totals belong to the player on each device. Couch co-op uses compact icons in each viewport and shows team resources once at the divider. A key count needed by just one character moves to that player's strip. The menu text size setting applies to both HUD layouts.

The online director draws its chest sites from the loaded arena. Both players can open them, spend shared keys and receive their own loot. The shop offers personal healing and reward reroll tokens alongside repeat purchases. Heal-on-kill effects use the confirmed attacker's perk and maximum health. Both devices honor their owner's scope and music settings. The host offers Public Assembly, The Mines, Missile Area, Ship Deck and Prison. Each device checkpoints cleared arenas and confirmed team wipes on its owner's profile. The boss boundary banks the interrupted-run payout and returns the party to Rogue's Online Co-op menu.

The next hardware check is one continuous run from Rogue's Online Co-op menu, including a guest chest pickup, shopping independently and travelling with both inventories. A separate survivor check needs a player who can take damage. Online inventory supports moving and swapping cells. Shared storage, selling equipment, weapon rewards, offensive perk effects and native replication for bosses and the wider enemy roster are still open.

**Implementation order**

1. Capture the same intermission on solo, both couch seats and an online guest. Lay out the shop at Deck size and in a single couch viewport first. Build shared rendering for the header, offer rows, selected-item detail, nine-slot grid, focus and button prompts. Calculate drawing, clipping, mouse targets and directional navigation from the same viewport and measured text. Extend the existing Standard, Large and Extra Large setting to Rogue screens and preserve the user's current split-screen preference.
2. Deliver one playable sequence across all three modes. Show the clear summary and reward, support buying and organizing, then leave the shop, resolve the route and open the next arena. Retain independent seat focus, local pause behavior, the online live world and suppression of gameplay actions under a menu. Give items and actions stable identifiers. Extend the versioned online shop data with catalog identifiers, price and quantity so both machines can draw matching art and localized descriptions while keeping the existing purchase and inventory acknowledgements.
3. Apply those components to Play, character/loadout selection, settings and the online lobby. Keep Start or Continue easy to reach. Show controller ownership in couch setup and host/guest status online. Match button hints to the player's actual input and respect remapped confirm/back. Returning from a character, shop detail or failed search should restore the previous selection.
4. Finish combat HUD, results and exceptional states. Show which player is still choosing and what the local player can do. Preserve selection across a stock refresh, a delayed acknowledgement and a resize. Verify every return path after a death, disconnect, unsupported next stage and completed run. Leave developer diagnostics in their own panel.

**Acceptance for the first playable build.** Buy an item, identify its owner and remaining supplies, move it, leave the shop, choose a route and find the item in the same slot next arena. Repeat solo, with two different couch controllers and across PC and Deck. Include P1 dying, P2 continuing to use their own menu, simultaneous purchases against the last shared supplies, a full inventory, a delayed online acknowledgement and a split vote. A confirm press must never also fire, give an item or jump over cover. Check 1280×800 Deck, 1080p split-screen at couch distance, 4K with differing client/back-buffer sizes and ultrawide. At the largest text setting, long localized labels must wrap or reflow inside each viewport, the active control and price must remain visible, and a mouse click must select the row or slot it points at. Compare both players' screenshots and frame times on a bright arena as well as a dark one.

Current implementation references are the [menu and seat model](adapters/re5/src/native_menu.h), [world pause and viewport ownership](adapters/re5/src/match_ui.h), [online intermission rows](adapters/re5/src/online_intermission_messages.h), [online organizer](adapters/re5/src/online_shop_organizer.h) and [screen-coordinate tests](tests/test_screen_coordinates.cpp).

### Arena rating: Score climb (chosen 2026-11-29)

The user, on the page "Rating rework" (https://claude.ai/artifact/Nr9VhhpSQXS3jw4BrNwFN9): "I like score climb". Today every
arena starts at S and only falls (ComputeRating: time against par and damage taken); the new one builds up from nothing.

1. Every arena starts at 0 points and no letter. Each kill adds the enemy's points (by its threat), times the chain (x1.0 up
   to x2.0 at a chain of 10) and the clean streak (+10 percent for every 10 s without a hit, up to +50; a hit resets the
   streak, never the score).
2. At the clear: Untouched (no hit all arena) +25 percent, Quick (under par) +1 percent per second under up to +30,
   Finisher (the last kill in melee) +500.
3. Letters are marks from the arena's own worth (its enemies' points at x1.0): C 40, B 60, A 80, S 100 and a new S+ at 130
   percent. Rewards stay tied to the letter; S+ gets its own. Co-op: one team score, each player's own clean streak.
4. HUD: the arena box shows the score, the five letters lighting up with a bar to the next and the CHAIN and CLEAN chips; the
   clear shows a short tally under the box (no results screen). Online carries the score and the letters on the wire.

**Kept for later (the user: "let the style and medals somewhere so we have them in mind, we can re-purpose them for other
modes or different characters"):** the **style meter** (a gauge climbing D to S with varied kills, draining over time,
dropping a letter on a hit; the rating from where it spent the most time) and the **medals** (four per arena from a list:
Untouched, Under par, Chain of 10, 5 headshots, 3 melee finishes, No healing, 3 kills with one grenade, Boss without a hit,
Last one in melee; the rating is how many are won). Both are drawn on the same page.

## 6. Risks and how they are handled

- **Context-bound engine objects** (screens and models created outside their context
  freeze the game). Rule: never create an engine object without first reproducing what its
  owner loads; spikes start in a dev command and a disposable test run.
- **Scripts in campaign areas.** Suppress per area (event list, triggers); start with areas
  that are open combat spaces.
- **Co-op and network code paths.** Solo only until M10 (local split screen); flows that wait
  on partner sync are entered past the sync or not at all. Online co-op: planned as M11 (2026-11-24),
  not started; its step O0 decides whether it is done.
- **Game updates.** Every address is checked by signature at start; a mismatch disables the
  feature and says so.

## 7. Working rules

- Verify in game before marking anything done; screenshots and log lines go to `TASKS.md`.
- No overwritten game files: everything lives in the deployed DLL and `RogueMercenaries\`;
  uninstall restores the folder and the executable hash is checked.
- No pirated or leaked material; only the user's own copy, Ghidra on it, and our code.
- Dangerous experiments (object creation, scene changes) only in dev commands, logged.
