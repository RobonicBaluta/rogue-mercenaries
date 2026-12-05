// A run's stack sizes (rm::SkinBuild stack_max, ammo_stack_mult, stack_mult: a skin's build with its perks', Ammo Belt's
// x1.5 on every ammo among them) for one item, from the game's own size. mod.cpp ApplyBuildStacks writes it into the item
// table at each arena's start; SyncBuildStackSlots puts it on every slot of the item the player holds, since a slot keeps
// the size it was made with and the game makes the slots again at every stage (the user, 2026-12-05: "ammo belt perk either
// doesn't do anything, or it doesn't do anything after the first stage": only stack_max items had their slots raised, and
// the table, raised at arena 1, was not looked at again).
#pragma once

#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace rmre5::buildstacks {

/// The game's ammo items (category 2, handgun rounds 0x0201 to the flamethrower fuel 0x0211).
inline bool IsAmmo(std::uint32_t id) { return id >= 0x0201 && id <= 0x0211; }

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
        for (std::uint32_t id = 0x0201; id <= 0x0211; ++id) add(id);
    }
    for (const auto& [item, mult] : stack_mult) add(static_cast<std::uint32_t>(item));
    return out;
}

}  // namespace rmre5::buildstacks
