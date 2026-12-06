---
title: re5tex.py
summary: Turn an RE5 .tex texture into a PNG, or encode a PNG back into a .tex using an existing one as the template.
order: 2
group: Game data
---

# re5tex.py

`scripts/re5tex.py` converts RE5 (MT Framework 1) `.tex` textures to PNG and back, for the mod's own replacement textures. It decodes DXT1, DXT5 and 32-bit textures. It encodes only into a DXT5 template of the same size.

## When to use it

- You want to look at a texture from the game, such as a UI sheet.
- You made a replacement picture and need it as a `.tex` in the game's format.
- For DDS work or whole archives, ARCtool converts `.tex` to DDS and back (see its guide).

## How to run it

From the repo root. Decode:

```
python scripts/re5tex.py topng TEX PNG
```

Encode a PNG, taking the format and size from a template `.tex`:

```
python scripts/re5tex.py frompng PNG TEMPLATE OUT
```

Get a `.tex` out of an archive first with `arc_extract.py` (type `241f5deb`).

## What it makes and where

- `topng`: the PNG you named. It prints `<png>: <width>x<height> <format>`.
- `frompng`: the `.tex` you named as OUT: the template's 0x2C-byte header, then your pixels as DXT5, then the rest of the template. It prints `<out>: <width>x<height> DXT5, <n> bytes of pixels`.

## Gotchas

- The template must be DXT5. It stops with `only DXT5 templates are encoded` otherwise.
- The PNG must be the template's exact size. It stops with `the PNG must be <w>x<h>`.
- It writes only the first mip level. Use a single-level texture as the template, like the UI's `*_NOMIP_*` textures.
- It needs `numpy` and `Pillow`.
- Wrong arguments print the usage and exit with code 2.

## Source

- [re5tex.py](repo:scripts/re5tex.py)
- [arc_extract.py](repo:scripts/arc_extract.py)
