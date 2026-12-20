# "?" stops: design from the Run Events Workshop answers (2026-12-02)

The user's Run Events Workshop page (https://claude.ai/artifact/Xf7ddhdPEiwuCa2xGVWn8T) answered all 50 cards on
2026-12-02; on "continue with the roadmap" the stops are built from those answers. This note is the rules the code follows.

## Built (2026-12-02)

configs/stops.json (the 15 stops), rm/stops.h + core/runs/stops.cpp, RunController (ChooseStop and the outcomes), scripts/write_perks.py (the run-only perks and the curses), the adapter's MATCH STOP and effects. Where it differs from the page: Frailty's health and Empty Pockets' Naira are taken per gun hit, not per shot (no shot event the mod reads); the bounty's melee contract asks 12 kills, not 30 (an arena has about 20); the runs are not longer yet.

## Placement (q.where stop, q.count per4 + note, q.first any, q.score counts, q.visible mark)

- A "?" is a node of the run map in place of an arena in its layer: the layer keeps its other arena nodes, so taking
  the "?" is a choice. It counts as that layer's stop: the run keeps its length in stops, a "?" gives no arena score.
- About one per four layers, "a bit more random" (the user's note): each layer from the second on has a chance, weighted
  so a run sees about one in four; never two layers in a row; never the first layer. Before a boss is allowed
  (q.first "any": anywhere but the first).
- The map shows just "?" (no hint). The user's note also says runs will be made a bit longer because of the "?" and the
  elite fights: the lengths' arena counts are a later step (ladder lengths), not part of this build.

## The screen (q.screen map, q.tone short, q.odds words, q.choices three)

- The stop's map picture behind the text, the event's title, one or two lines of scene, three choices. Chances in words
  ("likely", "maybe", "a long shot"), costs and rewards shown.
- Always three choices (one of them may be a trap); a "leave" is one of the three where the workshop had one.

## Outcomes (q.fail fall, q.curses luck, q.perkkeep never, q.generous fair, q.chain some)

- An event fight is an arena: falling ends the run.
- Curses come from deals and from bad luck (a gamble can curse).
- Run-only perks end with the run; they are never sold or kept.
- About an arena's worth: 7,000 to 9,500 Naira of value, or one good pick.
- A few events remember: the soldier you helped comes back with a gift before a boss.

## Modes (q.daily same, q.style no, q.coop vote, q.online later)

- The daily run's stops are seeded with the day: everyone meets the same events.
- Style runs have none. Two players on one screen vote (as NEXT ROUTE). Online comes after offline.

## Events (all 15 kept)

cache, merchant, stranger, sample, ambush, champion, soldier, dice, bench, ruins, bounty, radio, case, hunted, nest
(texts and choices on the workshop page).

## Run-only perks

Kept: Blood Money, Last Breath, Clean Hands, Hot Streak, Thick Skin, Brawler, Executioner, Uroboros Strain. Cut: Field
Dressing, Grenadier, Weak Spot. Adrenaline changed: the user, "No already existing perks, we should see this as artifacts,
perks that are not already in the game": a new effect, not one the shop's perks already have.

## Curses

- Marked (a big one breaks into every arena) and Shaky Hands (no crits): kept.
- Frailty, changed: shooting hurts you, kills heal you more, and you use no ammo. Reworked 2026-12-20 (the Frailty Rework
  workshop; the endless ammo and the heal made it a buff that carried endless runs): every 1,000 damage the guns deal costs
  0.5% of the player's health, down to 2 of 1,000, never killing; ammo as always, no heal.
- Dull Blades, changed: one weapon type deals less damage.
- Empty Pockets, changed: your guns spend Naira to shoot; the more damage, the more Naira. Reworked with Frailty: ammo as
  always, and every 100 damage costs 10 Naira while there is any.
