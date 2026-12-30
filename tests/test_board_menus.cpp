// The online leaderboards' screens (adapters/re5/src/board_menus.h; the plan's step 3 and the user's answers of
// 2026-12-02): LEADERBOARDS' tabs and rows from the service's pages, the player's own row, NAME's keys, and the tab row
// a list gets (the menu's SHOP and LEADERBOARDS).
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/board_layout.h"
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
    r.ranked = total;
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

TEST_CASE("LEADERBOARDS: one board at a time, a placeholder while it loads, its rows and the player's place", "[menu]") {
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    REQUIRE(tabs.size() == 11);  // DAILY, ONLINE, DAILY FOR TWO, SHORT, LONG, MARATHON, ENDLESS, SPLIT SCREEN, STYLE
    std::vector<boardmenus::Board> boards(tabs.size());
    boards[0].waiting = true;                          // DAILY: asked
    boards[3].error = "no connection (error 12007)";   // SHORT: no answer
    boards[4].page = rm::leaderboard::Page{};          // LONG: nobody yet
    rm::leaderboard::Page endless;
    endless.entries = 341;
    endless.rows = {RowOf(1, "p1", "BSAA_Ghost", 82410, 9), RowOf(2, "p2", "KijujuRunner", 79955, 8), RowOf(11, "p11", "Kirk_Pilot", 61230, 6),
                    RowOf(12, "me", "OsoLibertoso", 58630, 6), RowOf(13, "p13", "S.T.A.R.S", 57904, 5)};
    endless.rows[0].verified = true;
    endless.rows[0].hits = 2;
    endless.rows[0].version = "0.3.4h";
    endless.rows[0].arenas = {{1, "Village", false, 21800, 200.0, 61, 0, true}, {2, "Mines", true, 22950, 225.0, 64, 1, true}};
    boards[6].page = endless;                          // ENDLESS

    boardmenus::BoardInputs in;
    in.tabs = &tabs;
    in.boards = &boards;
    in.me = "me";
    in.today = "2026-12-03";
    in.period = rm::leaderboard::Period::Week;
    in.dailyInfo = {"Sheva Alomar, BSAA", "Short, 4 arenas"};
    in.dailyNote = "Resets in 8h 54m";
    const auto parts = boardmenus::BoardScreen(*content, in, metamenus::Same, [](const std::string&, const std::string&) { return 7; });
    REQUIRE(parts.table);
    const auto& t = *parts.table;
    REQUIRE(t.tabs.size() == 11);
    CHECK(t.tabs[9].title == "ONLINE 3P");
    CHECK(t.tabs[10].title == "ONLINE 4P");
    REQUIRE(t.rows.size() == parts.items.size());
    CHECK(t.periods == std::vector<std::string>{"TODAY", "THIS WEEK", "ALL TIME"});
    CHECK(t.period == 1);
    CHECK(t.character == "ALL CHARACTERS");
    // The daily's strip: its day, then its draw; its note.
    CHECK(t.tabs[0].info.front() == "3 DEC 2026");
    CHECK(t.tabs[0].note == "Resets in 8h 54m");
    CHECK(t.tabs[3].info.front().find("Solo runs of") == 0);
    // Loading, not answering and empty boards are one placeholder each.
    const auto find = [&](const std::string& key) -> std::size_t {
        for (std::size_t i = 0; i < parts.items.size(); ++i) {
            if (parts.items[i].key == key) return i;
        }
        FAIL("no item " << key);
        return 0;
    };
    CHECK(t.tabs[0].status == "LOADING");
    CHECK(t.rows[find("lb/0")].entry == false);
    CHECK(t.tabs[3].status == "NO ANSWER");
    CHECK(parts.items[find("lb/3")].help.find("error 12007") != std::string::npos);
    CHECK(parts.items[find("lb/4")].label == "NO RUNS YET");
    CHECK(t.tabs[4].count == "0 PLAYERS THIS WEEK");
    // A board's rows: every column, the Steam mark, the gap before the places far below, the preview.
    CHECK(t.tabs[6].count == "341 PLAYERS THIS WEEK");
    const auto& first = t.rows[find("lb/6/p1")];
    CHECK(first.tab == 6);
    CHECK(first.place == "1");
    CHECK(first.name == "BSAA_Ghost");
    CHECK(first.score == "82,410");
    CHECK(first.asc == "-");  // no Ascension level
    CHECK(first.arenas == "9/4");
    CHECK(first.time == "46m 03s");
    CHECK(first.kills == "230");
    CHECK(first.hits == "2");
    CHECK(first.verified);
    CHECK_FALSE(first.gapBefore);
    CHECK(first.sub == "1st this week, Steam linked");
    REQUIRE(first.bars.size() == 2);
    CHECK(first.bars[1].label == "Mines");
    CHECK(first.bars[1].boss);
    bool boss = false, version = false;
    for (const auto& stat : first.stats) {
        if (stat.label == "BOSS") boss = stat.value == "Mines, beaten";
        if (stat.label == "VERSION") version = stat.value == "0.3.4h";
    }
    CHECK(boss);
    CHECK(version);
    CHECK(parts.items[find("lb/6/p1")].portrait == 7);
    CHECK(parts.items[find("lb/6/p1")].category == "ENDLESS");
    CHECK(t.rows[find("lb/6/p2")].hits == "-");     // board_page's rows: no hits
    CHECK(t.rows[find("lb/6/p11")].gapBefore);       // places 3 to 10 are not on the page
    CHECK_FALSE(t.rows[find("lb/6/me")].gapBefore);
    CHECK(t.rows[find("lb/6/me")].mine);
    CHECK(t.canJump);
    // The player's own place: its ordinal, top percent, the points to the next one up.
    CHECK(t.tabs[6].youTitle == "YOU, 12TH");
    CHECK(t.tabs[6].youSub == "top 4 percent");
    CHECK(t.tabs[6].youLine == "58,630 points, 2,600 points behind 11th.");
    CHECK(t.tabs[4].youTitle == "YOU");  // on no board yet
    CHECK(t.tabs[4].youSub == "not on this board this week");
    CHECK(t.tabs[0].youTitle.empty());   // still loading
    // R3's row and the tab of a key.
    CHECK(boardmenus::MineIndex(parts.items, 6, "me") == static_cast<int>(find("lb/6/me")));
    CHECK(boardmenus::MineIndex(parts.items, 4, "me") == -1);
    CHECK(boardmenus::TabOfKey("lb/6/me") == 6);
    CHECK(boardmenus::TabOfKey("lb/12") == 12);
    CHECK(boardmenus::TabOfKey("run/me") == -1);

    // LB and RB go board to board: a tab's rows share its title.
    nativemenu::Screen screen;
    screen.items = parts.items;
    const int second = intermissionnav::CategoryJump(screen, 0, true);
    REQUIRE(second > 0);
    CHECK(parts.items[static_cast<std::size_t>(second)].key == "lb/1");  // ONLINE, loading
    CHECK(parts.items[static_cast<std::size_t>(intermissionnav::CategoryJump(screen, 0, false))].key == "lb/10");
    // A placeholder that loads keeps the cursor on its board, and so does a row gone from a new period's page.
    CHECK(intermissionnav::RestoreCursor(screen, 0, "lb/6") == static_cast<int>(find("lb/6/p1")));
    CHECK(intermissionnav::RestoreCursor(screen, 0, "lb/6/gone") == static_cast<int>(find("lb/6/p1")));
    CHECK(intermissionnav::RestoreCursor(screen, 3, "lb/4/gone") == static_cast<int>(find("lb/4")));
}

TEST_CASE("LEADERBOARDS' Enhanced Movement chips: ALL, WITHOUT EM, WITH EM; ALL's rows tagged EM, a side's not", "[menu][emlimits]") {
    // The Enhanced Movement in runs workshop (2026-12-23): "A board of their own: BOARDS gets a WITH EM / WITHOUT EM filter, and
    // each side ranks on its own" (its mock's chips ALL / WITHOUT EM / WITH EM).
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    std::vector<boardmenus::Board> boards(tabs.size());
    rm::leaderboard::Page page;
    page.entries = 2;
    auto withEm = RowOf(1, "p1", "Dodger", 90000, 4);
    withEm.em = true;
    page.rows = {withEm, RowOf(2, "me", "Plain", 80000, 4)};
    boards[1].page = page;
    boards[2].page = rm::leaderboard::Page{};  // nobody yet
    boardmenus::BoardInputs in;
    in.tabs = &tabs;
    in.boards = &boards;
    in.me = "me";
    in.today = "2026-12-24";
    in.period = rm::leaderboard::Period::All;
    const auto rowOf = [](const boardmenus::BoardScreenParts& parts, const std::string& key) -> const nativemenu::BoardTable::Row* {
        for (std::size_t i = 0; i < parts.items.size(); ++i) {
            if (parts.items[i].key == key) return &parts.table->rows[i];
        }
        return nullptr;
    };
    // ALL (the default): the chips, the first on; the run with Enhanced Movement tagged, its preview says so.
    {
        const auto parts = boardmenus::BoardScreen(*content, in);
        REQUIRE(parts.table);
        CHECK(parts.table->emSides == std::vector<std::string>{"ALL", "WITHOUT EM", "WITH EM"});
        CHECK(parts.table->emSide == 0);
        const auto* dodger = rowOf(parts, "lb/1/p1");
        const auto* plain = rowOf(parts, "lb/1/me");
        REQUIRE(dodger != nullptr);
        REQUIRE(plain != nullptr);
        CHECK(dodger->em);
        CHECK_FALSE(plain->em);
        bool said = false;
        for (const auto& stat : dodger->stats) said = said || stat.label == "WITH EM";
        CHECK(said);
        for (const auto& stat : plain->stats) CHECK(stat.label != "WITH EM");
    }
    // WITH EM: its chip on; every row is that side's, no tag; an empty board says no one posted one with it.
    {
        in.em = rm::leaderboard::EmSide::With;
        const auto parts = boardmenus::BoardScreen(*content, in);
        REQUIRE(parts.table);
        CHECK(parts.table->emSide == 2);
        const auto* dodger = rowOf(parts, "lb/1/p1");
        REQUIRE(dodger != nullptr);
        CHECK_FALSE(dodger->em);
        bool said = false;
        for (const auto& stat : dodger->stats) said = said || stat.label == "WITH EM";
        CHECK(said);  // the preview still says it
        bool empty = false;
        for (const auto& item : parts.items) {
            if (item.key == "lb/2") empty = item.label == "NO RUNS YET" && item.help.find("Enhanced Movement") != std::string::npos;
        }
        CHECK(empty);
    }
    {
        in.em = rm::leaderboard::EmSide::Without;
        const auto parts = boardmenus::BoardScreen(*content, in);
        REQUIRE(parts.table);
        CHECK(parts.table->emSide == 1);
        for (const auto& item : parts.items) {
            if (item.key == "lb/2") CHECK(item.help.find("Enhanced Movement") == std::string::npos);
        }
    }
}

TEST_CASE("Ascension on the boards: the ASC column, the raised score, the level in the preview and the run card", "[menu]") {
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    std::vector<boardmenus::Board> boards(tabs.size());
    rm::leaderboard::Page page;
    page.entries = 2;
    auto climber = RowOf(1, "p1", "Climber", 544870, 4);
    climber.ascension = 7;
    climber.ranked = 926279;
    page.rows = {climber, RowOf(2, "me", "Plain", 900000, 4)};
    boards[1].page = page;
    boardmenus::BoardInputs in;
    in.tabs = &tabs;
    in.boards = &boards;
    in.me = "me";
    in.today = "2026-12-08";
    in.period = rm::leaderboard::Period::All;
    const auto parts = boardmenus::BoardScreen(*content, in);
    REQUIRE(parts.table);
    const nativemenu::BoardTable::Row* top = nullptr;
    for (std::size_t i = 0; i < parts.items.size(); ++i) {
        if (parts.items[i].key == "lb/1/p1") top = &parts.table->rows[i];
    }
    REQUIRE(top != nullptr);
    CHECK(top->asc == "7");
    CHECK(top->score == "926,279");
    bool shown = false;
    for (const auto& stat : top->stats) shown = shown || (stat.label == "ASCENSION 7" && stat.value == "544,870 raised to 926,279");
    CHECK(shown);
    // The player's own line chases the raised score.
    CHECK(parts.table->tabs[1].youLine == "900,000 points, 26,279 points behind 1st.");
    // The run card: its raised score and its level.
    boardmenus::RunCardInputs card;
    card.tab = &tabs[1];
    card.page = &page;
    card.me = "me";
    card.period = rm::leaderboard::Period::All;
    const auto runs = boardmenus::RunCards(*content, card);
    REQUIRE(runs.runs->size() == 2);
    const auto& totals = runs.runs->front().totals;
    REQUIRE(totals.size() >= 2);
    CHECK(totals[0].value == "926,279");
    CHECK(totals[1].label == "ASCENSION 7");
    CHECK(runs.runs->front().summary.find("26,279 points behind") == 0);
    // The table's columns: PLACE, then ASC, then PLAYER.
    const auto b = boardlayout::MakeBoard(intermissionlayout::Make(false, 0, false, 3, true));
    CHECK(b.columns[boardlayout::kAsc].left > b.columns[boardlayout::kPlace].right);
    CHECK(b.columns[boardlayout::kPlayer].left > b.columns[boardlayout::kAsc].right);
}

TEST_CASE("A run opened: every arena beside the player's best, perks, totals and the line against it", "[menu]") {
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    rm::leaderboard::Page page;
    page.entries = 341;
    page.rows = {RowOf(1, "p1", "BSAA_Ghost", 82410, 4), RowOf(12, "me", "OsoLibertoso", 58630, 4)};
    page.rows[0].run = 23;
    page.rows[0].perks = {"field_medic", "no_such_perk"};
    page.rows[0].posted = "2 Dec, 10.41 UTC";
    page.rows[0].hits = 2;
    page.rows[0].arenas = {{1, "Village", false, 21800, 200.0, 61, 0, true}, {2, "The Mines", true, 22950, 225.0, 64, 1, true}};
    page.rows[1].run = 40;
    page.rows[1].arenas = {{1, "Village", false, 15900, 210.0, 50, 2, true}, {2, "The Mines", true, 16800, 230.0, 55, 3, true}};
    boardmenus::RunCardInputs in;
    in.tab = &tabs[3];  // SHORT
    in.page = &page;
    in.me = "me";
    in.today = "2026-12-03";
    in.period = rm::leaderboard::Period::All;
    in.report = [](std::int64_t run) { return run == 23 ? std::string("Press Y again to report this run.") : std::string(); };
    const auto parts = boardmenus::RunCards(*content, in, metamenus::Same, [](const std::string&, const std::string&) { return 3; });
    REQUIRE(parts.items.size() == 2);
    REQUIRE(parts.runs->size() == 2);
    CHECK(parts.items[0].key == "run/p1");
    CHECK(parts.items[0].category == "run/p1");  // LB and RB step run to run
    const auto& card = (*parts.runs)[0];
    CHECK(card.name == "BSAA_GHOST");
    CHECK(card.place == "1ST OF 341");
    CHECK(card.board == "SHORT, ALL TIME");
    CHECK(card.character == "SHEVA ALOMAR");
    CHECK(card.portrait == 3);
    REQUIRE(card.perks.size() == 2);
    CHECK_FALSE(card.perks[0].slot.empty());
    CHECK(card.perks[1].name == "no_such_perk");
    CHECK(card.hasBest);
    REQUIRE(card.arenas.size() == 2);
    CHECK(card.arenas[1].map == "The Mines");
    CHECK(card.arenas[1].boss);
    CHECK(card.arenas[1].points == "22,950");
    CHECK(card.arenas[1].you == "16,800");
    CHECK(card.arenas[1].diff == "-6,150");  // the player's side: behind by that much
    CHECK(card.arenas[1].ahead);
    CHECK(card.arenas[1].bar == 1.0f);
    CHECK(card.summary == "23,780 points behind, most of it in The Mines (6,150).");
    CHECK(card.best == "Your best: 58,630, 12th");
    CHECK(card.report == "Press Y again to report this run.");
    CHECK(card.counter == "1 OF 2");
    bool posted = false;
    for (const auto& total : card.totals) posted = posted || (total.label == "POSTED" && total.value == "2 Dec, 10.41 UTC");
    CHECK(posted);
    // The player's own run: no best beside it, nothing to report.
    const auto& own = (*parts.runs)[1];
    CHECK(own.mine);
    CHECK_FALSE(own.hasBest);
    CHECK(own.arenas[0].you.empty());
    CHECK(own.summary == "Your best on this board.");
    CHECK(own.report.empty());
    // X hides the best: the column goes, the card still knows there is one.
    in.hideBest = true;
    const auto hidden = boardmenus::RunCards(*content, in);
    CHECK((*hidden.runs)[0].hasBest);
    CHECK((*hidden.runs)[0].arenas[0].you.empty());
    // The daily's card names its day.
    in.tab = &tabs[0];
    in.period = rm::leaderboard::Period::Today;
    CHECK((*boardmenus::RunCards(*content, in).runs)[0].board == "DAILY, 3 DEC 2026");
}

TEST_CASE("NAME: a keyboard grid, its actions, the Steam name and the rule", "[menu]") {
    auto parts = boardmenus::NameScreen("", false, "OsoLibertoso", "12", "58,630");
    REQUIRE(parts.keys);
    CHECK(parts.keys->keys == 40);
    CHECK(parts.keys->columns == 10);
    REQUIRE(parts.items.size() == 44);
    CHECK(parts.items[0].key == "name/char/Q");
    CHECK(parts.items[9].key == "name/char/P");
    CHECK(parts.items[19].key == "name/char/.");
    CHECK(parts.items[29].key == "name/char/ ");
    CHECK(parts.items[29].label == "SPACE");
    CHECK(parts.items[29].locked);  // no space first
    CHECK(parts.items[39].key == "name/char/0");
    CHECK(parts.items[40].key == "name/case");
    CHECK(parts.items[40].label == "ABC");
    CHECK(parts.items[41].key == "name/delete");
    CHECK(parts.items[41].locked);  // nothing to take off
    CHECK(parts.items[42].key == "name/steam");
    CHECK_FALSE(parts.items[42].locked);
    CHECK(parts.items[43].key == "name/done");
    CHECK(parts.items[43].locked);  // no name
    CHECK_FALSE(parts.keys->valid);
    CHECK(parts.keys->count == "0 / 24");
    CHECK(parts.keys->steam == "OsoLibertoso");
    CHECK(parts.keys->place == "12");

    parts = boardmenus::NameScreen("Os", true, "");
    CHECK(parts.items[0].key == "name/char/q");
    CHECK(parts.items[40].label == "abc");
    CHECK_FALSE(parts.items[41].locked);
    CHECK(parts.items[42].locked);  // no Steam name
    CHECK_FALSE(parts.items[43].locked);
    CHECK(parts.keys->valid);
    // A Steam name the boards can't show is not offered.
    CHECK(boardmenus::NameScreen("Os", false, "\xD0\x9E\xD1\x81\xD0\xBE").items[42].locked);
    CHECK(boardmenus::NameFromSteam("  Oso   Libertoso ") == "Oso Libertoso");
    CHECK(boardmenus::NameFromSteam("x").empty());

    parts = boardmenus::NameScreen(std::string(24, 'x'), false, "");
    for (int i = 0; i < 40; ++i) CHECK(parts.items[static_cast<std::size_t>(i)].locked);  // full
    CHECK(parts.keys->count == "24 / 24");
}

TEST_CASE("NAME's keys: the D-pad four ways, down onto the actions and back up", "[menu]") {
    using boardlayout::StepKeys;
    // 40 keys in rows of 10, then 4 actions.
    CHECK(StepKeys(0, 40, 44, 10, 1, 0) == 1);
    CHECK(StepKeys(9, 40, 44, 10, 1, 0) == 9);    // no wrap
    CHECK(StepKeys(10, 40, 44, 10, -1, 0) == 10);
    CHECK(StepKeys(5, 40, 44, 10, 0, 1) == 15);
    CHECK(StepKeys(5, 40, 44, 10, 0, -1) == 5);
    CHECK(StepKeys(31, 40, 44, 10, 0, 1) == 40);  // the last row's first columns: the first action
    CHECK(StepKeys(39, 40, 44, 10, 0, 1) == 43);  // its last: the last action
    CHECK(StepKeys(36, 40, 44, 10, 0, 1) == 42);
    CHECK(StepKeys(40, 40, 44, 10, 1, 0) == 41);
    CHECK(StepKeys(43, 40, 44, 10, 1, 0) == 43);
    CHECK(StepKeys(43, 40, 44, 10, 0, -1) == 38);  // up over the action's middle
    CHECK(StepKeys(40, 40, 44, 10, 0, -1) == 31);
    CHECK(StepKeys(41, 40, 44, 10, 0, 1) == 41);
}

TEST_CASE("The board's table keeps the cursor in sight inside its tab", "[menu]") {
    using boardlayout::FirstRow;
    CHECK(FirstRow(0, 0, 0, 5) == 0);
    CHECK(FirstRow(0, 12, 0, 20) == 2);    // the cursor below the window: it scrolls
    CHECK(FirstRow(5, 3, 0, 20) == 3);     // above: it scrolls back
    CHECK(FirstRow(0, 25, 20, 40) == 20);  // another tab: its own rows
    CHECK(FirstRow(30, 39, 20, 40) == 29); // never past the tab's last row
    const auto panel = intermissionlayout::Make(false, 0, false, 3, true);
    const auto b = boardlayout::MakeBoard(panel);
    CHECK(b.Row(boardlayout::kTableRows - 1).bottom <= b.table.bottom + 0.5f);
    CHECK(b.preview.left >= b.table.right);
    CHECK(b.you.top >= b.preview.bottom);
    CHECK(b.tabs.bottom <= b.filters.top);
    const auto k = boardlayout::MakeKeys(panel, 10, 40, 4);
    CHECK(k.Key(39).bottom <= k.actions.top);
    CHECK(k.Action(3).right <= k.actions.right + 0.5f);
    CHECK(k.Key(0).Contains(k.Key(0).left + 1.0f, k.Key(0).top + 1.0f));
}

TEST_CASE("The first time: the Steam name offered, or the name made for the player", "[menu]") {
    auto w = boardmenus::WelcomeScreen("OsoLibertoso", "MERCENARY_4F2A");
    REQUIRE(w.items.size() == 3);
    CHECK(w.items[0].key == "welcome/keep");
    CHECK(w.items[0].detail == "see the boards");
    CHECK(w.items[1].key == "welcome/choose");
    CHECK(w.items[2].key == "welcome/off");
    CHECK(w.card->name == "OsoLibertoso");
    CHECK(w.card->from == "YOUR STEAM NAME");
    w = boardmenus::WelcomeScreen("\xD0\x9E\xD1\x81\xD0\xBE", "MERCENARY_4F2A");
    CHECK(w.card->name == "MERCENARY_4F2A");
    CHECK(w.card->lines.back().find("MERCENARY_4F2A") != std::string::npos);
    w = boardmenus::WelcomeScreen("", "MERCENARY_4F2A");
    CHECK(w.card->from == "A NAME MADE FOR YOU");
}

TEST_CASE("After a run: its place, up from before, a new best, the places around it and the gap", "[menu]") {
    const auto content = Shipped();
    const auto tabs = rm::leaderboard::Tabs(content->economy());
    rm::leaderboard::Page page;
    page.entries = 341;
    page.rows = {RowOf(1, "p1", "BSAA_Ghost", 82410, 4),  RowOf(2, "p2", "Kijuju", 80000, 4), RowOf(3, "p3", "Plaga", 79000, 4),
                 RowOf(10, "p10", "Wesker_Fan", 61980, 4), RowOf(11, "p11", "Kirk_Pilot", 61230, 4), RowOf(12, "me", "OsoLibertoso", 58630, 4),
                 RowOf(13, "p13", "S.T.A.R.S", 57904, 4)};
    page.rows[5].run_id = "run_0090";
    const auto l = boardmenus::LandingOf(tabs[0], page, "me", rm::leaderboard::Period::Today, 19, "run_0090");
    REQUIRE(l.has_value());
    CHECK(l->title == "SENT TO THE DAILY BOARD");
    CHECK(l->place == "12TH");
    CHECK(l->of == "of 341 today");
    CHECK(l->chips == std::vector<std::string>{"UP FROM 19TH", "NEW BEST", "TOP 4 PERCENT"});
    REQUIRE(l->nearby.size() == 4);
    CHECK(l->nearby[0].place == "10");
    CHECK(l->nearby[2].mine);
    CHECK(l->line == "2,600 points to 11th.");
    // Not a best this time: the old one stands.
    const auto stands = boardmenus::LandingOf(tabs[0], page, "me", rm::leaderboard::Period::Today, 12, "run_0091");
    REQUIRE(stands.has_value());
    CHECK(stands->chips.front() == "YOUR BEST STANDS");
    // First time on the board.
    const auto fresh = boardmenus::LandingOf(tabs[0], page, "me", rm::leaderboard::Period::Today, 0, "run_0090");
    CHECK(fresh->chips.front() == "NEW ON THE BOARD");
    CHECK_FALSE(boardmenus::LandingOf(tabs[0], page, "nobody", rm::leaderboard::Period::Today, 0, "").has_value());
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
