#pragma once

// How much of the game's address space is left. re5dx9.exe is 32-bit and not large-address-aware (the log's first lines:
// "memory: the game may use 2048 MB"), so the game, Direct3D, the graphics driver and every mod share 2 GB. A tester's game
// stopped with "ERR08 : Memory overrun" on Prison's first frame with a big costume mod (Discord "RE6 chris causes memory
// overrun crash" 1581139918800027760, 2026-12-12): the game's Present (0x00454F3B, vtable +0x44) returned an error other than
// a lost device and its D3D result check (0x0045B3F0) ends the game with ERR08 for E_OUTOFMEMORY or D3DERR_OUTOFVIDEOMEMORY.
// The log reads this at every match's start, at a failed Present and at the game's fatal error, so a report says how close
// a stage came.

#include <windows.h>

#include <cstdint>
#include <cstdio>
#include <string>

namespace rmre5::addrspace {

struct Usage {
    std::uint32_t limitMb = 0;        // the game's top address
    std::uint32_t freeMb = 0;         // not reserved by anything
    std::uint32_t largestFreeMb = 0;  // the biggest free run (a big allocation needs one piece)
    std::uint32_t committedMb = 0;    // committed: the game's heaps, Direct3D's and the driver's copies, the modules
};

/// Walks the address space (a few thousand regions, a few milliseconds): not for every frame.
inline Usage Read() {
    Usage u;
    SYSTEM_INFO si{};
    GetSystemInfo(&si);
    const auto low = reinterpret_cast<std::uintptr_t>(si.lpMinimumApplicationAddress);
    const auto high = reinterpret_cast<std::uintptr_t>(si.lpMaximumApplicationAddress);
    std::uint64_t free = 0, largest = 0, committed = 0;
    for (std::uintptr_t at = low; at < high;) {
        MEMORY_BASIC_INFORMATION info{};
        if (VirtualQuery(reinterpret_cast<const void*>(at), &info, sizeof(info)) == 0) break;
        const std::uint64_t size = info.RegionSize;
        if (info.State == MEM_FREE) {
            free += size;
            if (size > largest) largest = size;
        } else if (info.State == MEM_COMMIT) {
            committed += size;
        }
        const std::uintptr_t next = reinterpret_cast<std::uintptr_t>(info.BaseAddress) + info.RegionSize;
        if (next <= at) break;
        at = next;
    }
    u.limitMb = static_cast<std::uint32_t>((static_cast<std::uint64_t>(high) >> 20) + 1);
    u.freeMb = static_cast<std::uint32_t>(free >> 20);
    u.largestFreeMb = static_cast<std::uint32_t>(largest >> 20);
    u.committedMb = static_cast<std::uint32_t>(committed >> 20);
    return u;
}

/// "612 of 2048 MB free (largest free piece 88 MB), 1180 MB committed"
inline std::string Text(const Usage& u) {
    char text[128];
    std::snprintf(text, sizeof(text), "%u of %u MB free (largest free piece %u MB), %u MB committed", u.freeMb, u.limitMb,
                  u.largestFreeMb, u.committedMb);
    return text;
}

inline std::string Now() { return Text(Read()); }

}  // namespace rmre5::addrspace
