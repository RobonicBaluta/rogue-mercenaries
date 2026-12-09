---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.7c (a public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-09. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.7c, a public release with a letter (a normal build, no -TestBuild), packaged on 2026-12-09 at 21:25 on desktop-ejb6m8p (DLL A453580C): the run's end after Uroboros Wesker no longer stands on the boulder camera, and 0.3.7b's online "?" stops, RUN card and STUCK? go public. Online bosses, TEST BUILD, TESTS and the logs sent by themselves stay in tester builds. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, version 29) has 0.3.7c's changelog (5 lines, everything since 0.3.7a) and the 0.3.7c files; the description and the ten images are unchanged (the counts are 0.3.7's).
- **Downloads:** dist/RogueMercenaries-0.3.7c.zip (main) and -plugin.zip, their -unlocked twins; the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.7c-tests.txt (testers) and -tests-dev.md.
- **Installed:** 0.3.7c unlocked on desktop-ejb6m8p (2026-12-09 21:27; adapter.json kept; before it, the 0.3.7b tester build with the Wesker test DLL, in build/backups/pc-before-0.3.7c-unlocked-20261209-212719). The Steam Deck has 0.3.7c normal (21:27; adapter.json kept without the tester build's "test_build" line; before it in ~/rm-backups/before-0.3.7c-285290c7-20261209-212757). desktop-rjc1qut has 0.3.6e unlocked.
- **Leaderboards:** 0.3.7c posts, as do 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h.
- **Last public release:** 0.3.7c (2026-12-09); before it 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.7c packaged Rock-related cinematic bug? (1580257386671902841). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
