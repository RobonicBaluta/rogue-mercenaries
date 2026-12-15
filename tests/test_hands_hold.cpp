// The hold of the gun in the hands (hands_hold.h): IcedCovfefe's report, 2026-12-14 ("Certain characters would hold their
// handguns as if they were another weapons").
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/hands_hold.h"

using namespace rmre5::handshold;

namespace {
constexpr std::uintptr_t kBowHold = 0x1000;     // pl01wp0f, Tribal Sheva's longbow
constexpr std::uintptr_t kPistolHold = 0x2000;  // pl01wp02, the M92F
}  // namespace

TEST_CASE("a pistol made at the start takes its own hold once its unit has one", "[hands]") {
    // Assignment Ada: the M92F is made and takes the hands in one tick; the slot still holds the longbow's list.
    Look look{true, true, 0, kBowHold, 0.0};
    CHECK(Next(look) == Step::Wait);
    look.waited = 0.2;
    look.gunList = kPistolHold;
    CHECK(Next(look) == Step::Put);
    look.handsList = kPistolHold;
    CHECK(Next(look) == Step::Done);
}

TEST_CASE("a gun the costume already had is held right at once", "[hands]") {
    // Degeneration Claire: BSAA Sheva's own M92F takes the hands from the VZ61; the game's change put its list itself.
    CHECK(Next({true, true, kPistolHold, kPistolHold, 0.0}) == Step::Done);
}

TEST_CASE("the hold is left alone once the hands hold something else", "[hands]") {
    // The knife drawn, or another gun: the game's own change set that hold, never the pistol's over it.
    CHECK(Next({true, false, kPistolHold, kBowHold, 0.1}) == Step::Drop);
    // Another match, or the player gone: its list is never written.
    CHECK(Next({false, true, kPistolHold, kBowHold, 0.1}) == Step::Drop);
    CHECK(Next({false, true, 0, kBowHold, 60.0}) == Step::Drop);
}

TEST_CASE("a gun with no hold for this body is given up", "[hands]") {
    // The longbow on Chris's body: its archive has Sheva's motions alone.
    CHECK(Next({true, true, 0, kPistolHold, kGiveUpSeconds}) == Step::Wait);
    CHECK(Next({true, true, 0, kPistolHold, kGiveUpSeconds + 0.1}) == Step::GiveUp);
}

TEST_CASE("each body has its own slot of the gun's motions", "[hands]") {
    CHECK(GunSlotFor(0) == 1);  // Chris's, +0xA8C
    CHECK(GunSlotFor(1) == 2);  // Sheva's, +0xA90
}
