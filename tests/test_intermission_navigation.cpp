#include <catch_amalgamated.hpp>

#include <cmath>
#include <vector>

#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/menu_control_hints.h"

using namespace rmre5;

TEST_CASE("Action hints use the observed device and invalidate bindings after a remap", "[menu][shop]") {
    using namespace menucontrols;
    Hints hints;
    hints.UpdateMasks(1, 2);
    hints.Press(Device::Pad, true, "B");
    hints.Press(Device::Pad, false, "A");
    CHECK(hints.Legend(true, "Back") == "B  Select      A  Back");
    hints.Press(Device::Keyboard, true, "Space");
    CHECK(hints.Legend(true, "") == "Space  Select");
    hints.device = Device::Mouse;
    CHECK(hints.Legend(false, "Cancel") == "Right click  Cancel");
    hints.UpdateMasks(2, 1);
    hints.device = Device::Pad;
    CHECK(hints.Legend(true, "") == "Confirm to select");
    CHECK(hints.Legend(false, "").empty());
}

TEST_CASE("Every Rogue phase shares the published text size, visible rows and pointer targets", "[menu][shop]") {
    using namespace nativemenu;
    using namespace matchui;
    Screen screen;
    CHECK(screen.panel == Panel::Menu);
    screen.owner = "P2";
    screen.portrait = 3;
    for (int i = 0; i < 18; ++i) {
        Item item;
        item.key = std::to_string(i);
        item.label = "Row " + item.key;
        item.help = "Details " + item.key;
        item.portrait = i;
        screen.items.push_back(item);
    }
    for (Panel panel : {Panel::Menu, Panel::Results, Panel::Reward, Panel::Route, Panel::Inventory, Panel::Shop, Panel::Waiting}) {
        screen.panel = panel;
        screen.grid = panel == Panel::Inventory ? 9 : 0;
        for (const bool split : {true, false}) {
            for (int size : {0, 1, 2}) {
                int offset = 0;
                const auto view = MenuView(screen, 15, offset, split, size);
                CHECK(view.panel == panel);
                CHECK(view.owner == "P2");
                CHECK(view.help == "Details 15");
                CHECK(view.portrait == 15);
                CHECK(view.textSize == size);
                const auto layout = intermissionlayout::Make(split, size, screen.grid != 0);
                for (const auto& row : view.rows) {
                    const auto box = layout.Row(row.cell ? row.index : row.index - offset, row.cell);
                    const float x = (box.left + box.right) * 0.5f, y = (box.top + box.bottom) * 0.5f;
                    CHECK(MenuHit(view, screen, x, y) == row.index);
                    CHECK(row.selected == (row.index == 15));
                }
            }
        }
    }
    Screen waiting;
    waiting.panel = Panel::Waiting;
    waiting.empty_help = "Waiting for your partner's vote.";
    int offset = 12;
    const auto empty = MenuView(waiting, 9, offset, false, 2);
    CHECK(empty.rows.empty());
    CHECK(empty.help == waiting.empty_help);
    CHECK(MenuHit(empty, 640, 360) == -1);
}

TEST_CASE("An offer retains focus across refreshes and a stale click cannot buy its replacement", "[shop]") {
    nativemenu::Screen shop;
    auto offer = [](const char* key) {
        nativemenu::Item item;
        item.label = "Handgun ammo";
        item.key = key;
        return item;
    };
    shop.items = {offer("stock/0"), offer("stock/1"), offer("stock/2")};
    shop.items.erase(shop.items.begin());
    CHECK(intermissionnav::RestoreCursor(shop, 2, "stock/2") == 1);
    CHECK_FALSE(intermissionnav::FocusReplaced(shop, 1, "stock/2"));
    CHECK(intermissionnav::FocusReplaced(shop, 0, "stock/0"));
    CHECK_FALSE(intermissionnav::FocusReplaced(shop, 0, ""));
    CHECK_FALSE(intermissionnav::SameRow(shop, 1, "stock/1", "Handgun ammo"));
    CHECK(intermissionnav::SameRow(shop, 0, "stock/1", "Handgun ammo"));
    CHECK(intermissionnav::RestoreCursor(shop, 2, "sold-out") == 1);
    shop.items.clear();
    CHECK(intermissionnav::RestoreCursor(shop, 2, "stock/2") == 0);
    CHECK(intermissionnav::FocusReplaced(shop, 0, "stock/2"));
    CHECK_FALSE(intermissionnav::SameRow(shop, 0, "stock/2", "Handgun ammo"));
}

TEST_CASE("The grid and the scrolled action list can be navigated in either viewport", "[shop]") {
    using intermissionnav::Direction;
    constexpr int grid = 9, count = 22;
    for (bool split : {false, true}) {
        for (int size : {0, 1, 2}) {
            const auto layout = intermissionlayout::Make(split, size, true);
            REQUIRE(layout.listRows > 0);
            const int offset = intermissionnav::FirstListed(grid, count - 1, grid, count, layout.listRows);
            CHECK(offset + layout.listRows == count);
            CHECK(intermissionnav::FirstListed(offset, 2, grid, count, layout.listRows) == offset);
            CHECK(intermissionnav::FirstListed(offset, 0, grid, grid, layout.listRows) == grid);
            for (int i = 0; i < grid; ++i) {
                CHECK(intermissionnav::Step(i, count, grid, offset, layout, Direction::Left) == (i % 3 == 0 ? i : i - 1));
                const int right = intermissionnav::Step(i, count, grid, offset, layout, Direction::Right);
                if (i % 3 != 2) CHECK(right == i + 1);
                else {
                    REQUIRE(right >= offset);
                    REQUIRE(right < count);
                    const int left = intermissionnav::Step(right, count, grid, offset, layout, Direction::Left);
                    CHECK(left < grid);
                    CHECK(left % 3 == 2);
                }
            }
            CHECK(intermissionnav::Step(4, count, grid, offset, layout, Direction::Up) == 1);
            CHECK(intermissionnav::Step(4, count, grid, offset, layout, Direction::Down) == 7);
            CHECK(intermissionnav::Step(8, grid, grid, grid, layout, Direction::Right) == 8);
            CHECK(intermissionnav::Step(count - 1, count, grid, offset, layout, Direction::Down) == count - 1);
            CHECK(intermissionnav::Step(count - 1, count, grid, offset, layout, Direction::Up) == count - 2);
        }
    }
}

// Map pictures (2026-11-29, the user: "add icon for each map instead of the text only"): a map's row carries its stage,
// and the cursor row's stage (else the screen's) goes above the help.
TEST_CASE("A map row carries its stage picture to the panel", "[menu]") {
    nativemenu::Screen screen;
    nativemenu::Item arena{"ARENA   SHIP DECK", "The host's starting arena.", false, 0, "flag"};
    arena.stage = 6;
    screen.items.push_back(arena);
    screen.items.push_back(nativemenu::Item{"READY", "Press when set.", false, 0, "crosshair"});
    int offset = 0;
    auto view = matchui::MenuView(screen, 0, offset, false, 1);
    REQUIRE(view.rows.size() == 2);
    CHECK(view.rows[0].stage == 6);
    CHECK(view.rows[1].stage == -1);
    CHECK(view.stage == 6);
    view = matchui::MenuView(screen, 1, offset, false, 1);
    CHECK(view.stage == -1);
    screen.stage = 1;
    view = matchui::MenuView(screen, 1, offset, false, 1);
    CHECK(view.stage == 1);
}

// The character select rework (the user's design, 2026-11-30, the canvas "Character Select Rework").
TEST_CASE("Portrait tiles fit the panel at every MENU TEXT size: bigger tiles, fewer columns", "[menu]") {
    float lastTile = 0.0f;
    int lastColumns = 1000;
    for (int size = 0; size <= 2; ++size) {
        INFO("MENU TEXT " << size);
        const auto base = intermissionlayout::Make(false, size, false);
        const auto g = intermissionlayout::MakePortraitGrid(base, size, 15, false);
        CHECK(g.tile > lastTile);
        CHECK(g.columns < lastColumns);
        CHECK(g.columns >= 5);
        CHECK(g.rows >= 2);
        lastTile = g.tile;
        lastColumns = g.columns;
        CHECK(g.strip.bottom <= base.footer.top);
        for (int first = 0; first <= std::max(0, g.TotalRows() - g.rows); ++first) {
            for (int i = 0; i < 15; ++i) {
                const auto t = g.Tile(i, first);
                const int row = i / g.columns - first;
                CHECK((t.Width() > 0.0f) == (row >= 0 && row < g.rows));
                if (t.Width() <= 0.0f) continue;
                CHECK(t.left >= base.panel.left);
                CHECK(t.right <= base.panel.right);
                CHECK(t.top - 4.0f >= base.header.bottom);  // the cursor's tile stands 4 higher
                CHECK(g.Name(t).bottom <= g.strip.top);
            }
        }
    }
    // A screen of one skin: its tile in the middle.
    const auto base = intermissionlayout::Make(false, 0, false);
    const auto one = intermissionlayout::MakePortraitGrid(base, 0, 1, false);
    const auto t = one.Tile(0, 0);
    CHECK(std::fabs((t.left + t.right) * 0.5f - (one.area.left + one.area.right) * 0.5f) < 0.5f);
}

TEST_CASE("The portrait cursor goes four ways along the tiles and its row always shows", "[menu]") {
    using intermissionnav::Direction;
    using intermissionnav::PortraitStep;
    CHECK(PortraitStep(0, 15, 9, Direction::Left) == 0);
    CHECK(PortraitStep(9, 15, 9, Direction::Left) == 8);  // on past the row's start
    CHECK(PortraitStep(8, 15, 9, Direction::Right) == 9);
    CHECK(PortraitStep(14, 15, 9, Direction::Right) == 14);
    CHECK(PortraitStep(3, 15, 9, Direction::Down) == 12);
    CHECK(PortraitStep(7, 15, 9, Direction::Down) == 14);  // over the shorter last row: its last tile
    CHECK(PortraitStep(12, 15, 9, Direction::Down) == 12);
    CHECK(PortraitStep(12, 15, 9, Direction::Up) == 3);
    CHECK(PortraitStep(2, 15, 9, Direction::Up) == 2);
    CHECK(PortraitStep(0, 0, 9, Direction::Down) == 0);
    const auto base = intermissionlayout::Make(false, 2, false);
    const auto g = intermissionlayout::MakePortraitGrid(base, 2, 15, false);
    REQUIRE(g.TotalRows() > g.rows);
    int first = 0;
    for (int cursor = 0; cursor < 15; ++cursor) {
        first = intermissionlayout::PortraitFirstRow(first, cursor, g);
        CHECK(g.Tile(cursor, first).Width() > 0.0f);
    }
    CHECK(first > 0);
    for (int cursor = 14; cursor >= 0; --cursor) {
        first = intermissionlayout::PortraitFirstRow(first, cursor, g);
        CHECK(g.Tile(cursor, first).Width() > 0.0f);
    }
    CHECK(first == 0);
}

TEST_CASE("A portrait screen's view holds every tile, and the pointer picks a tile or its name", "[menu]") {
    nativemenu::Screen screen;
    screen.header = "CHARACTERS";
    screen.portraits = true;
    for (int i = 0; i < 15; ++i) {
        nativemenu::Item item;
        item.label = "C" + std::to_string(i);
        item.key = "c" + std::to_string(i);
        item.portrait = i;
        item.help = "NAME\nLine";
        if (i == 4) item.badge = "MOD";
        screen.items.push_back(item);
    }
    int offset = 0;
    const auto view = matchui::MenuView(screen, 14, offset, false, 2);
    CHECK(view.portraits);
    REQUIRE(view.rows.size() == 15);
    CHECK(view.rows[14].selected);
    CHECK(view.rows[3].portrait == 3);
    CHECK(view.rows[4].badge == "MOD");
    CHECK(view.help == "NAME\nLine");
    const auto g = intermissionlayout::MakePortraitGrid(intermissionlayout::Make(false, 2, false), 2, 15, false);
    CHECK(view.firstListed == intermissionlayout::PortraitFirstRow(0, 14, g));
    CHECK(offset == view.firstListed);
    const auto t = g.Tile(14, view.firstListed);
    REQUIRE(t.Width() > 0.0f);
    CHECK(matchui::MenuHit(view, screen, (t.left + t.right) * 0.5f, (t.top + t.bottom) * 0.5f) == 14);
    const auto name = g.Name(t);
    CHECK(matchui::MenuHit(view, screen, (name.left + name.right) * 0.5f, (name.top + name.bottom) * 0.5f) == 14);
    CHECK(g.Tile(0, view.firstListed).Width() == 0.0f);  // scrolled out: no pointer target
    CHECK(matchui::MenuHit(view, screen, g.strip.left + 40.0f, g.strip.top + 20.0f) == -1);
}

TEST_CASE("A skin picked closes SKINS and CHARACTERS; from PERKS just SKINS; a new screen starts on the one worn", "[menu]") {
    using nativemenu::ScreenId;
    struct L {
        ScreenId id;
    };
    using intermissionnav::KeepAfterBackPast;
    CHECK(KeepAfterBackPast(std::vector<L>{{ScreenId::Main}, {ScreenId::Characters}, {ScreenId::Skins}}, ScreenId::Characters) == 1);
    CHECK(KeepAfterBackPast(std::vector<L>{{ScreenId::Main}, {ScreenId::Perks}, {ScreenId::Skins}}, ScreenId::Characters) == 2);
    CHECK(KeepAfterBackPast(std::vector<L>{{ScreenId::OnlineLobby}, {ScreenId::Characters}, {ScreenId::Skins}}, ScreenId::Characters) == 1);
    CHECK(KeepAfterBackPast(std::vector<L>{{ScreenId::Main}, {ScreenId::Characters}, {ScreenId::Skins}, {ScreenId::ModSetup}},
                            ScreenId::Characters) == 1);
    CHECK(KeepAfterBackPast(std::vector<L>{{ScreenId::Skins}}, ScreenId::Characters) == 1);  // the host leaves instead

    // Outcome::BackTo (the run map's B back to the shop, 2026-12-22): the shop under the map, or the map giving way to it.
    using intermissionnav::ApplyBackTo;
    using intermissionnav::KeepAfterBackTo;
    CHECK(KeepAfterBackTo(std::vector<L>{{ScreenId::MatchResults}, {ScreenId::MatchShop}, {ScreenId::MatchRoute}}, ScreenId::MatchShop) == 2);
    CHECK(KeepAfterBackTo(std::vector<L>{{ScreenId::MatchRoute}}, ScreenId::MatchShop) == 0);
    std::vector<L> fromShop{{ScreenId::MatchResults}, {ScreenId::MatchShop}, {ScreenId::MatchRoute}};
    REQUIRE(ApplyBackTo(fromShop, ScreenId::MatchShop));
    REQUIRE(fromShop.size() == 2);
    CHECK(fromShop.back().id == ScreenId::MatchShop);
    std::vector<L> resumed{{ScreenId::MatchRoute}};  // a resumed run's map alone
    REQUIRE(ApplyBackTo(resumed, ScreenId::MatchShop));
    REQUIRE(resumed.size() == 1);
    CHECK(resumed.back().id == ScreenId::MatchShop);
    std::vector<L> none;
    CHECK_FALSE(ApplyBackTo(none, ScreenId::MatchShop));
    nativemenu::Screen screen;
    for (const char* key : {"chris_bsaa", "chris_safari", "chris_stars"}) {
        nativemenu::Item item;
        item.key = key;
        screen.items.push_back(item);
    }
    CHECK(intermissionnav::FocusIndex(screen) == -1);
    screen.focus = "chris_stars";
    CHECK(intermissionnav::FocusIndex(screen) == 2);
    screen.focus = "jill_bsaa";
    CHECK(intermissionnav::FocusIndex(screen) == -1);
}

TEST_CASE("A press after a stop ends its reveal over the route's map, not a closed refine card's turn", "[menu][stops]") {
    // The user, 2026-12-18: "if there's a "?" that doesn't get you to any location you don't get to choose in the map and you
    // get the first option, specially bad when you have to choose boss". A refine taken earlier in the run left its card
    // (closed) on the screens between arenas; the press that ended the stop's result chose the first road under it.
    using intermissionnav::PressTarget;
    nativemenu::Screen route;
    route.refineReveal.id = 0x11;  // the refine's card: closed, the panel no longer draws it
    route.stopReveal.id = 0x23;    // the stop's result over the map
    CHECK(PressTarget(route, 0x23) == 0x23u);  // the panel draws the reveal: the press ends it
    CHECK(PressTarget(route, 0x11) == 0x11u);  // the card still open, drawn over the reveal: it takes the press first
    CHECK(PressTarget(route, 0) == 0u);        // nothing playing: the press chooses a road
    CHECK(PressTarget(route, 0x99) == 0u);     // the screen before's animation, marked a moment ago: not this screen's
    // Each animation a screen can carry.
    nativemenu::Screen other;
    other.runEnd.id = 1;
    other.stageClear.id = 2;
    other.roulette.id = 3;
    for (const std::uint32_t id : {1u, 2u, 3u}) CHECK(PressTarget(other, id) == id);
    CHECK(PressTarget(nativemenu::Screen{}, 0x23) == 0u);  // a screen with none: a stale mark ends nothing
}
