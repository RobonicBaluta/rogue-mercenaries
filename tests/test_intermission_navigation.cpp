#include <catch_amalgamated.hpp>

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
