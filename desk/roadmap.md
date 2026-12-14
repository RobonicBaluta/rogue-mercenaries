---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9a (a public fix release, on Nexus once uploaded): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-14. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9a, a public fix release for Nexus (a letter, but public as you asked: no -TesterBuild), packaged on 2026-12-14 at 22:24 on desktop-ejb6m8p from main 2df01f4 (DLL 39ACD25E3EF8287F, the gate's tested build of that commit, 91 s; the same code as test DLL 4634A9E8): everything since 0.3.9: Twin Fury's third fixes (e07d98b: its bullets hurt bosses, each use up to a share of the boss's health; the Slide goes straight from a run or a reload) and Kijuju's town Majini with their legs (0942b7d: no more T-pose without a lower body). The 58 cards it carries are noted In 0.3.9a and stay To test.
- **Downloads:** dist/RogueMercenaries-0.3.9a.zip and -plugin.zip (the Nexus main files), their -unlocked twins (optional files); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9a-tests.txt (testers) and -tests-dev.md. Images: dist/nexus-images, unchanged since 0.3.9 (01-main, 03-runs, 05-cast, 09-stops and 10-mods were new then). The Nexus kit page (v43) has the 0.3.9a changelog and files.
- **Installed:** 0.3.9a unlocked on desktop-ejb6m8p (2026-12-14 22:25; adapter.json kept byte for byte; before it test DLL 4634A9E8 in build/backups/pc-before-0.3.9a-unlocked-20261214-222541). desktop-rjc1qut had RE5 open (started 22:26), so it still has test DLL 4634A9E8 (0.3.9 + the same fixes): it gets the normal package when the game is closed (`python tools/bugdesk/pcs.py install desktop-rjc1qut` with a copy of RogueMercenaries-0.3.9a.zip without modinfo.ini, for its older agent); until then the two PCs do not pair online (0.3.9 against 0.3.9a). The Steam Deck was offline (last seen 2026-12-14 18:17 UTC): `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.9a.zip` when it is back.
- **Leaderboards:** 0.3.9a posts and pays BOUNTY (added 2026-12-14 21:28 UTC), as do 0.3.9, 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). The WARDROBE on the boards' server parts are not rolled out yet (20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p): until then only your own rows show your achievement looks.
- **Last public release:** 0.3.9a (2026-12-14, a fix); before it 0.3.9 (2026-12-14), 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9a and 0.3.9 packaged no Discord report; 0.3.8e one (wesker midnight, 1582013993936232630), 0.3.8d three, 0.3.8c and 0.3.8b none. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
