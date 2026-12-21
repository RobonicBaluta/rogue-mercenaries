// The game's own map on the Marshlands stage (s200), where two of the mod's maps are: Stilt Village (212) and Palisade Village
// (213). The game crashed when the map was opened there (2026-12-18 13:40:09, SUPER HOT, solo, Palisade Village; 2026-12-21
// 21:17:03, desktop-rjc1qut as the online guest, Stilt Village; both "0xC0000005 at 00A8A580 ... info=[00000000 000017FC]
// ecx=00000000"; the user: "I was when I used the ability of HUNK", whose pad combo is LB + RB).
//
// uIdMap00 (vtable 0x00FA6B48; a player's +0x264C) sets itself up once when the stage is ready (its state 0, 0x00A14A40,
// calls 0x00A13A50): stage 200 gets mode 1 (+0x19B4), nine map pages (+0x19C4, the table 0x01129D60 in +0x19C8) and a unit
// to follow (+0x19BC): the one 0x007F2FD0 finds by (kind, 12) and class, the story's own (the Marshlands' boat, by its use:
// its state nibble picks the page). The mod's arenas never have it, so +0x19BC stays null. The map's button (0x00A13240)
// opens it (+0x18 = 1, 0x00A16BD0), and the open map (0x00A16000) then reads that unit's +0x17FC (0x00A8A580, `mov eax,
// [ecx+0x17FC]`) with no null check. Every other stage's map has mode 0 (or 2 on s204, which reads story flags, no unit): it
// shows its first page (0x00A160ED: +0x19C0, a null-checked unit, else page 0), which the stage 200 table has too (its
// overview; the second read, 2026-12-21: stages 0x1F4 and 0x1FC already run mode 0 with a page table).
//
// So a map that would follow a unit that is not there is set to the plain mode before its button can open it, once its
// set-up is over: the set-up runs on the game's job threads and writes the mode (0x00A13E81) before it looks for the unit
// (0x00A13EF4), so a story Marshlands map caught in between would lose its boat for good. Its state (+0x14: 0 the set-up,
// 1 at work, 0x00A16E20) turns 1 only after the set-up returns (0x00A14A84).
#pragma once

#include <cstdint>
#include <optional>

namespace rmre5::stagemap {

inline constexpr std::uintptr_t kState = 0x14;     // byte: 0 setting itself up, 1 at work
inline constexpr std::uint8_t kStateAtWork = 1;
inline constexpr std::uintptr_t kMode = 0x19B4;      // 0 plain, 1 follows +0x19BC (s200), 2 by story flags (s204)
inline constexpr std::uintptr_t kFollowed = 0x19BC;  // the unit mode 1 reads (+0x17FC) with no null check
inline constexpr std::uint32_t kModeFollowsUnit = 1;
inline constexpr std::uint32_t kModePlain = 0;

// The mode the map should have instead of `mode`, or nothing when it is safe as it is (or still setting itself up).
inline std::optional<std::uint32_t> SafeMode(std::uint8_t state, std::uint32_t mode, std::uintptr_t followed) {
    if (state == kStateAtWork && mode == kModeFollowsUnit && followed == 0) return kModePlain;
    return std::nullopt;
}

}  // namespace rmre5::stagemap
