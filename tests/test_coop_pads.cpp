// Whose pad is whose in split screen (adapters/re5/src/coop_pads.h). A tester, 2026-12-04: "now, with the new update, when
// we play splitscreen we have to take our turns to shop and upgrade our stuff": the mod saw no XInput pad on their PC, never
// knew player 2's, and fell back to one screen in turns without a word, while the game's lobby had player 2 on pad 0.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/coop_pads.h"

using namespace rmre5::cooppads;

TEST_CASE("player 2's pad: seen joining, else the game's lobby record, else the last connected", "[run]") {
    const bool none[4] = {false, false, false, false};
    const bool two[4] = {true, true, false, false};
    // The tester's PC: no pad seen, none seen connected, the game's lobby "+658=0".
    CHECK(PlayerTwoPad(-1, 0, none) == 0);
    // Seen joining wins over everything.
    CHECK(PlayerTwoPad(2, 0, two) == 2);
    // The game's record wins over a guess from the connected pads.
    CHECK(PlayerTwoPad(-1, 0, two) == 0);
    // No record (out of range): the last connected; nothing at all: none.
    CHECK(PlayerTwoPad(-1, -1, two) == 1);
    CHECK(PlayerTwoPad(-1, 7, two) == 1);
    CHECK(PlayerTwoPad(-1, -1, none) == -1);
}

TEST_CASE("the game's lobby record says whose pad is whose", "[run]") {
    const bool zero[4] = {true, false, false, false};
    const bool none[4] = {false, false, false, false};
    const bool two[4] = {true, true, false, false};
    // The user's friend on the controller as player 1, the user on the keyboard as player 2 (their logs: "+654=0 +658=1").
    auto p = FromGameRecord(0, 1, zero);
    REQUIRE(p);
    CHECK(p->one == 0);
    CHECK(p->two == 1);
    CHECK(p->keyboard_seat == 1);
    // The tester's: the keyboard player 1, player 2 on pad 0 ("+654=1 +658=0").
    p = FromGameRecord(1, 0, zero);
    REQUIRE(p);
    CHECK(p->one == -1);
    CHECK(p->two == 0);
    CHECK(p->keyboard_seat == 0);
    // Two controllers: both as the game has them, the keyboard not known.
    p = FromGameRecord(1, 0, two);
    REQUIRE(p);
    CHECK(p->one == 1);
    CHECK(p->two == 0);
    CHECK(p->keyboard_seat == -1);
    // No controller the mod can see: the game's indexes as they are.
    p = FromGameRecord(0, 1, none);
    REQUIRE(p);
    CHECK(p->one == 0);
    CHECK(p->two == 1);
    CHECK(p->keyboard_seat == -1);
    // Not a record: out of range or the same index twice.
    CHECK_FALSE(FromGameRecord(-1, 0, zero));
    CHECK_FALSE(FromGameRecord(0, 4, zero));
    CHECK_FALSE(FromGameRecord(1, 1, zero));
}

TEST_CASE("one screen in turns always says why", "[run]") {
    CHECK(std::string(WhyOneScreen(true, true, 0, 2)).empty());   // a screen each
    CHECK(std::string(WhyOneScreen(true, false, -1, 1)).empty()); // solo: nothing to explain
    CHECK(std::string(WhyOneScreen(true, true, -1, 2)) == "player 2's pad is not known");
    CHECK(std::string(WhyOneScreen(true, true, -2, 2)).find("signatures") != std::string::npos);
    CHECK(std::string(WhyOneScreen(false, true, 0, 2)).find("overlay") != std::string::npos);
}
