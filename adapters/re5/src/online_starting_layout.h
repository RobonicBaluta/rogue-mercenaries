#pragma once

// Builds an initial Rogue loadout from an owner's observed inventory. This is
// a pure proposal: the owner must separately validate and apply it locally.
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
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

// `why`, when given, names the reason of a refusal (for the log), and `whyItem` the starting item it was about (0: none).
// A starting item over its stack's size takes cells of its own after its kept stack, as offline: two green herbs are two
// cells (a herb stacks to one; S.T.A.R.S. Rebecca's kit could not start online, 2026-11-30: `a starting item over its
// stack's size`). A gun never: its count is its magazine.
inline std::optional<Inventory> MakeStartingLayout(const Inventory& current,
                                                   const std::vector<StartingItem>& additions,
                                                   KeepStartingItem keep,
                                                   StartingItemCapacity capacity,
                                                   void* context = nullptr,
                                                   const char** why = nullptr,
                                                   std::uint16_t* whyItem = nullptr) {
    std::uint16_t about = 0;
    const auto refuse = [why, whyItem, &about](const char* reason) -> std::optional<Inventory> {
        if (why) *why = reason;
        if (whyItem) *whyItem = about;
        return std::nullopt;
    };
    if (!keep || !capacity) return refuse("no rules");
    if (additions.size() > kCells) return refuse("more starting items than cells");
    if (!ValidateInventoryShape(current)) return refuse("the grid is not a valid shape");
    Inventory result{};
    std::array<bool, kCells> kept{};  // the cells the old grid keeps (an addition's overflow never counts them as its own)
    bool equippedKept = false;
    for (std::size_t i = 0; i < kCells; ++i) {
        const Cell& cell = current[i];
        if (Empty(cell)) continue;
        if (!cell.item || cell.count > kMaxCount) return refuse("a cell's count is out of range");
        if (keep(context, cell)) {
            result[i] = cell;
            kept[i] = true;
            if (cell.equipped) equippedKept = true;
        } else if (cell.equipped) {
            return refuse("the gun in hand would go"); // never discard or silently switch the held weapon
        }
    }
    if (!equippedKept) return refuse("no gun in hand");
    for (const StartingItem& add : additions) {
        about = add.item;
        if (!add.item || !add.count) return refuse("an empty starting item");
        const std::uint16_t limit = capacity(context, add.item);
        if (!limit || (add.weapon && add.count > limit)) return refuse("a starting item over its stack's size");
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
        // Onto the item's kept stack up to its size (one only: two would be ambiguous), then onto the cells earlier additions
        // made for it, then cells of its own, each up to its size.
        std::size_t keptStack = kCells;
        for (std::size_t i = 0; i < kCells; ++i) {
            if (!kept[i] || result[i].item != add.item) continue;
            if (keptStack != kCells) return refuse("two stacks of one item"); // ambiguous duplicate stack
            keptStack = i;
        }
        unsigned left = add.count;
        const auto fill = [&](Cell& cell) {
            const unsigned room = cell.count < limit ? static_cast<unsigned>(limit - cell.count) : 0u;
            const unsigned put = std::min(room, left);
            cell.count = static_cast<std::uint16_t>(cell.count + put);
            left -= put;
        };
        if (keptStack != kCells) {
            Cell& cell = result[keptStack];
            if (cell.equipped || cell.levels0 || cell.levels1) return refuse("an item adds to a gun's cell");
            fill(cell);
        }
        for (std::size_t i = 0; i < kCells && left; ++i) {
            if (!kept[i] && result[i].item == add.item && !result[i].equipped && !result[i].levels0 && !result[i].levels1) fill(result[i]);
        }
        while (left) {
            std::size_t free = 0;
            while (free < kCells && !Empty(result[free])) ++free;
            if (free == kCells) return refuse("no free cell");
            const auto put = static_cast<std::uint16_t>(std::min<unsigned>(left, limit));
            result[free] = {add.item, put, 0, 0, false};
            left -= put;
        }
    }
    // Where a stack the old grid held goes on in its cell (its native count replaced, not kept) beside new ones of its item, the
    // fullest is that one: the game adds a new stack's rounds to any stack of it with room, so the apply makes one only beside
    // full ones (PlanInventory's AmbiguousStack; 2026-12-20, Leon's Matilda: 30 rounds in the costume's cell, 50 in a new one).
    for (std::size_t i = 0; i < kCells; ++i) {
        if (kept[i] || Empty(result[i]) || current[i].item != result[i].item || (result[i].item >> 8) == 1) continue;
        for (std::size_t j = 0; j < kCells; ++j) {
            if (kept[j] || result[j].item != result[i].item || current[j].item == result[j].item || result[j].count <= result[i].count) continue;
            std::swap(result[i].count, result[j].count);
        }
    }
    about = 0;
    if (!ValidateInventoryShape(result)) return refuse("the result is not a valid shape");
    return result;
}

}  // namespace rmre5::online_inventory
