---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9d (a tester build; 0.3.9b the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-17. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9d, a tester build (closed beta, -TesterBuild), packaged on 2026-12-17 at 15:55 on desktop-ejb6m8p from main a46ef639 (DLL 74514A2C39411445, the gate's tested build of that commit): everything since 0.3.9c: Nightmares (2419de1d), map pack 3, the marsh and the oil field (21708865), Bonus Time online and the cards for two (70cf77d2), fair play (07cf728c, 1c9d0136), El Gigante on the Savanna at arena 8 (9e405d8, 42f92ef8, d5313157), no guns on the maps, Ustanak and the Savanna's and Train Station's pictures (9e405d8), RE3Controls in split screen (e9078b0), the song Chimerical Perfection (your desk edit, committed with the release) and ten Discord fixes. Its cards stay To test, noted In 0.3.9d. Not played yet. The fan-made maps are held back: off in every zip. The Nexus kit page could not be reached from the packaging chat ("not found"), so 0.3.9d's tester changelog is in TASKS.md's 0.3.9d entry, not on the kit; the Nexus files stay 0.3.9b.
- **Downloads:** dist/RogueMercenaries-0.3.9d-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9d-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.9b (dist/RogueMercenaries-0.3.9b.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.9d tester build unlocked on desktop-ejb6m8p (2026-12-17 15:56; before it test DLL F86B47C8 in build/backups/pc-before-0.3.9d-testerbuild-unlocked-20261217-155651) and normal on desktop-rjc1qut (16:01, a copy without modinfo.ini for its older agent; F86B47C8 in its backup D:\Proyectos\Projects\re5mod\build\backups\pc-before-0.3.9d-testerbuild-20261217-160111 there); each PC's adapter.json kept. Both have the repo's economy.json over the package's, so the fan-made maps stay on there: the two PCs pair with each other, but not with a tester's 0.3.9d until they have the package's economy.json (kept in each backup as economy.package-0.3.9d.json). The Steam Deck was offline (last seen 2026-12-16): `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.9d-TesterBuild.zip` when it is back.
- **Leaderboards:** 0.3.9d posts and pays BOUNTY for the Season Shop (added 2026-12-17 14:52 UTC, your note "Leaderboards and Bounty is accepted"), as do 0.3.9c, 0.3.9b, 0.3.9a, 0.3.9, 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). Fair play is live on the server (submit v11, season-desk v5, notices v1): God_Wesker's run 274 waits for your look in Season > Fair play. Endless runs of up to 500 arenas post since 2026-12-15. One server part still waits for your OK: the WARDROBE on the boards (20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p); until then only your own rows show your achievement looks.
- **Last public release:** 0.3.9b (2026-12-15, a patch); before it 0.3.9a (2026-12-14, a fix), 0.3.9 (2026-12-14), 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9d packaged twelve Discord reports (Anchor Enemy No Escape, Broken back weapon holster, Unreachable Hourglasses, black screen after arena 39.c, closed container new map 3.9.c, El Gigante is not Big Enough, Crash on the new Sewers map?, instan crash 3.9.c, Adjule grab that kills breaks co-op, All dogs go to heaven..., enemy in pieces, my record in the clouds); 0.3.9c two, 0.3.9b three, 0.3.9a and 0.3.9 none, 0.3.8e one, 0.3.8d three. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
