---
name: re5-release
description: Package a Rogue Mercenaries version (closed beta letter or public release) with its changelog, send it to Rogue Launcher's list and update the Nexus kit page (no package installs on the test PCs since 2026-12-17). Use when the user says "make a package", "make it 0.3.0x", "release", or asks for changelogs.
---

# Package a version

## Name it

The user names versions. Closed betas for testers carry a letter (`0.3.0a`..`0.3.0e`, `0.3.2a`..); public ones do not.
If the user did not name it, ask with one question (offer the next letter as the recommendation). Fixes after a
release go into one next version; never fold them into a release already made.

## From the desk's Package view

The user often asks from Rogue Desk's Package view: the prompt names the cards (built and not tested, shipped before,
done, still building), the fixed bug reports, what they left out, and the two test lists the desk wrote to
`dist/RogueMercenaries-<v>-tests.txt` (testers) and `-tests-dev.md` (the user). `python tools/bugdesk/bugdesk.py package
<v>` prints it all. Make the testers' file read right for players: no log lines, nothing that needs the user's two
machines or the developer menu; keep both lists true to the build. Still-building cards ship as they are: make sure each
is hidden or harmless, or ask. At the end run `python tools/bugdesk/bugdesk.py packaged <v> [bug report ids]`: it marks
the reports and the board's package, and takes the lists from `dist/` as they are then.

## Prepare

1. `adapters/re5/src/version.h`: `kModVersion`.
2. `installer/README.txt`: one "New in <version>:" bullet per change, in player terms, wrapped at 88 columns, under
   the previous version's lines. README.md's feature text updated where numbers changed. TASKS.md entry for the
   version (what changed, tests, negative controls, DLL hash).
3. The desk's Roadmap: `desk/roadmap.md` (Status: the version, date, what is installed where) and the board
   (`desk/roadmap.json`): each item the version ships that the user confirmed goes to Done with
   `python tools/bugdesk/bugdesk.py work ID done "In <version>" --version <version>`; shipped but not played yet stays
   To test with the version noted (`work ID note "In <version>" --version <version>`). Guides in `desk/guides/` whose
   commands changed.
4. Build and test (`re5-build-test`), commit on main (no feature branches; push only when asked).
5. Look at Project Bingo's page (https://www.nexusmods.com/residentevil5goldedition/mods/1326, the user's pick "watch",
   2026-12-15): a version newer than V2 "Build 177" gets a desk card to check it first. Its Zealots and Sisters work as
   long as its class lookup is where we know it; its Giant waits for us (`bingo_units.cpp` kKnownStamp, MOD SETTINGS says
   RUNNING, NO EL GIGANTE), and a new enemy of its joins only once added and tested.

## Package

```powershell
$v = '0.3.0e'
foreach ($c in @(@{Version=$v}, @{Version=$v;Unlocked=$true}, @{Version=$v;Manual=$true}, @{Version=$v;Manual=$true;Unlocked=$true},
                 @{Version=$v;Plugin=$true}, @{Version=$v;Plugin=$true;Unlocked=$true})) { & .\scripts\package_release.ps1 @c }
```

**A closed beta is a test build** (the user's Online: What's Next workshop, 2026-12-09, T1 "beta" and T3 "auto"): first
`python tools/bugdesk/bugdesk.py tests-config --version $v` (configs/tests.json: the version's online checks for the game's
TESTS screen; commit it with the version; its "since" per check says from which version a tester's answer still stands: a card
built again asks its own checks again, and `bugdesk.py reask CARD#N` before this names other cards' checks the build changed), then add `TestBuild=$true` to every hashtable above. That package's adapter.json
gets `"test_build": true`: online bosses, more enemy types and champion fights for the host (the TEST BUILD row turns them
off), the TESTS row, and each online session's and crash's logs uploaded to the desk's TESTER LOGS view on their own
(server/supabase/README.md, "Tester logs"). A lettered version the user says goes public is packaged without it, like a
numbered one; check a zip's adapter.json for the line.

**The fan-made maps are held back** (the user, 2026-12-15: the next version carries map packs 1 and 2; "a pack a version").
Every package leaves them out by itself (off in its economy.json, no `mods\Maps` folders, nothing in README.txt), so keep
them out of the changelog, the Nexus text and the two test lists too. When the user names the version that brings them, add
`FanMaps=$true` to every hashtable, and thank the maps' makers there. Their own PCs' test builds have them on: after
installing a release there, ask before the fan maps go (copying the repo's `configs/economy.json` over the package's brings
them back, on both PCs alike or they do not pair online).

Hashtable splatting is required (positional switches break). Outputs in `dist\`: `RogueMercenaries-<v>.zip` (the
release, by hand) and `-plugin.zip`, their `-unlocked` twins, and `-installer` zips (the user's own installs, not
for Nexus). Online co-op tests use `-OnlineTest` instead (one manual zip with `configs\adapter.online-diag.json`).
Check a zip: its `dinput8.dll` hash equals the build's, and its configs carry the new numbers.

## Rogue Launcher

Once the zips are checked, the version goes to the launcher's server (`desk/guides/launcher.md`). A tester build goes to
the testers with `python tools/launcher/publish.py version $v --channel tester`, which also posts its changelog in
#beta-builds. A public release goes to everyone with `--channel public`, and its tester build of the same name leaves
the tester list. The user can do the same from the desk's Package view > Rogue Launcher. Send only when the user asked
for the package; if the run says the server could not be reached, say so in the report and leave it. For a public
release, also remind the user that RogueLauncher.exe can sit on the Nexus page as an extra file. When
`tools/launcher/app` changed since the last time, raise `RL_VERSION`, build the `RogueLauncher` target and run
`publish.py launcher`.

**The previous public version stops posting a week after a public release** (the Interactive Leaderboard workshop,
2026-12-19, quick pick "week": 0.3.9b had none of the fair-play checks the tester builds have). Put a TASKS line dated a
week after the release day: "<previous public version> stops posting: `delete from public.versions where version =
'<previous>'`" (the server answers the game "this mod version does not post", and its records wait in the outbox for a
version that posts; it needs the user's OK in a session with the Supabase tools). The tester builds of the new version's
letters can go the same day.

## Install on the PC (unlocked package): not any more

**Since 2026-12-17 a package is not installed on the test PCs** (the user: "complete packages should not be added to the
test PC's, I will use the launcher, but to check stuff and finished cards are still required to be added"). The user
puts a version on with Rogue Launcher; the release's part ends at the launcher's list (above). Test DLLs for fixes to
check and finished cards are still installed (`re5-pc-test-install`). The steps below are for when the user asks for a
package on a device by name.

Game closed. Back up `dinput8.dll` and the whole `RogueMercenaries` folder to
`build\backups\pc-before-<v>-unlocked-<time>\`, keep the installed `RogueMercenaries\adapter.json` text, expand the
unlocked zip over the game folder, write the kept adapter.json back (it has `"map_editor": true` and
`"test_character": true`), verify the DLL hash. Update the `play-latest-build` memory.

`python tools/bugdesk/pcs.py` (on a PC with the repo and Tailscale) lists every PC and Deck on the tailnet and what
its game has. `python tools/bugdesk/pcs.py install <device> RogueMercenaries-<v>[-unlocked].zip` installs the same way
there: RE5 closed, a backup of what it replaces, the device's adapter.json kept (`--package-adapter` takes the
package's). `this PC` is the PC it runs on, the other Windows PCs need Rogue PC Agent (desktop-rjc1qut has it), and the
Deck goes over Tailscale SSH. The user can also press Install on <device>… in the desk's Your PCs and Deck (Package
view). See `desk/guides/pc-agent.md`.

## Steam Deck (normal package)

Not by default either (the same 2026-12-17 rule): only when the user asks for the package on the Deck.

`python tools/bugdesk/pcs.py install robodeck RogueMercenaries-<v>.zip` (backup in `~/rm-backups/before-<v>-<time>/`,
the Deck's adapter.json and mods kept, every file checked). Run it in the background: if Tailscale wants the user's OK
it prints the `login.tailscale.com/a/...` link; give it to the user and wait. If the OK times out, say so and offer a
fresh link. The by-hand steps are in `re5-steam-deck`.

## Nexus kit page

The closed betas' changelogs live on the Nexus kit artifact (its URL is in memory). Read it first
(`Artifact` action `read`), add the new version's textarea above the previous one (newest first, one change per line,
player terms), update the hint's version range, republish to the same URL. Description rules: the Discord button block
stays, no version number in the description, and the **Original soundtrack** section (above Requirements) stays: one
list line per composer of music made for the mod, each with their own link (Stanley Cooper's Goin' Rogue on Bandcamp
since 2026-12-28). A composer whose album joins the game joins that list.

A public release also checks the page's images (`dist/nexus-images`, ten PNGs and captions.txt): run
`python scripts/nexus_counts.py` and compare its numbers with the images and the description. A number or feature that
changed: edit `build/nexus-art/parts/body.html` (or scenes.js), `python build/nexus-art/parts/assemble.py`,
`bash build/nexus-art/parts/render.sh c <scenes>`, look at each image, copy them into `dist/nexus-images`.
