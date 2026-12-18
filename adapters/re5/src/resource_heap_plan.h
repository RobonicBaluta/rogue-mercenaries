#pragma once

// The game's "Resource" heap: the room the mod gives it at start-up, how full it is, and what its fatal error means
// (resource_heap.cpp; research/resource-heap.md). No Windows and no game memory here: the tests run it.
//
// A tester's report (Discord "Random crash with inflate error when loading next arena", 2026-12-11, 0.3.7c on SteamOS,
// split screen, Midnight Wesker with the Uroboros Virus and Sherry): the game stopped with "inflate: ??? : -2" as the next
// arena loaded, three times in one afternoon. The game's archive reader (0x00446190) unpacked a sound bank (0x005F8490,
// "SPAC" version 4) into a buffer the Resource heap (0x006DABF0) had returned null for: zlib's Z_STREAM_ERROR (-2) with no
// message. That heap is one block, 140 MB x 1.5 = 210 MB, committed once at start-up by sMain's heap set-up (0x0077DE90);
// a run's loads (47 guns, up to 15 enemy classes, Uroboros Wesker's body and arm) filled it.

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace rmre5::resourceheap {

// The ten heap sizes in MB the exe holds at 0x010E3F10, read once by the set-up (each times 1.5). The third is the
// Resource heap's.
inline constexpr std::uint32_t kGameSettings[10] = {0, 30, 140, 44, 0, 20, 5, 3, 47, 0};
inline constexpr std::size_t kResourceIndex = 2;
inline constexpr std::uint32_t kGameResourceMb = 140;  // 210 MB once scaled
// The mod's: 360 MB once scaled (150 MB more). Only in a process that may use more than 2 GB (the exe large address aware:
// the community's 4GB Patch, or Proton, which runs every game so); in 2 GB that room is what Direct3D runs out of
// ("ERR08 : Memory overrun").
inline constexpr std::uint32_t kModResourceMb = 240;
inline constexpr double kScale = 1.5;

inline double ScaledMb(std::uint32_t settingMb) { return settingMb * kScale; }

enum class Plan {
    Grow,             // the game's own settings, more than 2 GB: the Resource heap's becomes kModResourceMb
    LeaveTwoGigabytes,  // the game's own settings, 2 GB: as the game made it
    LeaveChanged,     // the settings are not the game's: another mod's, or still packed (resource_heap.cpp waits until it
                      // is sure); untouched
};

/// What the mod does to the game's heap settings, read from the unpacked exe, in a process whose highest address is
/// `topAddress` (GetSystemInfo's lpMaximumApplicationAddress: 0x7FFEFFFF in 2 GB, 0xFFFEFFFF large address aware).
inline Plan PlanFor(const std::uint32_t (&settings)[10], std::uint64_t topAddress) {
    for (std::size_t i = 0; i < 10; ++i) {
        if (settings[i] != kGameSettings[i]) return Plan::LeaveChanged;
    }
    return topAddress > 0x80000000ull ? Plan::Grow : Plan::LeaveTwoGigabytes;
}

// One look at the game (resource_heap.cpp's Decide, from the start-up watch, the start-up hooks and the mod's start).
enum class Step {
    Wait,         // still packed, or settings not the game's while the game may still be unpacking: look again
    Grow,         // write kModResourceMb now: unpacked, the game's own settings, more than 2 GB and no heap made yet
    LeftTwoGb,    // 2 GB: as the game makes it
    LeftChanged,  // the settings are not the game's, for good (the game surely unpacked, or its heaps made)
    TooLate,      // the heaps were made with the game's own setting before any look saw them unpacked
    NoSetup,      // the set-up's code is not there once the game is surely unpacked
};

/// The packer's last step before the game's own start-up code is filling the game's imports. One import slot (0x00F4A1EC
/// GetSystemTimeAsFileTime, 0x00F4A234 GetCommandLineA) is resolved when it holds what GetProcAddress gives for that function,
/// or an address inside another module's image. On disk, and so in memory until the packer writes it, the slot holds packed
/// bytes (0x94DA793B and 0xB829AFD2 in build 11465250); then the import's name entry inside the exe, then the function.
inline bool ImportResolved(std::uint32_t slot, std::uint32_t expected, bool inOtherModule) {
    return slot != 0 && (slot == expected || inOtherModule);
}

/// The start-up watch after a fault (resource_heap.cpp; MrPatriot's 0.3.9, Discord "Crash" 1582151661479010445: kernel32's
/// GetTickCount not executable for a moment, DEP on for the game there). It waits a fault out and looks again while the run of
/// faults since its last whole look is shorter than kWatchFaultMs by the call-free clock (KUSER_SHARED_DATA's interrupt time),
/// and shorter than kWatchFaultStreak faults (a clock that never moves: Wine before it kept that page up to date).
inline constexpr std::uint32_t kWatchFaultMs = 3000;
inline constexpr std::uint32_t kWatchFaultStreak = 20000;
inline bool WatchGoesOn(std::uint32_t faultsInARow, std::uint32_t msSinceWholeLook) {
    return faultsInARow < kWatchFaultStreak && msSinceWholeLook < kWatchFaultMs;
}

// What the Resource heap's pointer (0x011AF2C0) holds from the unpack until the set-up makes the heap, and again after the
// game's shutdown took it away (0x0077E1ED): the game's default allocator, a static object. Not null: only the set-up and the
// shutdown ever write the pointer, and the pointers beside it that nothing writes hold this address too.
inline constexpr std::uint32_t kDefaultAllocator = 0x011AF930;
inline constexpr std::uint32_t kHeapVtable = 0x010BADD0;  // the class of the heaps the set-up makes (0x006DA960)

/// Whether the Resource heap's pointer, as read, is the heap the set-up made: `vtable` is the first word of the object there (0:
/// not readable, so a pointer half written by the packer is none). A plain "not null" took the default allocator for a made
/// heap: every session with more than 2 GB, the watch's included, ended TooLate the moment the game was unpacked and the heap
/// stayed 210 MB, so El Gigante had no room (Discord "El Gigante is not Big Enough" 1582728186758963300).
inline bool IsMadeHeap(std::uint32_t pointer, std::uint32_t vtable) {
    return pointer != 0 && pointer != kDefaultAllocator && vtable == kHeapVtable;
}

/// `codeThere`: the set-up's first bytes (0x0077DE90) are the game's. `settings`: the ten sizes as read, null when they
/// could not be read. `heapMade`: the Resource heap's pointer is the set-up's heap (IsMadeHeap). `importsResolved`:
/// ImportResolved for either slot (the packer done: nothing of it runs any more that could check or copy the data again).
/// `final`: the game is surely unpacked (the mod's start); earlier looks (the watch, the hooks) wait on what may still be packed or still in the packer's hands.
/// The watch looks from the packer's work to the heaps. The 2 GB answer waits for the same moment, so its log line shows the
/// watch's timing on a game that is never written.
inline Step StepFor(bool codeThere, const std::uint32_t (*settings)[10], bool heapMade, bool importsResolved,
                    std::uint64_t topAddress, bool final) {
    if (!codeThere || settings == nullptr) return final ? Step::NoSetup : Step::Wait;
    const Plan plan = PlanFor(*settings, topAddress);
    if (heapMade) {
        return plan == Plan::LeaveChanged ? Step::LeftChanged : plan == Plan::LeaveTwoGigabytes ? Step::LeftTwoGb : Step::TooLate;
    }
    switch (plan) {
        case Plan::LeaveChanged: return final ? Step::LeftChanged : Step::Wait;
        case Plan::LeaveTwoGigabytes: return importsResolved || final ? Step::LeftTwoGb : Step::Wait;
        case Plan::Grow: break;
    }
    return importsResolved || final ? Step::Grow : Step::Wait;
}

// The heap's free blocks: a chain through +0x0C (next), each with its size in 16-byte units at +0x14, from the first bucket's
// node in the heap object (+0x3C) to a null next. The 18 bucket nodes sit in the chain with size 0 (0x006DA960).
inline constexpr std::uint32_t kNodeNext = 0x0C;
inline constexpr std::uint32_t kNodeUnits = 0x14;

struct FreeSummary {
    std::uint64_t largest = 0;  // bytes
    std::uint64_t total = 0;    // bytes
    std::uint32_t blocks = 0;
    bool complete = false;  // the chain's end was reached (not a read that failed or the step limit)
};

/// Walks the free chain from `first`; `read(address, value)` reads one 32-bit word (false: not readable).
template <class Read>
FreeSummary WalkFree(std::uint32_t first, Read&& read, std::uint32_t maxSteps) {
    FreeSummary s;
    std::uint32_t node = first;
    for (std::uint32_t step = 0; step <= maxSteps; ++step) {
        if (node == 0) {
            s.complete = true;
            return s;
        }
        std::uint32_t units = 0;
        std::uint32_t next = 0;
        if (!read(node + kNodeUnits, units) || !read(node + kNodeNext, next)) return s;
        if (units != 0) {
            const std::uint64_t bytes = static_cast<std::uint64_t>(units) * 16u;
            ++s.blocks;
            s.total += bytes;
            if (bytes > s.largest) s.largest = bytes;
        }
        node = next;
    }
    return s;
}

inline double Mb(std::uint64_t bytes) { return static_cast<double>(bytes) / (1024.0 * 1024.0); }

/// "183.2 of 360.0 MB used, 176.8 MB free in 42 blocks, the largest 150.3 MB" (" (the free list not read to its end)").
inline std::string UsageText(std::uint32_t used, std::uint32_t size, const FreeSummary& free) {
    char buf[200];
    std::snprintf(buf, sizeof(buf), "%.1f of %.1f MB used, %.1f MB free in %u blocks, the largest %.1f MB%s", Mb(used), Mb(size),
                  Mb(free.total), free.blocks, Mb(free.largest), free.complete ? "" : " (the free list not read to its end)");
    return buf;
}

/// The game's "inflate: ??? : -2": zlib's stream error with no message, which the archive reader gets when the buffer it
/// unpacks into is null (the Resource heap had no room for the file; zlib also says it with no inflate state, a failed malloc
/// of its own). A damaged file says "incorrect data check : -3".
inline bool IsOutOfRoomInflate(std::string_view fatalText) {
    return fatalText.rfind("inflate:", 0) == 0 && fatalText.find(": -2") != std::string_view::npos;
}

// ---- More room when the heap is full (Discord #bug-reports "Game crashed after loading the second stage", 1583199976970911914,
// Hemlok, 2026-12-17: "inflate: ??? : -2" on the loading screen after a run's first arena, Windows; their other report is
// about split screen). In other testers' logs split screen's stages take 178 to 209 MB of a 210 MB heap (a game without the
// 4GB Patch keeps 210: its room is the address space), and their crashes came as a stage loaded. The game's alloc (0x006DABF0)
// returns null when no free block is big enough and the heap never grows (research/resource-heap.md). The mod then gives
// the heap another region, laid out as the game's constructor (0x006DA960) lays out its first, and asks the alloc again.
// The game's free (0x006DADD0) gives a block back to the block it was cut after, never to the heap's first region, so a
// region added stays the heap's and is used again by the next loads.
//
// A block's header, 0x20 bytes before what the alloc hands out: +0x00 the block it was cut after (0 for a region's own
// header, which is never given back), +0x04 the block cut after it, +0x08 and +0x0C its neighbours in the free chain while
// it has free room after it (+0x08 is 0 when it is not in the chain), +0x10 its units of 16 bytes (the pad before it, the
// header and its unused tail included), +0x14 the free units after it, +0x18 (16 bits) the pad before it, +0x1A (16 bits)
// its unused tail, +0x1C a count only the game's debug pages show.
inline constexpr std::uint32_t kHeaderBytes = 0x20;
inline constexpr std::uint32_t kNodePrev = 0x08;
inline constexpr std::uint32_t kBlockUnits = 0x10;
inline constexpr std::uint32_t kFirstBucket = 0x3C;  // the heap object's first bucket node; 18 of them, 0x20 apart
inline constexpr std::uint32_t kBucketStride = 0x20;
inline constexpr std::uint32_t kMaxInsertSteps = 1000000;  // a chain longer than this is no chain (nothing is written)

/// The free chain's bucket of a block with `units` free units after it (0x006DAE90; the alloc picks where to start looking
/// the same way): log2 rounded down, which the game reads from a float's exponent, and 16 from 0x10000 units (1 MB) on.
inline std::uint32_t BucketOf(std::uint32_t units) {
    if (units >= 0x10000) return 16;
    std::uint32_t k = 0;
    while (units >>= 1) ++k;
    return k;
}

/// The units the alloc takes for `size` bytes aligned to `align` (0x006DABF0): the header, the pad and the tail included.
inline std::uint64_t UnitsFor(std::uint32_t size, std::uint32_t align) {
    return (static_cast<std::uint64_t>(size) + align + 0x2F) >> 4;
}

inline constexpr std::uint32_t kGrowStepBytes = 16u << 20;        // a region is at least this big
inline constexpr std::uint32_t kGrowRoundBytes = 64u << 10;       // VirtualAlloc's granularity
inline constexpr std::uint64_t kGrowCapBytes = 256ull << 20;      // the most the mod adds in a session, with more than 2 GB
inline constexpr std::uint64_t kGrowCapTwoGbBytes = 128ull << 20;  // and in 2 GB, where the room left is Direct3D's

/// The bytes of the region the mod adds for a request the heap had no room for: the region's own header and the request's
/// units, at least kGrowStepBytes, in VirtualAlloc's steps; 0 for a request no region could hold.
inline std::uint32_t RegionBytesFor(std::uint32_t size, std::uint32_t align) {
    const std::uint64_t need = kHeaderBytes + UnitsFor(size, align) * 16;
    if (align == 0 || (align & (align - 1)) != 0 || align > kGrowRoundBytes || need > (1ull << 30)) return 0;
    const std::uint64_t rounded = (need + kGrowRoundBytes - 1) / kGrowRoundBytes * kGrowRoundBytes;
    return static_cast<std::uint32_t>(rounded > kGrowStepBytes ? rounded : kGrowStepBytes);
}

/// The most the mod adds to the heap in a session, in a process whose highest address is `topAddress`.
inline std::uint64_t GrowCapFor(std::uint64_t topAddress) {
    return topAddress > 0x80000000ull ? kGrowCapBytes : kGrowCapTwoGbBytes;
}

/// Whether a region of `bytes` may be added when `grown` bytes were added already this session.
inline bool MayGrow(std::uint64_t grown, std::uint32_t bytes, std::uint64_t cap) {
    return bytes != 0 && grown + bytes <= cap;
}

/// Puts the block whose header is at `node` into the heap's free chain where the game's own insert (0x006DAE90) puts a block
/// with free room after it: just before the next bucket's node, and in the buckets above 4 among their blocks by address.
/// `read(address, value)` / `write(address, value)` take one 32-bit word (false: it could not); every read comes before the
/// first write, so a failed read changes nothing. False when a read or a write failed or the chain did not end.
template <class Read, class Write>
bool InsertFree(std::uint32_t heap, std::uint32_t node, Read&& read, Write&& write) {
    std::uint32_t units = 0;
    if (!read(node + kNodeUnits, units)) return false;
    const std::uint32_t k = BucketOf(units);
    const std::uint32_t bucket = heap + kFirstBucket + k * kBucketStride;
    std::uint32_t before = bucket + kBucketStride;  // the next bucket's node
    if (k > 4) {
        std::uint32_t at = 0;
        if (!read(before + kNodePrev, at)) return false;
        for (std::uint32_t steps = 0; at != bucket && node <= at; ++steps) {
            if (steps >= kMaxInsertSteps) return false;
            before = at;
            if (!read(at + kNodePrev, at)) return false;
        }
    }
    std::uint32_t prev = 0;
    if (!read(before + kNodePrev, prev) || prev == 0) return false;
    return write(node + kNodeNext, before) && write(node + kNodePrev, prev) && write(prev + kNodeNext, node) &&
           write(before + kNodePrev, node);
}

/// Makes the `bytes` at `region` (16-byte aligned, writable) a region of the heap at `heap`, as the game's constructor makes
/// its first (0x006DA960): a header of 2 units (itself) with everything after it free, cut after nothing; then into the free
/// chain (InsertFree). False: nothing usable was added (the region's memory is the caller's to give back).
template <class Read, class Write>
bool AddRegion(std::uint32_t heap, std::uint32_t region, std::uint32_t bytes, Read&& read, Write&& write) {
    if (bytes < 2 * kHeaderBytes || (region & 0xFu) != 0 || region == 0) return false;
    const std::uint32_t header[8] = {0, 0, 0, 0, 2, (bytes - kHeaderBytes) >> 4, 0, 0};
    for (std::uint32_t i = 0; i < 8; ++i) {
        if (!write(region + i * 4, header[i])) return false;
    }
    return InsertFree(heap, region, read, write);
}

/// The test switch (test_heap_ballast.txt in the mod's data folder, a number of MB): that much of the heap is taken for the
/// session at its first alloc after the mod's start, so that a run's loads fill it and the mod's regions are seen in game.
/// 0 (no switch) for anything but a whole number from 1 to 300 at the text's start.
inline std::uint32_t TestBallastMb(std::string_view text) {
    std::size_t i = 0;
    while (i < text.size() && (text[i] == ' ' || text[i] == '\t' || text[i] == '\xEF' || text[i] == '\xBB' || text[i] == '\xBF')) ++i;
    std::uint32_t mb = 0;
    std::size_t digits = 0;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9' && digits < 4; ++i, ++digits) mb = mb * 10 + static_cast<std::uint32_t>(text[i] - '0');
    if (digits == 0 || (i < text.size() && text[i] >= '0' && text[i] <= '9')) return 0;
    return mb >= 1 && mb <= 300 ? mb : 0;
}

/// "the mod added a 16 MB region (16 MB added this session, in 1 region; the most it adds is 128 MB)": the growth's log part.
inline std::string GrowText(std::uint32_t bytes, std::uint64_t grown, std::uint32_t regions, std::uint64_t cap) {
    char buf[160];
    std::snprintf(buf, sizeof(buf), "the mod added a %.0f MB region (%.0f MB added this session, in %u region%s; the most it adds is %.0f MB)",
                  Mb(bytes), Mb(grown), regions, regions == 1 ? "" : "s", Mb(cap));
    return buf;
}

}  // namespace rmre5::resourceheap
