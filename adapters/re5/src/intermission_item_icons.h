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
        case 0x0309: return "herb";
        default: return (id >> 8) == 2 ? "ammo" : "";
    }
}

}  // namespace rmre5
