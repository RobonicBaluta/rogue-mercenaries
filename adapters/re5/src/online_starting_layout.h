#pragma once

// Builds an initial Rogue loadout from an owner's observed inventory. This is
// a pure proposal: the owner must separately validate and apply it locally.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "online_inventory_plan.h"

namespace rmre5::online_inventory {

struct StartingItem { std::uint16_t item = 0; std::uint16_t count = 0; };
using KeepStartingItem = bool (*)(void*, const Cell&);
using StartingItemCapacity = std::uint16_t (*)(void*, std::uint16_t);

// RE5's native Hydra table on the supported build. Power 11 = 550,
// reload 1 = 0.9, capacity 6 = 10, range 2 = 15. Other stats have no upgrades.
inline constexpr Cell kMaxHydra{0x0119, 10, 0x0601000B, 0x02000000, false};
inline constexpr std::uint16_t kHydraShells = 0x0203;

inline int MissingHydraReserve(const Inventory& grid) {
    int held = 0;
    for (const auto& cell : grid) if (cell.item == kHydraShells) held += cell.count;
    return std::max(0, static_cast<int>(kMaxHydra.count) - held);
}

inline std::optional<Inventory> MakeStartingLayout(const Inventory& current,
                                                   const std::vector<StartingItem>& additions,
                                                   KeepStartingItem keep,
                                                   StartingItemCapacity capacity,
                                                   void* context = nullptr) {
    if (!keep || !capacity || additions.size() > kCells || !ValidateInventoryShape(current)) return std::nullopt;
    Inventory result{};
    bool equippedKept = false;
    for (std::size_t i = 0; i < kCells; ++i) {
        const Cell& cell = current[i];
        if (Empty(cell)) continue;
        if (!cell.item || cell.count > kMaxCount) return std::nullopt;
        if (keep(context, cell)) {
            result[i] = cell;
            if (cell.equipped) equippedKept = true;
        } else if (cell.equipped) {
            return std::nullopt; // never discard or silently switch the held weapon
        }
    }
    if (!equippedKept) return std::nullopt;
    for (const StartingItem& add : additions) {
        if (!add.item || !add.count) return std::nullopt;
        const std::uint16_t limit = capacity(context, add.item);
        if (!limit || add.count > limit) return std::nullopt;
        std::size_t existing = kCells;
        for (std::size_t i = 0; i < kCells; ++i) {
            if (result[i].item != add.item) continue;
            if (existing != kCells) return std::nullopt; // ambiguous duplicate stack
            existing = i;
        }
        if (existing != kCells) {
            Cell& cell = result[existing];
            if (cell.equipped || cell.levels0 || cell.levels1 ||
                static_cast<unsigned>(cell.count) + add.count > limit) return std::nullopt;
            cell.count = static_cast<std::uint16_t>(cell.count + add.count);
            continue;
        }
        std::size_t free = 0;
        while (free < kCells && !Empty(result[free])) ++free;
        if (free == kCells) return std::nullopt;
        result[free] = {add.item, add.count, 0, 0, false};
    }
    if (!ValidateInventoryShape(result)) return std::nullopt;
    return result;
}

}  // namespace rmre5::online_inventory
