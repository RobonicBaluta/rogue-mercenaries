---
title: Rogue PC Agent
summary: Install a package from the desk onto another of your PCs over the tailnet; the agent on that PC checks it, backs up, installs and can put it back.
order: 4
group: Desk & release
---

# Rogue PC Agent

The desk runs on desktop-ejb6m8p and its packages land in `dist/` there. To put one on another of your PCs, that PC runs **Rogue PC Agent** (`tools/pcagent/pcagent.py`), a small server the desk talks to over the tailnet. Windows has no Tailscale SSH and the PCs' shares want a password, so this is the way in.

## When to use it

- A version is packaged on the desk's PC and you want it on another PC's game, without copying zips around.
- You want to see what another PC's game has: the version, the DLL, whether its adapter.json is unlocked, whether RE5 is running.
- An install there went wrong and you want the files that were there before back.

## Set it up on a PC (once)

On the PC that receives installs, from the repo root:

```
python tools/pcagent/pcagent.py setup
```

It does three things:

1. Starts the agent at every logon (the **Rogue PC Agent** value in HKCU `...\CurrentVersion\Run`, `pythonw` with the script's real path, so it needs no G: drive).
2. Starts it now. It listens on `127.0.0.1:8766` and logs to `build/pcagent/pcagent.log`.
3. Brings it to the tailnet: `tailscale serve --bg --http 8766 http://127.0.0.1:8766`. The desk then reaches it at `http://<pc>:8766`, for example `http://desktop-rjc1qut:8766`.

`python tools/pcagent/pcagent.py setup --undo` takes away the logon start and the tailnet address (a running agent stays until you end its `pythonw.exe` or sign out).

desktop-rjc1qut has it since 2026-12-10.

## Install from the desk

Open the desk (`http://desktop-ejb6m8p:8765` from any of your PCs), then **Roadmap > Package**. The section **Install on your PCs** lists every PC whose agent answers:

- What its game has: the version, the DLL's first hash digits, adapter.json (unlocked or not, test build, developer), **RE5 is running**.
- A list of the desk's packages in `dist/`: the by-hand zips, normal and unlocked, newest first. The plugin and installer zips are for other setups and are not offered.
- **Use the package's adapter.json**: leave it unticked to keep the PC's own adapter.json byte for byte. The unlocked package differs from the normal one only in its adapter.json, so a PC whose adapter.json has no `"everything_unlocked"` plays the unlocked package like the normal one. The page warns when the pick and the PC's adapter.json don't match.
- **Install on <pc>…**, then **Install it**. The toast names the DLL. **Look again** reads every PC again.
- **Put back what was there…** under the last install puts that install's backup back.

The section also lists the online Windows PCs with no agent ("No agent on …").

## What an install does on the PC

1. Takes the zip with its SHA-256 and checks that it arrived the same.
2. Checks every file against the package's own `RogueMercenaries/SHA256SUMS.txt`. A file that differs, a path outside the game folder, a plugin or installer zip: refused, nothing touched.
3. Refuses while `re5dx9.exe` runs.
4. Copies each file it is about to replace to `build\backups\pc-before-<version>[-unlocked]-<time>\` on that PC, with `backup.json`: the files it replaced and the ones it added, with their hashes.
5. Writes each file next to the old one, then over it, and checks its hash. If one fails (a file held open, for example), it puts back what it had written and says so.
6. Never touches the mods you downloaded into `RogueMercenaries\mods\` (the package brings only its folder notes).

**Put back** copies the replaced files back and takes out the files the install added, unless one changed since (then it stays, and the toast says so).

Every install and put back goes into `build/pcagent/state.json` on that PC; the desk shows the last one.

## From Claude or a terminal

On the desk's PC:

| Command | What it does |
|---|---|
| `python tools/bugdesk/pcs.py` | Every PC whose agent answers: its game, version, DLL, adapter.json, last installs |
| `python tools/bugdesk/pcs.py install desktop-rjc1qut RogueMercenaries-0.3.7c-unlocked.zip` | A zip from `dist/` (or a path) to that PC; `--package-adapter` takes the package's adapter.json |
| `python tools/bugdesk/pcs.py restore desktop-rjc1qut pc-before-0.3.7c-unlocked-20261210-153012` | Put back what that install replaced |

On the PC itself:

| Command | What it does |
|---|---|
| `python tools/pcagent/pcagent.py status` | Its game, what is installed, the last installs |
| `python tools/pcagent/pcagent.py install path\to\RogueMercenaries-<v>.zip [--package-adapter]` | The same install from a zip on that PC |
| `python tools/pcagent/pcagent.py restore pc-before-…` | Put back an install made by the agent |

## Who can use it

- It listens on 127.0.0.1 only. From other devices the only way in is `tailscale serve`, so only the tailnet's devices reach it.
- From the tailnet it answers only to your Tailscale login. `tailscale serve` sets the `Tailscale-User-Login` header and drops one a client sends.
- It answers only to its own names (`desktop-rjc1qut`, its full MagicDNS name, its 100.x address), so a web page elsewhere cannot rename itself to reach it.
- Its API needs the `X-RM-Agent` header, which another site's page cannot send.

## Gotchas

- The desk reaches a PC by its tailnet name, not by IP: `tailscale serve` answers per name.
- An agent that was already running keeps its old code after you change `pcagent.py`. End its `pythonw.exe` (Task Manager) and run `setup` again, or sign out and in.
- A PC that is asleep or offline does not show. The desk asks only the online Windows PCs of `tailscale status`.
- The game folder comes from Steam's library folders. `RM_GAME_DIR` overrides it, and the tests use it to work on a scratch copy.
- The Steam Deck has no agent: it uses SSH (see the Steam Deck guide).

## Source

- [pcagent.py](repo:tools/pcagent/pcagent.py): the agent
- [pcs.py](repo:tools/bugdesk/pcs.py): the desk's side and its command line
- [pcs.js](repo:tools/bugdesk/pcs.js): the Package view's Install on your PCs
