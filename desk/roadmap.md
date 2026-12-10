---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.7f (a tester build; 0.3.7c the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-10. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.7f, a tester build (closed beta, -TesterBuild), packaged on 2026-12-10 at 18:38 on desktop-ejb6m8p (DLL 48F5EDB3): everything since 0.3.7e: character skills (LB+RB, a skin's special on LB+R3), Uroboros Wesker's oomph, supply crates on bosses (and Supply Line), Chela's Dream (the 16th "?" stop), co-op 2.5/1.8, the Season Shop (BOUNTY, SEASON and WARDROBE; 0.3.7f pays BOUNTY on the live server), achievements (the server's half waits), crash files sent with the logs, the daily run's skin fix and modinfo.ini for Fluffy. Its testers' list holds the daily fix and the earlier builds' checks; the cards you left out ship and are noted In 0.3.7f. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA) has 0.3.7f's changelog on top as the testers' post; the Nexus files stay 0.3.7c.
- **Downloads:** dist/RogueMercenaries-0.3.7f-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.7f-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.7c.
- **Installed:** the 0.3.7f tester build unlocked on desktop-ejb6m8p (2026-12-10 18:42; adapter.json kept byte for byte; before it the test DLL BC4668D3 and the test stops.json in build/backups/pc-before-0.3.7f-testerbuild-unlocked-20261210-184245). The Steam Deck has the 0.3.7f tester build normal (18:43; adapter.json kept; before it in ~/rm-backups/before-0.3.7f-testerbuild-20261210-184308). desktop-rjc1qut has the 0.3.7f tester build normal (18:54; adapter.json kept; before it in its pc-before-0.3.7f-testerbuild-20261210-185407), sent as a copy without modinfo.ini: its Rogue PC Agent refuses that file until its repo has the agent's fix (02cb9cb) and the agent restarts.
- **Leaderboards:** 0.3.7e posts (added 2026-12-10), as do 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h.
- **Last public release:** 0.3.7c (2026-12-09); before it 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.7e packaged no Discord report (its fixes came from the TESTER LOGS and your workshops); 0.3.7d packaged no Discord report (its fix came from the TESTER LOGS); 0.3.7c packaged Rock-related cinematic bug? (1580257386671902841). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
