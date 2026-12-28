#pragma once

// The grenade launcher's items and the record the game files them under, without the game (online_start_items.h's rules, here
// alone so headers that online_start_items.h itself includes can use them: online_gun_looks.h).
//
// The launcher is one item per round type loaded (0x0125 explosive, 0x0126, 0x0127, 0x0139..0x013B; the Organize table), and
// the game files the gun as a 0x010C record: its unit maker 0x00C4C9B0 picks the round (0x0140..0x0142, 0x014D..0x014F, kept at
// the unit's +0x1C80), writes 0x010C as the record's item and makes a uWp0c for every one of them (re5_layout.h kLauncherRound).
// Records are compared by their record id and the gun is made again as 0x0125.
#include <cstdint>

namespace rmre5::launcher_record {

inline constexpr std::uint32_t kRecord = 0x010C;
inline constexpr std::uint32_t kExplosive = 0x0125;
inline constexpr bool IsRounds(std::uint32_t id) { return (id >= 0x0125 && id <= 0x0127) || (id >= 0x0139 && id <= 0x013B); }
/// The id an inventory record of this item carries.
inline constexpr std::uint32_t RecordItemId(std::uint32_t id) { return IsRounds(id) ? kRecord : id; }
/// The item to create for a record id.
inline constexpr std::uint32_t MakeItemId(std::uint32_t id) { return id == kRecord ? kExplosive : id; }

}  // namespace rmre5::launcher_record
