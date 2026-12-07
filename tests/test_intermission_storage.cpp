#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/organize_rows.h"

using namespace rmre5;

TEST_CASE("The organizer keeps the nine cells addressable while storage actions change", "[shop][intermission]") {
    const auto solo = OrganizeRows(-1, 0, true);
    REQUIRE(solo.size() == 11);
    for (int i = 0; i < 9; ++i) {
        CHECK(solo[i].kind == OrganizeRow::Cell);
        CHECK(solo[i].index == i);
    }
    CHECK(solo[9].kind == OrganizeRow::ItemBox);
    CHECK(solo[10].kind == OrganizeRow::Back);

    const auto couch = OrganizeRows(-1, 0, false);
    REQUIRE(couch.size() == 10);
    CHECK(couch.back().kind == OrganizeRow::Back);
    for (const int pick : {8, kStashPick + 53}) {
        const auto rows = OrganizeRows(pick, 54, true);
        REQUIRE(rows.size() == 66);
        CHECK(rows[9].kind == (pick == 8 ? OrganizeRow::ToStorage : OrganizeRow::Take));
        CHECK(rows[10].kind == OrganizeRow::Sell);
        CHECK(rows[64].kind == OrganizeRow::Stash);
        CHECK(rows[64].index == 53);
        CHECK(rows.back().kind == OrganizeRow::Back);
    }
}

TEST_CASE("Removing a shared storage record preserves the other controller's selection", "[shop][intermission]") {
    CHECK(AfterStashRemoval(-1, 1) == -1);
    CHECK(AfterStashRemoval(8, 1) == 8);
    CHECK(AfterStashRemoval(kStashPick, 1) == kStashPick);
    CHECK(AfterStashRemoval(kStashPick + 1, 1) == -1);
    CHECK(AfterStashRemoval(kStashPick + 2, 1) == kStashPick + 1);
}

// A stored item picked in ORGANIZE goes to the cell pressed (the user, 2026-12-07: "select the slot to make it go there").
TEST_CASE("a stored item goes where the player presses", "[organize]") {
    CHECK(StashPutKind(0x0304, 0, false, false, false) == StashPut::Move);       // an empty cell takes it
    CHECK(StashPutKind(0x0305, 0x0306, false, false, false) == StashPut::Combine);  // a green herb on a red one: the mix
    CHECK(StashPutKind(0x0305, 0x0305, false, false, false) == StashPut::Combine);
    CHECK(StashPutKind(0x0201, 0x0102, false, true, false) == StashPut::Load);   // handgun rounds on the M92F
    CHECK(StashPutKind(0x0201, 0x0201, true, false, false) == StashPut::Stack);  // rounds on rounds
    CHECK(StashPutKind(0x0106, 0x0106, false, false, false) == StashPut::Swap);  // the same item that does not stack
    CHECK(StashPutKind(0x0102, 0x0304, false, false, false) == StashPut::Swap);  // anything else trades places
    CHECK(StashPutKind(0x0102, 0x0101, false, false, true) == StashPut::Refuse);  // the knife stays
}

// ORGANIZE combines as the game's item box does (its table at 0x01146A00; the user, 2026-11-28: "I can merge, sell, conveniently?").
TEST_CASE("organize combines herbs by the game's own table", "[organize]") {
    CHECK(CombineResult(0x0305, 0x0305) == 0x0307u);  // green + green
    CHECK(CombineResult(0x0305, 0x0306) == 0x0309u);  // green + red, either way
    CHECK(CombineResult(0x0306, 0x0305) == 0x0309u);
    CHECK(CombineResult(0x0301, 0x0302) == 0x0309u);  // the world's herbs are the same herbs
    CHECK(CombineResult(0x0306, 0x0306) == 0u);       // two reds make nothing
    CHECK(CombineResult(0x0305, 0x0304) == 0u);       // nor a herb and a spray
    CHECK(CombineResult(0x0307, 0x0305) == 0u);       // a mix is final
}
