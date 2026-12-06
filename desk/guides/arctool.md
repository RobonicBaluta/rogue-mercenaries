---
title: ARCtool (FluffyQuack)
summary: Unpack and repack RE5 .arc archives by hand, and turn .tex textures into DDS and back.
order: 1
group: Others' modding tools
---

# ARCtool

FluffyQuack's command-line tool unpacks and repacks MT Framework `.arc` archives. It can also convert what is inside: `.tex` to DDS on PC, and XFS to XML. Your copy is v0.9.713 (2026-04-19) in `re5-tools\archives-models\ARCtool`.

## When to use it

- You want to open a game archive by hand, or change a file in one for a local test.
- You want a `.tex` as a DDS image to look at or edit, then back as `.tex`.
- The repo's own scripts already read archives (`scripts/arc_extract.py`) and decode `.tex` (`scripts/re5tex.py`). ARCtool adds what they don't: repacking a folder into an `.arc`, and DDS back to `.tex`.
- It is your tool to run. The research notes keep Claude from running downloaded executables.

## How to run it

Work on a copy, never on the game's own archive. The game's archives are in `...\Resident Evil 5\nativePC_MT\Image\Archive\*.arc`.

1. Copy the `.arc` to a work folder, next to `ARCtool.exe` or anywhere you can reach from a command prompt.
2. To unpack, pass the `.arc`. To repack, pass the folder it made. Since v0-9-34, ARCtool chooses extract or repack from the argument. `-x`, `-c` and `-l` set the mode by hand.

The RE5 enemy randomizer in `research/references` runs this exact line for both steps (first `s100.arc`, then the folder `s100`):

```
ARCtool.exe s100.arc -alwayscomp -xfs -re5 -texRE5 -v 7 -pc
ARCtool.exe s100 -alwayscomp -xfs -re5 -texRE5 -v 7 -pc
```

What each flag does, from the readme and change log:

| Flag | What it does |
|---|---|
| `-re5` | RE5 settings and RE5's file extensions |
| `-tex` | turns on TEX conversion while extracting or repacking |
| `-texRE5` | the TEX type (the readme: you must name it) |
| `-xfs` | XFS files to XML and back |
| `-alwayscomp` | compress every file when repacking |
| `-x` / `-c` / `-l` | extract / create / write an archive's info to a text file |
| `-renameconvtex` | unique names for converted textures, so you control which go back |
| `-noextractdir` | leave the archive's name out of the extracted paths |
| `-tostage #` | rename a stage to another stage number while extracting |
| `-silent` | no `log.txt` and no console output |

To convert one texture without an archive, give only `-tex`, the type and the file (the readme's single-file mode):

```
ARCtool.exe -tex -texRE5 cmi00_CM.tex
```

> **Unverified:** neither the readme nor the change log explains `-v 7`, or says whether `-pc` is needed in single-file mode. The readme's examples (`pc-re5 fig01.arc`) are .bat files that are not in your download. Check the tool's thread (residentevilmodding.boards.net thread 481) before relying on either.

## What it makes and where

- Unpacking `s100.arc` makes a folder `s100` beside it. With `-xfs`, XFS files come out as `.xml`. With `-tex`, each `.tex` gets a `.dds` plus a `.txt` of the same name that holds its properties.
- Repacking the folder writes the `.arc` again. Files with the `.dds`, `.tga` or `.txt` extension are never added to the archive as they are.
- Each run writes `log.txt` (unless `-silent`).
- The repo has a worked example: a copied `s100.arc` (610 files) was extracted, repacked (96 XFS rebuilt from XML), extracted again, and one TEX went to DDS and back. The logs are in `research/scratch/arc_validation`. LOT and GMD conversion were not tried.

## Gotchas

> **Careful:** converting back to TEX updates every TEX file in the archive and in its extracted folder. Keep backups (the readme says so too).

- Pass `-texRE5`. A re-extract log in `research/scratch/arc_validation` printed `RE6 tex format selected.`, so read ARCtool's first lines to see which type it picked.
- The TEX file must still be there when you convert a DDS back: ARCtool reads some data from it.
- Files inside an archive can be about 100 MB at most. A folder and file name together (without the extension) can be 64 bytes at most.
- The author calls the tool experimental.
- `-tostage` is for experienced modders: in RE5 you also have to move the players' spawn positions in the stage's `stp` file.
- Keep extracted and repacked game files out of git: work in `build\` or another git-ignored folder. A package carries only what `scripts/package_release.ps1` copies into it.

## Source

- [ARCtool readme](repo:re5-tools/archives-models/ARCtool/readme.txt)
- [ARCtool change log](repo:re5-tools/archives-models/ARCtool/change-log.txt)
- [Texture format list](repo:re5-tools/archives-models/ARCtool/texture-formats.txt)
- [The randomizer's ARCtool call](repo:research/references/re5-randomizer/re5-randomizer-gui/Randomizer.cs)
- [RESEARCH.md, ARCTool and formats](repo:RESEARCH.md)
- [Validation logs](repo:research/scratch/arc_validation)
- [Modding tools notes](repo:research/re5-modding-tools.md)
- [re5-tools index](repo:re5-tools/README.txt)
