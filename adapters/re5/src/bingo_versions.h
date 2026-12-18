#pragma once

// The versions of Project Bingo's re4_enemies.dll (Cixon64's RE4 Enemies, Nexus 1326) whose El Gigante this mod knows, and
// where each keeps what bingo_units.cpp hooks and reads. No Windows and no game memory here: the tests run it.
//
// Each row was read statically from the download (research/re5-engine-map.md "Project Bingo"); scripts/bingo_offsets.py
// reads a new download by the names its DLL keeps and prints its row. A version that is not here keeps El Gigante out (the
// Project Bingo V3 workshop, 2026-12-18: "off until we check it"); its Zealots and Sisters still come while its class lookup
// is where the game's call goes (bingo_units.cpp LookupTarget).

#include <cstddef>
#include <cstdint>

namespace rmre5::bingoversions {

struct Version {
    const char* name;
    std::uint32_t stamp;   // the PE header's TimeDateStamp
    std::uint32_t image;   // SizeOfImage
    // Offsets in its module (from its base), each by the name its DLL keeps:
    std::uintptr_t climbCheck;     // _validate_gigante_climb: int __cdecl(player, seat, giant), may he be climbed now
    std::uintptr_t parasiteHit;    // _gigante_plaga_amount: its answer to a melee blow at a parasite (thiscall(hit))
    std::uintptr_t parasiteTable;  // _mount_plaga_table: the vtable it gives the parasites (+0x20C is the one above, once bound)
    std::uintptr_t activeMount;    // _active_mount: the climb under way (its record; the Giant is its first word)
    std::uintptr_t giantVtable;    // _gigante_actor_vtable: its Giant's vtable (a copy of uEm45's, +0x204 and +0x18 the game's)
    std::uintptr_t farLimit;       // its only float 1e10 in .rdata (no name): "a place this far from the map's middle is nonsense"
    const char* climbCheckBytes;   // _validate_gigante_climb's first bytes, up to its first address (relocated at load)
};

inline constexpr Version kKnown[] = {
    // 2026-12-14 (Nexus file 2); read 2026-12-15.
    {"V2 \"Build 177\"", 0x6B2021A0, 0x163000, 0x12D90, 0x5390, 0x120620, 0x121A1C, 0x127B80, 0x40F54,
     "53 31 C0 83 EC 18 8B 5C 24 28 85 DB 74 39 BA"},
    // 2026-12-18 08:47 UTC (Nexus file 3, "RE4 Enemies V3"); read 2026-12-18. Its climb check also wants the climber's seat to
    // be the local player's (0 offline); its records grew by 0x40; its death after the parasite on his back is emptied, its
    // parasites' table and its Giant's table are V2's. The archives are V2's byte for byte.
    {"V3", 0x6B24F0A2, 0x169000, 0x12A80, 0x5510, 0x124720, 0x125D84, 0x12CE00, 0x4315C,
     "57 56 53 31 DB 83 EC 10 8B 74 24 28 8B 7C 24 24 85 F6 74 24 B8"},
};

/// The version with this TimeDateStamp and SizeOfImage; null for any other.
inline const Version* Find(std::uint32_t stamp, std::uint32_t image) {
    for (const Version& v : kKnown) {
        if (v.stamp == stamp && v.image == image) return &v;
    }
    return nullptr;
}

}  // namespace rmre5::bingoversions
