# The game's Resource heap and "inflate: ??? : -2"

Steam build 11465250 (re5dx9.exe TimeDateStamp 0x63E9CE00). Found 2026-12-12 from a tester's report (Discord #bug-reports
"Random crash with inflate error when loading next arena", 1581054650415710390: 0.3.7c on SteamOS, split screen, Midnight
Wesker with the Uroboros Virus and Sherry over Jill, Enhanced Movement's loader). Static, from `build/dump/re5dx9_mem.exe`
with `scripts/ghidra_batch.py`. The mod's side: `adapters/re5/src/resource_heap.cpp`, `resource_heap_plan.h`.

## The crash

| What | Where | How it reads |
|---|---|---|
| The message | `0x00446190`, the archive stream's read (zlib 1.2.1; the z_stream at `+0x0C`: next_in, avail_in, total_in, next_out `+0x18`, avail_out `+0x1C`, msg `+0x24`) | inflate (`0x006CC240`) returning anything but 0/1 ends in the fatal error `0x006CFEF0` with `"inflate: %s : %d"`, msg or `"???"` (`0x010A3610`) when zlib set none. The return address of that call is `0x0044631F`: first on the logged stack |
| -2 | zlib 1.2.1's `Z_STREAM_ERROR` | inflate's first check: `next_out == NULL` (or no state). No message is set, so `???`. A damaged file is `incorrect data check : -3` instead |
| Who read into null | `0x005F8490`, a sound bank's load (vtable entry at `0x010B496C`) | `buf = Resource heap->alloc(size, 0x10)` (`[0x011AF2C0]`, vtable `+0x14`), stored at `+0x60`, then the buffered read `0x006EB0F0(buf, size)` (return `0x005F8507` on the stack) and only then the `"SPAC"` version 4 check. The alloc's result is never checked |
| The alloc | `0x006DABF0` (vtable `0x010BADD0` `+0x14`) | first fit in free lists by size bucket; **returns 0 when no free block is big enough** (no growth, no error) |
| The loader thread | `0x00449730` (the stack's `0x00449840`, `0x00449879`) | the resource worker: a request's load (vtable `+0x20`) on a 0x1BA8-byte inflate context from malloc |

Three of the tester's four crashes that day were this exact stack (14:17:03, 14:18:00, 14:39:59); each came as a run's stage
loaded, every archive the handler re-read unpacked whole. The fourth (14:02:13, `0x00620ABD`, read of `0+0xC`) is the
renderer's buffer set-up taking a null buffer (`xor esi,esi` at `0x00620AB5`) on the same loader thread at the same moment of
the same load: most likely the same full heap, not proven.

## The heaps

`0x0077DE90` (sMain's heap set-up, called once from `0x00781760`, sMain's init, from its DTI `new` `0x00783F50`) reads ten
sizes in MB at `0x010E3F10` = `0 30 140 44 0 20 5 3 47 0`, shifts each to bytes into sMain `+0x103FC..+0x10420`, sums a few,
scales all ten by 1.5 (`0x00F5F090`), and makes:

| Heap | Size | Pointer(s) |
|---|---|---|
| Unit (`0x006DB2A0`) | 30 x 1.5 = 45 MB | `0x011AF294`, also `0x011AD880` (the sound bank's 4 KB scratch) |
| **Resource** (`0x006DA960`) | **140 x 1.5 = 210 MB** (`0x010E3F18`, sMain `+0x10404`) | `0x011AF2C0` (1000+ readers), `0x0110B200`, `0x011AF290`, `0x011AF2D0`, ... |
| System | 44 x 1.5 = 66 MB | `0x0113C46C`, `0x011AF2C4` |
| Global | (0/2 + 3 + 20) x 1.5 = 34.5 MB | `0x011AD87C` |
| Havok(SYS) | 5 x 1.5 = 7.5 MB | `0x0120C74C` |

`0x006DA960` commits the whole size at once (`VirtualAlloc(0, size, MEM_COMMIT, PAGE_READWRITE)`) and never grows it. Only
`0x0077DE90` reads `0x010E3F18` or sMain `+0x10404` (a scan of the code for the displacement).

Heap object (0x284 bytes; base constructor `0x006DA410`): `+0x04` bytes in use (alloc adds, free `0x006DADD0` takes away,
16-byte units with their headers), `+0x0C` its size, `+0x1A` flags (4 from the base constructor: it locks while the byte
`0x01249C2F` is set; 2 always locks), `+0x20` its critical section, `+0x38` the region. From `+0x3C` 18 bucket nodes 0x20
apart, chained through `+0x0C` (next) / `+0x08` (prev) with size `+0x14` = 0; free blocks sit in that chain after their
bucket's node with their size in 16-byte units at `+0x14`. A new heap is one free block between the 17th and 18th nodes.

What a run adds (unpacked sizes of the archives, all types): a Majini class 20-48 MB (uEm14 47.9, uEm10 43.4, uEm12 41.0;
about half of it textures), Uroboros Wesker's uEm80/uEm82/uEm8c 38.3/26.0/26.4 MB, every gun archive together 181.6 MB. The
mod queues 47 guns and up to 15 enemy classes with every run load (resources.cpp); Midnight Wesker with the Uroboros Virus
adds uEm82 and uEm8c, his partner turns uEm80.

## The packer and the start-up

The exe on disk is packed: the code and data sections are compressed (raw 0x41CA00 of 0xB49000 for the code), so
`0x010E3F18` holds no 140 until the unpack, about 400 ms after the mod's DllMain (the logs' `code unpacked after 450 ms`).
Its import table lists one function per DLL; the stub imports GetModuleHandleA, GetProcAddress, ExitProcess and
LoadLibraryA and fills the game's real import table itself. The game's entry `0x00E68A01` is the VS2005 C runtime:
`___security_init_cookie` (`0x00E76877`), whose first call is GetSystemTimeAsFileTime (slot `0x00F4A1EC`), then
`__tmainCRTStartup` (`0x00E68A0B`: GetStartupInfoA, GetVersionExA, ..., GetCommandLineA `0x00F4A234`), then WinMain
`0x00713F40`, which makes sMain and its heaps.

The mod (resource_heap.cpp) hooks what `GetProcAddress(kernel32, ...)` gives for GetSystemTimeAsFileTime and GetCommandLineA
from DllMain. The first call that finds the set-up's code unpacked (`0x0077DE90`'s first 49 bytes), the ten settings as the
game has them and the Resource heap not made writes 240 (360 MB) to `0x010E3F18`, when the process may use more than 2 GB.
The packer writes in chunks, so settings that are not the game's only count once the game is surely unpacked (the mod's
start, after the signature wait) or the heaps exist; until then a call waits. Started after the unpack (another loader), it
decides in DllMain. The hooks stay in (MinHook's disable would put back its saved bytes over a later hook of another mod).
Logged at the start (`memory: the game's resource heap made 360 MB instead of 210 ...`, or `stays 210 MB` in 2 GB; a late
raise is caught by the heap's own size), at each stage load (`memory: the game's resource heap as the stage loads: ...;
the most since the last load ... MB`) and in the fatal error report.
