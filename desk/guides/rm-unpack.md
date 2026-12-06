---
title: rm_unpack
summary: The mod's own RAR and 7z reader as a command-line tool; the desk uses it to unpack testers' archived logs.
order: 7
group: Game data
---

# rm_unpack

`rm_unpack.exe` unpacks a RAR or 7z archive with the mod's own readers, the same code the mod uses for mod downloads (`adapters/re5/src/mod_extract.cpp`). Testers send logs as `.rar` or `.7z`, which Windows 10's `tar.exe` cannot open.

## When to use it

- The desk runs it for you on every RAR or 7z log it fetches.
- Run it yourself on an archive the desk could not unpack, or one you got another way.

## How to run it

Build it first: `scripts/build_core.ps1` builds it in both trees (not with `-CoreOnly`). The desk's own hint builds only it, in a tree that is already configured:

```
cmake --build build/x64 --target rm_unpack --config Release
```

Then run it:

```
build\x64\Release\rm_unpack.exe <archive.rar|archive.7z> <folder>
```

| Exit code | Meaning |
|---|---|
| 0 | Unpacked; it prints `<n> files` |
| 1 | The reader refused it; the reason is on stderr |
| 2 | Bad arguments, or the archive cannot be read |
| 3 | The file is neither RAR nor 7z |

## What it makes and where

The archive's files under `<folder>`. The desk uses `user-logs/discord/<report>/<archive name>_files/`.

## Gotchas

- It tells RAR from 7z by the file's first bytes, not its extension.
- Entry names are made safe below `<folder>`: nothing is written outside it.
- A 7z solid block over 512 MB is refused. It is not a log.
- The desk looks for it at `build/x64/Release/rm_unpack.exe`, then `build/win32/Release/rm_unpack.exe`. Without either, RAR and 7z logs stay packed and `REPORT.md` says `not unpacked: build the unpacker first`.
- The desk skips an archive whose `_files` folder already has files. To unpack again, empty that folder.
- TESTING.md notes that `cmake` is not on PATH, and gives the path of Visual Studio's copy to use instead.
- ZIP files do not need it: the desk opens those itself.

## Source

- [rm_unpack.cpp](repo:tools/rm_unpack.cpp)
- [mod_extract.cpp](repo:adapters/re5/src/mod_extract.cpp)
- [CMakeLists.txt](repo:CMakeLists.txt)
- [bugdesk.py](repo:tools/bugdesk/bugdesk.py)
