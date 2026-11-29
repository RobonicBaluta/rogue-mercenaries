#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/u8_grenade.h"

using namespace rmre5;

TEST_CASE("The game's own U-8 grenade prompt is Chris's and Sheva's; the mod throws for the rest", "[bosses]") {
    CHECK(GameThrowsU8Grenade("uPl00ChrisCos1"));
    CHECK(GameThrowsU8Grenade("uPl01ShebaNormal"));
    CHECK_FALSE(GameThrowsU8Grenade("uPl02Jill"));
    CHECK_FALSE(GameThrowsU8Grenade("uPl03Wesker"));
    CHECK_FALSE(GameThrowsU8Grenade("uPl05ExcellaNormal"));
    CHECK_FALSE(GameThrowsU8Grenade("uPl07"));
}

TEST_CASE("U-8's mouth is where the game puts its prompt: 4.5 m ahead of bone 3, 3 m lower", "[bosses]") {
    const U8Point bone{100.0f, -10600.0f, -200.0f};
    const U8Point ahead = U8MouthPoint(bone, 0.0f, 1.0f);  // facing +Z
    CHECK(ahead.x == Catch::Approx(100.0f));
    CHECK(ahead.y == Catch::Approx(-10900.0f));
    CHECK(ahead.z == Catch::Approx(250.0f));
    const U8Point side = U8MouthPoint(bone, -1.0f, 0.0f);  // facing -X
    CHECK(side.x == Catch::Approx(-350.0f));
    CHECK(side.z == Catch::Approx(-200.0f));

    // Standing in the shape (2.5 m, with 0.5 m to spare), not beside it, not on another floor.
    CHECK(AtU8Mouth({100.0f, -10900.0f, 250.0f}, ahead));
    CHECK(AtU8Mouth({300.0f, -10850.0f, 300.0f}, ahead));
    CHECK_FALSE(AtU8Mouth({500.0f, -10900.0f, 250.0f}, ahead));
    CHECK_FALSE(AtU8Mouth({100.0f, -10900.0f, -200.0f}, ahead));  // at the bone, not in front of it
    CHECK_FALSE(AtU8Mouth({100.0f, -10400.0f, 250.0f}, ahead));   // 5 m up
}
