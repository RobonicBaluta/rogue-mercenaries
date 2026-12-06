---
title: Ghidra queries
summary: Decompile, disassemble and cross-reference the game's code from the command line, find game classes' vtables, and write findings into the mod.
order: 1
group: Reverse engineering
---

# Ghidra queries

Static reverse engineering of Resident Evil 5 (Steam build 11465250, 32-bit MT Framework), with no game running. A Ghidra project holds the unpacked game's memory dump, and three scripts query it from the command line. This is the `re5-reverse-engineering` skill.

## When to use it

- Before writing code that calls or patches the game: every address the mod uses is read from the game's code.
- To explain the game's behaviour behind a bug.
- To find a class's vtable, an action's motion, or an effect.

Search `research/re5-engine-map.md` first: earlier findings are there.

## How to run it

### What it uses

| Piece | Where |
|---|---|
| Ghidra 12.2 | `G:\tools\ghidra-dl\ghidra_12.2_PUBLIC` |
| JDK 25 | `C:\Program Files\Eclipse Adoptium\jdk-25.0.5.8-hotspot` |
| Project | `G:\tools\ghidra-proj`, named `re5` |
| Program | `build\dump\re5dx9_mem.exe`: the game's memory dump as a PE, image base 0x400000, so addresses match the live game |
| Python package | `pyghidra` (`pip install pyghidra`) |

### One query

```
python scripts/ghidra_query.py count
python scripts/ghidra_query.py decompile 0x00585F60 200
python scripts/ghidra_query.py callers 0x...
python scripts/ghidra_query.py callees 0x...
python scripts/ghidra_query.py xrefs 0x...
python scripts/ghidra_query.py disasm 0x... [count]
python scripts/ghidra_query.py words 0x... [count]
python scripts/ghidra_query.py seed FILE
```

| Command | What it prints |
|---|---|
| `count` | The program's function and instruction counts |
| `decompile ADDR... [max_lines]` | The C of the function(s) at those addresses (default 400 lines) |
| `callers` / `callees` | Functions that call it, or that it calls |
| `xrefs` | Every reference to the address |
| `disasm ADDR [count]` | Instructions from there (default 40) |
| `words ADDR [count]` | Dwords from there, with the function each names (a vtable's slots; default 16) |
| `seed FILE` | Creates missing functions from a file of hex addresses, one per line, and saves the project |

### Many queries in one Ghidra start

Ghidra takes a while to start, so batch your queries. Write one per line in a file (lines starting with `#` are skipped):

```
decompile 00585F60 200
xrefs 011EE2B0
words 00F81118 90
disasm 008CE7A0 90
```

Then run:

```
python scripts/ghidra_batch.py FILE > out.txt
```

Its commands: `words ADDR N`, `decompile ADDR [MAXLINES]`, `slot VTABLE OFFSET [MAXLINES]` (decompiles the function in that slot), `callers ADDR`, `xrefs ADDR`, `disasm ADDR N`, and `find32 VALUE` (aligned dwords equal to VALUE, up to 40). Each answer starts with `===== <your line>`.

### A class by name

```
python -I scripts/find_vtables.py cEm82AtkArmAttack uEm8c
```

It prints each class's DTI, GetDTI function and vtable with the first 12 slots. It reads the dump directly, without Ghidra. For an action class, slot 6 (+0x18) is its start and slot 7 (+0x1C) its update.

### Writing a finding into the mod

1. A constant with a comment in `adapters/re5/src/re5_layout.h` (`addr::` or `off::`), saying what proves it.
2. A signature entry: the function's leading bytes, without relative call targets.
3. A capability in `engine.cpp` that the code checks before calling; the call wrapped in SEH.
4. A row in `research/re5-engine-map.md`, marked "verified-static" or "verified-runtime".

Before adding a hook, run `python scripts/photo_mode_overlap.py`. It lists our hooks on game functions that RE5 Photo Mode checks. Such a hook must go through `latehooks::Queue`, or Photo Mode leaves out all its hooks. Exit code 1 means one does not.

## What it makes and where

The queries print to the console (or the file you redirect to). `seed` adds functions to the Ghidra project. Findings go into `re5_layout.h`, `engine.cpp` and `research/re5-engine-map.md`.

## Gotchas

- Run `ghidra_query.py` and `ghidra_batch.py` without `-I`: `pyghidra` is in the user site. `find_vtables.py` runs with `-I`.
- The scripts default to the `G:\tools` and `G:\Projects\re5mod` paths above. `ghidra_query.py` takes `GHIDRA_INSTALL_DIR`, `JAVA_HOME`, `GHIDRA_PROJECT`, `GHIDRA_PROJECT_NAME` and `GHIDRA_BINARY` from the environment; `ghidra_batch.py` has the project and program paths fixed.
- `ghidra_batch.py`'s docstring also names `vtableof`, but the script has no handler for it: such a line prints only its `=====` header.
- In batch files, addresses are hex with or without `0x`.
- On your second PC the project's owner in `re5.rep\project.prp` was changed to that PC's Windows user; the old file is kept beside it as a `.bak`. Copying the project back to the main PC needs the main PC's user as owner again.
- After installing Python or a tool, close and reopen VS Code. A window reload keeps the old PATH, `python` stays the Microsoft Store stub, and the `ghidra` MCP server fails.
- First analysis needs a big heap: `GHIDRA_HEADLESS_MAXMEM=12G` with `analyzeHeadless.bat` (see `research/ghidra.md`). The default 2 GB dies on this image.
- Enemy hit and grab flows often go through the game's message dispatch (the 0x007898F0 family). When static tracing stalls there, add a bounded developer log and ask for a run.

> **Unverified:** that a second process cannot open the project while the Ghidra window or the MCP server holds it. If a query fails to open `re5`, close the others and try again.

## Source

- [re5-reverse-engineering skill](repo:.claude/skills/re5-reverse-engineering/SKILL.md)
- [research/ghidra.md](repo:research/ghidra.md)
- [ghidra_query.py](repo:scripts/ghidra_query.py)
- [ghidra_batch.py](repo:scripts/ghidra_batch.py)
- [find_vtables.py](repo:scripts/find_vtables.py)
- [ghidra_mcp.py](repo:scripts/ghidra_mcp.py)
- [photo_mode_overlap.py](repo:scripts/photo_mode_overlap.py)
- [Engine map](repo:research/re5-engine-map.md)
- [re5_layout.h](repo:adapters/re5/src/re5_layout.h)
