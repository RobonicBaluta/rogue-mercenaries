// The UI rework to the user's picks (2026-11-29, the canvas "Your picks, refined"): the Xbox button prompts, the Naira
// sign on the wire, the shop's tiles and categories, NEXT ROUTE's run map and the Rogue lobby's cards and action bar.
#include <catch_amalgamated.hpp>

#include <string>
#include <vector>

#include "../adapters/re5/src/intermission_screens.h"
#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/lobby_layout.h"
#include "../adapters/re5/src/naira_glyph.h"
#include "../adapters/re5/src/online_shop_organizer.h"
#include "../adapters/re5/src/run_map_layout.h"
#include "../adapters/re5/src/run_map_view.h"
#include "../adapters/re5/src/ui_prompts.h"
#include "../adapters/re5/src/wire_text.h"
#include "rm/content.h"
#include "rm/economy.h"
#include "test_support.h"

using namespace rmre5;

TEST_CASE("The footer's prompts are the Xbox buttons in a fixed order, A and B swapped with the game's", "[menu]") {
    using namespace prompts;
    Footer f;
    f.choose = "Buy";
    f.back = "Leave";
    f.x = "New stock";
    f.y = "Organize";
    f.tabs = true;
    f.move = Glyph::DPad;
    const auto row = Build(f);
    REQUIRE(row.size() == 6);
    CHECK(row[0] == Prompt{Glyph::LB, Glyph::RB, "Category"});
    CHECK(row[1] == Prompt{Glyph::DPad, Glyph::None, "Move"});
    CHECK(row[2] == Prompt{Glyph::A, Glyph::None, "Buy"});
    CHECK(row[3] == Prompt{Glyph::X, Glyph::None, "New stock"});
    CHECK(row[4] == Prompt{Glyph::Y, Glyph::None, "Organize"});
    CHECK(row[5] == Prompt{Glyph::B, Glyph::None, "Leave"});
    // The game's confirm on B: the glyphs follow it.
    f.confirmIsB = true;
    const auto swapped = Build(f);
    CHECK(swapped[2] == Prompt{Glyph::B, Glyph::None, "Buy"});
    CHECK(swapped[5] == Prompt{Glyph::A, Glyph::None, "Leave"});
    // Nothing to choose on this row, nothing to go back to: no prompt for them.
    Footer bare;
    bare.choose = "";
    CHECK(Build(bare).empty());
    bare.back = "Back";
    CHECK(Build(bare) == std::vector<Prompt>{{Glyph::B, Glyph::None, "Back"}});

    CHECK(ButtonGlyph("X") == Glyph::X);
    CHECK(ButtonGlyph("Y") == Glyph::Y);
    CHECK(ButtonGlyph("LB") == Glyph::LB);
    CHECK(ButtonGlyph("RB") == Glyph::RB);
    CHECK(ButtonGlyph("A") == Glyph::A);
    CHECK(ButtonGlyph("B") == Glyph::B);
    CHECK(ButtonGlyph("A", true) == Glyph::B);
    CHECK(ButtonGlyph("B", true) == Glyph::A);
    CHECK(ButtonGlyph("X", true) == Glyph::X);
    CHECK(ButtonGlyph("") == Glyph::None);
    CHECK(ButtonGlyph("START") == Glyph::Start);  // its own glyph since 2026-12-09 (a keycap before)
    CHECK(ButtonGlyph("SELECT") == Glyph::None);
}

TEST_CASE("The online messages carry printable ASCII and the Naira sign, nothing else", "[menu]") {
    CHECK(rm::NairaText(150) == std::string(rm::kNairaSign) + "150");
    CHECK(wiretext::Allowed(""));
    CHECK(wiretext::Allowed("Sold for 150"));
    CHECK(wiretext::Allowed(rm::NairaText(40)));
    CHECK(wiretext::Allowed("+" + rm::NairaText(1200) + " a kill"));
    CHECK_FALSE(wiretext::Allowed("caf\xC3\xA9"));    // another letter
    CHECK_FALSE(wiretext::Allowed("\xE2\x82\xAC" "5"));  // the euro sign
    CHECK_FALSE(wiretext::Allowed("cut \xE2\x82"));   // a sign cut short
    CHECK_FALSE(wiretext::Allowed("tab\there"));
    CHECK_FALSE(wiretext::Allowed(std::string("nul\0x", 5)));
}

TEST_CASE("The shop sorts its offers into tabs and splits an upgrade's levels onto their own line", "[shop]") {
    using intermission::ShopCategory;
    CHECK(ShopCategory("weapon", "handgun") == "GUNS");
    CHECK(ShopCategory("upgrade", "") == "UPGRADES");
    CHECK(ShopCategory("refine", "") == "UPGRADES");
    CHECK(ShopCategory("heal", "") == "HEALING");
    CHECK(ShopCategory("perk", "") == "PERKS");
    CHECK(ShopCategory("item", "ammo") == "AMMO");
    CHECK(ShopCategory("item", "herb") == "HEALING");
    CHECK(ShopCategory("item", "grenade") == "GEAR");
    CHECK(ShopCategory("", "").empty());

    std::string name, level;
    REQUIRE(intermission::SplitUpgradeTitle("Upgrade M3 to Lv 3", name, level));
    CHECK(name == "Upgrade M3");
    CHECK(level == "LV 2 > 3");
    CHECK_FALSE(intermission::SplitUpgradeTitle("Handgun ammo", name, level));
    CHECK_FALSE(intermission::SplitUpgradeTitle("Upgrade M3 to Lv 1", name, level));
    CHECK_FALSE(intermission::SplitUpgradeTitle("Upgrade M3 to Lv max", name, level));

    CHECK(intermission::RewardKind("weapon") == "WEAPON");
    CHECK(intermission::RewardKind("supplies") == "SUPPLIES");
    CHECK(intermission::RewardKind("heal") == "ITEMS");
    CHECK(intermission::RewardKind("mystery").empty());
}

TEST_CASE("LB and RB jump to the first offer of the previous or next category, round the shop", "[shop]") {
    nativemenu::Screen shop;
    for (const char* category : {"AMMO", "AMMO", "HEALING", "GUNS", "", ""}) {
        nativemenu::Item item;
        item.category = category;
        shop.items.push_back(item);
    }
    using intermissionnav::CategoryJump;
    CHECK(CategoryJump(shop, 0, true) == 2);
    CHECK(CategoryJump(shop, 1, true) == 2);
    CHECK(CategoryJump(shop, 2, true) == 3);
    CHECK(CategoryJump(shop, 3, true) == 0);   // round to the first
    CHECK(CategoryJump(shop, 0, false) == 3);  // and back round to the last
    CHECK(CategoryJump(shop, 3, false) == 2);
    CHECK(CategoryJump(shop, 4, true) == 0);   // from LEAVE SHOP and the like: the first category
    nativemenu::Screen plain;
    plain.items.resize(3);
    CHECK(CategoryJump(plain, 1, true) == -1);
}

TEST_CASE("The shop's tiles sit four to a row under the tab row, and the D-pad walks them", "[shop]") {
    using intermissionnav::Direction;
    for (bool split : {false, true}) {
        for (int size : {0, 1, 2}) {
            const auto layout = intermissionlayout::Make(split, size, true, 4, true);
            CHECK(layout.columns == 4);
            REQUIRE(layout.tabs.Height() > 0.0f);
            CHECK(layout.grid.top >= layout.tabs.bottom);
            // A row of four inside the grid, the second row under the first.
            CHECK(layout.Row(3, true).right <= layout.grid.right + 0.01f);
            CHECK(layout.Row(3, true).top == Catch::Approx(layout.Row(0, true).top));
            CHECK(layout.Row(4, true).top > layout.Row(0, true).bottom);
            constexpr int grid = 10, count = 12;
            const int offset = grid;
            CHECK(intermissionnav::Step(4, count, grid, offset, layout, Direction::Left) == 4);
            CHECK(intermissionnav::Step(4, count, grid, offset, layout, Direction::Right) == 5);
            CHECK(intermissionnav::Step(5, count, grid, offset, layout, Direction::Down) == 9);
            CHECK(intermissionnav::Step(6, count, grid, offset, layout, Direction::Down) == 9);  // under a short last row
            CHECK(intermissionnav::Step(9, count, grid, offset, layout, Direction::Up) == 5);
            CHECK(intermissionnav::Step(9, count, grid, offset, layout, Direction::Down) == offset);
            CHECK(intermissionnav::Step(3, count, grid, offset, layout, Direction::Right) >= grid);  // off the grid's right: the list
        }
    }
    // Twelve tiles at most (four columns by three rows); a fifth column is not drawn.
    nativemenu::Screen shop;
    shop.items.resize(15);
    shop.gridColumns = 4;
    shop.grid = 15;
    int offset = 0;
    auto view = matchui::MenuView(shop, 0, offset, false, 1);
    CHECK(view.gridColumns == 4);
    CHECK(view.grid == 12);
    shop.gridColumns = 6;
    view = matchui::MenuView(shop, 0, offset, false, 1);
    CHECK(view.gridColumns == 4);
}

namespace {
rm::RunMapNodeView Node(const char* arena, int map, int tier, std::vector<int> next, bool current = false, const char* boss = "") {
    rm::RunMapNodeView v;
    v.arena_name = arena;
    v.map_key = map;
    v.tier = tier;
    v.next = std::move(next);
    v.current = current;
    v.boss_name = boss;
    return v;
}
}  // namespace

TEST_CASE("NEXT ROUTE's run map shows the road taken, where the run is and the choices on screen", "[routes]") {
    using State = nativemenu::MapNode::State;
    std::vector<std::vector<rm::RunMapNodeView>> layers = {
        {Node("Public Assembly", 0, 1, {0, 1})},
        {Node("Mines", 3, 2, {0}, true), Node("Ship Deck", 6, 1, {1})},
        {Node("Port", 2, 2, {0}), Node("Prison", 7, 3, {0})},
        {Node("Missile Area", 5, 2, {}, false, "Uroboros")},
    };
    std::vector<rm::ArenaResult> results(2);
    results[0].arena = 1;
    results[0].arena_name = "Public Assembly";
    results[0].rating = rm::Rating::A;
    results[1].arena = 2;
    results[1].arena_name = "Mines";
    results[1].rating = rm::Rating::S;
    std::vector<rm::RouteChoice> choices(2);
    choices[0].node = 1;  // the screen lists Prison first
    choices[1].node = 0;
    const auto map = runmapview::Make(layers, results, choices);
    REQUIRE(map.layers.size() == 4);
    CHECK(map.layers[0][0].state == State::Done);
    CHECK(map.layers[0][0].rating == "A");
    CHECK(map.layers[1][0].state == State::Here);
    CHECK(map.layers[1][0].rating == "S");
    CHECK(map.layers[1][1].state == State::Skipped);
    CHECK(map.layers[1][1].rating.empty());
    CHECK(map.layers[2][0].state == State::Choice);
    CHECK(map.layers[2][0].item == 1);
    CHECK(map.layers[2][1].state == State::Choice);
    CHECK(map.layers[2][1].item == 0);
    CHECK(map.layers[2][1].tier == 3);
    CHECK(map.layers[3][0].state == State::Later);
    CHECK(map.layers[3][0].boss);
    CHECK(map.layers[3][0].name == "Uroboros");
    CHECK(map.layers[3][0].stage == 5);
    CHECK(map.note == "Boss at arena 4");
    layers.push_back({Node("Ship Deck", 6, 3, {}, false, "Jill")});
    layers.push_back({Node("Volcano", 8, 3, {}, false, "Wesker")});
    CHECK(runmapview::Make(layers, results, choices).note == "Bosses at arenas 4, 5 and 6");

    // Drawn on the panel: layers left to right inside the map's box; a choice's node is its item under the mouse.
    const auto panel = intermissionlayout::Make(false, 1, false);
    const auto boxes = runmaplayout::Make(panel, map, false);
    REQUIRE(boxes.nodes.size() == 6);
    float lastLeft = -1.0f;
    for (const auto& node : boxes.nodes) {
        CHECK(node.rect.left >= boxes.map.left - 0.01f);
        CHECK(node.rect.right <= boxes.map.right + 0.01f);
        CHECK(node.rect.top >= boxes.map.top - 0.01f);
        CHECK(node.rect.bottom <= boxes.map.bottom + 0.01f);
        CHECK(node.rect.left >= lastLeft);
        lastLeft = node.rect.left;
    }
    const auto centre = [](const intermissionlayout::Rect& r) { return std::pair{(r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f}; };
    for (const auto& node : boxes.nodes) {
        const auto [x, y] = centre(node.rect);
        CHECK(runmaplayout::ItemAt(boxes, map, x, y) == map.layers[static_cast<std::size_t>(node.layer)][static_cast<std::size_t>(node.index)].item);
    }
    CHECK(runmaplayout::ItemAt(boxes, map, boxes.details.left + 1.0f, boxes.details.bottom - 1.0f) == -1);
}

TEST_CASE("The Rogue lobby draws its cards and takes the mouse on its action bar", "[menu]") {
    using namespace nativemenu;
    Screen screen;
    screen.header = "ROGUE LOBBY";
    screen.lobby.title = "FIRST ARENA   PUBLIC ASSEMBLY";
    screen.lobby.stage = 0;
    screen.lobby.cards.resize(2);
    screen.lobby.cards[0].mine = true;
    const auto add = [&](const char* label, const char* button) {
        Item item;
        item.label = label;
        item.key = std::string("lobby/") + label;
        item.button = button;
        screen.items.push_back(item);
    };
    add("ARENA", "");
    add("CHARACTER", "A");
    add("PERKS", "X");
    add("PARTNER", "");
    add("READY", "Y");
    add("LEAVE", "B");
    int offset = 0;
    const auto view = matchui::MenuView(screen, 1, offset, false, 1);
    CHECK(view.lobby.cards.size() == 2);
    CHECK(view.lobby.title == screen.lobby.title);
    const auto actions = matchui::LobbyActions(view);
    REQUIRE(actions.size() == 4);
    CHECK(actions[0]->index == 1);
    CHECK(actions[1]->index == 2);
    CHECK(actions[2]->index == 4);
    CHECK(actions[3]->index == 5);
    const auto panel = intermissionlayout::Make(false, 1, false);
    const auto l = lobbylayout::Make(panel, 4, false);
    REQUIRE(l.actions.size() == 4);
    for (std::size_t i = 0; i < l.actions.size(); ++i) {
        const auto& r = l.actions[i];
        CHECK(r.top == Catch::Approx(l.bar.top));
        CHECK(r.right <= l.bar.right);
        if (i > 0) CHECK(r.left >= l.actions[i - 1].right);
        CHECK(matchui::MenuHit(view, screen, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f) == actions[i]->index);
    }
    CHECK(l.note.left >= l.actions.back().right);
    // The cards side by side between the banner and the bar; the banner and the cards take no clicks.
    CHECK(l.cards[0].right < l.cards[1].left);
    CHECK(l.cards[0].top >= l.banner.bottom);
    CHECK(l.cards[0].bottom <= l.bar.top);
    CHECK(matchui::MenuHit(view, screen, (l.banner.left + l.banner.right) * 0.5f, (l.banner.top + l.banner.bottom) * 0.5f) == -1);
    CHECK(matchui::MenuHit(view, screen, (l.cards[1].left + l.cards[1].right) * 0.5f, (l.cards[1].top + l.cards[1].bottom) * 0.5f) == -1);
    CHECK(lobbylayout::ActionAt(l, l.note.right - 1.0f, l.note.top + 1.0f) == -1);
}

TEST_CASE("A font without the Naira sign gets the mod's own: an N with two bars on the baseline", "[menu]") {
    const auto box = nairaglyph::Measure(20.0f, 16.0f);
    CHECK(box.height == 14);
    CHECK(box.width == 12);
    CHECK(box.top + static_cast<float>(box.height) == Catch::Approx(16.0f));  // standing on the baseline
    CHECK(box.advance > box.left + static_cast<float>(box.width));
    CHECK(nairaglyph::Measure(4.0f, 3.0f).height == 6);  // never smaller than a few pixels
    CHECK(nairaglyph::Measure(4.0f, 3.0f).top == 0.0f);

    constexpr int stride = 16, w = 12, h = 20;
    std::vector<unsigned char> pixels(static_cast<std::size_t>(stride * h), 0);
    pixels[19 * stride + 13] = 77;  // beside the glyph: untouched
    pixels[2 * stride + 6] = 250;   // inside it: kept when brighter
    nairaglyph::Paint(pixels.data(), stride, w, h);
    const auto at = [&](int x, int y) { return static_cast<int>(pixels[static_cast<std::size_t>(y * stride + x)]); };
    for (int y = 0; y < h; ++y) {
        CHECK(at(0, y) == 255);      // the left stem
        CHECK(at(w - 1, y) == 255);  // the right stem
    }
    CHECK(at(w / 2, h / 2) > 128);   // the diagonal through the middle
    CHECK(at(8, 8) > 128);           // the upper bar (40% down), right of the diagonal
    CHECK(at(3, 12) > 128);          // the lower bar (62% down), left of it
    CHECK(at(8, 10) == 0);           // between the bars, off the diagonal
    CHECK(at(8, 2) == 0);            // open above the diagonal, right of it
    CHECK(at(3, h - 3) == 0);        // and below it, left of it
    CHECK(at(13, 19) == 77);
    CHECK(at(6, 2) == 250);
    nairaglyph::Paint(nullptr, stride, w, h);  // nothing to paint into: nothing happens
}

// The keyboard (2026-11-29, the user: "they didn't change to keyboard when using keyboard on pc"): its keys in the
// prompts, R and F for X's and Y's actions, Q and E for the bumpers, the mouse's clicks.
TEST_CASE("On the keyboard the prompts are its keys, with the mouse its clicks", "[menu]") {
    using namespace prompts;
    Footer f;
    f.choose = "Buy";
    f.back = "Leave";
    f.x = "New stock";
    f.y = "Organize";
    f.tabs = true;
    f.move = Glyph::DPad;
    f.input = Input::Keyboard;
    f.confirmKey = "Space";
    f.backKey = "Esc";
    const auto keys = Build(f);
    REQUIRE(keys.size() == 6);
    CHECK(keys[0] == Prompt{Glyph::Key, Glyph::Key, "Category", "Q", "E"});
    CHECK(keys[1] == Prompt{Glyph::Arrows, Glyph::None, "Move", "", ""});
    CHECK(keys[2] == Prompt{Glyph::Key, Glyph::None, "Buy", "Space", ""});
    CHECK(keys[3] == Prompt{Glyph::Key, Glyph::None, "New stock", "R", ""});
    CHECK(keys[4] == Prompt{Glyph::Key, Glyph::None, "Organize", "F", ""});
    CHECK(keys[5] == Prompt{Glyph::Key, Glyph::None, "Leave", "Esc", ""});
    f.move = Glyph::DPadUpDown;
    CHECK(Build(f)[1].glyph == Glyph::ArrowsUpDown);
    // The mouse: no move prompt, clicks for A and B, the same keys for the shortcuts.
    f.input = Input::Mouse;
    const auto mouse = Build(f);
    REQUIRE(mouse.size() == 5);
    CHECK(mouse[1] == Prompt{Glyph::Key, Glyph::None, "Buy", "Click", ""});
    CHECK(mouse[4] == Prompt{Glyph::Key, Glyph::None, "Leave", "Right click", ""});
    // The pad's own glyphs are unchanged.
    f.input = Input::Pad;
    CHECK(Build(f)[2] == Prompt{Glyph::A, Glyph::None, "Buy"});

    CHECK(KeyCap("A", Input::Keyboard, "Enter", "Backspace") == "Enter");
    CHECK(KeyCap("B", Input::Keyboard, "Enter", "Backspace") == "Backspace");
    CHECK(KeyCap("A", Input::Mouse) == "Click");
    CHECK(KeyCap("X", Input::Keyboard) == "R");
    CHECK(KeyCap("Y", Input::Mouse) == "F");
    CHECK(KeyCap("LB", Input::Keyboard) == "Q");
    CHECK(KeyCap("RB", Input::Keyboard) == "E");
    CHECK(KeyCap("", Input::Keyboard).empty());
}

// The lobby's bar, left to right (the same day: "they are left to right but you have to press up and down").
TEST_CASE("The lobby's bar moves left and right one button, stopping at its ends", "[menu]") {
    using lobbylayout::BarStep;
    CHECK(BarStep(1, 4, false, true) == 2);
    CHECK(BarStep(1, 4, true, false) == 0);
    CHECK(BarStep(0, 4, true, false) == 0);
    CHECK(BarStep(3, 4, false, true) == 3);
    CHECK(BarStep(2, 4, false, false) == 2);
    CHECK(BarStep(2, 4, true, true) == 2);
    CHECK(BarStep(9, 4, false, false) == 3);
    CHECK(BarStep(0, 0, false, true) == 0);
}

// Split screen's vote on one map (2026-11-29, the user: "show the map in big screen with the lower side being one half
// one player and the other lower half the other player's selection").
TEST_CASE("Split screen votes on one map across the screen, a half for each player under it", "[routes]") {
    using State = nativemenu::MapNode::State;
    nativemenu::RunMap map;
    map.layers.resize(3);
    map.layers[0].push_back({"Public Assembly", 0, 1, false, State::Here, "A", -1, {0, 1}});
    map.layers[1].push_back({"Mines", 3, 2, false, State::Choice, "", 0, {0}});
    map.layers[1].push_back({"Port", 2, 2, false, State::Choice, "", 1, {0}});
    map.layers[2].push_back({"Uroboros", 5, 3, true, State::Later, "", -1, {}});
    // Restyled 2026-12-09 (the Smaller Improvements quick pick: "the map as big as each player's half allows"): the slabs
    // only as tall as their lines, the map down to them, at every MENU TEXT size.
    for (const int size : {0, 1, 2}) {
        const auto s = runmaplayout::MakeSplitRoute(size, map);
        CHECK(s.map.map.left == Catch::Approx(s.panel.list.left));
        CHECK(s.map.map.right == Catch::Approx(s.panel.help.right));
        CHECK(s.map.map.top > s.panel.header.bottom);
        CHECK(s.map.map.Height() > 300.0f);  // it was 246 before the restyle
        CHECK(s.seat[0].top > s.map.map.bottom);
        CHECK(s.seat[0].top - s.map.map.bottom < 20.0f);  // no box left empty between them
        CHECK(s.seat[0].right < s.seat[1].left);
        CHECK(s.seat[0].top == Catch::Approx(s.seat[1].top));
        CHECK(s.seat[1].bottom <= s.panel.panel.bottom);
        CHECK(s.seat[0].Height() == Catch::Approx(runmaplayout::SplitSlabHeight(s.panel)));
        CHECK(s.seat[0].Height() < 160.0f);
        for (const auto& node : s.map.nodes) {
            CHECK(node.rect.top >= s.map.map.top);
            CHECK(node.rect.bottom <= s.map.map.bottom);
        }
        CHECK(s.map.nodeH > 64.0f);  // larger than the one-player map's nodes
    }
    const auto split = runmaplayout::MakeSplitRoute(1, map);
    const auto& boxes = split.map;
    const auto& halves = split;
    // The mouse picks a choice on the whole screen, whichever player it belongs to.
    nativemenu::Screen screen;
    screen.panel = nativemenu::Panel::Route;
    screen.map = map;
    for (const char* name : {"MINES", "PORT"}) {
        nativemenu::Item item;
        item.label = name;
        item.key = name;
        screen.items.push_back(item);
    }
    int offset = 0;
    auto view = matchui::MenuView(screen, 0, offset, true, 1);  // a split screen's view
    for (const auto& node : boxes.nodes) {
        const auto& n = map.layers[static_cast<std::size_t>(node.layer)][static_cast<std::size_t>(node.index)];
        const float x = (node.rect.left + node.rect.right) * 0.5f, y = (node.rect.top + node.rect.bottom) * 0.5f;
        CHECK(matchui::SplitRouteHit(view, screen, x, y) == n.item);
    }
    CHECK(matchui::SplitRouteHit(view, screen, (halves.seat[1].left + halves.seat[1].right) * 0.5f, halves.seat[1].top + 20.0f) == -1);
    screen.panel = nativemenu::Panel::Waiting;
    CHECK(matchui::SplitRouteHit(view, screen, 640.0f, 300.0f) == -1);
}

// Score climb's tally at the clear (2026-11-29).
TEST_CASE("The clear's tally names the score and the bonuses it took", "[menu]") {
    CHECK(intermission::ScoreTally(24350, 4550, 1200, 500) == "Score 24,350 (Untouched +4,550, Quick +1,200, Finisher +500).");
    CHECK(intermission::ScoreTally(9000, 0, 600, 0) == "Score 9,000 (Quick +600).");
    CHECK(intermission::ScoreTally(800, 0, 0, 0) == "Score 800.");
    CHECK(intermission::ClearSummary(rm::Rating::S, 70, 30, 0, 2000, 40, true).rfind("Rating S+, 70 seconds", 0) == 0);
}

// The menus draw each item's own picture from the game's item sheet (2026-11-29, the user: "the icons in inventory have to
// be the game ones"): an offer or reward of an item or a gun carries its game item, the rest none.
TEST_CASE("An item's or a gun's offer carries its game item for its picture; upgrades, perks and Naira carry none", "[shop]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content* content = loaded.content.get();
    const auto* spray = content->loadouts().FindEquipment("first_aid_spray");
    REQUIRE(spray);
    CHECK(rmre5::intermission::OfferGameItem(content, "item", "first_aid_spray") == 0x0304);
    CHECK(rmre5::intermission::OfferGameItem(content, "weapon", "m92f") == 0x0102);
    CHECK(rmre5::intermission::OfferGameItem(content, "weapon", "flamethrower") == 0x0121);
    CHECK(rmre5::intermission::OfferGameItem(content, "upgrade", "m92f") == 0);
    CHECK(rmre5::intermission::OfferGameItem(content, "perk", "second_wind") == 0);
    CHECK(rmre5::intermission::OfferGameItem(content, "supplies", "supplies") == 0);
    CHECK(rmre5::intermission::OfferGameItem(content, "item", "no_such_item") == 0);
    CHECK(rmre5::intermission::OfferGameItem(nullptr, "weapon", "m92f") == 0);
    // A reward row of a gun carries it too.
    const auto row = rmre5::intermission::Reward(content, "weapon", "hydra", "HYDRA", "", "rare", 0);
    CHECK(row.gameItem == 0x0119);
    CHECK(rmre5::intermission::Reward(content, "perk", "second_wind", "SECOND WIND", "", "epic", 1).gameItem == 0);
}

// 2026-11-29, the user: "check inventory, when selecting an item the animation like a "refresh" happens".
TEST_CASE("Picking an item in ORGANIZE keeps the screen still; a new screen rises in", "[menu]") {
    rmre5::online_stage_ui::ShopOrganizer organizer;
    organizer.open = true;
    rmre5::online_inventory::Inventory grid{};
    grid[0] = {0x0102, 12, 0, 0, true};
    grid[1] = {0x0201, 30, 0, 0, false};
    std::array<std::string, rmre5::online_inventory::kCells> names{"M92F", "HANDGUN AMMO"};
    REQUIRE(organizer.Update(grid, names, false, false, {}));
    int offset = 0;
    const auto before = organizer.Build("P1");
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);  // the rounds picked
    const auto after = organizer.Build("P1");
    REQUIRE(before.header != after.header);  // the header says what to do with the pick
    CHECK(matchui::MotionKey(matchui::MenuView(before, 1, offset, false, 1)) ==
          matchui::MotionKey(matchui::MenuView(after, 1, offset, false, 1)));

    // A screen without a motion name is named by its header: another header is another screen.
    nativemenu::Screen menu;
    menu.header = "ROGUE MERCENARIES";
    menu.items.push_back(nativemenu::Item{"START RUN", "", false});
    nativemenu::Screen mods = menu;
    mods.header = "MOD   SETTINGS";
    CHECK(matchui::MotionKey(matchui::MenuView(menu, 0, offset, false, 1)) !=
          matchui::MotionKey(matchui::MenuView(mods, 0, offset, false, 1)));
    // The same name on another panel or for another player is another screen too.
    nativemenu::Screen shop = menu;
    shop.panel = nativemenu::Panel::Shop;
    CHECK(matchui::MotionKey(matchui::MenuView(menu, 0, offset, false, 1)) !=
          matchui::MotionKey(matchui::MenuView(shop, 0, offset, false, 1)));
    nativemenu::Screen other = after;
    other.owner = "P2";
    CHECK(matchui::MotionKey(matchui::MenuView(after, 1, offset, false, 1)) !=
          matchui::MotionKey(matchui::MenuView(other, 1, offset, false, 1)));
}

// 2026-12-08, the user: "when I select an album it does the refresh animation, it shouldn't do that, it is very annoying".
TEST_CASE("Switching a cover on the MUSIC screen keeps the screen still", "[menu]") {
    const auto musicScreen = [](const std::string& count, bool secondOn) {
        nativemenu::Screen screen;
        screen.header = "MUSIC";
        screen.motion = "music";
        screen.owner = count;  // the tiles on, live
        auto shelf = std::make_shared<nativemenu::MusicShelf>();
        for (const char* id : {"@mercenaries", "@battle", "goin-rogue"}) {
            nativemenu::MusicShelf::Tile tile;
            tile.id = id;
            tile.title = id;
            tile.state = nativemenu::MusicShelf::State::On;
            shelf->tiles.push_back(tile);
            screen.items.push_back(nativemenu::Item{id, "", false});
        }
        if (!secondOn) shelf->tiles[1].state = nativemenu::MusicShelf::State::Off;
        shelf->count = count;
        screen.music = shelf;
        return screen;
    };
    int offset = 0;
    const auto before = musicScreen("3 OF 3 ON", true);
    const auto after = musicScreen("2 OF 3 ON", false);  // A on BATTLE THEMES: off
    CHECK(matchui::MotionKey(matchui::MenuView(before, 1, offset, false, 1)) ==
          matchui::MotionKey(matchui::MenuView(after, 1, offset, false, 1)));
    // Its songs (Y) are another screen: they rise in.
    nativemenu::Screen songs;
    songs.header = "GOIN' ROGUE";
    songs.motion = "songs";
    songs.owner = "MUSIC";
    songs.items.push_back(nativemenu::Item{"BREAKING IN", "", false});
    CHECK(matchui::MotionKey(matchui::MenuView(before, 1, offset, false, 1)) !=
          matchui::MotionKey(matchui::MenuView(songs, 0, offset, false, 1)));
}
