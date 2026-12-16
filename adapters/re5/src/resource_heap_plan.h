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

}  // namespace rmre5::resourceheap
