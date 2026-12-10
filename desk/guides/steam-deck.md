---
title: Steam Deck
summary: Reach roboDECK over Tailscale SSH to install the normal package or read its logs.
order: 4
group: Desk & release
---

# Steam Deck

Your Steam Deck (roboDECK) plays the normal package (not the unlocked one), so you see what players see. You reach it over Tailscale SSH to install a package or read the mod's logs. This is the `re5-steam-deck` skill.

## When to use it

- A version is packaged and the Deck should get its normal zip.
- You played on the Deck and want its logs read.

## How to run it

### Connect

```
ssh -i ~/.ssh/id_ed25519_robodeck -o BatchMode=yes deck@100.92.249.18
```

This is the Deck's Tailscale address; there is no plain sshd. Tailscale SSH runs in check mode: the first connection prints a `https://login.tailscale.com/a/...` link. Open it and approve. If the connection fails with "failed to fetch next SSH action", the approval timed out. Start a new connection when you are ready.

### Where things are

| What | Path on the Deck |
|---|---|
| Game folder (SD card) | `/run/media/deck/9b60ff53-fbd7-4e89-b735-a9e28729bbc6/steamapps/common/Resident Evil 5` |
| The mod's logs | `~/.local/share/Steam/steamapps/compatdata/21690/pfx/drive_c/users/steamuser/AppData/Local/RogueMercenaries/logs` |
| Backups | `~/rm-backups/<old version>-<time>/` by hand, `~/rm-backups/before-<version>-<time>/` from the desk |

### Install the normal package from the desk

On the desk's Package view, **Your PCs and Deck** has a row for the Deck: what its game has, and **Install on robodeck…**. The desk sends the zip over Tailscale SSH, refuses while RE5 runs, backs up what it replaces to `~/rm-backups/before-<version>-<time>/`, keeps the Deck's adapter.json and mods folder, and checks every file. When Tailscale wants your OK, the row shows **Approve in Tailscale ↗**. From a terminal it is `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-<v>.zip`. See the [Rogue PC Agent](#guides/pc-agent) guide.

### Install the normal package by hand

1. Check the game is not running: `pgrep -f "[r]e5dx9"`. The brackets keep the pattern from matching the ssh shell itself. Run it as its own command and look at its answer.
2. Back up the game folder's `dinput8.dll` and `RogueMercenaries` to `~/rm-backups/<old version>-<time>/`. Leave out `RogueMercenaries/mods`: your mod skins (1.7 GB), which no install touches.
3. Copy the release zip over with `scp`. Newer OpenSSH takes remote paths literally: no inner quotes around a path with spaces.
4. Unzip over the game folder with the Deck's `/usr/bin/unzip -o`.
5. Write down the Deck's version, DLL hash and backup folder.

## What it makes and where

- The package's files in the Deck's game folder.
- A backup folder in `~/rm-backups/`.

## Gotchas

- Proton has no `tar.exe`. Since 0.3.4d the mod unpacks RAR and 7z downloads itself.
- Network changes on the Deck (DNS) are yours to make. Claude gives you the commands and does not run them.
- The key `~/.ssh/id_ed25519_robodeck` is only on your main PC. Claude's notes say that from your second PC, plain `ssh deck@100.92.249.18` worked through Tailscale SSH after one approval.
- SteamOS has no `hostname` command. For 0.3.6c's install, `python3` unpacked the zip.

> **Unverified:** whether `/usr/bin/unzip` is still on the Deck after SteamOS updates. The 0.3.6c install used `python3` instead. Check with `ssh deck@100.92.249.18 "ls -l /usr/bin/unzip"`.

## Source

- [re5-steam-deck skill](repo:.claude/skills/re5-steam-deck/SKILL.md)
- [re5-release skill](repo:.claude/skills/re5-release/SKILL.md)
