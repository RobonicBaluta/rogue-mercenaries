---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8b (a tester build; 0.3.8 the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-13. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8b, a tester build (closed beta, -TesterBuild), packaged on 2026-12-13 at 15:40 on desktop-ejb6m8p from main 9b7e3f3 (DLL CA2124E27523F126, the gate's tested build of that commit): everything since 0.3.8a: ACHIEVEMENTS that fit (0fcc4f9), Irving's Loan (e1a3ae9), the Quartermaster's Bet (4d27b74), Wesker's Test (b8cb21a), the pose at the stage clear (c71fb43), the gun finish loaded when the game has not (42b2964), Sherry's new Monitor portrait (68776fd) and the Code: Veronica X album made on the desk (in 9b7e3f3, with test_albums.cpp at five albums). Moves previewed on the real model (ffc5cba) is desk tools, not in the zips. The seven cards stay To test, noted In 0.3.8b. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v37) has 0.3.8b's changelog on top as the testers' post; the Nexus files stay 0.3.8.
- **Downloads:** dist/RogueMercenaries-0.3.8b-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8b-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.8 (dist/RogueMercenaries-0.3.8.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.8b tester build unlocked on desktop-ejb6m8p (2026-12-13 15:40; adapter.json kept byte for byte; before it test DLL 811C00DC with the test stops.json (Irving, the bet and Wesker at weight 100) in build/backups/pc-before-0.3.8b-testerbuild-unlocked-20261213-154053) and the normal 0.3.8b tester build on desktop-rjc1qut (15:45, adapter.json kept, sent without modinfo.ini for its older agent; backup there pc-before-0.3.8b-testerbuild-20261213-154511): the two PCs pair online. The Steam Deck was offline (last seen 2026-12-13 14:10 UTC): it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8b-TesterBuild.zip`.
- **Leaderboards:** 0.3.8b posts and pays BOUNTY (added 2026-12-13 14:38 UTC), as do 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset).
- **Last public release:** 0.3.8 (2026-12-13); before it 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8b packaged no report (none on its lists); 0.3.8a packaged the eleven Discord reports you left off 0.3.8's lists, their fixes in 0.3.8 already; 0.3.8 packaged none. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
