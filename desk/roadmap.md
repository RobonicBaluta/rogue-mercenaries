---
title: Roadmap
summary: Where Rogue Mercenaries stands at 0.3.6c, what is waiting on you, what comes next in your order, and each milestone's state.
order: 1
group: Roadmap
---

# Roadmap

A reminder written on 2026-12-06 from ROADMAP.md, TASKS.md, the changelog, git and your boards. The full plan stays in [ROADMAP.md](repo:ROADMAP.md). Ideas that are not on this page are on [Ideas not built yet](#ideas).

## Where it stands

- **Version:** 0.3.6c, a closed beta packaged today at 13:34 (commit 7cc0c98, DLL 02A92DBD). It holds everything since 0.3.6b.
- **Installed:** 0.3.6c unlocked on this PC (desktop-rjc1qut), the normal 0.3.6c on the Steam Deck.
- **Last public release:** 0.3.6 (2026-12-04).
- **Bug desk:** the two Discord reports (Poison Element Bug, game crash on ancient ruins) are fixed in 0.3.6c, and both reporters were told at 14:00.
- **The main PC (desktop-ejb6m8p)** still runs test DLL D398785E over 0.3.6b. Put 0.3.6c unlocked there when you are back on it.

### Waiting on your test

Built and packaged, not played yet. The steps and log lines are in [TESTING.md](repo:TESTING.md), in the rows dated 2026-12-05 and 2026-12-06.

- [ ] Split screen: player 1 on a controller, player 2 on the keyboard.
- [ ] Split screen: each kill counts for the player who made it. Field Medic heals only on its owner's kills.
- [ ] Split screen: the BONUS TIME card shows on both halves.
- [ ] Real explosions: the Explosive element, Chain Reaction, volatile elites, cluster bomblets and Thunderclap go off like the game's hand grenade.
- [ ] No crash at an arena's end with Enhanced Movement at 240 fps.
- [ ] Online: hosting as S.T.A.R.S. Barry starts without "could not sync the inventory". Both players need 0.3.6c.
- [ ] Online lobby: the partner's card names their costume's character (Chris, not Leon).
- [ ] Shock stuns: Shock, Arc and the shock flamethrower make enemies kneel, stagger or cover their face for 3 s.
- [ ] Poison: plain Majini turn green, and poison staggers them instead of the burning flail.
- [ ] Device lost: press Win+Ctrl+Shift+B in a match. The game comes back and the match goes on.
- [ ] The F8 map editor (test DLL CEB5308E on this PC, not in a package): tabs, the map view (does the drawing match the place, and how long does it take), clicking points onto it, big-enemy points, three tests at once, Undo. TESTING.md's row "The F8 map editor, reworked".

### Waiting on you (not tests)

- **The beside probe's second half** (to-do t.beside2): carry a second, different gun and run the probe. Card 1 below waits on it.
- **Your Albam round trip** (to-do g.m92f): export the M92F unchanged into `mods\Custom` and check that it looks the same in a run.
- **A two-machine online session** (PC and Deck, or a friend): the boss probe, five arenas in a row for the slowdown, the Browse Hosts logs and more enemy types.
- **The mod-maker messages** (to-do m.send, not ticked): weapon packs 196, 1206 and 320 have no yes yet, and neither have 772's co-makers.

## Now

- **0.3.6c on the Nexus kit page:** its box is not done. The kit page was not found from this PC's artifact server.
- **The Steam Deck's crash logs:** not read. The Deck was offline on Tailscale.
- **A tester's 0.3.6b crashes:** in the game's code at `re5dx9.exe+0x25922`, `+0x57872` and `+0x1179BC0`. Not investigated yet.

## Next, in your order

This is the Next Plan page's order (answered 2026-12-01, [the page](https://claude.ai/artifact/PQzQBivG7N5ZdKhrohnMvJ)), with what changed since.

1. **A unique beside its base gun** (p1.beside). You carry, for example, the M92F and the Red9 together, each with its own model and stats. The research and a developer probe are built (88457dc). Your probe run on 2026-12-02 showed that two records of one gun work. The model half waits on t.beside2. See [research/beside.md](repo:research/beside.md).
2. **"?" stops** (p1.events): built in 0.3.4f. Nothing left on this card.
3. **Cursed Daily** (p1.modifier, your note "Extra run called Cursed Daily"): an extra daily run with a modifier of the day, the same for everyone. Not started. The curses it can use exist since 0.3.4f.
4. **Bosses online** (p1.online_bosses, M11b B8): the probe is built for developers, and champion fights stand in at arenas 4, 8 and 12. A two-machine session decides whether real bosses work.
5. **Campaign arenas online** (p1.online_campaign): research, no promise. Online sessions load only the five Duo stages.
6. **Your own guns in runs** (Part 2, step 5): your guns sold in the shop (your p2.drops pick). This comes after card 1. Step 1 (the `mods\Custom` folder and TEST WEAPON) is built.

## Later

Your "later" picks on the Next Plan page (2026-12-01):

- A new charm batch, items made from the game's own.
- Infinite ammo as a reward.
- The second Jill, the gunner (uEm83).
- Your own music.

Also kept for later: the medals from the rating rework, "?" stops online, Bonus Time on campaign maps, the leaderboards' web board and Steam link. Each is on [Ideas not built yet](#ideas) with its state.

## Milestones

The milestones of ROADMAP.md section 5, and the two sections after them.

| Milestone | State | What is left |
|---|---|---|
| M1 The director | done | Nothing. The mod spawns, counts and clears every arena. |
| M2 No timer, no score | done | Nothing. |
| M3 Resources | done | Run-wide rosters and enemy threat are in. A guest class that misbehaves off its home stage leaves the pool. |
| M4 World objects | done | Chests are in. You dropped in-world exits on 2026-11-02. |
| M5 Arenas beyond Mercenaries | done | Of the four extra campaign areas, only the Caves joined the rotation (2026-12-04). |
| M6 Bosses | done | The ladder's eight bosses are in. uEm46, uEm52, uEm60 and the second Jill (uEm83) are not. |
| M7 Between arenas and native-looking menus | done | ROADMAP's M7.1 still lists treasures (never in a run) and upgrades checked only on the M92F. |
| M8 Builds | done | Every skin has its build. Two balance passes are done, and tuning goes on from playtests. |
| M9 Ship | partly | Releases ship with both packages. The test matrix's cells with no full run (49 on 2026-11-24) need play. |
| M10 Local co-op (split screen) | partly | 0.3.6c's split-screen fixes wait on your test. Your two-controller sign-off is open (TASKS item 10). |
| M11 Online co-op (O0 to O6) | partly | O0 and the Rogue lobby (O0.5) are done. O1 to O4 work through M11b. O5 lacks bosses, and O6 is M11b's part D. |
| M11b Online to a stable release | partly | Done: A1, A2, A4, C1. Partly: A3, A6, B1 to B7, B9, C2 to C4, D1. Open: A5 (the slowdown), B8 (bosses), D2 (a soak run). |
| Shared interface (solo, couch, online) | partly | One menu renderer serves every Rogue screen in all three modes. No record of the acceptance pass (Deck size, 4K, ultrawide, the largest text). |
| Arena rating: Score climb | done | In since 0.3.2o. The medals are parked, and the style meter lives on as STYLE RUN's gauge. |

> **Tip:** ROADMAP.md's M11b list has the details of each online step and its check. TASKS.md has the evidence for each item.
