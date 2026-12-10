// The ammo a player picks up, given as ammo for their own guns where the game dropped another kind (2026-12-10, the user
// after the 2026-12-09 online sessions: "Hunk was Chris STARS the first stage and the drops continued to be for him the whole
// game").
//
// The game drops ammo for the guns it sees each player of the match carry. Online, each PC's copy of the other player carries
// the costume's own Mercenaries loadout, never the run's guns: on the 2026-12-09 host the guest's HUNK RE2R (a mod worn in
// Chris S.T.A.R.S.'s costume slot 2) read "0202 x150 010C x12 0209 x6 0109 x65 010B x12 0101 x1" in all three arenas while
// he really held the MP5, the Hydra and the rocket launcher, so the drops kept following Chris S.T.A.R.S.'s guns. Josh's
// backup partner made the same drops offline (mod.cpp PartnerAmmoSwap, 2026-11-11). The pickup is where the mod mends it:
// ammo none of the player's guns takes becomes ammo for the gun in hand, else for the first gun that takes any.
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace rmre5::online_drops {

// The game's ammo items are category 2 (0x0201 handgun ammo to 0x0210 electric rounds).
inline bool IsAmmo(std::uint32_t item) { return (item >> 8) == 2; }

// What ammo item `picked` is given as (0: kept as it is). `takes` holds the ammo each of the player's guns takes, in grid
// order (a grenade launcher's every round, nothing for a gun without ammo); `held` is the ammo of the gun in hand (0: none).
// A player with no gun that takes ammo keeps what they pick up, and so does one whose guns take it.
inline std::uint32_t OwnAmmo(std::uint32_t picked, const std::vector<std::uint32_t>& takes, std::uint32_t held) {
    if (!IsAmmo(picked) || takes.empty()) return 0;
    const auto taken = [&takes](std::uint32_t ammo) { return std::find(takes.begin(), takes.end(), ammo) != takes.end(); };
    if (taken(picked)) return 0;
    return held != 0 && taken(held) ? held : takes.front();
}

}  // namespace rmre5::online_drops
