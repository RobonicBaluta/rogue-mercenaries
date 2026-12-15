---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.9c (a tester build; 0.3.9b the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-15. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.9c, a tester build (closed beta, -TesterBuild), packaged on 2026-12-15 at 21:25 on desktop-ejb6m8p from main a8a47bb (DLL F17C829EA2243A25, the gate's tested build of that commit, 305 s): everything since 0.3.9b: map pack 1, Desperate Escape's four yards (98f6a11), map pack 2, the Estate Hall and The Sewers with the anchor monster's grab (540c62a), night and fog (66434a6), Bonus Time hourglasses on every campaign map and boss arena (036e724), Project Bingo (5816984), the mid-run crash (131fc65), the Discord fixes "Enemies T-Posing" (9779247) and "Wesker Scammed Me :(" (ee881a2), your F8 edits (16b3e9d, 29b9d58) and Endless after a restart (in ee94e45). Its cards stay To test, noted In 0.3.9c. Not played yet. The fan-made maps are held back: off in every zip. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v45) has 0.3.9c's changelog on top as the testers' post; the Nexus files stay 0.3.9b.
- **Downloads:** dist/RogueMercenaries-0.3.9c-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.9c-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.9b (dist/RogueMercenaries-0.3.9b.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.9c tester build unlocked on desktop-ejb6m8p (2026-12-15 21:25; before it test DLL 23505622 in build/backups/pc-before-0.3.9c-testerbuild-unlocked-20261215-212542) and normal on desktop-rjc1qut (21:27, a copy without modinfo.ini for its older agent; 23505622 in its backup pc-before-0.3.9c-testerbuild-20261215-212755 there); each PC's adapter.json kept. Both have the repo's economy.json over the package's, so the fan-made maps stay on there: the two PCs pair with each other, but not with a tester's 0.3.9c until they have the package's economy.json. The Steam Deck was offline (last seen 2026-12-14 18:17 UTC): `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.9c-TesterBuild.zip` when it is back.
- **Leaderboards:** 0.3.9c posts and pays BOUNTY for the Season Shop (added 2026-12-15 20:06 UTC), as do 0.3.9b, 0.3.9a, 0.3.9, 0.3.8e, 0.3.8d, 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset). Two server parts wait for your OK. Endless past 60 arenas: the live server refuses those runs (565f0b0 and 2f5545f are written, not deployed; server/supabase/README.md says how). The WARDROBE on the boards: 20261211100100 again, 20261214120000_wardrobe_boards, then deploy season, submit and season-desk from a terminal `claude` on desktop-ejb6m8p; until then only your own rows show your achievement looks.
- **Last public release:** 0.3.9b (2026-12-15, a patch); before it 0.3.9a (2026-12-14, a fix), 0.3.9 (2026-12-14), 0.3.8c and 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.9c packaged two Discord reports (Enemies T-Posing 1582348532029853796, Wesker Scammed Me :( 1582349081882140712); 0.3.9b three, 0.3.9a and 0.3.9 none, 0.3.8e one, 0.3.8d three. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
