// The game's map on the Marshlands (stage_map_guard.h): a map that would follow a unit the stage has not got becomes the
// plain map once it has set itself up; every other map stays as the game set it up.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/stage_map_guard.h"

using namespace rmre5::stagemap;

TEST_CASE("stage map: a map following a missing unit becomes the plain map", "[stage_map]") {
    // s200 in a run: mode 1, nothing found to follow (the 00A8A580 crash on opening it).
    const auto fixed = SafeMode(kStateAtWork, kModeFollowsUnit, 0);
    REQUIRE(fixed.has_value());
    CHECK(*fixed == kModePlain);
    // s200 in the story: a unit to follow (any address), the map keeps following it.
    CHECK_FALSE(SafeMode(kStateAtWork, kModeFollowsUnit, 0x12345678).has_value());
    // Still setting itself up: mode 1 is written before the unit is looked for, so it is left alone.
    CHECK_FALSE(SafeMode(0, kModeFollowsUnit, 0).has_value());
    // Every other stage: mode 0 has no unit to follow; s204's mode 2 reads story flags.
    CHECK_FALSE(SafeMode(kStateAtWork, kModePlain, 0).has_value());
    CHECK_FALSE(SafeMode(kStateAtWork, 2, 0).has_value());
    // The fields the map's work (0x00A16E20, 0x00A16000) reads.
    CHECK(kState == 0x14);
    CHECK(kMode == 0x19B4);
    CHECK(kFollowed == 0x19BC);
}
