---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8 (a public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-13. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8, a public release (no -TestBuild, like 0.3.7c), packaged on 2026-12-13 at 02:10 on desktop-ejb6m8p from main 413ecaa (DLL 0950B7E8FAFDAE77, the gate's tested build): everything since 0.3.7f: the main menu's SHOP as tabs, the Season Shop rework (contracts, gun finishes, the Winter season to 1 March, no reset), achievement looks (titles, plates, badges; the LADDER ones wait for the server step), achievements in their metal, the Bounty Board's contract, menu music and Goin' Rogue's ten songs (composer Stanley Cooper), fewer out-of-memory crashes (the ERR08 effects split, landed for it as 42289f1, and the resource heap), and the Discord fixes (G-Virus, rocket launcher, Reaper, fallen dogs, player 2's moves, Gatling, busts, gun give, a player down online, Enhanced Movement 4.0 RUNNING). The cards you left out ship and are noted In 0.3.8. Not played yet.
- **Downloads:** dist/RogueMercenaries-0.3.8.zip and -plugin.zip (the Nexus main files), their -unlocked twins (optional files); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8-tests.txt (players) and -tests-dev.md. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA) has the 0.3.8 changelog, description, Files checklist and the three new images (01-main, 05-cast, 09-stops).
- **Installed:** 0.3.8 unlocked on desktop-ejb6m8p (2026-12-13 02:13; adapter.json kept byte for byte; before it test DLL 11F686FD in build/backups/pc-before-0.3.8-unlocked-20261213-021326). The Steam Deck was offline: it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8.zip`. desktop-rjc1qut keeps test DLL 2B11C4B2 (not 0.3.8: no online pairing with this PC until it gets it).
- **Leaderboards:** 0.3.8 posts and pays BOUNTY (added 2026-12-13 00:57 UTC), as do 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset).
- **Last public release:** 0.3.8 (2026-12-13); before it 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8 packaged no report on its lists (the eleven Discord reports you left out ship all the same: the fallen dogs, the gun give, the ERR08 split and the rest); 0.3.7e and 0.3.7d packaged none; 0.3.7c packaged Rock-related cinematic bug? (1580257386671902841). Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
