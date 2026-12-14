---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8e (a tester build; 0.3.8c the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-14. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8e, a tester build (closed beta, -TesterBuild), packaged on 2026-12-14 at 18:23 on desktop-ejb6m8p from main 1aacf7a (DLL 4FC55451F0C52FA2, the gate's tested build of that commit, 39 of 39 groups in x64 and Win32): everything since 0.3.8d: Twin Fury rebuilt (5918e7b, aa1a7d9: Battle Suit Jill's four moves, bullets from the barrels), MrPatriot's four run-only perks (09b51e8), the daily countdown, health in the run's shop and the chest card (22d2c7f), enemy issues (27209a5: dogs and the big ones from where they can walk, the Bui Kichwa's death, banners in the WARDROBE), the WARDROBE on the boards (b38f250; its server rollout still waits on a terminal session), Suggestions on the desk (8f9edc7, desk tools), and the Discord fix "wesker midnight" (2b04b04, the resource heap's 360 MB). The 57 cards stay To test, noted In 0.3.8e. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v41) has 0.3.8e's changelog on top as the testers' post; the Nexus files stay 0.3.8c.
- **Downloads:** dist/RogueMercenaries-0.3.8e-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8e-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.8c (dist/RogueMercenaries-0.3.8c.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.8e tester build unlocked on desktop-ejb6m8p (2026-12-14 18:24; adapter.json kept byte for byte; before it test DLL B24C507A in build/backups/pc-before-0.3.8e-testerbuild-unlocked-20261214-182414) and normal on desktop-rjc1qut 18:26 (a copy without modinfo.ini for its older agent; adapter.json kept; 13 files written, 3 new; 7A7ECB5B in its backup pc-before-0.3.8e-testerbuild-20261214-182633 there): the two PCs pair online. The Steam Deck was offline (last seen 2026-12-13 14:06 UTC): it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8e-TesterBuild.zip`.
- **Leaderboards:** 0.3.8e posts and pays BOUNTY (added 2026-12-14 17:21 UTC), as do 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). The WARDROBE on the boards' server parts are not rolled out yet (20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p): until then only your own rows show your achievement looks.
- **Last public release:** 0.3.8c (2026-12-13); before it 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8e packaged one Discord report: wesker midnight (1582013993936232630); 0.3.8d three, 0.3.8c and 0.3.8b none. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
