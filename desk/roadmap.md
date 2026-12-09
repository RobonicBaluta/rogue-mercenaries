---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.7d (a tester build; 0.3.7c the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-09. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.7d, a tester build (closed beta, -TesterBuild), packaged on 2026-12-09 at 22:46 on desktop-ejb6m8p (DLL E1B09E38): online starts that split an ammo stack (Sheva BSAA with Close Support, HUNK RE2R, Wesker Midnight) no longer stop 2 s into arena 1 (the 2026-12-09 tester logs, 7564a0d); a stopped start names the side that stopped it; SEND LOGS says who hosted and pairs the two sides by the arena's epoch. Not played yet: online needs both testers. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, version 30) has 0.3.7d's changelog on top as the testers' post; the Nexus files stay 0.3.7c.
- **Downloads:** dist/RogueMercenaries-0.3.7d-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.7d-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.7c.
- **Installed:** the 0.3.7d tester build unlocked on desktop-ejb6m8p (2026-12-09 22:48; adapter.json kept; before it 0.3.7c unlocked in build/backups/pc-before-0.3.7d-TesterBuild-unlocked-20261209-224803). The Steam Deck has the 0.3.7d tester build normal (22:49; adapter.json kept with the "test_build": true line added back; before it in ~/rm-backups/before-0.3.7d-TesterBuild-a453580c-20261209-224908). desktop-rjc1qut has 0.3.6e unlocked.
- **Leaderboards:** 0.3.7d posts, as do 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h.
- **Last public release:** 0.3.7c (2026-12-09); before it 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.7d packaged no Discord report (its fix came from the TESTER LOGS); 0.3.7c packaged Rock-related cinematic bug? (1580257386671902841). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
