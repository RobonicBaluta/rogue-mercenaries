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

// `weapon`: a gun (a supply perk's): its own cell, a fresh one with `count` rounds, never merged into a stack; one the
// grid keeps already (the gun in hand) is not given twice.
struct StartingItem { std::uint16_t item = 0; std::uint16_t count = 0; bool weapon = false; };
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

// `why`, when given, names the reason of a refusal (for the log).
inline std::optional<Inventory> MakeStartingLayout(const Inventory& current,
                                                   const std::vector<StartingItem>& additions,
                                                   KeepStartingItem keep,
                                                   StartingItemCapacity capacity,
                                                   void* context = nullptr,
                                                   const char** why = nullptr) {
    const auto refuse = [why](const char* reason) -> std::optional<Inventory> {
        if (why) *why = reason;
        return std::nullopt;
    };
    if (!keep || !capacity) return refuse("no rules");
    if (additions.size() > kCells) return refuse("more starting items than cells");
    if (!ValidateInventoryShape(current)) return refuse("the grid is not a valid shape");
    Inventory result{};
    bool equippedKept = false;
    for (std::size_t i = 0; i < kCells; ++i) {
        const Cell& cell = current[i];
        if (Empty(cell)) continue;
        if (!cell.item || cell.count > kMaxCount) return refuse("a cell's count is out of range");
        if (keep(context, cell)) {
            result[i] = cell;
            if (cell.equipped) equippedKept = true;
        } else if (cell.equipped) {
            return refuse("the gun in hand would go"); // never discard or silently switch the held weapon
        }
    }
    if (!equippedKept) return refuse("no gun in hand");
    for (const StartingItem& add : additions) {
        if (!add.item || !add.count) return refuse("an empty starting item");
        const std::uint16_t limit = capacity(context, add.item);
        if (!limit || add.count > limit) return refuse("a starting item over its stack's size");
        if (add.weapon) {
            if (std::any_of(result.begin(), result.end(), [&](const Cell& c) { return c.item == add.item; })) continue;
            // A fresh gun: a free cell where the old grid did not hold that gun, so a native one there is cleared and a new
            // record made (an update would keep the native one's tune).
            std::size_t free = 0;
            while (free < kCells && (!Empty(result[free]) || current[free].item == add.item)) ++free;
            if (free == kCells) return refuse("no free cell for a gun");
            result[free] = {add.item, add.count, 0, 0, false};
            continue;
        }
        std::size_t existing = kCells;
        for (std::size_t i = 0; i < kCells; ++i) {
            if (result[i].item != add.item) continue;
            if (existing != kCells) return refuse("two stacks of one item"); // ambiguous duplicate stack
            existing = i;
        }
        if (existing != kCells) {
            Cell& cell = result[existing];
            if (cell.equipped || cell.levels0 || cell.levels1) return refuse("an item adds to a gun's cell");
            if (static_cast<unsigned>(cell.count) + add.count > limit) return refuse("a stack would pass its size");
            cell.count = static_cast<std::uint16_t>(cell.count + add.count);
            continue;
        }
        std::size_t free = 0;
        while (free < kCells && !Empty(result[free])) ++free;
        if (free == kCells) return refuse("no free cell");
        result[free] = {add.item, add.count, 0, 0, false};
    }
    if (!ValidateInventoryShape(result)) return refuse("the result is not a valid shape");
    return result;
}

}  // namespace rmre5::online_inventory
