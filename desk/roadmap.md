---
title: Status
summary: Where Rogue Mercenaries stands at 0.3.6f: the version, what is installed where, the bug desk. The lists are on the Roadmap board.
order: 1
group: Roadmap
---

# Status

Written on 2026-12-08. The plan's items (asked, workshops, decided, building, to test, done and decided against) are on the [Roadmap board](#roadmap), kept in [desk/roadmap.json](repo:desk/roadmap.json). Its [Plan](#roadmap/plan) view has them in your order, [Workshops](#roadmap/workshops) every page you answered, and [Milestones](#roadmap/milestones) the milestones of [ROADMAP.md](repo:ROADMAP.md) section 5.

## Where it stands

- **Version:** 0.3.6f, a closed beta packaged on 2026-12-08 at 18:06 on desktop-ejb6m8p (DLL FD2F4F39). It holds everything since 0.3.6e: the MUSIC screen (View or M), Ascension (15 levels after Uroboros Wesker), map music, every map's picture, Elite Ambush's result, Hand Cannon on every Wesker, a trait only with the style slot and the pause stopping every ability, the run's-end music crash and Bonus Time's Naira. The albums are yours from Rogue Desk > Albums as of 17:41: Goin' Rogue (six songs), Resident Evil, Resident Evil 2 and Resident Evil 3: Nemesis, all four marked Public (a public release would carry them: untick Public on an album the composer has not said yes to). Its test lists: dist/RogueMercenaries-0.3.6f-tests.txt (testers) and -tests-dev.md (you).
- **Downloads:** the Package view's Packages asked from here has Download buttons for each package's zips and test lists, from either PC.
- **Installed:** 0.3.6f unlocked on desktop-ejb6m8p (its music.json and four albums the package's; before it test DLL D398785E over 0.3.6b, kept in build/backups/pc-before-0.3.6f-unlocked-20261208-180839). The Steam Deck was offline at packaging: it still has 0.3.6b normal. desktop-rjc1qut has 0.3.6e unlocked.
- **Last public release:** 0.3.6 (2026-12-04).
- **Bug desk:** no reports packaged in 0.3.6f. The Discord reports fixed since 0.3.6e (Elite Ambush, Hand Cannon, Claire's Biker Charge and the pause, the style-mode crash, Bonus Time's Naira) are in it; they were never on the bug desk, so nothing there was marked, and nothing was posted.

## How the board works

1. **Asked.** You write what you want in **Ask something**. It can go straight to Claude for a workshop, or wait.
2. **Workshop.** Claude makes a page with every question it needs (options, mockups, its own pick marked) and puts the link on the card.
3. **Decided.** You answer the page and press **I answered it**. Claude reads your answers and writes what you decided on the card.
4. **Building.** Claude builds it and reports on the card as it goes. When it needs you, the card says **Needs you**.
5. **To test.** Built and installed. The card lists what to try: tick each check. **Not yet** sends the failures back to Claude.
6. **Done.**

Each ▸ button opens a new Claude tab in VS Code with the prompt typed in: press Enter there. The [Rogue Desk guide](#guides/desk) has the details.

> **Tip:** the number on the Roadmap tab is what waits on you: answers Claude asked for, pages to answer and builds to test.
