---
name: re5-reverse-engineering
description: Static reverse engineering of Resident Evil 5 (Steam build 11465250, 32-bit MT Framework) to find classes, vtables, action motions, effects and engine functions for the mod. Use before writing any code that calls or patches the game, and to explain game behaviour behind a bug.
---

# Reverse engineering RE5 for the mod

Never invent offsets or behaviour: every address the mod uses is read from the game's code, written down in
`adapters/re5/src/re5_layout.h` with a signature, and noted in `research/re5-engine-map.md` (with "verified-static" or
"verified-runtime"). Earlier findings are there first: search it before starting.

## Tools (no game running needed)

- Memory dump of the unpacked game: `build\dump\re5dx9_mem.exe` (image base 0x400000).
- Ghidra project `G:\tools\ghidra-proj` (`re5`), Ghidra 12.2 at `G:\tools\ghidra-dl\ghidra_12.2_PUBLIC`, JDK 25.
  - One query: `python scripts/ghidra_query.py decompile 0x00585F60 200` (also `xrefs`, `callers`, `callees`,
    `disasm ADDR N`, `words ADDR N`).
  - Many queries in one Ghidra start (much faster): write lines like `decompile 00585F60 200` / `xrefs 011EE2B0` /
    `words 00F81118 90` / `disasm 008CE7A0 90` to a file and run `python scripts/ghidra_batch.py FILE > out.txt`
    (pyghidra lives in the user site: run these two without `-I`).
  - Class by name: `python -I scripts/find_vtables.py cEm82AtkArmAttack uEm8c` prints its DTI, GetDTI and vtable with
    the first 12 slots. A DTI's name is at DTI+4, its vtable slot 1 is its `new`, its size at +0x1C.
  - Strings and byte patterns: search the dump directly in Python (`re.finditer` on the file bytes; VA = offset +
    0x400000).
- Archives (`G:\SteamLibrary\...\nativePC_MT\Image\Archive\*.arc`): entries are 80 bytes from offset 8 (name 64,
  type, packed size, size, offset; zlib). Types: rModel 0x58A15856, rMotionList 0x76820D81, rTexture 0x241F5DEB,
  rEffectList 0x6D5AE854 (`zlib.crc32(name) & 0x7FFFFFFF` names others). `scripts/arc_extract.py` extracts.
- Motions: `python scripts/motion_sheet.py ARC MODEL LIST BODY[:ARM],... OUT.png 6 [ARM_MODEL ARM_LIST]` draws a
  list's motions on a model's skeleton as stick figures (LMT v51; motions run at 60 frames a second). Look before
  picking a borrowed motion.

## Patterns that recur

- Actions (`cEmXXAct*`, `cPlAction_*`): vtable +0x18 start, +0x1C update. A start's
  `(*(vtable+0x16C))(layer, slot<<8|index, blend, start, speed, flags)` is its motion; `FUN_007723E0(&{3,0,em,n},
  unit, joint, offset, 4, settings)` starts `effect\efl\em\em<em>\em<em><n>`.
- Units: model at +0xA80 (set through vtable +0x48/+0x4C), joints +0x318 (0x90 each, count +0x314), bone map +0x31C,
  motion lists +0xA88 (16), layers from +0x380 (0xE0 each, count +0x374; layer 0 id +0x384, frame +0x398, speed
  +0x3A4), parent +0x18 and joint +0x1C when attached, materials +0xAC8/+0xACC.
- Enemy hit/grab flows often go through the game's message dispatch (0x007898F0 family) rather than direct calls:
  when static tracing stalls there, add a bounded developer log (the mod's `u8 watch` pattern) and ask for a run.

## Writing it into the mod

1. Constant + comment in `re5_layout.h` (`addr::`/`off::`), with what proves it.
2. A signature entry (`{"name", addr::kFn..., "bytes"}`): leading bytes without relative call targets.
3. A capability in `engine.cpp`; the wrapper in `engine.cpp/.h` under SEH; callers check the capability.
4. A row in `research/re5-engine-map.md`.
