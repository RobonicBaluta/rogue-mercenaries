#pragma once

// The game's Resource heap (resource_heap_plan.h): 150 MB more room at start-up where the game may use more than 2 GB, a region
// more whenever it is full, and how full it is in the logs (each stage load, the fatal error).

#include <cstdint>
#include <string>

namespace rmre5::resourceheap {

/// DllMain, the running copy, before anything else: the game's code is still packed, so the heap setting is changed by a
/// start-up watch (a thread that looks, yielding, from the moment the loader lets it run until the game's code and
/// settings are unpacked, before WinMain makes the heaps) or at the game's first start-up calls (GetSystemTimeAsFileTime,
/// GetCommandLineA), or at once when another loader started the mod
/// after the unpack. Nothing is logged here (the log is not open yet).
void PrepareEarly();

/// StartMod, after the log is open and the game's code is unpacked: decides what is still open, logs what was done
/// ("memory: the game's resource heap ...") and starts the peak watch. The start-up hooks stay in (taking them out could undo
/// another mod's hook on the same function).
void ReportStart();

/// The Resource heap now: "183.2 of 360.0 MB used, ... the largest 150.3 MB"; "" before the game made it. `lock`: take the
/// heap's own lock as the game does (never in the fatal error handler).
std::string UsageText(bool lock);

/// The mod's start (the game unpacked, before the one batch of hooks): a hook on the game's heap alloc (0x006DABF0) that,
/// when the Resource heap has no free block for a request, adds a region to it and asks again (resource_heap_plan.h
/// AddRegion; "inflate: ??? : -2" as a stage loads, Discord 1583199976970911914). False: the heap's code is not as known.
/// `testBallastMb`: the test switch (TestBallastMb; 0 without it).
bool InstallGrowth(std::uint32_t testBallastMb);

/// The heap's largest free block in bytes, under its own lock as the game takes it; 0 when it cannot be read (before the
/// game made it, another build, a free chain not walked to its end).
std::uint64_t LargestFree();

/// The heap in numbers, MB: its size, its biggest free block, the most it has held this session (all 0 when not read).
struct Numbers {
    double sizeMb = 0;
    double largestFreeMb = 0;
    double sessionPeakMb = 0;
};
Numbers Read();

/// The most the heap held since the last call, in MB (0 before the watch runs).
double TakePeakMb();

}  // namespace rmre5::resourceheap
