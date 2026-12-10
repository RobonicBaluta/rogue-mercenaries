---
title: Rogue PC Agent
summary: The desk's Your PCs and Deck - every PC and Deck on your tailnet, what its game has, and installs of a package on any connected one (a PC through Rogue PC Agent, the Deck over Tailscale SSH), with a backup to put back.
order: 4
group: Desk & release
---

# Your PCs and Deck (Rogue PC Agent)

The desk runs on desktop-ejb6m8p and its packages land in `dist/` there. **Your PCs and Deck**, in the desk's Package view, lists every PC and Steam Deck on your tailnet. For each one it shows what its game has, and it can install a package there when that device is connected.

| Device | How the desk reaches it | What it needs once |
|---|---|---|
| The desk's own PC | Installs in the desk's own process | Nothing |
| Your other Windows PCs | **Rogue PC Agent** (`tools/pcagent/pcagent.py`), a small server on port 8766, through `tailscale serve` | `python tools/pcagent/pcagent.py setup` on that PC. Windows has no Tailscale SSH and the PCs' shares want a password, so this is the way in. |
| The Steam Deck (roboDECK) | Tailscale SSH (`deck@<its 100.x address>`). The desk sends the same `pcagent.py` each time. | Nothing. Tailscale may ask for your OK (below). |
| A device that is asleep or offline | Not reached | It is listed with when Tailscale last saw it |

## When to use it

- A version is packaged on the desk's PC and you want it on another PC's game or the Deck, without copying zips around.
- You want to see what a device's game has: the version, the DLL, whether its adapter.json is unlocked, whether RE5 is running.
- An install there went wrong and you want the files that were there before back.

## Set up a Windows PC (once)

On the PC that receives installs, from the repo root:

```
python tools/pcagent/pcagent.py setup
```

It does three things:

1. Starts the agent at every logon. It adds the **Rogue PC Agent** value in HKCU `...\CurrentVersion\Run`: `pythonw` with the script's real path, so it needs no G: drive.
2. Starts it now. It listens on `127.0.0.1:8766` and logs to `build/pcagent/pcagent.log`.
3. Brings it to the tailnet: `tailscale serve --bg --http 8766 http://127.0.0.1:8766`. The desk then reaches it at `http://<pc>:8766`, for example `http://desktop-rjc1qut:8766`.

`python tools/pcagent/pcagent.py setup --undo` takes away the logon start and the tailnet address. A running agent stays until you end its `pythonw.exe` or sign out.

desktop-rjc1qut has it since 2026-12-10. The desk's own PC and the Deck need no setup.

## Install from the desk

Open the desk (`http://desktop-ejb6m8p:8765` from any of your PCs), then **Roadmap > Package**. **Your PCs and Deck** shows a row for each device:

- **Its kind and whether it is connected.** The kinds are "this PC · the desk", "PC" and "Steam Deck". An offline device says "Tailscale last saw it …" and offers no install.
- **What its game has.** It shows the version, the DLL's first hash digits and the adapter.json flags (unlocked, test build, developer), or **RE5 is running**. The Deck's row also says when it was read. The desk reads the Deck again when its reading is older than 45 seconds, or when you press **Look again**.
- **A list of the desk's packages in `dist/`.** These are the by-hand zips, normal and unlocked, newest first. The list starts on the one that matches the device's adapter.json: unlocked for an unlocked PC, normal for the Deck. Plugin and installer zips are for other setups and are not offered.
- **Use the package's adapter.json.** Leave it unticked to keep the device's own adapter.json byte for byte. The unlocked package differs from the normal one only in its adapter.json, so a device whose adapter.json has no `"everything_unlocked"` plays the unlocked package like the normal one. The page warns when the pick and the device's adapter.json don't match.
- **Install on <device>…**, then **Install it**. The row shows each step, for example "sending the zip to robodeck: 40%" or "installing on robodeck". A toast names the DLL when it is done. A device takes one install or put back at a time; another one is refused with "<device> is busy".
- **Put back what was there…** under the last install puts that install's backup back.
- **No agent.** An online Windows PC with no agent says "No Rogue PC Agent answers there", with the setup command.
- **Errors.** A device that could not be read says why and offers **Try again**.

### When Tailscale asks for your OK

The Deck's Tailscale SSH runs in check mode. The first connection after a while needs you to approve it. The row then shows **Tailscale asks for your OK** with an **Approve in Tailscale ↗** button. A toast says so too, even if you are in another part of the desk. Open the link, approve with your Tailscale login, and the job goes on by itself. It waits about 15 minutes. If the OK doesn't come, the job ends with "the Tailscale OK was not given", or with Tailscale's own "failed to fetch next SSH action". **Look again**, or the install again, then asks for a fresh link. One approval lasts Tailscale's check period, so the reads and installs right after it don't ask again.

## What an install does on the device

1. Takes the zip with its SHA-256 and checks that it arrived the same.
2. Checks every file against the package's own `RogueMercenaries/SHA256SUMS.txt`. A file that differs, a path outside the game folder, a plugin or installer zip: refused, nothing touched.
3. Refuses while `re5dx9.exe` runs (on the Deck, the Proton game process).
4. Backs up each file it is about to replace, with `backup.json`: the files it replaced and the ones it added, with their hashes. The backup goes to:
   - on a PC: `build\backups\pc-before-<version>[-unlocked]-<time>\`
   - on the Deck: `~/rm-backups/before-<version>-<time>/`
5. Writes each file next to the old one, then over it, and checks its hash. If one fails (a file held open, for example), it puts back what it had written and says so.
6. Never touches the mods you downloaded into `RogueMercenaries\mods\`. The package brings only its folder notes. On the Deck those are the 1.7 GB of skins.

**Put back** copies the replaced files back and takes out the files the install added. A file that changed since the install stays, and the toast says so.

Every install and put back goes into a history on that device, and the desk shows the last one:

- on a PC: `build/pcagent/state.json`
- on the Deck: `~/rm-backups/.pcagent/state.json`

On the Deck, the agent's file goes to `~/rm-staging/pcagent.py` each time, so it is always the desk's version.

## From Claude or a terminal

On a PC with the repo and Tailscale (the desk's PC, or desktop-rjc1qut):

| Command | What it does |
|---|---|
| `python tools/bugdesk/pcs.py` | Every device, online or not: its game, version, DLL, adapter.json, last installs. It waits for the Deck, and prints Tailscale's link if it asks. |
| `python tools/bugdesk/pcs.py install robodeck RogueMercenaries-0.3.7e.zip` | Installs a zip from `dist/` (or a path) on that device. `--package-adapter` takes the package's adapter.json. |
| `python tools/bugdesk/pcs.py install desktop-rjc1qut RogueMercenaries-0.3.7e-unlocked.zip` | The same on a PC with the agent. `this PC` installs on the PC you run it on. |
| `python tools/bugdesk/pcs.py restore robodeck before-0.3.7e-20261210-153012` | Puts back what that install replaced |

On a PC itself:

| Command | What it does |
|---|---|
| `python tools/pcagent/pcagent.py status` | Its game, what is installed, the last installs |
| `python tools/pcagent/pcagent.py install path\to\RogueMercenaries-<v>.zip [--package-adapter]` | The same install from a zip on that PC |
| `python tools/pcagent/pcagent.py restore pc-before-…` | Puts back an install made by the agent |

## Who can use it

- The agent listens on 127.0.0.1 only. From other devices the only way in is `tailscale serve`, so only the tailnet's devices reach it.
- From the tailnet the agent answers only to your Tailscale login. `tailscale serve` sets the `Tailscale-User-Login` header and drops one a client sends.
- The agent answers only to its own names (`desktop-rjc1qut`, its full MagicDNS name, its 100.x address), so a web page elsewhere cannot rename itself to reach it.
- The agent's API needs the `X-RM-Agent` header, which another site's page cannot send.
- The Deck takes Tailscale SSH only, and its check mode wants your own login's approval.
- The page opens only `login.tailscale.com/a/…` approval links.

## Gotchas

- The desk reaches a PC by its tailnet name, not by IP, because `tailscale serve` answers per name. It reaches the Deck by its 100.x address.
- An agent that was already running keeps its old code after you change `pcagent.py`. End its `pythonw.exe` (Task Manager) and run `setup` again, or sign out and in. The Deck needs nothing: it gets the file with each call.
- A second agent on the same port stops with "port 8766 is taken" instead of sharing the port with the first.
- Which devices are listed:
  - Windows PCs in `tailscale status` get the agent.
  - Linux devices with Tailscale SSH and "deck" in their name use SSH as `deck`.
  - `RM_SSH_PCS=name1,name2` adds other SSH devices, and `RM_SSH_USER` changes the user.
- The game folder comes from Steam's library folders, on the Deck the SD card's too. `RM_GAME_DIR` overrides it, and the tests use it to work on a scratch copy.
- Tailscale SSH ends a session's processes when it closes, so nothing the desk starts on the Deck outlives the call.

## Source

- [pcagent.py](repo:tools/pcagent/pcagent.py): the agent, also what runs on the Deck
- [pcs.py](repo:tools/bugdesk/pcs.py): the desk's side (devices, jobs, SSH) and its command line
- [pcs.js](repo:tools/bugdesk/pcs.js): the Package view's Your PCs and Deck
