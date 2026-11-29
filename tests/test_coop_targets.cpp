// Enemies leave a fallen co-op player for the one standing (coop_targets.h, 2026-11-29).
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/coop_targets.h"

using namespace rmre5;

TEST_CASE("An enemy after a fallen co-op player goes for the one standing", "[coop]") {
    constexpr std::uintptr_t one = 0x1000, two = 0x2000;
    CHECK(StandingInstead(two, one, false, two, true) == one);   // player 2 fell: its enemies go for player 1
    CHECK(StandingInstead(one, one, true, two, false) == two);
    CHECK(StandingInstead(one, one, false, two, true) == 0);     // its target stands: left as it is
    CHECK(StandingInstead(two, one, true, two, true) == 0);      // both down: nobody to go for
    CHECK(StandingInstead(0, one, false, two, true) == 0);       // no target
    CHECK(StandingInstead(0x3000, one, false, two, true) == 0);  // not a player
    CHECK(StandingInstead(two, one, false, 0, true) == 0);       // one player only
}
