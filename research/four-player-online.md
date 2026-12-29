# Four players online (desk 4-player-online-coop)

The workshop: https://claude.ai/artifact/NWZbF5oDz3gNQxzg8LB9CL (answered 2026-12-29; the answers are on the desk card's
decisions). Two to four players in one online run: a group of 2, 3 or 4, never a mode of its own. A pair keeps today's game.

## What the game already does (static, build 11465250, 2026-12-29)

| What | Where | What it does |
|---|---|---|
| Seats | game work `+0x620 + 4*seat` (state: 0 empty, 1 in, 2 ready, 3 gone, 5 removed), `+0x630 + 4*seat` (kind: 1 public, 2 private, 3 this PC's) | four of each in every mode |
| The host's Steam lobby size | `0x00797050` (thiscall on the network facade: total, private) | stored at facade `+0x44`/`+0x4C`; Mercenaries' slot screen (uIdStartUp23, `0x00A487E0`) calls it through `0x00A19D70`, which counts the kinds of seats **0 and 1** only; Versus' (`0x00A4E1E0`) through `0x00A19B20`, which counts all four. Rogue's `RequestHostDetour` (online_sessions.cpp) already changes the private count |
| A joiner's seat | the host's reply `0x00787840` -> `0x00C42EE0` | the first of the **four** seats whose kind fits (public/private) and whose state is 0; the reply carries all four seats' data. Mode 5 sets the new seat's costume to -1 (`0x0078799E`, QOL writes 0) |
| Custom messages | NetworkSession vtable `+0x4C` = `0x0041B970` (data, size, destination byte) -> `0x0041B030` | destination -1 every member, **-2 every member but this one** (what Rogue sends today), **n: member n only**. Each member has its own reliable queue (8 KB) |
| The ready lobby (uIdStartUp24) | `0x00A4A3B0` move, `0x00A46A40` per frame | its object is the Versus lobby's twin with arrays for four seats, but its per-frame mirror of game work into the lobby loops seats 0 and 1, and its host start (state 10) checks seat 1 alone (`+0x670 == 2`). Each machine's own READY writes `+0x620 + 4*own seat` = 2 and sends it (`0x0078FC80`): any seat |
| All players loaded | `0x00785E40` | builds the mask of present seats over **2** seats outside the campaign (4 in it) and starts the match once every one has loaded; QOL makes it 4 (`0x00785E58`) |
| Both down | `0x007E95EE` (sPlayer's move) | outside the campaign, players 0 and 1 dying ends the match through `0x00B79CE0`; QOL skips it in Mercenaries Duo |
| The dying state | `0x00B79CE0` (`0x00B79FA2`) | a campaign-only branch QOL also takes in Mercenaries Duo |
| HUD | `0x009F8F7B`, `0x00A13B70`, `0x00A158AB`, `0x00A167C6`, `0x00A168E5` | the campaign's partner HUD paths for four players; Rogue draws its own teammate cards instead |

QOL's FourPlayerMercs (its 22 sites, qol_limits.h) runs Mercenaries online through Versus' four-seat screens: its jump table
change at `0x00BF8044` sends the Mercenaries setup's states 0xB and 0xC (`0x00BF7AA0`) to Versus' Step(2) (host slots,
`0x00A4E1E0`) and Step(3) (the Versus lobby, vtable `0x00FAA2C8`, layout `id\jpn\versus\versus_03`, which QOL swaps for its own
`versus_03_QOL`), loads `Image\Archive\VersusResource` in Mercenaries (`0x007D4EB5`) and patches that lobby's Mercenaries
branches. Rogue keeps the Mercenaries screens it already drives (autopilot.cpp) and opens seats 2 and 3 itself:

1. **The host's lobby size:** seat kinds `+0x638`/`+0x63C` as seat 1's (public or private) before `0x00A19D70` counts, and
   `RequestHostDetour` asks for 4 (private 4 for a private party).
2. **The lobby's mirror and start:** `0x00A46A40`'s loop bound 2 -> 4 (the object has room for four), and the host's start only
   once every present seat is ready (Rogue's own READY gate already decides when the host starts).
3. **In the match:** QOL's in-match places, in Rogue's own code: `0x00785E58` (count 4), `0x007E95EE` (no both-down end: Rogue
   ends a run when everyone is down), `0x00B79FA2`, `0x0078799E`. Only in Rogue's online runs with three or four.

Not known until four machines play: whether the guests in seats 2 and 3 get everything a joiner needs from the host's lobby
(`0x00795260` runs on a join in the mirror loop), and how many enemies four machines keep in step.

## The wire: a star

Today every message is a pair's: a binding (member numbers and challenges, online_inventory_codec.h `Binding`) that the receiver
checks, sent to -2. With four:

- **The host keeps one binding per guest** (its handshake with each), and sends each guest's copy of a message to that guest's
  member alone (destination n). Each guest's queue then holds what a pair's holds today.
- **A guest keeps one binding, the host's**, and sends to the host's member alone. Another guest's messages fail its binding.
- **Seats:** a guest's run seat is its RE5 player slot (`+0x574`), told in its hello. The host's run seats are 0 (itself) and its
  guests' slots.
- **What the host says to everyone** (the arena's news, the stage, the run) is built once and sealed for each guest.
- **What a guest says** goes to the host, which applies it for that seat and tells the others.

## Numbers by group size (core, configs/economy.json "coop")

| Players | Enemies | At once | Bosses' health | Drone blast |
|---|---|---|---|---|
| 2 | x2.0 | x1.5 | x1.6 | 30 s |
| 3 | x2.5 | x1.75 | x2.1 | 45 s |
| 4 | x3.0 | x2.0 | x2.6 | 60 s |

At once is still capped by what four machines keep in step (the alive cap). Naira is split between everyone the moment it is
earned; Y gives 1,000 to the teammate picked. The route vote: most votes win, a tie is drawn among the tied.

## Build order and state

Each piece lands through the gate with a pair's game unchanged; the user tests once with the whole group (p-build: all).

1. Core: the numbers by group size, the purse split, the vote (most votes win, a tie drawn among the tied: `rm::ResolveRouteVote`, the stops' too), `max_players` 4. Landed 2026-12-29.
2. The wire: destinations, a binding per guest, seats in the hello.
3. The lobby for 2 to 4: the native seats above, the four cards, READY for all, REMOVE, free seats in Quick Join / Browse Hosts,
   invites, the Discord card.
4. The fight: the host's run for every seat, the arena's news for each guest, falls and the drone.
5. Between arenas: rewards, shop, purses, the vote, stops, the team box (24 places for three or four).
6. HUD and screens: three teammate cards stacked above the ring, the stage clear and run end for everyone, pings in the pause menu.
7. Drops: a guest's seat kept and REJOIN at the next shop; the host dropping stops everyone.
8. Boards: ONLINE's 2 / 3 / 4 chip, DAILY FOR TWO and Project Bingo for three and four, achievements.
9. Test-only stand-in seats (developer switch): the host fills seats 2 and 3 with computer players that count as run seats.
