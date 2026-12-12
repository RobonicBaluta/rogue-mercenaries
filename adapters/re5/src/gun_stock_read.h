#pragma once

// A gun's numbers as this game holds them (gun_stock.h): its row of the game's level tables, read (any thread: the tables
// are the game's static data; a fault reads as nothing).

#include <cstdint>

#include "engine.h"
#include "gun_stock.h"
#include "memory.h"
#include "re5_layout.h"

namespace rmre5::gunstock {

// `item`: a gun's game item (0x01xx; the grenade launcher's loads are its 0x010C row). False without the tables (another
// build) or for an item that is no gun.
inline bool ReadRaw(std::uint32_t item, Raw& raw) {
    if (!engine::Caps().weaponLevels) return false;
    if ((item >= 0x0125 && item <= 0x0127) || (item >= 0x0139 && item <= 0x013B)) item = 0x010C;
    if ((item & 0xFF00) != 0x0100 || item >= 0x0150) return false;
    const std::uintptr_t row = static_cast<std::uintptr_t>(item & 0xFF) * re5::addr::kWeaponLevelStride;
    for (int i = 0; i < kLevels; ++i) {
        const std::uintptr_t at = row + static_cast<std::uintptr_t>(i) * 4;
        raw.power[static_cast<std::size_t>(i)] = ReadOr<float>(re5::addr::kWeaponPowerLevels + at, 0.0f);
        raw.rounds[static_cast<std::size_t>(i)] = ReadOr<std::int32_t>(re5::addr::kWeaponCapacityLevels + at, 0);
    }
    raw.fire = ReadOr<float>(re5::addr::kWeaponFireLevels + row, 0.0f);
    return true;
}

}  // namespace rmre5::gunstock
