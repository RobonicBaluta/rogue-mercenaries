---
title: arc_extract.py
summary: List the entries of an RE5 .arc archive, or extract chosen resource types, decompressed.
order: 1
group: Game data
---

# arc_extract.py

`scripts/arc_extract.py` reads an MT Framework `.arc` archive. Without type hashes it lists every entry. With type hashes it writes those entries, decompressed, to a folder. It only reads the archive.

## When to use it

- You want to see what an archive holds: models, motions, textures, effects, layouts.
- You need one resource out of it to study, or to feed another script (a `.tex` to `re5tex.py`).
- To repack an archive, use ARCtool instead (see its guide). This script cannot write archives.

## How to run it

From the repo root. List everything:

```
python scripts/arc_extract.py ARCHIVE
```

Extract entries of some types:

```
python scripts/arc_extract.py ARCHIVE TYPE_HASH [TYPE_HASH ...] [--out DIR]
```

Type hashes are hex. The listing prints each entry as `<type hash> <size> <name>`.

| Type hash | Resource |
|---|---|
| `58a15856` | rModel |
| `241f5deb` | rTexture |
| `76820d81` | rMotionList |
| `6d5ae854` | rEffectList |
| `4ef19843` | rNavigationMesh |
| `5f36b659` | rAIWayPoint |
| `15302ef4` | rLayout (set data) |
| `65b275e5` | rScenario |
| `66b45610` | rAIFSM |

For other types, `zlib.crc32(name) & 0x7FFFFFFF` of the class name gives the hash.

The game's archives are in `G:\SteamLibrary\steamapps\common\Resident Evil 5\nativePC_MT\Image\Archive\*.arc`.

## What it makes and where

Extracted entries go to `build/extract` (or `--out DIR`), named `<path with \ turned into _>.<type hash>`. For each file it prints the path, its size and its first 16 bytes in hex.

## Gotchas

- The output folder is relative to where you run it. Run it from the repo root to land in `build/extract`.
- An entry that does not decompress is written as it is.
- The listing's size column is the unpacked size (the low 24 bits of the size field).
- It stops with `not an ARC file` if the file does not start with `ARC`.
- `build/` is git-ignored, so the extracted game files stay out of the repo. Keep them there. The mod reads the player's own archives at run time.

## Source

- [arc_extract.py](repo:scripts/arc_extract.py)
- [re5-reverse-engineering skill (archive layout)](repo:.claude/skills/re5-reverse-engineering/SKILL.md)
- [RESEARCH.md](repo:RESEARCH.md)
