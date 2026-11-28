#pragma once

#include <cstdint>
#include <optional>

namespace rmre5::online_inventory {

// The native equip routine (0x00C4D480) can set the previous weapon's flag
// to 2 when it draws the new gun. The game's equipped lookup compares to 1.
inline std::optional<bool> DecodeNativeEquipped(std::int32_t flag) {
    if (flag < 0 || flag > 2) return std::nullopt;
    return flag == 1;
}

}  // namespace rmre5::online_inventory
