#pragma once

#include <cstdint>

namespace rmre5 {

inline const char* EquipmentIcon(std::uint32_t id) {
    switch (id) {
        case 0x0106: return "grenade";
        case 0x0107: return "fire";
        case 0x0108: return "flash";
        case 0x010A: return "mine";
        case 0x0304: return "medkit";
        case 0x0301:
        case 0x0302:
        case 0x0305:
        case 0x0306:
        case 0x0307:
        case 0x0309: return "herb";
        default: return (id >> 8) == 2 ? "ammo" : "";
    }
}

// Any item by its kind (the game's category, id >> 8), so none is left without one: 1 a grenade or bomb (the guns have
// their own), 2 ammo, 3 a recovery item, 4 a treasure, 6 a key item.
inline const char* CategoryIcon(std::uint32_t id) {
    switch (id >> 8) {
        case 1: return "grenade";
        case 2: return "ammo";
        case 3: return "heal";
        case 4: return "trophy";
        case 6: return "key";
        default: return "badge";
    }
}

}  // namespace rmre5
