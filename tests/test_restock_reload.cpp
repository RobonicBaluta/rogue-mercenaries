// A restocking gun that came back empty (restock_reload.h): the rocket launcher fired as the arena ended is loaded again at
// the next arena's start (a tester, Discord 1581428613440475198: "Used rocket at end of last match, next match 0 rockets").
#include <catch_amalgamated.hpp>

#include <vector>

#include "../adapters/re5/src/restock_reload.h"

using namespace rmre5;

TEST_CASE("an empty restocking gun carried into the next arena is loaded again in place", "[restock]") {
    // Their arena 4: the launcher in the grid at 0 (its rocket killed arena 3's last enemy).
    CHECK(RestockEmptyRecord({0}) == 0);
    // Two empty records (an extra rocket's launcher too): the first one, once.
    CHECK(RestockEmptyRecord({0, 0}) == 0);
}

TEST_CASE("a loaded or missing restocking gun is not loaded again", "[restock]") {
    CHECK(RestockEmptyRecord({}) == -1);      // none held: the restock gives a new one
    CHECK(RestockEmptyRecord({1}) == -1);     // the arena's rocket is there
    CHECK(RestockEmptyRecord({0, 1}) == -1);  // a loaded one beside an empty one: one rocket an arena, not two
    CHECK(RestockEmptyRecord({1, 0}) == -1);
}
