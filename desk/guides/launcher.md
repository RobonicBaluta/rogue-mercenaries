---
title: Rogue Launcher
summary: RogueLauncher.exe - one download that installs, updates and switches Rogue Mercenaries for anyone (testers sign in with Discord for the tester builds); its server on the Oracle VM; a package sent to the testers or to everyone from the desk.
order: 5
group: Desk & release
---

# Rogue Launcher

**RogueLauncher.exe** is a program you can hand to anyone. It finds Resident Evil 5, installs the newest Rogue Mercenaries, and updates it with one press. It downloads only the files that changed. Testers who sign in with Discord also get the tester builds. It is built from your answers on the "A mod launcher" workshop (2026-12-17; desk card `a-mod-launcher`).

| What | Where |
|---|---|
| The program | `tools/launcher/app` (C++, one exe, no installer, not signed). Build target `RogueLauncher`, output `build\x64\Release\RogueLauncher.exe` |
| Its rules (versions, manifests, switches, the plan) | `core/include/rm/launcher.h`, tested in `tests/test_launcher.cpp` |
| The server | `server/launcher` (Node, no packages). It runs on the Oracle VM next to the Discord bot, at **https://152.70.9.24** (the address itself, a Let's Encrypt certificate for the IP) and **https://152-70-9-24.nip.io** (a name for it, for TLS stacks that cannot check an IP's certificate), behind Caddy. The launcher and the game's card try them in that order. The first name was 152-70-9-24.sslip.io: Romania's ISPs answer sslip.io with a block page (2026-12-17) |
| The publisher | `tools/launcher/publish.py`: puts a version, the launcher or the weapon packs on the server |
| The desk's buttons | Package view, **Rogue Launcher** (`tools/bugdesk/launcher_desk.py`, `launcher.js`) |
| The game's card | "A NEW VERSION IS OUT" above the Rogue menu, once per version (`adapters/re5/src/update_notice.inc`) |

## For players and testers

1. They download RogueLauncher.exe from the mod's Nexus page (an extra file there) and open it. The server's home page has it too, but Nexus is the download to point people at, because only a launcher already installed checks the signatures. Windows SmartScreen may warn, because the exe is not signed: **More info > Run anyway**.
2. It finds the game itself: Steam's folders, its library list and RE5's own manifest, and on the Deck the same through Wine. If it does not, **FIND THE GAME** asks for the folder. The folder shows on PLAY's INSTALLED card and in the footer, each with **CHANGE**; picking the Steam library or its `steamapps\common` folder finds the game inside it.
3. **PLAY** starts RE5 through Steam. Otherwise the big button reads **UPDATE TO 0.3.9e**, **GO BACK TO**, **APPLY** (a switch changed), **TAKE OVER** (a copy installed by hand) or **REPAIR**.
4. Three switches sit under it, and each applies without another download:
   - **PROGRESS**: MY OWN, or EVERYTHING UNLOCKED (its own progress file; the normal one is never touched).
   - **LOADS AS**: DINPUT8.DLL, or a plugin of another mod's dinput8.dll.
   - **FAN MAPS**: on or off, for the versions that carry them.
5. **VERSIONS** holds the newest five of each list. Going back costs no more than going forward: only the files that differ come down.
6. **MODS** has four tabs:
   - **WEAPON PACKS** installs or removes the six weapon packs whose makers said yes.
   - **COSTUMES**, **ENEMIES** and **MOVEMENT** get the other makers' mods from the makers' own pages (see below).
7. **TOOLS** has six tiles:
   - **CHECK FILES** checks every file and puts any broken one right.
   - **PUT BACK** restores the folder as it was before one of the last three installs.
   - **PROGRESS COPIES** has the last ten copies of the progress; one is made before every install.
   - **SEND LOGS** sends the logs and gives the same code as the game's button.
   - **GAME FOLDER** shows or changes the game's folder.
   - **MODS FOLDER** opens the mods folder.
8. **SIGN IN WITH DISCORD** (top right) opens the browser. A member with the Beta Tester role then sees **TESTER BUILDS** in VERSIONS. Signing in sends only the Discord id and name; the launcher keeps a token of its own, protected by Windows.

The launcher updates itself when it starts (RogueLauncher.exe on the server is newer). The game also tells the player: when a newer version is out (a test build counts the tester list too), a card says so above the Rogue menu, once per version.

## Costumes, enemies and Enhanced Movement (launcher 1.2)

From your answers on the "Costume mods inside the mod" workshop (2026-12-25; desk card `costume-mods-inside`): "add them directly on the launcher to get from nexus, but not from us, since its going to be a very large size". None of these files passes through our server.

- **The list** comes with the installed version: `configs/characters.json` (each costume's drop folder, files and sizes), `economy.json` (the enemy mods and Project Bingo) and `configs/downloads.json` (one line per download: the Nexus page and file id, or the forum post's MediaFire / Google Drive link, and its size). A new costume needs a new version anyway, so the list goes with it. An older version without `downloads.json` makes the tabs say to install the newest one.
- **GET** opens the maker's page at that exact file (a free Nexus account has to press Manual download, then Slow download). The launcher watches the Downloads folder (CHANGE picks another; on the Deck the Deck's own Downloads under Wine). When the file has stopped growing, it unpacks it with the game's own ZIP / RAR / 7z code into the same folder the game would (`mods\Skins\<folder>\<archive name>`, with the `.rm-unpacked` marker, so the game does not unpack it again), checks every file's name and size against the config, and moves the download out of Downloads into that folder. A wrong file is refused with the reason, and nothing is left behind.
- **READY** shows for any costume the game plays. Its files can be at their sizes anywhere in the mods folder (the launcher's, or put there by hand) or in the game's own `nativePC_MT\Image\Archive` (where Fluffy puts them). They can also be another version of its files in its own folder. The tile then offers **ENDORSE**, which opens the maker's page. The maker's name opens the page too. A download that would not unpack is not offered again: GET opens its page.
- **GET ALL MISSING** goes through every missing download one at a time, with SKIP and STOP.
- **REMOVE** (on a picked READY tile, game closed) empties that costume's drop folder, keeping its PUT THE DOWNLOAD HERE note. CHECK FILES, PUT BACK and installing a version never touch the mods folder.
- **A newer file.** Once a session the launcher asks Nexus's public GraphQL (no key; only the mod ids are sent) for each page's files. A MAIN or UPDATE file that `downloads.json` does not list in `known` puts a rust dot on the tile and "A NEWER FILE IS ON ITS PAGE" on its card. `python scripts/downloads_check.py` asks the same from here. Check the new file by hand, then move the line to it.
- **SIGN IN WITH NEXUS** (one press, the launcher downloading by itself for Premium members) waits for Nexus to approve the launcher as an app. Their API policy wants a test build that works with a personal API key first: `RogueLauncher.exe --nexus-test` is that build. Its COSTUMES / ENEMIES / MOVEMENT tabs swap HOW IT WORKS for **PASTE KEY** (a personal key from the clipboard, kept with DPAPI in `nexus.bin`). With a Premium key, GET downloads the file straight from Nexus, with a bar and STOP, then unpacks and checks it as a caught one. With a free key, GET opens the page, because Nexus gives download links to Premium accounts only. Same from a terminal: `nexus-key KEY`, `fetch ID`, `nexus-forget`.

### EM FPS Fix (launcher 1.4)

**MODS > MOVEMENT** has separate downloads for [Enhanced Movement](https://www.nexusmods.com/residentevil5goldedition/mods/1142) and [Crystal-Shadow's EM FPS Fix](https://www.nexusmods.com/residentevil5goldedition/mods/1391?tab=files&file_id=3392). The fix reduces CPU work and was made for Enhanced Movement 4.0. Choose **GET**, or **UNPACK** if the ZIP is already in Downloads. The launcher checks the ZIP's SHA-256 and installs it under `mods\EM FPS Fix`. Removing that folder leaves Enhanced Movement in place.

**NEEDS EM** means the fix is installed but Enhanced Movement is missing. **READY** means the files are present. After starting RE5, check `RE5EnhancedMovement_FpsFix.log` beside the unpacked DLL or in `%TEMP%`. **ON** confirms it is active and **OFF** gives the reason it stopped. A manual copy in the game's plugins folder takes priority.

### The message to Nexus (you send it)

Send it to **support@nexusmods.com** from your Nexus account's email, with `build/nexus-app/rogue-launcher-logo-256.png` and the test build (`build\x64\Release\RogueLauncher.exe` 1.2, or the server's once it is published). When they answer with a slug, I add SIGN IN WITH NEXUS.

> **Subject:** API application registration: Rogue Launcher (Resident Evil 5 Gold Edition)
>
> Hello,
>
> I make Rogue Mercenaries, a mod for Resident Evil 5 Gold Edition (https://www.nexusmods.com/residentevil5goldedition/mods/1274). Its launcher, Rogue Launcher, installs and updates the mod. It now also helps players get the costume, enemy and movement mods that Rogue Mercenaries supports (28 mods) from their makers' Nexus pages. I would like to register it as an application so that players can sign in with Nexus SSO.
>
> What it does with your API:
> - Without a key, once per session, one v2 GraphQL request (`modFiles` for those 28 mods) shows a player when a maker has uploaded a newer file. GET opens that file's page on nexusmods.com in the player's browser, where they download it the usual way. The launcher then unpacks the file it finds in their Downloads folder.
> - With the player's key (today a personal API key, later SSO), `users/validate.json` runs once when the key is entered. `download_link.json` runs only when the player presses GET on one file. GET ALL MISSING goes one file at a time and opens each page for free accounts.
> - Nothing is mirrored or re-hosted. The files and the key never reach our server; the key stays on the player's PC, encrypted with Windows' DPAPI. Every request carries `Application-Name: Rogue Launcher` and `Application-Version`.
> - Each costume tile names its maker and links to the mod's page, and a READY tile asks the player to endorse it there.
>
> The test build is attached. Start `RogueLauncher.exe --nexus-test`, open MODS > COSTUMES, copy a personal API key, press PASTE KEY in the right-hand column, then press GET on any costume. A Premium key downloads the file directly; a free key opens the file's page.
>
> Name: Rogue Launcher. Description: "Installs and updates Rogue Mercenaries for Resident Evil 5, and gets the costume and enemy mods it supports from their makers' Nexus pages." The logo is attached (256 px).
>
> Thank you!

From a terminal: `RogueLauncher.exe --cli --game <folder> mods` (every download, its state and its link), `take ID FILE` (unpacks and checks one download; exit 4 = not this mod's file), `drop ID` (empties its folder), `newer` (asks Nexus). An ID is `skin:<folder>`, `enemy:<folder>`, `bingo:<folder>` or `movement:<folder>`, or the folder alone. The code: `core/launcher/mod_downloads.cpp` (the list and the checks, tested in `tests/test_mod_downloads.cpp`), `tools/launcher/app/mods.cpp` (the folders, unpacking, removing), the tabs in `ui.cpp`. `python tools/launcher/shoot.py OUT costumes enemies movement` draws the tabs (`READY=<folder>;...`, `WHEEL=n`, `CLICK=x,y`).

## Send a version (you)

After a package is made (the re5-release skill), open the desk's **Package view > Rogue Launcher**, pick the package and press **Send to the testers…** (a `-TesterBuild` package) or **Send to everyone…** (a plain one), then **Send it**.

- **Testers.** Their launchers offer the build within 10 minutes, and #beta-builds gets its changelog from the bot.
- **Everyone.** Every launcher offers it. The tester build of the same name leaves the tester list, and a released version cannot go back to the testers. The Nexus page stays by hand.
- Each list keeps its newest five. Files no listed version needs are deleted from the server.

The same from a terminal, from the repo root:

```
python tools/launcher/publish.py version 0.3.9e --channel tester      (or --channel public)
python tools/launcher/publish.py drop 0.3.9e --channel tester         takes it off a list
python tools/launcher/publish.py launcher                             the exe (after RL_VERSION in tools/launcher/app/version.h goes up)
python tools/launcher/publish.py mods                                 the weapon packs, from the game's mods folder
python tools/launcher/publish.py status                               what the server lists
```

`--dry-run` shows what would go up and sends nothing. `--no-announce` sends a tester build without the #beta-builds post.

**How a version goes up.** The publisher reads the version's six zips from `dist/` and stores each file once, by its SHA-256. When the version carries the fan-made maps, it also makes the "maps on" twins of each zip itself (economy.json's switch, the maps' pictures and notes, SHA256SUMS.txt). Every combination of the three switches is then exactly one package's files, byte for byte. Tester builds' files download only for a signed-in tester.

**Signed.** The publisher signs what it sends with a key that stays on this PC (`G:/Projects/re5modbot/rm_launcher_sign_key.pem`, never in the repo): each version's file list, the launcher's exe and each weapon pack. Every launcher carries the key's public half and refuses anything the key did not sign. The server's second address (`152-70-9-24.nip.io`) is a name lent by nip.io, so whoever controls that name could hide versions or offer an older one of ours (the lists themselves are not signed), but never install a file of its own, and a DLL it calls ours must be named by that version's signed list before the launcher replaces it. Without the key nothing can be sent, and a new key would leave every launcher already out there unable to update itself, so **keep a copy of the key with the other backed-up keys** (desktop-ejb6m8p).

## The server

`bash server/launcher/deploy.sh` (from the repo, Git Bash) sets the VM up and is safe to run again. It does these steps:

- installs Caddy;
- adds the `rm-launcher` service (user rmbot, the bot's token from `/etc/rm-bot.env`, the rest in `/etc/rm-launcher.env`);
- creates `/srv/rm-launcher`: `channels.json`, `versions/` and `blobs/` from the publisher, and `state/` with the sign-ins and check-ins;
- keeps ports 80 and 443 open in the VM's own firewall;
- sends `server.mjs` and `lib.mjs` and restarts the service.

The desk's key (`G:/Projects/re5modbot/rm_launcher_desk_key.txt`, never in the repo) lets the desk read who has which version; only its hash is on the VM.

Logs: `ssh -i G:/Projects/re5modbot/oracle_ssh_key ubuntu@152.70.9.24 'sudo journalctl -u rm-launcher -n 50'` (Caddy's: `-u caddy`).

### Steps only you can do

1. **Open ports 80 and 443 in Oracle Cloud.** Go to the instance "SFL Bot" (Frankfurt) > its subnet > Security List > Add Ingress Rules. Add source `0.0.0.0/0`, TCP, destination port `80`, and the same for `443`. Until then the server runs but nothing outside the VM reaches it, and sign-in cannot work. Caddy fetches both HTTPS certificates by itself a minute after the ports open (the IP's is a six-day one it renews on its own).
2. **Discord's redirects.** Open the Developer Portal > Wesker's Subordinate > OAuth2 > Redirects > add `https://152.70.9.24/login/done` and `https://152-70-9-24.nip.io/login/done`, remove the sslip.io one, and save. Sign-in comes back to the address the launcher reached. A bot cannot set this itself.
3. **Nexus.** Upload RogueLauncher.exe (`dist\RogueLauncher.exe`) to the mod's page as an extra file: that is the first download to point players and testers at (the #beta-builds posts do).
4. **Back up the signing key.** Copy `G:/Projects/re5modbot/rm_launcher_sign_key.pem` to wherever the other keys are backed up. It cannot be made again: a lost key means a new launcher download for everyone.

## Tests

- `rm_tests "[launcher]"`: versions, manifests, switches, the plan, Steam's files, the game's card, the signatures (checked against ones Python's `cryptography` made), and the MODS tabs' list and checks (every shipped download has its config line, and a wrong file is named).
- `node --test server/launcher/test/*.test.mjs`: the server, with a fake Discord.
- `python tools/launcher/test_publish.py`: the publisher, on made-up zips, with a key of its own.
- `python tools/launcher/test_e2e.py`: the real 0.3.9b and 0.3.9d zips published to a local server, then the exe's `--cli` installing each switch combination into a made-up game folder, which is compared with each package byte for byte. Then a list, a pack and the launcher are changed after signing and refused. It signs with the real key, so it runs only on this PC.
