// The ammo a player picks up is ammo for their own guns (online_drops.h, 2026-12-10): online the game drops for the guns its
// copy of the other player holds, their costume's own loadout, so a HUNK RE2R guest (worn in Chris S.T.A.R.S.'s slot) got
// drops for Chris S.T.A.R.S.'s guns all run.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_drops.h"

using rmre5::online_drops::IsAmmo;
using rmre5::online_drops::OwnAmmo;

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
