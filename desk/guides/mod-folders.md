---
title: mod_folders.py
summary: Writes the package's mods folder - a folder and a note for each supported skin and weapon download, Enhanced Movement, Custom, and HOW TO ADD MODS.txt.
order: 6
group: Game data
---

# mod_folders.py

`scripts/mod_folders.py` writes the `mods` folder as the package ships it. Each supported download gets a folder with a note that says which page and which file to get. Players drop the download in, and the mod unpacks it at the next game start.

## When to use it

- `package_release.ps1` runs it for every package. You rarely run it by hand.
- Run it yourself to preview the notes after you add a skin or weapon mod to the configs.
- Run it to give your own game's mods folder the new folders and notes.

## How to run it

From any folder:

```
python scripts/mod_folders.py OUT_MODS_DIR
```

It reads `configs/characters.json` (the skins' `mod` entries) and `configs/weapons.json` (the named guns' `mod` entries). A mod's folder name is its `drop_folder`. Skins and guns that share one download share its folder. It prints `<out>: <n> skin folders, <m> weapon folders`.

## What it makes and where

Under `OUT_MODS_DIR`:

| Path | What it is |
|---|---|
| `HOW TO ADD MODS.txt` | The three steps, and every skin and weapon folder with its mod and author |
| `Skins\<drop_folder>\PUT THE DOWNLOAD HERE.txt` | Its page, the file to get, the skins it adds |
| `Weapons\<drop_folder>\PUT THE DOWNLOAD HERE.txt` | Its page, the file to get, the named guns it adds and whether they need the mod |
| `Enhanced Movement\PUT THE DOWNLOAD HERE.txt` | Where to get Enhanced Movement and how MOD SETTINGS shows it works |
| `Custom\README.txt` | Your own guns: a copy of `installer/custom_guns_readme.txt` |

In a package this is `RogueMercenaries\mods\`.

## Gotchas

- The notes are ASCII with Windows line endings, wrapped at 88 columns. A non-ASCII character in a mod's name or description stops the script.
- It only writes notes. It never touches a download already in a folder.
- The mod finds a mod's files anywhere under `mods`, and also in the game's own folders if a mod manager put them there.
- Enhanced Movement's note says to start the game twice the first time: the mod unpacks it at one start and runs it from the next.

## Source

- [mod_folders.py](repo:scripts/mod_folders.py)
- [package_release.ps1](repo:scripts/package_release.ps1)
- [custom_guns_readme.txt](repo:installer/custom_guns_readme.txt)
- [characters.json](repo:configs/characters.json)
- [weapons.json](repo:configs/weapons.json)
