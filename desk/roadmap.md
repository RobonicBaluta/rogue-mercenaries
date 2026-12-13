---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8c (a public release for Nexus): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-13. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8c, a public release for Nexus (a letter, no test build: no -TesterBuild, no TESTS row, no automatic log uploads), packaged on 2026-12-13 at 17:21 on desktop-ejb6m8p from main b65e92e (DLL 8ED4857992C594B4, the gate's tested build of that commit): everything since 0.3.8b, Easier perk picking (6d5d9fe; To test, noted In 0.3.8c). Its Nexus changelog covers everything since 0.3.8, the tester builds 0.3.8a and 0.3.8b included. Not played yet.
- **Downloads:** dist/RogueMercenaries-0.3.8c.zip and -plugin.zip, their -unlocked twins, for Nexus; the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8c-tests.txt (testers) and -tests-dev.md. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v39) has 0.3.8c's changelog (the header's Copy button), its files checklist, 85 perks and 19 "?" scenes, and new 01-main, 05-cast and 09-stops images (also in dist/nexus-images).
- **Installed:** 0.3.8c unlocked on desktop-ejb6m8p (17:24; adapter.json kept; before it test DLL 77BEEA3D in build/backups/pc-before-0.3.8c-unlocked-20261213-172452) and normal on desktop-rjc1qut (17:27; adapter.json kept, its test_build line too; backup there pc-before-0.3.8c-20261213-172705): the two PCs pair online. The Steam Deck was offline (last seen 2026-12-13 14:10 UTC): it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8c.zip`.
- **Leaderboards:** 0.3.8c posts and pays BOUNTY (added 2026-12-13 16:23 UTC), as do 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset).
- **Last public release:** 0.3.8c (2026-12-13, once you upload it); before it 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8c packaged no report (none on its lists); 0.3.8b none; 0.3.8a packaged the eleven Discord reports you left off 0.3.8's lists, their fixes in 0.3.8 already. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
