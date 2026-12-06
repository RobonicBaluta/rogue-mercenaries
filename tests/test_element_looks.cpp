// How an enemy shows an element's status (adapters/re5/src/element_looks.h; the Discord report "Poison Element Bug",
// 2026-12-04: "half of the time they don't even get the green color").
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/element_looks.h"

using namespace rmre5::elementlook;

TEST_CASE("the plain Majini takes a status tint: its models have more than 128 materials", "[elements]") {
    // Each model's material count, from its MOD header in the game's archives.
    CHECK(Tintable(136));  // em1000, the plain Majini (uEm10)
    CHECK(Tintable(149));  // em1000_low
    CHECK(Tintable(147));  // em1001 (uEm1d)
    CHECK(Tintable(76));   // em1400 (uEm14), the most of any other enemy
    CHECK(Tintable(22));   // em1100 (uEm11)
    CHECK(Tintable(16));   // em3000 (uEm30)
}

TEST_CASE("a misread material count takes no tint", "[elements]") {
    CHECK_FALSE(Tintable(0));
    CHECK_FALSE(Tintable(-1));
    CHECK_FALSE(Tintable(kMaxMaterials + 1));
    CHECK_FALSE(Tintable(0x7FFFFFFF));
}
