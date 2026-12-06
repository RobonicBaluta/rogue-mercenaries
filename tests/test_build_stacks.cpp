// A run's stack sizes (adapters/re5/src/build_stacks.h; the user, 2026-12-05: "ammo belt perk either doesn't do anything, or it
// doesn't do anything after the first stage"): the size each item gets, always from the game's own slot size (the item
// record's +0xC: handgun rounds 50, not the 30 of its +0x20), so the slots the game makes again at every stage are raised to
// the same size the first arena's were, and higher than the game's.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/build_stacks.h"

using namespace rmre5::buildstacks;

namespace {
const std::vector<std::pair<std::int64_t, int>> kNoMax;
const std::vector<std::pair<std::int64_t, double>> kNoMult;

// The game's own slot size of each ammo (its record's +0xC, read from the game, 2026-12-05) and Ammo Belt's (x1.5).
struct Row {
    std::uint32_t id;
    int game;
    int belt;
};
constexpr Row kTable[] = {
    {0x0201, 50, 75},   {0x0202, 150, 225}, {0x0203, 30, 45}, {0x0204, 30, 45}, {0x0206, 12, 18}, {0x0207, 12, 18},
    {0x0208, 12, 18},   {0x0209, 12, 18},   {0x020E, 12, 18}, {0x020F, 12, 18}, {0x0210, 12, 18},
};
}  // namespace

TEST_CASE("Ammo Belt: every ammo half again as high as the game's own slot, at every stage alike", "[builds]") {
    for (const Row& r : kTable) {
        INFO("item " << r.id);
        CHECK(Wanted(kNoMax, 1.5, kNoMult, r.id, r.game) == r.belt);
        CHECK(Wanted(kNoMax, 1.5, kNoMult, r.id, r.game) > r.game);  // above the game's: a slot is raised
        CHECK(Wanted(kNoMax, 1.0, kNoMult, r.id, r.game) == 0);      // no Ammo Belt: left alone
    }
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0101, 1) == 0);  // a gun: not the build's
    CHECK(Wanted(kNoMax, 1.5, kNoMult, 0x0303, 1) == 0);  // a herb: not ammo
    // Heavy Metal's x3 with Ammo Belt's x1.5 (the build's factor is the product: rm::SkinBuild).
    CHECK(Wanted(kNoMax, 4.5, kNoMult, 0x0202, 150) == 675);
    const std::vector<std::uint32_t> items = Items(kNoMax, 1.5, kNoMult);
    CHECK(items.size() == 11);
    for (const Row& r : kTable) CHECK(std::find(items.begin(), items.end(), r.id) != items.end());
    CHECK(Items(kNoMax, 1.0, kNoMult).empty());
}

TEST_CASE("the game's ammo items: never the dummies, the rocket, the arrow or the rocket launcher's round", "[builds]") {
    for (const std::uint32_t id : {0x0205u, 0x020Au, 0x020Bu, 0x020Cu, 0x020Du, 0x0211u, 0x0200u, 0x0212u}) {
        INFO("item " << id);
        CHECK_FALSE(IsAmmo(id));
        CHECK(Wanted(kNoMax, 1.5, kNoMult, id, 10) == 0);
    }
    // Ammo and recovery items: the game sizes a new slot from the record's +0xC; guns and grenades from the weapon table.
    CHECK(SlotSizeInRecord(0x0201));
    CHECK(SlotSizeInRecord(0x0304));
    CHECK_FALSE(SlotSizeInRecord(0x010A));
    CHECK_FALSE(SlotSizeInRecord(0x0102));
}

TEST_CASE("a fixed size, an item's own factor and the ammo factor: the last that applies counts", "[builds]") {
    const std::vector<std::pair<std::int64_t, int>> bombs{{0x010A, 10}};
    CHECK(Wanted(bombs, 1.0, kNoMult, 0x010A, 5) == 10);  // Safari Chris's bombs: 10, whatever the game's
    CHECK(Wanted(bombs, 1.5, kNoMult, 0x010A, 5) == 10);  // not ammo: the ammo factor leaves it
    const std::vector<std::pair<std::int64_t, int>> rifleMax{{0x0204, 12}};
    CHECK(Wanted(rifleMax, 1.5, kNoMult, 0x0204, 30) == 45);  // ammo: its factor after the fixed size
    const std::vector<std::pair<std::int64_t, double>> rifleMult{{0x0204, 2.0}};
    CHECK(Wanted(kNoMax, 1.0, rifleMult, 0x0204, 30) == 60);  // Sharpshooter's rifle rounds alone (it aimed at 20 before)
    CHECK(Wanted(kNoMax, 1.5, rifleMult, 0x0204, 30) == 90);  // with Ammo Belt
    const std::vector<std::pair<std::int64_t, double>> handgunMult{{0x0201, 2.0}};
    CHECK(Wanted(kNoMax, 1.0, handgunMult, 0x0201, 50) == 100);  // Weapon Expert
    const std::vector<std::uint32_t> items = Items(bombs, 1.5, rifleMult);
    CHECK(items.size() == 12);  // the bombs, the 11 ammo items (the rifle rounds once)
}

// An online start predicts the game's creates (2026-12-05 22:50, S.T.A.R.S. Barry: his 12 magnum rounds laid out as two cells
// of the +0x20's 6, the game's create topped the first up to 12 instead of making the second, the start stopped).
TEST_CASE("a new slot holds what the game's slot builder gives it: +0xC for ammo and herbs, +0x20 for the rest", "[builds]") {
    for (const Row& r : kTable) {
        CHECK(NewSlotSize(r.id, r.game, r.game / 2) == r.game);  // the record's +0xC, never the mod's smaller +0x20
    }
    CHECK(NewSlotSize(0x0209, 12, 6) == 12);  // Barry's magnum rounds: one cell of 12
    CHECK(NewSlotSize(0x0301, 1, 1) == 1);    // a herb stacks to one
    CHECK(NewSlotSize(0x0209, 18, 6) == 18);  // Ammo Belt's raise, written into +0xC, is what a new slot takes
    CHECK(NewSlotSize(0x0106, 99, 4) == 4);   // a grenade (category 1): its size is not the record's +0xC
    CHECK(NewSlotSize(0x0209, 0, 6) == 6);    // no +0xC read: the +0x20
    CHECK(NewSlotSize(0x0209, 0, 0) == 1);    // nothing read: a stack of one
}
