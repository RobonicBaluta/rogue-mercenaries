// A run's stack sizes (adapters/re5/src/build_stacks.h; the user, 2026-12-05: "ammo belt perk either doesn't do anything, or it
// doesn't do anything after the first stage"): the size each item gets, always from the game's own size, so the slots the game
// makes again at every stage are raised to the same size the first arena's were.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/build_stacks.h"

using namespace rmre5::buildstacks;

namespace {
const std::vector<std::pair<std::int64_t, int>> kNoMax;
const std::vector<std::pair<std::int64_t, double>> kNoMult;
}  // namespace

TEST_CASE("Ammo Belt: every ammo half again as high, from the game's own size, at every stage alike", "[builds]") {
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0201, 30) == 45);   // handgun rounds
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0211, 100) == 150);  // the last ammo item
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0101, 1) == 0);     // a gun: not the build's
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0303, 5) == 0);     // a herb: not ammo
    // From the game's own 30, never from the table's 45 the first arena left: the same 45 at every stage.
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0201, 30) == Wanted(kNoMax, 1.5, kNoMult, 0x0201, 30));
    CHECK(Wanted(kNoMax, 1.0, kNoMult, 0x0201, 30) == 0);    // no Ammo Belt: left alone
    // Heavy Metal's x3 with Ammo Belt's x1.5 (the build's factor is the product: rm::SkinBuild).
    CHECK(Wanted(kNoMax, 4.5, kNoMult, 0x0202, 100) == 450);
    const std::vector<std::uint32_t> items = Items(kNoMax, 1.5, kNoMult);
    CHECK(items.size() == 17);
    CHECK(std::find(items.begin(), items.end(), 0x0201u) != items.end());
    CHECK(std::find(items.begin(), items.end(), 0x0211u) != items.end());
    CHECK(Items(kNoMax, 1.0, kNoMult).empty());
}

TEST_CASE("a fixed size, an item's own factor and the ammo factor: the last that applies counts", "[builds]") {
    const std::vector<std::pair<std::int64_t, int>> bombs{{0x0106, 10}};
    CHECK(Wanted(bombs, 1.0, kNoMult, 0x0106, 5) == 10);    // Safari Chris's bombs: 10, whatever the game's
    CHECK(Wanted(bombs, 1.5, kNoMult, 0x0106, 5) == 10);    // not ammo: the ammo factor leaves it
    const std::vector<std::pair<std::int64_t, int>> rifleMax{{0x0204, 12}};
    CHECK(Wanted(rifleMax, 1.5, kNoMult, 0x0204, 10) == 15);  // ammo: its factor after the fixed size
    const std::vector<std::pair<std::int64_t, double>> rifleMult{{0x0204, 2.0}};
    CHECK(Wanted(kNoMax, 1.0, rifleMult, 0x0204, 10) == 20);  // Sharpshooter's rifle rounds alone
    CHECK(Wanted(kNoMax, 1.5, rifleMult, 0x0204, 10) == 30);  // with Ammo Belt
    const std::vector<std::uint32_t> items = Items(bombs, 1.5, rifleMult);
    CHECK(items.size() == 18);  // the bombs, the 17 ammo items (the rifle rounds once)
}
