#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/boss_holds.h"

using namespace rmre5;

TEST_CASE("U-8 lets go of a fallen player once its kill has played", "[bosses]") {
    const HeldKill* u8 = FindHeldKill("uEm43", "cEm43ActCatchKill");
    REQUIRE(u8 != nullptr);
    CHECK(std::string_view(u8->after) == "cEm43ActWait");

    // The kill still plays: it keeps holding, even with the victim at 0.
    CHECK_FALSE(HeldKillEnds(*u8, 3.0, 0));
    // The victim is down and the kill has played: it fights on (the 2026-11-28 run held 95 s).
    CHECK(HeldKillEnds(*u8, 6.0, 0));
    CHECK(HeldKillEnds(*u8, 7.5, -20));
    // A victim still standing is not let go of early, and one that cannot be read waits for the longest hold.
    CHECK_FALSE(HeldKillEnds(*u8, 8.0, 500));
    CHECK_FALSE(HeldKillEnds(*u8, 8.0, std::nullopt));
    CHECK(HeldKillEnds(*u8, kHeldKillLongest, 500));
    CHECK(HeldKillEnds(*u8, kHeldKillLongest, std::nullopt));
}

TEST_CASE("Only the held kills are treated as held kills", "[bosses]") {
    CHECK(FindHeldKill("uEm43", "cEm43ActCatch") == nullptr);       // the grab itself (a held grenade may still answer it)
    CHECK(FindHeldKill("uEm43", "cEm43ActWait") == nullptr);
    CHECK(FindHeldKill("uEm40", "cEm43ActCatchKill") == nullptr);   // another class
    CHECK(FindHeldKill("uEm40", "cEm40ActNearCatchOk") == nullptr); // the Uroboros' hold is released elsewhere
}
