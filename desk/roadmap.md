---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.6g: the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-09. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.6g, a closed beta packaged on 2026-12-09 on desktop-ejb6m8p (DLL 83338179). It holds everything since 0.3.6f: Smaller Improvements (the RUN card from the pause screen and F7, STUCK?, quits keep the run on every screen, MAKE A BUG REPORT, the menus' leftovers restyled, STATISTICS in sections, split screen's one CHARACTERS screen and bigger vote, real pad glyphs), the supply perks naming each skin's gun, and the skin texts in plain sentences (the Discord report). Found at packaging and fixed: with the game in Japanese, Chinese or Russian, F7 keeps the old window (those games have no Rogue row on the Play menu). Its test lists: dist/RogueMercenaries-0.3.6g-tests.txt (testers) and -tests-dev.md (you).
- **Downloads:** the Package view's Packages asked from here has Download buttons for each package's zips and test lists, from either PC.
- **Installed:** 0.3.6g unlocked on desktop-ejb6m8p (2026-12-09 11:06; adapter.json kept; before it test DLL 97110EA8 over 0.3.6f, kept in build/backups/pc-before-0.3.6g-unlocked-20261209-110621). The Steam Deck was offline at packaging (last seen a day before): it still has 0.3.6b normal. desktop-rjc1qut has 0.3.6e unlocked.
- **Last public release:** 0.3.6 (2026-12-04).
- **Bug desk:** "Gramatical errors in some descriptions" (1579987231035363549) packaged in 0.3.6g. Nothing was posted on Discord.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
