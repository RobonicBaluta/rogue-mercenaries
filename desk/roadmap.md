---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.7b (a tester build): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-09. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.7b, a tester build (a closed beta made with -TestBuild), packaged on 2026-12-09 at 20:25 on desktop-ejb6m8p (DLL 285290C7): the Online work (TEST BUILD and TESTS on ONLINE CO-OP, logs sent on their own to the desk's TESTER LOGS, real bosses online at arenas 4 and 8, the RUN card and STUCK? online with the partner's agreement, "?" stops online with votes). The last public release is 0.3.7a; the Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, version 28) has 0.3.7b's changelog on top for the testers' post and keeps the Nexus files at 0.3.7a.
- **Downloads:** dist/RogueMercenaries-0.3.7b-TesterBuild.zip (main) and -plugin.zip, their -unlocked twins (for testers); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.7b-tests.txt (testers) and -tests-dev.md.
- **Installed:** the 0.3.7b tester build unlocked on desktop-ejb6m8p (2026-12-09 20:26; adapter.json kept; before it in build/backups/pc-before-0.3.7b-TesterBuild-unlocked-20261209-202603). The Steam Deck has the 0.3.7b tester build normal (20:26; adapter.json kept plus "test_build": true; before it in ~/rm-backups/before-0.3.7b-TesterBuild-20261209-202629). desktop-rjc1qut has 0.3.6e unlocked.
- **Leaderboards:** 0.3.7b posts, as do 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h.
- **Last public release:** 0.3.7a (2026-12-09); before it 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** no reports in 0.3.7b (0.3.7a packaged Stuck at the "Music" section in the shop, 1580249279333802044). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
