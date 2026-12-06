---
title: MT Framework Material & DDS Converter
summary: Blender add-on (Nexus 1055) that rebuilds materials in the RE5 style and exports their textures as DDS.
order: 2
group: Others' modding tools
---

# MT Framework Material & DDS Converter

A Blender add-on that turns a model's materials and textures into an MT Framework / RE5 setup and exports the textures as DDS (DXT1/DXT5 with mipmaps). Your download is version 2.9 (Nexus 1055), still zipped in `re5-tools\archives-models`. Its add-on info says "based on chrisxx.blend".

## When to use it

- You made or edited a model's textures in Blender and need DDS files laid out the way RE5 expects (BM, MM, NM).
- Its texture rules are a quick reference for RE5's DDS layout, even if you never run it (see below).

## How to run it

Install, from the add-on's README:

1. Disable or remove an older version of the add-on.
2. Open **Edit → Preferences → Add-ons**.
3. Choose **Install from Disk** and select the ZIP (`MT FRAMEWORK TOOL 1055 ...zip`).
4. Enable **MT Framework Material & DDS Converter**.
5. Open **3D Viewport → N Panel → MT Framework**.

Then, in the **MT Framework Converter** panel:

1. **Chris reference blend** (optional): a `.blend` that holds the `MT Framework shader` node group. You don't need it when the group is already in your file. The panel's **Active group** line says "will be created" otherwise.
2. **Scope**: **Selected objects** or **All materials**.
3. **Analyze materials** shows what it found.
4. **Convert MT Framework + all DDS** runs the whole workflow. **Convert shader only** and **Export DDS** do one half each.

Other sections of the panel:

| Section | Buttons |
|---|---|
| Find Missing Textures | pick a folder, then **Find and import missing textures**; **Normalize texture names and paths** |
| Consolidate Material Copies | **Consolidate material copies** (supports Undo) |
| Manual role override | **Tag active texture**, **Clear tag** |
| DDS / MT Framework | **DDS output directory**, **Export DDS**, **Unpack DDS manually** |

## What it makes and where

- DDS files in **DDS output directory**: by default `//MTF_DDS/`, a folder beside the saved `.blend`.
- If the `.blend` is not saved yet, or the folder is protected, it writes to `Documents/MTF_DDS` and tells you the real path.
- The DDS files can be packed into the `.blend`. They are only written back to disk with **Unpack DDS manually**.

Its texture rules, from the README and the panel:

| Texture | DDS |
|---|---|
| BM, MM | DXT1 (BM with real alpha: DXT5) |
| NM, DNM | DXT5, A = source R, R = 255, G and B as the source |
| all | full mip chain down to 1×1 |

## Gotchas

- It makes DDS, not `.tex`. The game reads `.tex` files inside `.arc` archives. On PC, ARCtool converts DDS back to `.tex` (see the ARCtool guide), and the original `.tex` must still be there.

> **Unverified:** nothing in the repo shows a DDS from this add-on going through ARCtool into the game. Try one texture on a copied archive before you rely on the chain.

- A normal map already packed the RE5 way keeps its alpha. A standard normal map always gets its alpha from R.
- A texture it cannot place safely stays in the material as an **UNASSIGNED** image node. It is not deleted.
- The README says it works in Blender 2.80 and newer, including the Blender 4.x API. Your Blender is 5.1 (`G:\Blender` on the main PC).

> **Unverified:** Blender 5.1 is not named in the README. If the add-on fails to enable, check Blender's system console for the error.

- It is someone else's tool: never package or commit it (`re5-tools\` is git-ignored).

## Source

- [The download's folder](repo:re5-tools/archives-models) (open the 1055 zip; `mtframework_converter/README.md` and `__init__.py`)
- [re5-tools index](repo:re5-tools/README.txt)
- [ARCtool readme, TEX conversion](repo:re5-tools/archives-models/ARCtool/readme.txt)
