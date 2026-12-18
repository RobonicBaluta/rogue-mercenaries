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

`0x011AF2C0` is never null: until `0x0077E06B` (the set-up) writes the heap there it holds `0x011AF930`, the game's default
allocator (a static object, vtable `0x010BADA8`), and the shutdown `0x0077E1ED` puts that address back. No other code writes
it, and the pointers beside it that nothing writes (`0x0113C458`..`0x0113C464`, `0x0113C474`, `0x011AF2C8`, `0x011AF3B0`)
still hold `0x011AF930` in a running game's dump, so it is the data section's own value (found 2026-12-16).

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

## The raise never took (2026-12-14)

Discord #bug-reports "wesker midnight" (1582013993936232630, 0.3.8a-0.3.8c on Windows with the 4GB Patch, Midnight Wesker
with the Uroboros Virus): every session logged `memory: the game made its heaps before the mod could change them: the
resource heap stays 210 MB`, without the "no start-up hook" note, so both hooks were in. Across every log in user-logs/ that
day: 59 sessions "too late" (Windows with the 4GB Patch and Proton alike), 10 "stays 210 MB" (2 GB), not one "made 360".
The state machine reaches "too late" only from the mod's start, after `engine::VerifySignatures` (it looks every 50 ms,
then waits 100 ms): every look from the hooks had ended "still packed" (or none came after the unpack). Not proven which:
the game's import table in a dump holds kernel32's own addresses (`[0x00F4A1EC]` GetSystemTimeAsFileTime, `[0x00F4A234]`
GetCommandLineA), the C runtime's `___security_init_cookie` (`0x00E76877`) calls the first through it when the cookie is the
default `0xBB40E64E`, and the packer stub (`.bind` at `0x01CFF000` is SteamStub; the unnamed sections are compressed) plays
exception tricks at start-up (crash.cpp's IsPackerTrick), so it may restore the functions' bytes or call around them.

What that cost: stage loads in that run started at about 84 MB used and peaked near 210: stage 204 (Drilling Facilities, 13:34:48) ended in
`inflate: ??? : -2` at 206.6 of 210 MB (largest free block 1.8 MB); its resumed load fit (the heap less broken up: largest
125.7 MB at the load) but the arena's first frame died in the map cockpit's set-up (`0x00A55AA0` -> `0x00A54D50`, layout
`id\cockpit\cp_map_360`, page `byte[+0x28] + 0x31`): `0x00A54B10` sets byte `+8` of each element of the page
(`sLayoutSpr` `[0x011B2334]`, page lookup `0x007C16B0`, element `0x00CDAD80`, count `0x00CDADA0`) and element 13 was null
(`mov byte [eax+8], bl` at `0x00A54B4A`, eax 0), twice. Stage 704 (Last Platform, run 0192 arena 10) ended in
-2 at 209.8 and 209.7 of 210 MB, fresh and resumed.

The fix: a start-up watch, a thread made in DllMain that looks (yielding with SwitchToThread) from the moment the loader
lets it run (after every DllMain, while the packer unpacks) until the set-up's code and its settings are the game's, the
game's imports are filled (the packer's last step: the slot `0x00F4A1EC` or `0x00F4A234` holds what GetProcAddress gives,
or an address in another module; on disk they hold packed bytes, `0x94DA793B` and `0xB829AFD2`, as do the settings and the
set-up's code) and the heap is not made, then writes the setting (as the page is when it is already writable: no
protection change racing the packer's). Waiting for the imports keeps the write out of the packer's hands (a check or a
second copy of its data); after the write the watch keeps looking until the heap is made and writes again if the setting
reads 140 (counted in the start line). A failed write before the mod's start is tried again. The 2 GB answer waits for the
same moment, so its start line shows the watch's timing there. Tests: `StepFor`, `ImportResolved` (test_safety_nets.cpp;
negative control: Grow without the imports' wait failed the "imports not filled yet" check). The start line says who decided, how long after DllMain, whether before or after the heaps were made, how many
looks, how often each hook was called and whether their jumps are still at the functions' starts. On a 2 GB game the watch
decides "stays 210 MB" the same way, so its timing shows there too (`before the game made its heaps`). An unhandled
exception's log line now carries the heap's use (`UNHANDLED: the game's resource heap: ...`).

## The watch met a fault (2026-12-14)

Discord #bug-reports "Crash" (1582151661479010445, MrPatriot, 0.3.9 and 0.3.9a): every start died 223-245 ms after the mod
loaded on the watch's thread, `0xC0000005 at 75E02640 (KERNEL32.DLL+0x22640) info=[00000008 75E02640]`: an instruction
fetch fault at GetTickCount after hundreds of thousands of good looks. re5dx9.exe has no NX_COMPAT, so DEP is off for it under
Windows' default; on that PC it was on, and something (Avast's aswhook.dll and the AcLayers shims were in the game) held
kernel32's page without execute for a moment. A thread calling into kernel32 millions of times a second meets such a moment;
the game's own threads did not. Since then the watch's looks and every decision run under `RunCatchingFaults`
(fault_guard.h): a fault is caught, counted and waited out with pause instructions (no call), the looks go on, the decision's
lock is always released; after 3 s of faults in a row by KUSER_SHARED_DATA's interrupt time (`QuietClockMs`, no call) the
watch parks rather than return through the held pages. The start line then says `memory: the start-up check met N fault(s)
and went on; the first ... 0xC0000005 executing ...`.

## Why it really never took: the default allocator (2026-12-16)

Discord #bug-reports "El Gigante is not Big Enough" (1582728186758963300, MrPatriot, 0.3.9c, Windows with the 4GB Patch):
`bingo: giant needs ... 19 MB in the resource heap ...; the heap 210 MB with 185 at its fullest ...: no room`. His every
start, and every start of the test PC since it has the patch (2026-12-15), still said `the game made its heaps before the mod
could change them ...; decided by the start-up watch`, after 270,000 to 2,400,000 looks. The watch was in time; its question
was wrong: "made" was "the pointer at `0x011AF2C0` is not null", and from the unpack on it holds the default allocator
`0x011AF930` (The heaps, above). So the first look that saw the code and the settings ended TooLate. That also explains the
hooks' 59 sessions: the section above looked for the reason in the packer.

Since then a heap is made when the pointer is neither null nor `0x011AF930` and the object there has the heaps' class (vtable
`0x010BADD0`; `IsMadeHeap`), everywhere the heap is read. The
allocator has no size limit near 360 MB: sizes are 32-bit counts of 16 bytes (`+0x10`, `+0x14`), bytes in use 32-bit (`+4`),
every block of 1 MB or more in the last bucket. The log says what the game made: `memory: the game made its resource heap:
360.0 MB`.

## A region more when it is full (2026-12-18)

Discord #bug-reports "Game crashed after loading the second stage" (1583199976970911914, Hemlok, 2026-12-17, no logs, a photo
of `inflate: ??? : -2` over the loading screen's History of RESIDENT EVIL page, Windows; their other report is about split
screen). Across the logs in user-logs/ the heap's peak per stage is 150-185 MB solo and 178-209 MB in split screen on a
210 MB heap (scratchpad scan of every `memory: the game's resource heap as the stage loads` line), and its largest free block
falls from about 120 MB to 28-40 MB over a session. The 360 MB raise needs more than 2 GB (the 4GB Patch, Proton); a 2 GB game
keeps 210 MB, where a split-screen run has a few MB to spare at best.

What the heap code does with a block (from the disassembly, `0x006DABF0`, `0x006DADD0`, `0x006DAE90`, `0x006DAD60`):

| Where | What |
|---|---|
| Header (0x20 before the block) | `+0x00` the block it was cut after (0: a region's own header), `+0x04` the one cut after it, `+0x08`/`+0x0C` free chain prev/next while it has room after it (`+0x08` 0 when not in the chain), `+0x10` units (pad, header and tail), `+0x14` free units after it, `+0x18` u16 pad before it, `+0x1A` u16 unused tail |
| Alloc `0x006DABF0` | units = (size + align + 0x2F) >> 4; starts at bucket floor(log2(units)) (16 from 0x10000), walks `+0x0C` to the first block with that much free room after it; the new block's header right after that block's end, aligned; the rest of the room becomes the new block's, which goes into the chain if not 0 |
| Free `0x006DADD0` | the block's units and room are added to the room of the block it was cut after, the physical links mended, both taken out of the chain and that block put back (`0x006DAE90`); `this` is used only for its lock and `+0x04` |
| Insert `0x006DAE90` (esi block, edx heap) | before bucket k+1's node; for k > 4 sorted by address between nodes k and k+1 |
| Size `0x006DAD60` | `+0x10` * 16 - `+0x1A` |
| Vtable `0x010BADD0` (10 slots) | dtor, 0, 1, debug fields (`mRealSize` +0x27C, `mBreakNo` +0x280, `CalledNo` region +0x1C), DTI, alloc, free, size, `0x004340C0`, new. Nothing in it asks whether a block lies in the first region (`+0x38`) |
| Largest free `0x006DAF00` (eax heap) | follows the first region's blocks from `+0x38` by `+0x04` only: a region of the mod's is not in its answer. Its one caller, `0x0061E7EC`, is on a Resource alloc that returned null (the value to `0x01249C6C`, then a write through the null block): reached only when the mod adds no region |
| Size - used `0x006DA3B0` | `+0x0C` - `+0x04`, named for the debug pages only (its one reference, a constant at `0x006DA728`); below 0 once a region holds blocks |

So a heap can be given another region: a header of 2 units with all after it free, cut after nothing, put into the chain as
the insert puts a block. Blocks cut from it are freed back into it, never across regions. The mod's hook on the alloc
(resource_heap.cpp `AllocDetour`, from the mod's start in the one batch of hooks) calls the game's; only when it returned null
for the Resource heap (`0x011AF2C0`) does it take the heap's lock as the game does, ask once more, and then add a region
(`VirtualAlloc`, 16 MB or as big as the request in 64 KB steps; 128 MB a session at most in 2 GB, 256 MB with more) with
`AddRegion` (resource_heap_plan.h) and ask again. Regions are never given back: the next loads use them. The alloc's first
128 bytes, its take, the free and the insert must be the bytes build 11465250 has, or nothing is hooked. Tests
(test_safety_nets.cpp) run the game's constructor, alloc, free and insert ported from the disassembly on a heap the mod grows.

Logs: at the start `memory: a full resource heap gets more room: a region of 16 MB (or as big as the file) at a time, 128 MB at
most this session`; when it happens `memory: the game's resource heap had no room for X MB (<usage before>): the mod added a
16 MB region (...) at <address>; the game goes on`; every usage line after it ends `(N MB of it added by the mod in M
regions)`; the growth line ends with the address space (`its address space: N of 2048 MB free (largest free piece M MB)`), so
an "ERR08 : Memory overrun" after growth in a 2 GB game shows what the regions took (no reserve is kept for Direct3D: a
refusal is the fatal error now). A refusal (the cap, a file no region holds, no address space) is an ERROR line saying why,
five a session at most; one that ends growth for the session (the chain refused the region, the alloc still null) always.
