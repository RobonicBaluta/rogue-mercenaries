---
title: MT Framework Extender (MTFE)
summary: Another mod's dinput8.dll plugin loader with its own mod folders, and why it clashes with Rogue Mercenaries.
order: 5
group: Others' modding tools
---

# MT Framework Extender (MTFE)

MTFE (Nexus 1277, version 1.0) is a `dinput8.dll` plugin loader for RE5. It loads plugins from `MTFE\Plugins`, swaps game files from `MTFE\Mods`, and adds a settings page to the game's menu. Your download is in `re5-tools\plugins-code`, with **CommonLibRE5**, the C++ library for writing MTFE plugins.

## When to use it

- A player says they run MTFE, or a mod that needs it, and Rogue Mercenaries does not start or misbehaves.
- You want CommonLibRE5's tables as a second opinion while reverse engineering (below).
- You don't install it beside the mod: the mod's README says not to.

## The clash

Only one `dinput8.dll` can sit in the game folder. Rogue Mercenaries is one, and so is MTFE. The repo's `README.md` says:

> RE5 Wardrobe (Nexus 1284) and MT Framework Extender (Nexus 1277) each bring their own `dinput8.dll`, as this mod does, and only one of them can load. Do not install them over it.

The mod's code has nothing MTFE-specific (no "MTFE" in `adapters/re5/src`).

## What is in the download

The zip holds `dinput8.dll`, `MTFE\MTFE.ini`, and empty `MTFE\Plugins\` and `MTFE\Mods\` folders. The ini's settings:

| Section | Key | What it does |
|---|---|---|
| `[Loader]` | `bEnablePlugins` | 0 loads nothing (the dinput8.dll proxy keeps working) |
| `[Loader]` | `bLoadLegacyPlugins` | also loads the old RE5 Plugin Loader's `<game>\plugins\*.dll` |
| `[Loader]` | `bCloseLauncher` | closes Capcom's `Launcher.exe` once the game runs |
| `[Debug]` | `bConsole` | a console window with the MTFE log |
| `[Resources]` | `bModFolders` | `<game>\MTFE\Mods\<mod name>\` replaces game files without touching the originals |
| `[Resources]` | `bLogModFiles` | logs every mod file used to `Logs\mtfe.log` |
| `[Menu]` | `bModsMenu` | plugin settings under **Extras > Special Settings > MODS** |

In `MTFE\Mods`, an `.arc` is matched by name and any other file by its game path. When two mods have the same file, the folder last in alphabetical order wins. A folder whose name starts with `-` is off.

CommonLibRE5 (GPL-3.0 with a modding exception) targets the Steam Gold Edition 1.2.0, x86. It builds with Visual Studio and XMake 3.0. Plugins go into `<game>\MTFE\Plugins`, and each logs to `<game>\MTFE\Logs\<plugin name>.log`. Its `data\Functions.tsv`, `Fields.tsv`, `VFuncs.tsv` and `Names.tsv` list the game's functions, fields and vtable slots by class and name.

## How to check a player's setup

1. Ask what `dinput8.dll` is in their game folder, and whether there is an `MTFE` folder.
2. Get their logs (`python tools/bugdesk/bugdesk.py fetch ID` for a Discord report). `adapter.log` lists every file loaded from `plugins`, or why one was not.
3. A log line `loaded from ... (a plugin of another loader)` means another loader started the mod. `(the game's dinput8.dll)` means the mod's own DLL did.

> **Unverified:** for other loaders, `installer/README.txt` says to keep their `dinput8.dll` and copy everything but the package's, since they load `plugins\RogueMercenaries.dll`. MTFE's `bLoadLegacyPlugins=1` loads `<game>\plugins\*.dll`, so it might do the same, but nobody has tried it. Until someone does, follow `README.md`: don't install them together. To test it, use a copy of the game folder and look for the `loaded from` line above.

## Gotchas

- Installing MTFE over the mod replaces the mod's `dinput8.dll`, because both have the same file name.
- A mod in `MTFE\Mods` replaces the game's files. `README.md` warns that Mercenaries map replacements leave the mod's spawn points (`configs\maps.json`) in the wrong places.
- CommonLibRE5's addresses are someone else's. The reverse-engineering skill still wants every address the mod uses read from the game's code, with a signature.
- It is someone else's tool: never package it.

## Source

- [The download's folder](repo:re5-tools/plugins-code) (the MTFE zip and `CommonLibRE5-main.zip`)
- [README.md, what clashes](repo:README.md)
- [installer README, OTHER RE5 MODS](repo:installer/README.txt)
- [Costume mods notes, clashes](repo:research/costume-mods.md)
- [Where the "loaded from" line is written](repo:adapters/re5/src/dllmain.cpp)
- [re5-tools index](repo:re5-tools/README.txt)
