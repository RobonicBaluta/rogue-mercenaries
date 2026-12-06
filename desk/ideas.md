---
title: Ideas not built yet
summary: Everything you asked for or accepted that is not in the game yet, by area, with where it came from and where it stands.
order: 2
group: Roadmap
---

# Thought of, not built yet

Every idea or ask that was discussed and is not in the game as of 0.3.6c (2026-12-06). Each one was checked against the code, [TASKS.md](repo:TASKS.md) and the "New in" lines of installer/README.txt. Things that are built but not played yet are not here: they are on the [Roadmap](#roadmap) under "Waiting on your test".

**States:** *asked* (you asked, no plan yet), *planned* (a plan exists), *parked* (you said later), *waiting on you* (it needs your answer, test or action first), *partly built* (what is there is said).

## Gameplay

- **Cursed Daily**: an extra daily run with a modifier of the day, the same for everyone, where the curses come back. *Source:* proposed on the Content Roadmap (round 3, card `modifiers`), and you picked "daily" on 2026-12-01; on the Next Plan you set it Next with the note "Extra run called Cursed Daily". *State:* planned, third in your Next order. Not started; the curses exist since 0.3.4f.
- **Longer runs for the "?" stops**: more arenas in each length, since stops and elite fights take time. *Source:* your note on the Run Events Workshop (q.count), 2026-12-02. *State:* planned. [research/run-stops-design.md](repo:research/run-stops-design.md) calls the lengths a later step.
- **A new charm batch**: charms, items made from the game's own, with their pictures, effects and drops. *Source:* your Later list (2026-11-23: "New items made from the game's own"); "later" on the Content Roadmap (2026-11-30) and on the Next Plan (2026-12-01). *State:* parked.
- **Medals**: four medals an arena from a list (Untouched, Under par, Chain of 10, 5 headshots and more), rated by how many are won. *Source:* the Rating rework page, 2026-11-29: "let the style and medals somewhere so we have them in mind, we can re-purpose them for other modes or different characters". *State:* parked for another mode or character. The style meter from the same page is in, as STYLE RUN's gauge.

## Bosses

- **The second Jill, the gunner (uEm83)**: a boss choice at arena 8 or an add in the finale, with a look of her own. *Source:* your Later list, 2026-11-23; "later" on the Next Plan, 2026-12-01. *State:* parked. Found on 2026-11-08: she spawns and fights, but looks like the first Jill.
- **A bonus for picking Uroboros Aheri**: a reward for choosing her on the run map. *Source:* you, 2026-12-04: "if she is still more annoying than the other options we will add a bonus for picking her over the others". *State:* waiting on you. Her rework is in 0.3.5b; whether she is still worse than Mkono and Jill is your call.
- **More boss classes**: uEm60 (s305), which needs its story setup, and the odd ones, uEm46 (Irving's sea monster, s205) and uEm52 (s109). *Source:* ROADMAP M6, "more bosses as content allows", 2026-11-02. *State:* parked. None of them is in maps.json.

## Characters & skins

- **Perk items for dull skin perks**: an item that carries a skin's perk, so plain perks get something to hold. *Source:* you, 2026-11-23: "We need to think how to add new items that are perk related for boring or uninteresting skin specific perk"; the Perk Workshop page, 2026-11-24. *State:* partly built. The first batch of picks is in (commit fc7244b). The Perk Workshop page no longer opens, so further picks need asking again.
- **More costume-mod skins**: new characters and skins from costume mods. *Source:* the Character and Skin Workshops (2026-11-30). *State:* parked. Your answers of 2026-12-01 say no more costume mods for now.

## Weapons

- **A unique beside its base gun**: carry, for example, the M92F and the Red9 together, each with its own model and stats. *Source:* your Weapon Workshop note, 2026-12-01: "it should be its own gun"; proposed on the Content Roadmap (round 3) and picked the same day; first on the Next Plan. *State:* partly built. The research ([research/beside.md](repo:research/beside.md)) and a developer probe are in (commit 88457dc). Your probe run on 2026-12-02 showed two records of one gun work. The model half waits on your second probe (to-do t.beside2).
- **Your own guns in runs**: guns you model in Blender with Albam, as uniques and as looks, sold in the shop. *Source:* you, 2026-12-01: "let's make a plan for me to model weapons and stuff myself"; your Next Plan Part 2 answers (start now, the M92F first, both kinds, drops in the shop). *State:* partly built. The `mods\Custom` folder and TEST WEAPON are in since 0.3.3e (commit 938a396). Their drops wait on the unique beside its base gun, and your Albam round trip (to-do g.m92f) is not done.
- **Your guns shipped as your files only**: the mod builds the gun's archive at run time from your model files and the player's own game files, so no game file ships. *Source:* the Next Plan, Part 2 step 6, 2026-12-01. *State:* planned. Today `mods\Custom` reads your exported archive whole.
- **Infinite ammo as a reward**: a rare reward, for example one gun that never runs dry for an arena, or a charm that does it while carried. *Source:* your Later list, 2026-11-23; "later" on the Next Plan, 2026-12-01. *State:* parked. The effect exists: the Chicago Typewriter and the Frailty and Empty Pockets curses use no ammo.

## Online & co-op

- **Bosses online**: a real boss arena every four arenas online, with its phases and adds (M11b B8). *Source:* your Online Decisions pick `bosses` "probe", 2026-11-29; Next on the Next Plan, 2026-12-01. *State:* partly built. The developer boss probe (commits 00fddd5 and 1a5644d) and champion fights at arenas 4, 8 and 12 (commit 72e7d2c) are in. It waits on a two-machine session.
- **Campaign arenas online**: online runs on campaign areas, which needs the game's campaign co-op session. *Source:* your Online Decisions pick `campaign` "later", 2026-11-29, changed to Next on the Next Plan, 2026-12-01. *State:* planned, research with no promise. Online sessions load only the five Duo stages.
- **"?" stops online**: the stops and their vote in online runs. *Source:* your Run Events Workshop answer q.online "later", 2026-12-02. *State:* parked.
- **Split-screen STYLE RUN as a showdown**: a versus between the two players. *Source:* your note on q.coop, Style Missions Workshop, 2026-12-02: "Splitscreen style should be a showdown, see how can be the best while in coop. like a versus". *State:* asked. The gauge and the score are still the team's.
- **Browse Hosts with map, character and ping; Quick Join by ping** (M11b C3). *Source:* the M11b plan, 2026-11-28, from your "stable online version that can be accessed from friends and also from online without region limit". *State:* partly built. Each row's fields are logged (commit 25cbaff); the screens wait on a session's logs.
- **More enemy types online by default** (M11b B7). *Source:* your Online Decisions pick `enemies` "test", 2026-11-29. *State:* partly built. They come only with `online_more_enemies` or the host's F7 panel, off by default until seen on both machines.
- **The online slowdown after two arenas** (M11b A5): "both characters stop working like you can barely move". *Source:* your report, in the M11b plan of 2026-11-28. *State:* waiting on you. The 29 and 30 November logs did not show it; the next five-arena session's samples decide the fix.
- **Your character and skin pick sent over the network**: so a partner's mod skin (such as Leon) shows as itself in the lobby, not as its costume's character. *Source:* proposed on 2026-12-06 after the lobby name fix. *State:* proposed, not answered by you yet.
- **Leaderboards on the web**: a web board beside the in-game one. *Source:* your Leaderboards plan answer `where` "game_web", 2026-12-02. *State:* planned. Not built ([server/supabase/README.md](repo:server/supabase/README.md), "Not built yet"). Your to-do ticks GitHub Pages as done.
- **A Steam link for leaderboards**: a verified Steam mark through Steam sign-in. *Source:* your Leaderboards plan answer `identity` "steam_link", 2026-12-02. *State:* planned, not built.
- **Leaderboard moderation**: hide and block from players' reports, and the daily's draw checked on the server. *Source:* the leaderboards server's "Not built yet" list ([server/supabase/README.md](repo:server/supabase/README.md)), 2026-12-03. *State:* planned. Reports are collected; nothing acts on them yet.

## Menus & HUD

- **DELETE MY ENTRIES**: a way for a player to remove their leaderboard entries. *Source:* listed as not built in TASKS' 0.3.4b leaderboards entry, 2026-12-02. *State:* planned, not built.
- **Sounds for style missions**: the game's own sound when an order comes and when it is done. *Source:* your answer q.sound "game", Style Missions Workshop, 2026-12-02. *State:* partly built. The missions are in since 0.3.4g, but only the menus' tick plays until the game's pickup or bell sound is found.

## Maps & content

- **Bonus Time on campaign maps**: the hourglass pickup on campaign arenas too. *Source:* you, 2026-12-04: "add bonus time to campaign maps"; your Hourglass Missions pick "campaign maps too". *State:* partly built. It works on Mercenaries maps since 0.3.5b (commit 1d22482). Campaign maps need a way to place a ground item, which needs a look in game.
- **Your own music**: a music folder whose tracks join the rotation or play for a boss. *Source:* your Later list, 2026-11-23: "Boss music, or your own tracks"; "later" on the Next Plan, 2026-12-01. *State:* parked. The game's own boss themes are in since 0.3.3c. The game's track format (.sngw) needs research first.

## Tools & workflow

- **Wilsonso's RE5 animation list**: motion ids by name, only on web.archive.org, which is blocked from here. *Source:* the notes on the RE5 modding tools board, 2026-11-24 (you offered to download). *State:* waiting on you to save the page from a browser. It is not in `re5-tools`.

## Publishing

- **Ship the gun packs whose makers said yes**: 572, 772, 770 and 109 (the M1911 only), inside the packages and credited. *Source:* you, 2026-12-01: "remind me at some point to ask mod makers to have their mods inside mine and give them credit"; weapon mods only, 2026-12-04. *State:* partly built. The four are in CREDITS under WITH PERMISSION, but no package ships their files yet.
- **Ask the other weapon-pack makers**: 196 (RE4 VR Weapon Pack), 1206 (Revelations Legendary), 320 (Desert Eagle and AWP), and 772's co-makers. *Source:* the same ask; the drafts were made on 2026-12-01. *State:* waiting on you (to-do m.send is not ticked).
- **Costume mods inside the mod**: skins without separate downloads. *Source:* the same ask, 2026-12-01. *State:* parked. You said on 2026-12-04: "I don't want to include models yet". The 18 costume pages come to 880 MB.
- **Online without the "test" label** (M11b D1 and D2): the README and Nexus online text made final, then a soak run (a Long run on two machines, then one with a friend abroad). *Source:* the M11b plan, 2026-11-28. *State:* partly built. The README and Nexus texts carry an "early test" disclaimer; the soak run is not done.

---

## Decided against

- **Choosing the route in the world.** Exit statues to break after the shop were tried on 2026-11-02. You said: "lets just make it a menu instead? its not working, and I don't see this being fun". NEXT ROUTE stays a menu.
- **Timed spawners in the map editor.** A spawner is just one more spawn point (2026-11-20). No timers or waves unless you ask.
- **The map editor for players.** "Keep it for development only" (2026-11-23). Packages keep it off.
- **Element lights on enemies and auras on guns.** "Effects on weapons are too much, they obstruct visibility, just change the textures to a hue" (2026-11-24). Statuses show as tints instead.
- **Curses rolled by chance on routes.** Off since 2026-11-28: "keep no chance for curses we need to work and think it out". They came back as a "?" stop's bad luck, and the Cursed Daily is planned.
- **Run-only perks that copy existing perks.** "No already existing perks, we should see this as artifacts, perks that are not already in the game" (2026-12-02, on Adrenaline, which was changed). Dressing, Grenadier and Weak Spot were cut the same day.
- **Savanna, Train Station and Desperate Escape in the rotation.** "I don't like any of the maps except the caves" (2026-12-04). Main Deck, Spencer Mansion and the campaign Public Assembly stay out at your word too.
- **More costume picks from the search.** Carlos, Chris CVX, Claire Scarlet Angel and Grace Ashcroft: "None of them". Ada's Mercenaries attire and Leon RE4 with jacket: "Neither". Western Gunslinger's revolvers: "The pack is enough". All 2026-12-01.
- **HUNK's own moves.** "Keep Chris's moves" (2026-12-01).
- **Playing on alone after a partner drops online.** On 2026-11-30 you asked instead for "a way to continue playing the same run together after someone dropped", which became CONTINUE ONLINE RUN.
- **Brand-new guns in the item table's empty records.** On round 3 (2026-12-01) you picked the unique beside its base gun instead.
