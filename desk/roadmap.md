---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9k (a tester build; 0.3.9b the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-20. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9k, a tester build (closed beta, -TesterBuild), packaged on 2026-12-21 at 22:25 on desktop-ejb6m8p from main ed4b4b76 (DLL A8FCAEC52622BAC9, the gate's tested build of that commit): everything since 0.3.9j: online, each player's own Naira and storage with GIVE YOUR PARTNER; every perk, outfit and skill as solo and the boss's name and health at the top; the shop, refines, rewards, stage clear, run map and run end as solo's; online runs on the boards (one CO-OP row a pair, BOUNTY, feats) and every board by points; the boss session's fixes, the reward that closed the session, the guest's outfit at arena 1 and the FAN MAPS identity; the Marshlands map crash; your voices (The Duke, The Merchant (RE4R), RE4's Merchant everyone's, three packs off) and Goin' Rogue's The Run MUST DIE. The 105 cards it lists stay To test with "In 0.3.9k".
- **Downloads:** dist/RogueMercenaries-0.3.9k-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9k-tests.txt (testers) and -tests-dev.md. **Rogue Launcher** lists 0.3.9k under TESTER BUILDS (with 0.3.9j, 0.3.9i, 0.3.9h and 0.3.9g; 0.3.9f fell off), and #beta-builds has a post pinging the Beta Testers with how to get it (your note); its public list stays 0.3.9b, 0.3.9a, 0.3.9. The public downloads stay 0.3.9b (dist/RogueMercenaries-0.3.9b.zip and -plugin.zip, their -unlocked twins).
- **Installed:** packages are no longer installed on your PCs (your rule of 2026-12-17: you put a version on with Rogue Launcher; test DLLs for checks and finished cards still go on). Both PCs and the Steam Deck have test DLL EBA18598 (main 967f408d: 0.3.9k's code but for the version, the new voices and the new song), unlocked here and normal on desktop-rjc1qut: they pair. Online both sides need the same version, so put 0.3.9k on both or neither. desktop-rjc1qut has Project Bingo V3 in its mods (V2 in D:\RE5 backups) and the heap switch renamed `test_heap_ballast.txt.off`; its adapter.json no longer has `test_project_bingo` (checked 2026-12-19 23:3x). This PC still has `test_heap_ballast.txt`: delete it after the heap check. The Steam Deck has 0.3.9j's tester build with test DLL EBA18598 over it (its dev online_stand_in on).
- **Leaderboards:** 0.3.9k is in `public.versions` with BOUNTY (your note), online runs too. So are 0.3.9j, 0.3.9i, 0.3.9h, 0.3.9g, 0.3.9f, 0.3.9e, 0.3.9d, 0.3.9c, 0.3.9b, 0.3.9a, 0.3.9, 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). Fair play is live on the server (submit v14, season-desk v9, notices v2): no run is held, and God_Wesker's run 274 was approved on 2026-12-17. Endless runs of up to 500 arenas post since 2026-12-15. Nothing waits on the server: the wardrobe on the boards (everyone sees achievement looks), the Interactive Leaderboard and the public lobbies went live on 2026-12-20. The Discord lobby posts still wait on the bot's VM deploy (`npm run deploy`, `npm run setup` for #co-op-lobbies).
- **Last public release:** 0.3.9b (2026-12-15, a patch); before it 0.3.9a (2026-12-14, a fix), 0.3.9 (2026-12-14), 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9k, 0.3.9j and 0.3.9i packaged no reports; 0.3.9h packaged five Discord reports (Jill Boss Has No-Clip, Unreachable Chests, Event's Name instead of Map Name?, Josh's Active Ability, Chris' Active Ability); 0.3.9g packaged four Discord reports (Low fps during split screen, jill static in boss fight, Jacket Leon has the wrong voice, Fire effect funny when hit by Uroboros with fire attributes); 0.3.9f three (Game crashed after loading the second stage, Jill Battlesuit's Stream Ability, Elite Ambush Event); 0.3.9e three (Invisible Platform (Sewers), Nightmare U8 Cinematics, inflate error style run); 0.3.9d twelve (Anchor Enemy No Escape, Broken back weapon holster, Unreachable Hourglasses, black screen after arena 39.c, closed container new map 3.9.c, El Gigante is not Big Enough, Crash on the new Sewers map?, instan crash 3.9.c, Adjule grab that kills breaks co-op, All dogs go to heaven..., enemy in pieces, my record in the clouds); 0.3.9c two, 0.3.9b three, 0.3.9a and 0.3.9 none, 0.3.8e one, 0.3.8d three. Nothing was posted in the reports' threads.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
