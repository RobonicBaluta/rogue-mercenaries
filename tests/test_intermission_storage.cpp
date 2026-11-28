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
