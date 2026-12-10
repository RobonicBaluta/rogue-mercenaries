---
name: re5-steam-deck
description: Reach the user's Steam Deck (roboDECK) over Tailscale SSH to install a Rogue Mercenaries package or read its logs. Use when the user asks to put a version on the Deck or to check a Deck playtest.
---

# Steam Deck

- SSH: `ssh -i ~/.ssh/id_ed25519_robodeck -o BatchMode=yes deck@100.92.249.18` (Tailscale address; no plain sshd).
- Tailscale SSH runs in check mode: the first connection prints `https://login.tailscale.com/a/...`. Run the ssh in
  the background (`run_in_background`), read the URL from its output file, give it to the user to approve, and wait
  for the task notification. If it fails with "failed to fetch next SSH action", the approval timed out: report it and
  start a new connection only when the user is ready.
- Game folder (SD card): `/run/media/deck/9b60ff53-fbd7-4e89-b735-a9e28729bbc6/steamapps/common/Resident Evil 5`.
- Logs: `~/.local/share/Steam/steamapps/compatdata/21690/pfx/drive_c/users/steamuser/AppData/Local/RogueMercenaries/logs`.
- Before replacing files: `pgrep -f "[r]e5dx9"` (the bracket keeps the pattern from matching the ssh shell itself).
- Install a package from the repo instead: `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-<v>.zip`
  (the desk's Your PCs and Deck does the same). It sends pcagent.py and the zip over Tailscale SSH, refuses while RE5
  runs, backs up what it replaces to `~/rm-backups/before-<v>-<time>/` (with `backup.json`), keeps the Deck's
  adapter.json and `mods`, checks every file, and `pcs.py restore robodeck before-...` puts it back. It prints the
  approval link the same way; run it in the background.
- By hand, install the normal (not unlocked) release zip: back up the folder's `dinput8.dll` and `RogueMercenaries` (without
  its `mods` folder: the user's mod skins, 1.7 GB, which no install touches) to
  `~/rm-backups/<old version>-<time>/`, `scp` the zip (newer OpenSSH takes remote paths literally: no inner quotes
  around a path with spaces), unzip with the Deck's `/usr/bin/unzip -o` over the game folder. Proton has no tar.exe.
- Record the Deck's version, DLL hash and backup folder in the `steam-deck-re5` memory.
- Network changes on the Deck (DNS) are the user's to make: give them the commands, do not run them.
