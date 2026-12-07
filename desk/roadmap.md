---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.6e: the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-07. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.6e, a closed beta packaged on 2026-12-07 at 22:17 (commit 46d1756, DLL 69601FC9). It holds everything since 0.3.6d: music overlaps (one menu song at a time, the jukebox and the taste make sound, character songs, the song card with the cover) and Goin' Rogue with your song places from Rogue Desk > Albums (Breaking In set on MENU, BATTLE and BOSS at packaging: unplaced, it played in no run). Its test lists: dist/RogueMercenaries-0.3.6e-tests.txt (testers) and -tests-dev.md (you).
- **Installed:** 0.3.6e unlocked on this PC (desktop-rjc1qut), with the package's music.json (a shop song in it, so the shop-songs test runs on it). The Steam Deck was offline at packaging: it still has the normal 0.3.6d with the shop-songs test music.json until 0.3.6e goes on.
- **Last public release:** 0.3.6 (2026-12-04).
- **Bug desk:** no reports in 0.3.6d or 0.3.6e. The two Discord reports of 0.3.6c (Poison Element Bug, game crash on ancient ruins) were told on 2026-12-06.
- **The main PC (desktop-ejb6m8p)** still runs test DLL D398785E over 0.3.6b. Put 0.3.6e unlocked there when you are back on it.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
