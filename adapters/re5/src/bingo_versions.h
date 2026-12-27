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
    // Its calls of the game's two functions Enhanced Movement also takes the calls of (em_bingo_chain.h), each an
    // `add eax, imm32` (05, then the function's offset from the game's base, which it adds to it): pointed at Enhanced
    // Movement's functions, they chain the two mods.
    std::uintptr_t messageReach;      // _gigante_prompt_message's jump on to the game's message lookup 0x007D6C80
    std::uintptr_t cameraReaches[4];  // @update_mount_view@12's three calls of the camera's update 0x00837D30, @warning_view@12's one
    // _gigante_select_player: regparm (eax the Giant, edx where the player's place goes), the nearest living player within its
    // reach or 0; a plain ret. Every caller (its route, steering, attacks, punches, collision) does nothing without one, so he
    // stands (the Nightmare El Gigante workshop's "the other waits", 2026-12-23: bingo_units.cpp SelectPlayerDetour).
    std::uintptr_t selectPlayer;
    const char* selectPlayerBytes;  // its first bytes, up to its first address (relocated at load)
    // _gigante_palette: thiscall(unit, draw, arg), ret 8; what its _prepare_gigante puts in its Giant's table at +0x64 (the
    // game's 0x00830B70, a model part's shader values: its skinning palette from the joints at +0x318). Once he falls (its
    // "shrink" pose) or an arm pose is on, it puts a copy of his joints of its own (_giant_poses, 0x3060 bytes a record) at
    // +0x318 for the game's call and the real ones back after; it reads the real ones before its busy flag (V2 +0x1A426, its
    // cmpxchg +0x1A4F1; V3 +0x1C126, +0x1C1F1), so two threads drawing him at once can leave the copy there for good
    // (Discord "Random Crash", 2026-12-25: bingo_units.cpp GiantDrawDetour draws him one part at a time).
    std::uintptr_t giantDraw;
};

/// The game's function behind a reach (its imm32 is this minus the game's base, 0x400000).
inline constexpr std::uintptr_t kMessageLookup = 0x007D6C80;
inline constexpr std::uintptr_t kCameraUpdate = 0x00837D30;
inline constexpr std::uintptr_t kGameBase = 0x400000;

inline constexpr Version kKnown[] = {
    // 2026-12-14 (Nexus file 2); read 2026-12-15.
    {"V2 \"Build 177\"", 0x6B2021A0, 0x163000, 0x12D90, 0x5390, 0x120620, 0x121A1C, 0x127B80, 0x40F54,
     "53 31 C0 83 EC 18 8B 5C 24 28 85 DB 74 39 BA", 0xB57F, {0x22FD3, 0x233CD, 0x23757, 0x1616F}, 0x10BE0, "55 57 56 53 83 EC 4C 8B 35",
     0x1A3B0},
    // 2026-12-18 08:47 UTC (Nexus file 3, "RE4 Enemies V3"); read 2026-12-18. Its climb check also wants the climber's seat to
    // be the local player's (0 offline); its records grew by 0x40; its death after the parasite on his back is emptied, its
    // parasites' table and its Giant's table are V2's. The archives are V2's byte for byte.
    {"V3", 0x6B24F0A2, 0x169000, 0x12A80, 0x5510, 0x124720, 0x125D84, 0x12CE00, 0x4315C,
     "57 56 53 31 DB 83 EC 10 8B 74 24 28 8B 7C 24 24 85 F6 74 24 B8", 0xBC3F, {0x24283, 0x2466D, 0x249F7, 0x1785F}, 0x11E60,
     "55 57 56 53 83 EC 4C 8B 35", 0x1C0A0},
};

/// The version with this TimeDateStamp and SizeOfImage; null for any other.
inline const Version* Find(std::uint32_t stamp, std::uint32_t image) {
    for (const Version& v : kKnown) {
        if (v.stamp == stamp && v.image == image) return &v;
    }
    return nullptr;
}

}  // namespace rmre5::bingoversions
