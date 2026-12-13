---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8a (a tester build; 0.3.8 the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-13. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8a, a tester build (closed beta, -TesterBuild), packaged on 2026-12-13 at 09:40 on desktop-ejb6m8p from main 78d579c (DLL C30098B4A0F9F1AB, the gate's tested build, 38 of 38 twice): 0.3.8 plus the taunt with Piers and Midnight Wesker (c825fb6) and split screen's CHARACTERS for either player and a lone pad (2d0fb38). Its lists also carry the eleven Discord reports' fixes, which shipped in 0.3.8 (you left them off 0.3.8's lists). No board card ships new. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v36) has 0.3.8a's changelog on top as the testers' post; the Nexus files stay 0.3.8.
- **Downloads:** dist/RogueMercenaries-0.3.8a-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8a-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.8 (dist/RogueMercenaries-0.3.8.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.8a tester build unlocked on desktop-ejb6m8p (2026-12-13 09:40; adapter.json kept byte for byte; before it test DLL EE071D6E in build/backups/pc-before-0.3.8a-testerbuild-unlocked-20261213-094047). The Steam Deck was offline (last seen 2026-12-12 23:20): it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8a-TesterBuild.zip`. desktop-rjc1qut keeps test DLL 2B11C4B2 (0.3.7f; no online pairing with this PC until it gets 0.3.8a).
- **Leaderboards:** 0.3.8a posts and pays BOUNTY (added 2026-12-13 08:40 UTC), as do 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset).
- **Last public release:** 0.3.8 (2026-12-13); before it 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8a packaged the eleven Discord reports you left off 0.3.8's lists (fallen dogs, rocket launcher, G-Virus, Reaper, Bounty Board, player 2's moves, ERR08, inflate, gun give, achievement busts, Gatling champion), their fixes in 0.3.8 already; 0.3.8 packaged none; 0.3.7c packaged Rock-related cinematic bug? (1580257386671902841). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
