// The online leaderboards' screens (adapters/re5/src/board_menus.h; the plan's step 3 and the user's answers of
// 2026-12-02): LEADERBOARDS' tabs and rows from the service's pages, the player's own row, NAME's keys, and the tab row
// a list gets (the menu's SHOP and LEADERBOARDS).
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/board_menus.h"
#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/intermission_navigation.h"
#include "rm/content.h"
#include "test_support.h"

using namespace rmre5;

namespace {

std::shared_ptr<const rm::Content> Shipped() {
    const rm::ContentLoadResult r = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(r.ok());
    return r.content;
}

rm::leaderboard::Row RowOf(std::int64_t place, std::string player, std::string name, std::int64_t total, int cleared) {
    rm::leaderboard::Row r;
    r.place = place;
    r.player = std::move(player);
    r.name = std::move(name);
    r.character_id = "sheva";
    r.skin_id = "sheva_bsaa";
    r.length_id = "short";
    r.total = total;
    r.arenas_cleared = cleared;
    r.arena_count = 4;
    r.seconds = 2763.0;
    r.kills = 230;
    r.completed = cleared == 4;
    return r;
}

}  // namespace

TEST_CASE("Times read without a colon: minutes and seconds, hours past an hour", "[menu]") {
    CHECK(boardmenus::Clock(0) == "0m 00s");
    CHECK(boardmenus::Clock(245.2) == "4m 05s");
    CHECK(boardmenus::Clock(2763) == "46m 03s");
    CHECK(boardmenus::Clock(3723) == "1h 02m 03s");
    CHECK(boardmenus::Clock(-5) == "0m 00s");
}

TEST_CASE("LEADERBOARDS: a heading a board, loading, not answering, empty or its players by place", "[menu]") {
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    REQUIRE(tabs.size() == 7);
    std::vector<boardmenus::Board> boards(tabs.size());
    boards[0].waiting = true;                 // DAILY: asked
    boards[1].error = "no connection (error 12007)";  // SHORT: no answer
    boards[2].page = rm::leaderboard::Page{};          // LONG: nobody yet
    rm::leaderboard::Page endless;
    endless.entries = 341;
    endless.rows = {RowOf(1, "p1", "BSAA_Ghost", 82410, 9), RowOf(2, "p2", "KijujuRunner", 79955, 8), RowOf(12, "me", "OsoLibertoso", 58630, 6)};
    boards[4].page = endless;                 // ENDLESS: by arenas
    rm::leaderboard::Page shortRuns;
    shortRuns.entries = 1;
    shortRuns.rows = {RowOf(1, "p1", "BSAA_Ghost", 82410, 4)};
    boards[6].page = shortRuns;               // STYLE

    const auto items = boardmenus::BoardItems(*content, tabs, boards, "me", "2026-12-02", metamenus::Same,
                                              [](const std::string&, const std::string&) { return 7; });
    // Each board's heading leads its tab; the tab is its title.
    std::vector<std::string> heads;
    for (const auto& item : items) {
        CHECK(!item.category.empty());
        if (item.key.rfind("lb/", 0) == 0 && item.key.find('/', 3) == std::string::npos) heads.push_back(item.label);
    }
    CHECK(heads == std::vector<std::string>{"DAILY   2 DEC 2026", "SHORT", "LONG", "MARATHON", "ENDLESS", "CO-OP", "STYLE"});
    const auto find = [&](const std::string& key) -> const nativemenu::Item& {
        for (const auto& item : items) {
            if (item.key == key) return item;
        }
        FAIL("no item " << key);
        return items.front();
    };
    CHECK(find("lb/0").detail == "LOADING");
    CHECK(find("lb/1").detail == "NO ANSWER");
    CHECK(find("lb/1").help.find("error 12007") != std::string::npos);
    CHECK(find("lb/1").help.find("Press to try again") != std::string::npos);
    CHECK(find("lb/2").detail == "0 PLAYERS");
    CHECK(find("lb/2/none").label == "NO RUNS YET");
    CHECK(find("lb/4").detail == "341 PLAYERS");
    // Endless ranks by arenas: the row's figure is its arenas, its points in the help.
    const auto& first = find("lb/4/p1");
    CHECK(first.label == "1   BSAA_Ghost");
    CHECK(first.detail == "9 ARENAS");
    CHECK(first.help.find("Sheva Alomar") != std::string::npos);
    CHECK(first.help.find("82,410 points") != std::string::npos);
    CHECK(first.help.find("46m 03s") != std::string::npos);
    CHECK(first.portrait == 7);
    CHECK(first.color == 0u);
    // The player's own row, wherever it is: marked, in gold.
    const auto& mine = find("lb/4/me");
    CHECK(mine.label == "12   OsoLibertoso   YOU");
    CHECK(mine.color != 0u);
    CHECK(mine.help.rfind("Your best here.", 0) == 0);
    // A board by points shows them as its figure.
    CHECK(find("lb/6/p1").detail == "82,410");
    CHECK(find("lb/6/p1").help.find("4 of 4 stages") != std::string::npos);

    // LB and RB go heading to heading.
    nativemenu::Screen screen;
    screen.items = items;
    const int second = intermissionnav::CategoryJump(screen, 0, true);
    REQUIRE(second > 0);
    CHECK(items[static_cast<std::size_t>(second)].key == "lb/1");
    CHECK(items[static_cast<std::size_t>(intermissionnav::CategoryJump(screen, 0, false))].key == "lb/6");
}

TEST_CASE("NAME: DONE only for a name the service takes; DELETE, the letters' case, space and the characters", "[menu]") {
    auto items = boardmenus::NameItems("", false);
    REQUIRE(items.size() == 4 + 26 + 10 + 3);
    CHECK(items[0].key == "name/done");
    CHECK(items[0].locked);   // no name
    CHECK(items[1].key == "name/delete");
    CHECK(items[1].locked);   // nothing to take off
    CHECK(items[2].label == "LETTERS   UPPERCASE");
    CHECK(items[3].key == "name/char/ ");
    CHECK(items[3].locked);   // no space first
    CHECK(items[4].key == "name/char/A");
    CHECK(items[4].label == "A");
    CHECK(items.back().key == "name/char/_");

    items = boardmenus::NameItems("Os", true);
    CHECK_FALSE(items[0].locked);
    CHECK(items[0].help.find("Keep Os as your name") != std::string::npos);
    CHECK_FALSE(items[1].locked);
    CHECK(items[2].label == "LETTERS   lowercase");
    CHECK_FALSE(items[3].locked);
    CHECK(items[4].key == "name/char/a");

    items = boardmenus::NameItems(std::string(24, 'x'), false);
    CHECK_FALSE(items[0].locked);
    for (std::size_t i = 3; i < items.size(); ++i) CHECK(items[i].locked);  // full: no more characters
}

TEST_CASE("A list with tabs gets a tab row above it; a list without keeps its room", "[menu]") {
    for (const bool split : {false, true}) {
        for (int size = 0; size <= 2; ++size) {
            const auto plain = intermissionlayout::Make(split, size, false, 3, false);
            const auto tabbed = intermissionlayout::Make(split, size, false, 3, true);
            CHECK(plain.tabs.Height() == 0.0f);
            CHECK(tabbed.tabs.Height() > 0.0f);
            CHECK(tabbed.tabs.bottom <= tabbed.list.top);
            CHECK(tabbed.list.bottom == plain.list.bottom);
            CHECK(tabbed.listRows >= 1);
            CHECK(tabbed.listRows <= plain.listRows);
            CHECK(tabbed.help.top == plain.help.top);  // the help keeps its place beside the list
        }
    }
}
