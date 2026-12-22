#pragma once

// The named guns' traits on their owner's own gun record online (2026-12-22, card E, "Online: the rest of the run": "more named
// guns"): the Striker's rounds more in its magazine, the Chicago Typewriter's that never runs out. Each PC keeps its own
// player's, from the heartbeat's mask of that player's named guns (netprobe ArenaHud::named, online_gun_looks.h); the kill's
// reload (the Striker's one round) is the host's count, paid as the other kill rounds are (OnlineKillPays).
// online_named_ammo.inc does the writing: the magazine's maximum raised as solo's SyncGunMax raises it, the bonus rounds moved
// in after the game's own reload as solo's DriveGunLevelPerks does, and a gun that never runs out kept full by its count (not
// solo's infinite mark: that is a level byte, which the online inventory's deliveries check unchanged).

#include <algorithm>
#include <cstdint>
#include <map>

#include "online_gun_looks.h"

namespace rmre5::online_named_ammo {

struct Own {
    int magazine = 0;       // rounds more in its magazine (NamedWeaponDef::magazine)
    bool infinite = false;  // it never runs out (NamedWeaponDef::infinite_ammo)
    bool operator==(const Own&) const = default;
};

/// The player's named guns with a trait on their own record, by the record's game item (a named gun is its base gun's item in
/// the grid); the others are left out.
inline std::map<std::uint16_t, Own> OwnOf(const rm::Content& content, std::uint32_t mask) {
    std::map<std::uint16_t, Own> out;
    for (const online_gun_looks::Held& h : online_gun_looks::HeldOf(content, mask)) {
        if (h.named->magazine <= 0 && !h.named->infinite_ammo) continue;
        Own& o = out[h.item];
        o.magazine = std::max(o.magazine, h.named->magazine);
        o.infinite = o.infinite || h.named->infinite_ammo;
    }
    return out;
}

/// The items whose rounds more the player no longer has (their named gun gone, or a mask out of date gave them): each with
/// what it had.
inline std::map<std::uint16_t, Own> Shrunk(const std::map<std::uint16_t, Own>& before, const std::map<std::uint16_t, Own>& now) {
    std::map<std::uint16_t, Own> out;
    for (const auto& [item, own] : before) {
        if (own.magazine <= 0) continue;
        const auto it = now.find(item);
        if (it == now.end() || it->second.magazine < own.magazine) out[item] = own;
    }
    return out;
}

/// The game's own reload filled the magazine to its table's size (`max` less the `bonus`, the maximum SyncGunMax raised): the
/// bonus rounds to move in from the bag (0: not that reload).
inline int BonusAfterReload(int last, int count, int max, int bonus) {
    return bonus > 0 && last >= 0 && count > last && count == max - bonus && count < max ? max - count : 0;
}

/// A gun that never runs out: the rounds that bring its magazine back to full (0 when it is, or for no magazine).
inline int Refill(int count, int max) { return max > 1 && count >= 0 && count < max ? max - count : 0; }

}  // namespace rmre5::online_named_ammo
