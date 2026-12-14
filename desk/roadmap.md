---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.8d (a tester build; 0.3.8c the last public release): the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-14. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.8d, a tester build (closed beta, -TesterBuild), packaged on 2026-12-14 at 10:10 on desktop-ejb6m8p from main f5330fe (DLL 7A7ECB5B1CF95271, the gate's tested build of that commit, 39 of 39 groups in x64 and Win32): everything since 0.3.8c: New Enemies in offline runs (95d75e4: plagas, named variants, Kijuju Town looks, champion bosses, the Nightmare Executioner and the Giant Majini, Ascension's A6 and A11 bands, nine enemy mods in mods\Enemies), the Signal Flare (5e5d2a7) and the Executioner's Promise (d1123b4), the loader for your animation edits (3df2253), the weapon-pack makers in CREDITS (d2ac8b9), and the three Discord fixes: Sherry crash overrun (d60304b), P2 Claire's melee (6f76305), the "?" stop's pick on split screen (b8d4f5f). The 48 cards stay To test, noted In 0.3.8d. Not played yet. The Nexus kit (https://claude.ai/artifact/EkU1dStffV15dKbWP6VeiA, v40) has 0.3.8d's changelog on top as the testers' post; the Nexus files stay 0.3.8c.
- **Downloads:** dist/RogueMercenaries-0.3.8d-TesterBuild.zip and -plugin.zip, their -unlocked twins, for the Discord's testers (never Nexus); the -installer zips are only for your own installs. The test lists: dist/RogueMercenaries-0.3.8d-tests.txt (testers) and -tests-dev.md. The public downloads stay 0.3.8c (dist/RogueMercenaries-0.3.8c.zip and -plugin.zip, their -unlocked twins).
- **Installed:** the 0.3.8d tester build unlocked on desktop-ejb6m8p (2026-12-14 10:11; adapter.json kept byte for byte; before it test DLL E9E569C0 with the TEST stops.json in build/backups/pc-before-0.3.8d-testerbuild-unlocked-20261214-101121; the shipped stops.json is on now, your mods\Motions test edit stays) and the normal 0.3.8d tester build on desktop-rjc1qut (10:13, adapter.json kept, sent without modinfo.ini for its older agent; backup there pc-before-0.3.8d-testerbuild-20261214-101344): the two PCs pair online. The Steam Deck was offline (last seen 2026-12-13 14:10 UTC): it still has the 0.3.7f tester build with test DLL D7A3F7D7 over it until `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.8d-TesterBuild.zip`.
- **Leaderboards:** 0.3.8d posts and pays BOUNTY (added 2026-12-14 09:00 UTC), as do 0.3.8c, 0.3.8b, 0.3.8a, 0.3.8, 0.3.7f, 0.3.7e, 0.3.7d, 0.3.7c, 0.3.7b, 0.3.7a, 0.3.7, 0.3.5b, 0.3.6 and 0.3.6a to 0.3.6h. Season 1 Winter stays as rolled out (no reset).
- **Last public release:** 0.3.8c (2026-12-13); before it 0.3.8 (2026-12-13), 0.3.7c, 0.3.7a and 0.3.7 (2026-12-09) and 0.3.6 (2026-12-04).
- **Bug desk:** 0.3.8d packaged three Discord reports: Sherry crash overrun (1581746723901014047), P2 Claire's Melee Attacks Change Based on What Character P1 is Using (1581706058794143895) and "?" Event Soft Locks Run, Stages Won't Load (1581745308151586857); 0.3.8c and 0.3.8b none. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
