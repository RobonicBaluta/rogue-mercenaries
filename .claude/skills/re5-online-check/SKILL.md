---
name: re5-online-check
description: For every Rogue Mercenaries gameplay change, answer "what does the partner's PC see?" before it reaches the user - which PC decides it, how the other one learns it, the wire, the flags, a test with both sides, and the log lines that prove it in a two-PC playtest. Use whenever a change touches combat, enemies, items, rewards, the run, moves, HUD or menus that exist in online co-op, and when a change is solo-only (to make sure online leaves it out cleanly).
---

# The online check

The user's pick (the Next Improvements workshop, 2026-12-10): "an online check on every gameplay change". Online fixes
afterwards are the costliest kind (the guest not seeing what the host has, starting bags that differ, an item delivered
twice, each PC's own engine doing its own thing, flags that differ between the PCs). Answer these before building; put
the answers in the commit message or the desk report.

## 1. Does it exist online at all?

- Online runs are the host's `HostSession` (`online_run_session.h`): no local `RunController` events, no `rm_events.jsonl`
  beyond the run's end. Some things are deliberately solo: "?" stops with a fight, a partner or a supply drop
  (`StopOnlineGap`), perks that only the solo adapter applies (`PerkWorksOnline`), break-ins.
- Solo-only: say so, make sure the online path leaves it out (a test like `tests/test_online_stops.cpp`'s in/out sets),
  and log it once ("online ...: left out").

## 2. Who decides it

| Decision | Owner |
|---|---|
| The run's state, the director and spawns, damage and kill credit, rewards' offers, the shop and intermission, the route vote's result, chests | the host |
| A choice (reward, vote, shop action) | each player picks, the host applies (exactly once) |
| Each PC's own grid (inventory), camera, music, its own ammo drops | each PC, for itself |
| Lobby-time choices (arena, length, Ascension, test build, boss probe) | the host, published as Steam lobby data |

The guest never decides shared state: its specials, heals and requests go to the host as "uses" the host applies
(`QueueOnlineSpecialHit`, `ApplyGuestSpecials`). The role: `ArenaExchangeStatus.localIsHost` (`net_probe.h`), seat 0
the host, seat 1 the guest.

## 3. How the other PC learns it

- State the host already pushes every second: a block in the arena heartbeat (`online_arena_codec.h`). It changes the
  packet size (the `static_assert` in `net_probe.cpp`, the naked detour's size check): both PCs then need the same build.
- An event: an existing message (rewards RMR2, in parts, intermission RMT1, chests RMC1, specials RMP1, run card RMK1) or a new one
  (a codec header, the protocol constant and size assert in `net_probe.cpp`, the detour's branch, the `ReceivePing`
  dispatch, Send/Latest functions, a driver `.inc`, a test in CMakeLists' `rm_tests`). Bind in-arena messages to the
  arena (`online_inventory::Binding`) and make them idempotent (a serial, receipts).
- A shared config (characters, economy, loadouts, maps, perks, routes, weapons, stops JSON) is in the handshake's content
  hash: both PCs must have the same file, or they don't play together (good). adapter.json is not: a setting that
  changes gameplay must be published by the host (a lobby key with a SetHost*/HostLobby* pair, `online_sessions.h`), or
  the PCs disagree.

## 4. A test with both sides

Online logic lives in headers with no game pointers so it can be tested: `tests/test_online_*.cpp` (35 files: codecs,
the run session, combat authority, chests, inventory, rewards, stops...). `tests/online_startup_port.h`'s
`PairedStartupPort` joins two startup bridges in memory through the real codecs. Each change gets:
- a round trip through the wire (encode on one side, decode on the other, the same values);
- the guest's view after the host's change (not only the host's own state);
- a repeat or a stale message refused (exactly once).

## 5. The playtest

The user tests online with both PCs themselves (memory: online-test-both-sides: SUPER HOT = their PC as host, Grindin =
their Deck). Give one check per side, each with the log line that proves it ("online <feature>: ..." on the host,
"... received ..." on the guest), and read both sides' logs before answering (re5-playtest-logs). TESTING.md's online
rows list the expected lines per feature.
