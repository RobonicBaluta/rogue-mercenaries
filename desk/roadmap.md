---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9 (a public release, on Nexus once uploaded): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-14. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9, a public release for Nexus (no letter, no -TesterBuild), packaged on 2026-12-14 at 20:25 on desktop-ejb6m8p from main d1020fb (DLL CF69FB81C7046BEA, the gate's tested build of that commit, 73 s; the same code as test DLL 62CB9177): everything since 0.3.8e: Twin Fury's playtest fixes (8474ac9: the Stream on V and LB+B, A and 1 to 4 the game's again, the Spin three turns, no hit flash; 4c4f8e6: a move's end reloads her gun from the inventory's rounds) and board plates across the leaderboards' PLAYER column (232993d). For Nexus it carries everything since 0.3.8c (the tester builds 0.3.8d and 0.3.8e folded in). The 58 cards stay To test, noted In 0.3.9. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v42) has the 0.3.9 changelog (20 lines) on the header's Copy button, the description with 90 perks, 21 scenes, the new enemies and the nine enemy mods, the Files checklist for the 0.3.9 zips, and five new images.
- **Downloads:** dist/RogueMercenaries-0.3.9.zip and -plugin.zip (the Nexus main files), their -unlocked twins (optional files); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9-tests.txt (testers) and -tests-dev.md. Images: dist/nexus-images (01-main, 03-runs, 05-cast, 09-stops and 10-mods new for 0.3.9).
- **Installed:** 0.3.9 unlocked on desktop-ejb6m8p (2026-12-14 20:27; adapter.json kept byte for byte; before it test DLL 62CB9177 in build/backups/pc-before-0.3.9-unlocked-20261214-202704) and normal on desktop-rjc1qut (20:29, a copy without modinfo.ini for its older agent; adapter.json kept with its test_build line; 62CB9177 in its backup pc-before-0.3.9-20261214-202915 there): the two PCs pair online. The Steam Deck was offline (last seen 2026-12-14 18:20 UTC): `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.9.zip` when it is back.
- **Leaderboards:** 0.3.9 posts and pays BOUNTY (added 2026-12-14 19:26 UTC), as do 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). The WARDROBE on the boards' server parts are not rolled out yet (20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p): until then only your own rows show your achievement looks.
- **Last public release:** 0.3.9 (2026-12-14); before it 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9 packaged no Discord report; 0.3.8e one (wesker midnight, 1582013993936232630), 0.3.8d three, 0.3.8c and 0.3.8b none. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
