---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9e (a tester build; 0.3.9b the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-17. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9e, a tester build (closed beta, -TesterBuild), packaged on 2026-12-17 at 23:47 on desktop-ejb6m8p from main 4b6e1c3d (DLL 50D667D2F801C2E3, the gate's tested build of that commit): everything since 0.3.9d: Rogue Launcher's game side (the A NEW VERSION IS OUT card), El Gigante walking and climbed on the Savanna (0fa0bb70) and cut from the ground (6a81dc25), and three Discord fixes (The Sewers' invisible platform dee71ed6, Nightmare U-8's scenes aa0fed1c, the crash after SAVE AND LEAVE 9e461ba2). a-mod-launcher and project-bingo-re4-enemies stay To test, noted In 0.3.9e. Not played yet. The fan-made maps are held back: off in every zip (the launcher can still switch them on). The Nexus kit page still answers "not found" from the packaging chat, so 0.3.9d's and 0.3.9e's tester changelogs are in TASKS.md, not on the kit; the Nexus files stay 0.3.9b.
- **Downloads:** dist/RogueMercenaries-0.3.9e-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9e-tests.txt (testers) and -tests-dev.md. **Rogue Launcher** lists 0.3.9e under TESTER BUILDS (with 0.3.9d and 0.3.9c), and #beta-builds has a post pinging the Beta Testers with how to get it through the launcher (your ask); its public list stays 0.3.9b, 0.3.9a, 0.3.9. The public downloads stay 0.3.9b (dist/RogueMercenaries-0.3.9b.zip and -plugin.zip, their -unlocked twins).
- **Installed:** packages are no longer installed on your PCs (your rule of 2026-12-17: you put a version on with Rogue Launcher; test DLLs for checks and finished cards still go on). Both PCs have test DLL B4BC5C13 (main dee71ed6: 0.3.9e's code but for the version), unlocked here and normal on desktop-rjc1qut, the repo's economy.json on both (the fan maps on): they pair. desktop-rjc1qut still has `test_project_bingo` in its adapter.json. The Steam Deck is offline (last seen 2026-12-16) with 0.3.7f + test DLL D7A3F7D7.
- **Leaderboards:** 0.3.9e posts and pays BOUNTY for the Season Shop (added 2026-12-17 22:39 UTC, your note "Leaderboards and bounty goes"), as do 0.3.9d, 0.3.9c, 0.3.9b, 0.3.9a, 0.3.9, 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). Fair play is live on the server (submit v11, season-desk v5, notices v1): God_Wesker's run 274 waits for your look in Season > Fair play. Endless runs of up to 500 arenas post since 2026-12-15. One server part still waits for your OK: the WARDROBE on the boards (20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p); until then only your own rows show your achievement looks.
- **Last public release:** 0.3.9b (2026-12-15, a patch); before it 0.3.9a (2026-12-14, a fix), 0.3.9 (2026-12-14), 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9e packaged three Discord reports (Invisible Platform (Sewers), Nightmare U8 Cinematics, inflate error style run); 0.3.9d twelve (Anchor Enemy No Escape, Broken back weapon holster, Unreachable Hourglasses, black screen after arena 39.c, closed container new map 3.9.c, El Gigante is not Big Enough, Crash on the new Sewers map?, instan crash 3.9.c, Adjule grab that kills breaks co-op, All dogs go to heaven..., enemy in pieces, my record in the clouds); 0.3.9c two, 0.3.9b three, 0.3.9a and 0.3.9 none, 0.3.8e one, 0.3.8d three. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
