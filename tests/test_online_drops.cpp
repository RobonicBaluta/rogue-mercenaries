// The ammo a player picks up is ammo for their own guns (online_drops.h, 2026-12-10): online the game drops for the guns its
// copy of the other player holds, their costume's own loadout, so a HUNK RE2R guest (worn in Chris S.T.A.R.S.'s slot) got
// drops for Chris S.T.A.R.S.'s guns all run.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_drops.h"

using rmre5::online_drops::IsAmmo;
using rmre5::online_drops::OwnAmmo;
using rmre5::online_drops::TeamDrop;

namespace {
constexpr std::uint32_t kHandgunAmmo = 0x0201, kMachineGunAmmo = 0x0202, kShells = 0x0203, kMagnumAmmo = 0x0209;
constexpr std::uint32_t kExplosiveRounds = 0x0206, kAcidRounds = 0x0207, kElectricRounds = 0x0210;
// HUNK RE2R's start on 2026-12-09 (the host's "online startup: the starts" line): the MP5 (machine gun ammo), the rocket
// launcher (none) and the Hydra (shells), in grid order.
const std::vector<std::uint32_t> kHunkTakes = {kMachineGunAmmo, kShells};
}  // namespace

TEST_CASE("Ammo none of the player's guns takes becomes ammo for the gun in hand", "[online][drops]") {
    // Chris S.T.A.R.S.'s magnum and handgun ammo, dropped for the guns the host's copy of HUNK held.
    CHECK(OwnAmmo(kMagnumAmmo, kHunkTakes, kMachineGunAmmo) == kMachineGunAmmo);  // the MP5 in hand
    CHECK(OwnAmmo(kMagnumAmmo, kHunkTakes, kShells) == kShells);                  // the Hydra in hand
    CHECK(OwnAmmo(kHandgunAmmo, kHunkTakes, kShells) == kShells);
}

TEST_CASE("With a gun that takes no ammo in hand, the first gun's ammo is given", "[online][drops]") {
    CHECK(OwnAmmo(kMagnumAmmo, kHunkTakes, 0) == kMachineGunAmmo);  // the rocket launcher (or the knife) in hand
    CHECK(OwnAmmo(kMagnumAmmo, {kShells, kMachineGunAmmo}, 0) == kShells);
    // An ammo kind in hand that no gun in the grid takes (a gun just dropped) is not given either.
    CHECK(OwnAmmo(kMagnumAmmo, kHunkTakes, kHandgunAmmo) == kMachineGunAmmo);
}

TEST_CASE("Ammo one of the player's guns takes, anything that is not ammo, and a player without guns keep the game's pick",
          "[online][drops]") {
    CHECK(OwnAmmo(kMachineGunAmmo, kHunkTakes, kShells) == 0);
    CHECK(OwnAmmo(kShells, kHunkTakes, kMachineGunAmmo) == 0);
    CHECK(OwnAmmo(0x0301, kHunkTakes, kMachineGunAmmo) == 0);  // a green herb
    CHECK(OwnAmmo(0x0106, kHunkTakes, kMachineGunAmmo) == 0);  // a hand grenade
    CHECK(OwnAmmo(kMagnumAmmo, {}, 0) == 0);                    // a knife only: nothing to give it as
    CHECK(IsAmmo(kHandgunAmmo));
    CHECK(IsAmmo(kElectricRounds));
    CHECK_FALSE(IsAmmo(0x0113));  // the MP5 itself
}

TEST_CASE("A grenade launcher takes every round it can load", "[online][drops]") {
    const std::vector<std::uint32_t> takes = {kHandgunAmmo, kExplosiveRounds, kAcidRounds, 0x0208, 0x020E, 0x020F, kElectricRounds};
    CHECK(OwnAmmo(kAcidRounds, takes, kExplosiveRounds) == 0);
    CHECK(OwnAmmo(kElectricRounds, takes, kHandgunAmmo) == 0);
    CHECK(OwnAmmo(kShells, takes, kExplosiveRounds) == kExplosiveRounds);
}

// The drops the host's game makes (2026-12-23, MrPatriot's report: "enemies only are able to drop ammo from weapons we have ...
// and by we I mean both players"). On 2026-12-22 the guest held the longbow and the Hydra, the host the MP5 and the P8, and the
// host still picked up rifle rounds (0204) in arena 6.
TEST_CASE("The game's ammo drops are ammo for a gun one of the two players holds", "[online][drops]") {
    constexpr std::uint32_t kRifleAmmo = 0x0204;
    // The host's grid first (the MP5, the P8), then the guest's copy's (the Hydra; the longbow takes none).
    const std::vector<std::uint32_t> takes = {kMachineGunAmmo, kHandgunAmmo, kShells};
    const std::vector<std::uint32_t> gives = takes;
    // Ammo a gun of either player takes is left as the game made it: the host's MP5 rounds stay machine gun ammo, which the
    // guest's own pickup still gives as shells for their Hydra (OwnAmmo).
    CHECK(TeamDrop(kMachineGunAmmo, takes, gives, 0) == 0);
    CHECK(TeamDrop(kShells, takes, gives, 5) == 0);
    CHECK(TeamDrop(kHandgunAmmo, takes, gives, 7) == 0);
    // Rifle rounds and magnum rounds: nobody's. Each gun's ammo in its turn.
    CHECK(TeamDrop(kRifleAmmo, takes, gives, 0) == kMachineGunAmmo);
    CHECK(TeamDrop(kRifleAmmo, takes, gives, 1) == kHandgunAmmo);
    CHECK(TeamDrop(kMagnumAmmo, takes, gives, 2) == kShells);
    CHECK(TeamDrop(kMagnumAmmo, takes, gives, 3) == kMachineGunAmmo);
    // Anything that is not ammo is never asked about.
    CHECK(TeamDrop(0x0301, takes, gives, 0) == 0);
    CHECK(TeamDrop(0x0106, takes, gives, 0) == 0);
}

TEST_CASE("Two guns of one ammo give it once in the turns, and a team without ammo guns keeps the game's drops",
          "[online][drops]") {
    // Both players with a handgun, one with a shotgun: the turns go handgun, shells, handgun, not handgun twice as often.
    const std::vector<std::uint32_t> takes = {kHandgunAmmo, kHandgunAmmo, kShells};
    CHECK(TeamDrop(kMagnumAmmo, takes, takes, 0) == kHandgunAmmo);
    CHECK(TeamDrop(kMagnumAmmo, takes, takes, 1) == kShells);
    CHECK(TeamDrop(kMagnumAmmo, takes, takes, 2) == kHandgunAmmo);
    // Bows and knives only (MrPatriot's longbow before the Hydra): the drops stay as the game made them.
    CHECK(TeamDrop(kMagnumAmmo, {}, {}, 0) == 0);
}

TEST_CASE("A grenade launcher's every round counts as the team's, its loaded one is what drops become", "[online][drops]") {
    const std::vector<std::uint32_t> takes = {kExplosiveRounds, kAcidRounds, 0x0208, 0x020E, 0x020F, kElectricRounds, kShells};
    const std::vector<std::uint32_t> gives = {kAcidRounds, kShells};  // the launcher holds acid rounds
    CHECK(TeamDrop(kElectricRounds, takes, gives, 0) == 0);
    CHECK(TeamDrop(kMagnumAmmo, takes, gives, 0) == kAcidRounds);
    CHECK(TeamDrop(kMagnumAmmo, takes, gives, 1) == kShells);
}

TEST_CASE("the host keeps ammunition that only P3 or P4 can use", "[online][drops]") {
    constexpr std::uint32_t kRifleAmmo = 0x0204;
    const auto guns = [=](int seat, auto& takes, auto& gives) {
        const auto ammo = seat == 3 ? kShells : seat == 2 ? kRifleAmmo : kHandgunAmmo;
        takes.push_back(ammo);
        gives.push_back(ammo);
        return true;
    };
    using rmre5::online_drops::GroupDrop;
    CHECK(GroupDrop(kRifleAmmo, 2, 0, guns) == kHandgunAmmo);
    CHECK(GroupDrop(kRifleAmmo, 3, 0, guns) == 0);
    CHECK(GroupDrop(kShells, 4, 0, guns) == 0);
    CHECK(GroupDrop(kMagnumAmmo, 4, 2, guns) == kShells);
    CHECK(GroupDrop(kMagnumAmmo, 4, 2, [&](int seat, auto& takes, auto& gives) {
        return seat != 2 && guns(seat, takes, gives);
    }) == 0);
}
