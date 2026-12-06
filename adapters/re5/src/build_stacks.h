// A run's stack sizes (rm::SkinBuild stack_max, ammo_stack_mult, stack_mult: a skin's build with its perks', Ammo Belt's
// x1.5 on every ammo among them) for one item, from the game's own size. mod.cpp ApplyBuildStacks writes it into the item
// table at each arena's start; SyncBuildStackSlots puts it on every slot of the item the player holds, since a slot keeps
// the size it was made with and the game makes the slots again at every stage (the user, 2026-12-05: "ammo belt perk either
// doesn't do anything, or it doesn't do anything after the first stage": only stack_max items had their slots raised, and
// the table, raised at arena 1, was not looked at again).
//
// The game's own size of an ammo slot is its record's +0xC (re5_layout.h off::kItemRecordSlotMax: handgun 50, machine gun
// 150, shotgun and rifle 30, magnum and grenade rounds 12), not the +0x20 the mod read before (30, 100, 10, 10, 6): Ammo Belt
// aimed at 45, 150, 15 and 9, never above a slot's own size, so it never changed one (2026-12-05).
#pragma once

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace rmre5::buildstacks {

/// The game's ammo items a player can hold (category 2; the game's item names): handgun 0x0201, machine gun 0x0202,
/// shotgun 0x0203, rifle 0x0204; explosive, acid and nitrogen rounds 0x0206-0x0208, magnum 0x0209; flame, flash and
/// electric rounds 0x020E-0x0210. Left out: 0x0205, 0x020C, 0x020D (dummies), 0x020A (a rocket), 0x020B (an arrow) and
/// 0x0211 (the rocket launcher's round): never in a slot.
inline constexpr std::uint32_t kAmmoItems[] = {0x0201, 0x0202, 0x0203, 0x0204, 0x0206, 0x0207,
                                               0x0208, 0x0209, 0x020E, 0x020F, 0x0210};

inline bool IsAmmo(std::uint32_t id) {
    for (const std::uint32_t a : kAmmoItems) {
        if (a == id) return true;
    }
    return false;
}

/// The size the build gives item `id` whose own size is `original`, or 0 when the build leaves it alone. As the item table is
/// written: a fixed size (stack_max) first, then every ammo times ammo_stack_mult, then an item's own factor (stack_mult,
/// times ammo_stack_mult for ammo); the last that applies counts.
inline int Wanted(const std::vector<std::pair<std::int64_t, int>>& stack_max, double ammo_stack_mult,
                  const std::vector<std::pair<std::int64_t, double>>& stack_mult, std::uint32_t id, int original) {
    int out = 0;
    for (const auto& [item, max] : stack_max) {
        if (static_cast<std::uint32_t>(item) == id && max >= 1) out = max;
    }
    if (ammo_stack_mult > 1.0 && IsAmmo(id)) out = static_cast<int>(std::lround(original * ammo_stack_mult));
    for (const auto& [item, mult] : stack_mult) {
        if (static_cast<std::uint32_t>(item) != id) continue;
        const double factor = mult * (IsAmmo(id) && ammo_stack_mult > 1.0 ? ammo_stack_mult : 1.0);
        out = static_cast<int>(std::lround(original * factor));
    }
    return out >= 1 ? out : 0;
}

/// Every item the build has a size for (its fixed sizes, every ammo when ammo_stack_mult raises it, its own factors).
inline std::vector<std::uint32_t> Items(const std::vector<std::pair<std::int64_t, int>>& stack_max, double ammo_stack_mult,
                                        const std::vector<std::pair<std::int64_t, double>>& stack_mult) {
    std::vector<std::uint32_t> out;
    const auto add = [&out](std::uint32_t id) {
        for (const std::uint32_t k : out) {
            if (k == id) return;
        }
        out.push_back(id);
    };
    for (const auto& [item, max] : stack_max) add(static_cast<std::uint32_t>(item));
    if (ammo_stack_mult > 1.0) {
        for (const std::uint32_t id : kAmmoItems) add(id);
    }
    for (const auto& [item, mult] : stack_mult) add(static_cast<std::uint32_t>(item));
    return out;
}

/// Whether the game sizes a new slot of `id` from its record's +0xC (ammo and recovery items, categories 2 and 3); a
/// category-1 item (a grenade) takes its size from the weapon table, so only the mod's own +0x20 is its build's.
inline bool SlotSizeInRecord(std::uint32_t id) {
    const std::uint32_t category = (id >> 8) & 0xFF;
    return category == 2 || category == 3;
}

/// How many of `id` a slot the game makes now holds: its record's +0xC (`recordSlot`, with a build's raise written into
/// it) where the game reads that, else the mod's +0x20 (`recordStack`). An online start predicts the game's creates with
/// it (2026-12-05 22:50, S.T.A.R.S. Barry online: 12 magnum rounds laid out as two cells of the +0x20's 6, the game's
/// create topped the first up to its 12 instead of making the second, "Host inventory could not be applied").
inline int NewSlotSize(std::uint32_t id, int recordSlot, int recordStack) {
    if (SlotSizeInRecord(id) && recordSlot > 0) return recordSlot;
    return recordStack > 0 ? recordStack : 1;
}

}  // namespace rmre5::buildstacks
