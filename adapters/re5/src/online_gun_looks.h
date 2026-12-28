#pragma once

// What your partner sees of you, the looks (desk online-2, the Online: Next Moves workshop's o-looks, 2026-12-20: "...and
// your gun looks on their screen when they have the pack").
//
// A named gun online (Red9, Broken Butterfly, Killer7, Blacktail, Longshot, Thunderclap: core/rewards NamedWorksOnline) is
// its base gun's item in the grid; its look is its weapon mod's model (NamedWeaponDef::mod), and only the host's run knows
// which seat holds which (rm::RunState::weapons, one list a seat; the guest's PC keeps no copy). So the host's heartbeat
// carries each seat's named guns as a mask over weapons.json's "named" list (the file is in the handshake's content hash: the
// same list on both PCs), and each PC dresses both players' guns of those bases in their mods' models when its mods folder
// has them (mod.cpp DriveOnlineGunLooks, the unique-beside-its-base archives of UpdateModRedirects), the base gun's look
// otherwise. An online seat never holds two guns of one base (RunController: "never a base it holds"), so the base gun's
// record in a player's grid is that seat's named gun. No engine here.
#include <cstdint>
#include <string>
#include <vector>

#include "launcher_record.h"
#include "rm/content.h"
#include "rm/weapons.h"

namespace rmre5::online_gun_looks {

inline constexpr std::size_t kMaxNamed = 32;  // the mask's bits

/// A seat's named guns as the heartbeat's mask: bit i for weapons.json's "named" entry i. A named gun past the 32nd is left
/// out (`left` counts them).
inline std::uint32_t Mask(const rm::Content& content, const std::vector<rm::WeaponInstance>& weapons, int* left = nullptr) {
    std::uint32_t mask = 0;
    const auto& named = content.named_weapons();
    for (const rm::WeaponInstance& w : weapons) {
        if (w.named_id.empty()) continue;
        std::size_t i = 0;
        while (i < named.size() && named[i].id != w.named_id) ++i;
        if (i < named.size() && i < kMaxNamed) mask |= 1u << i;
        else if (left) ++*left;
    }
    return mask;
}

/// One named gun a player holds, as the dressing needs it: its entry, its base gun's item and the item its record in the grid
/// carries (the same item, but for the grenade launcher: the Thunderclap's Explosive rounds 0x0125 are filed as the launcher's
/// one record 0x010C, launcher_record.h).
struct Held {
    const rm::NamedWeaponDef* named = nullptr;
    std::uint16_t item = 0;    // its base gun's game item
    std::uint16_t record = 0;  // the item of its record in the grid
    bool operator==(const Held&) const = default;
};

/// The named guns of a mask; bits past the list, and entries whose base gun has no game item, are left out.
inline std::vector<Held> HeldOf(const rm::Content& content, std::uint32_t mask) {
    std::vector<Held> out;
    const auto& named = content.named_weapons();
    for (std::size_t i = 0; i < named.size() && i < kMaxNamed; ++i) {
        if (!(mask & (1u << i))) continue;
        const rm::WeaponBaseDef* base = content.FindWeapon(named[i].base);
        if (base == nullptr || base->game_item <= 0 || base->game_item > 0xFFFF) continue;
        const auto item = static_cast<std::uint16_t>(base->game_item);
        out.push_back(Held{&named[i], item, static_cast<std::uint16_t>(launcher_record::RecordItemId(item))});
    }
    return out;
}

/// The heartbeat's two masks for the log: "red9, longshot" ("none").
inline std::string Names(const rm::Content& content, std::uint32_t mask) {
    std::string s;
    for (const Held& h : HeldOf(content, mask)) s += (s.empty() ? "" : ", ") + h.named->id;
    return s.empty() ? std::string("none") : s;
}

}  // namespace rmre5::online_gun_looks
