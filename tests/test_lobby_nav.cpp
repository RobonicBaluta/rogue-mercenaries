// Moving in the lobby (adapters/re5/src/lobby_nav.h and lobby_layout.h's list; desk onlline-menu, the workshop answered
// 2026-12-24): one grid over the run's tiles and the action bar, a tile's choices in a drop-down, B asking before leaving.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/intermission_layout.h"
#include "../adapters/re5/src/lobby_layout.h"
#include "../adapters/re5/src/lobby_nav.h"

namespace nav = rmre5::lobbynav;
using nav::Act;
using nav::Key;

namespace {
nav::Facts Host(int choices = 8, int now = 2) {
    nav::Facts f;
    f.tiles = 4;
    f.editable = true;
    f.choices = choices;
    f.now = now;
    return f;
}
nav::Facts Guest() {
    nav::Facts f = Host();
    f.editable = false;
    return f;
}
nav::Result Press(nav::State& s, Key k, const nav::Facts& f) {
    nav::Settle(s, f);
    return nav::Step(s, k, f);
}
}  // namespace

TEST_CASE("the lobby opens on the bar; Up lands on ARENA, then on the tile you left") {
    nav::State s;
    CHECK(s.tile == -1);
    CHECK(Press(s, Key::Up, Host()) == nav::Result{Act::Move, 0});
    CHECK(s.tile == 0);
    CHECK(Press(s, Key::Right, Host()) == nav::Result{Act::Move, 1});
    CHECK(Press(s, Key::Right, Host()) == nav::Result{Act::Move, 2});
    CHECK(Press(s, Key::Down, Host()).act == Act::Move);
    CHECK(s.tile == -1);
    CHECK(Press(s, Key::Up, Host()) == nav::Result{Act::Move, 2});  // back on ASCENSION, where it left
}

TEST_CASE("left and right move along the tiles and stop at the ends (no change of value, no wrap)") {
    nav::State s;
    s.tile = 0;
    CHECK(Press(s, Key::Left, Host()).act == Act::None);
    CHECK(s.tile == 0);
    for (int i = 0; i < 5; ++i) Press(s, Key::Right, Host());
    CHECK(s.tile == 3);
    CHECK(Press(s, Key::Right, Host()).act == Act::None);
    CHECK(Press(s, Key::Up, Host()).act == Act::None);  // the top row
}

TEST_CASE("on the bar left and right are the bar's, A presses its action, Down does nothing") {
    nav::State s;
    CHECK(Press(s, Key::Left, Host()).act == Act::BarMove);
    CHECK(Press(s, Key::Right, Host()).act == Act::BarMove);
    CHECK(Press(s, Key::A, Host()).act == Act::BarPress);
    CHECK(Press(s, Key::Down, Host()).act == Act::None);
    CHECK(s.tile == -1);
}

TEST_CASE("A on a tile opens its list on the value now; up and down choose, A sets, B keeps") {
    nav::State s;
    s.tile = 2;
    s.dropFirst = 9;  // a list opened before: the new one is placed afresh
    CHECK(Press(s, Key::A, Host(6, 3)) == nav::Result{Act::Open, 3});
    CHECK(s.drop == 3);
    CHECK(s.dropFirst == -1);
    CHECK(Press(s, Key::Left, Host(6, 3)).act == Act::None);  // left and right do nothing in a list
    CHECK(s.tile == 2);
    CHECK(Press(s, Key::Down, Host(6, 3)) == nav::Result{Act::Move, 4});
    CHECK(Press(s, Key::Down, Host(6, 3)) == nav::Result{Act::Move, 5});
    CHECK(Press(s, Key::Down, Host(6, 3)).act == Act::None);  // the list's end
    CHECK(Press(s, Key::A, Host(6, 3)) == nav::Result{Act::Set, 5});
    CHECK(s.drop == -1);
    CHECK(s.tile == 2);
    CHECK(Press(s, Key::A, Host(6, 5)).act == Act::Open);
    CHECK(Press(s, Key::Up, Host(6, 5)) == nav::Result{Act::Move, 4});
    CHECK(Press(s, Key::B, Host(6, 5)).act == Act::Keep);
    CHECK(s.drop == -1);
    CHECK(s.tile == 2);       // B in a list never leaves the tile
    CHECK_FALSE(s.leaveAsk);  // nor asks LEAVE?
}

TEST_CASE("the guest's and a READY host's tiles are visited but not changed") {
    nav::State s;
    CHECK(Press(s, Key::Up, Guest()).act == Act::Move);
    CHECK(Press(s, Key::Right, Guest()).act == Act::Move);
    CHECK(Press(s, Key::A, Guest()).act == Act::Deny);
    CHECK(s.drop == -1);
    nav::Facts none = Host(0, 0);
    CHECK(Press(s, Key::A, none).act == Act::Deny);  // a tile with nothing to choose
}

TEST_CASE("an open list closes when its tile can no longer change") {
    nav::State s;
    s.tile = 1;
    Press(s, Key::A, Host());
    REQUIRE(s.drop >= 0);
    nav::Facts ready = Host();
    ready.editable = false;
    CHECK(nav::Settle(s, ready));
    CHECK(s.drop == -1);
    CHECK(s.tile == 1);
}

TEST_CASE("B goes to LEAVE and asks; B again leaves; anything else stays") {
    nav::State s;
    s.tile = 2;
    CHECK(Press(s, Key::B, Host()).act == Act::AskLeave);
    CHECK(s.tile == -1);
    CHECK(s.leaveAsk);
    nav::Facts onLeave = Host();
    onLeave.onLeave = true;  // the driver put the bar's cursor on LEAVE
    CHECK(Press(s, Key::B, onLeave).act == Act::Leave);

    nav::State t;
    CHECK(Press(t, Key::B, Host()).act == Act::AskLeave);
    CHECK(Press(t, Key::Left, onLeave).act == Act::BarMove);  // a move takes it back
    CHECK_FALSE(t.leaveAsk);
    CHECK(Press(t, Key::B, onLeave).act == Act::AskLeave);  // asked again, not left

    nav::State u;
    CHECK(Press(u, Key::B, Host()).act == Act::AskLeave);
    CHECK(Press(u, Key::Up, onLeave).act == Act::Move);  // up to the tiles: stays
    CHECK_FALSE(u.leaveAsk);
    CHECK(u.tile == 0);  // ARENA: B came from the bar, so no tile was left
}

TEST_CASE("the mouse: pointing moves the cursor, a click opens a tile's list, the list keeps the pointer's hover") {
    nav::State s;
    CHECK(nav::PointTile(s, 3, Host()) == nav::Result{Act::Move, 3});
    CHECK(nav::ClickTile(s, 1, Host(8, 2)) == nav::Result{Act::Open, 2});
    CHECK(s.tile == 1);
    CHECK(nav::PointTile(s, 3, Host()).act == Act::None);  // an open list keeps the cursor
    CHECK(s.tile == 1);
    CHECK(nav::PointChoice(s, 6, Host(8, 2)) == nav::Result{Act::Move, 6});
    CHECK(nav::ClickChoice(s, 7, Host(8, 2)) == nav::Result{Act::Set, 7});
    CHECK(s.drop == -1);
    CHECK(nav::ClickTile(s, 1, Host(8, 7)).act == Act::Open);
    CHECK(nav::ClickTile(s, 1, Host(8, 7)).act == Act::Keep);  // its own tile again: closed
    CHECK(nav::ClickTile(s, 0, Guest()).act == Act::Deny);
    CHECK(s.tile == 0);
    CHECK(nav::ClickTile(s, 2, Host()).act == Act::Open);
    CHECK(nav::PointBar(s, false).act == Act::None);  // a hover on the bar leaves the list open
    CHECK(s.drop >= 0);
    CHECK(nav::PointBar(s, true).act == Act::Keep);  // a click there closes it, and presses nothing
    CHECK(nav::PointBar(s, true).act == Act::BarPress);
    CHECK(s.tile == -1);
}

TEST_CASE("the cursor follows a strip that loses a tile, and none at all") {
    nav::State s;
    s.tile = 4;
    s.lastTile = 4;
    nav::Facts four = Host();
    nav::Settle(s, four);
    CHECK(s.tile == 3);
    CHECK(s.lastTile == -1);
    nav::Facts none = Host();
    none.tiles = 0;
    nav::Settle(s, none);
    CHECK(s.tile == -1);
    CHECK(Press(s, Key::Up, none).act == Act::None);
}

TEST_CASE("a tile's list sits under its tile, inside the panel and above the bar, scrolled to its cursor") {
    using namespace rmre5;
    const auto panel = intermissionlayout::Make(false, 1, false);
    const auto l = lobbylayout::Make(panel, 5, false, 4);
    const auto d = lobbylayout::MakeDrop(l, 2, 6, 3, false);
    CHECK(d.box.top >= l.tiles[2].bottom);
    CHECK(d.box.bottom <= l.bar.top);
    CHECK(d.box.left >= l.banner.left);
    CHECK(d.box.right <= l.banner.right + 0.5f);
    CHECK(d.first == 0);
    CHECK(static_cast<int>(d.rows.size()) == 6);
    CHECK(lobbylayout::DropAt(d, (d.rows[4].left + d.rows[4].right) * 0.5f, (d.rows[4].top + d.rows[4].bottom) * 0.5f) == 4);
    CHECK(lobbylayout::DropAt(d, d.box.left - 5.0f, d.box.top + 5.0f) == -1);

    // Thirty arenas: only as many rows as fit, the cursor's in view, more above and below marked.
    const auto many = lobbylayout::MakeDrop(l, 0, 30, 20, false);
    REQUIRE(!many.rows.empty());
    CHECK(static_cast<int>(many.rows.size()) < 30);
    CHECK(many.first <= 20);
    CHECK(many.first + static_cast<int>(many.rows.size()) > 20);
    CHECK(many.moreAbove);
    CHECK(many.moreBelow);
    CHECK(many.box.bottom <= l.bar.top);
    const auto top = lobbylayout::MakeDrop(l, 0, 30, 0, false);
    CHECK(top.first == 0);
    CHECK_FALSE(top.moreAbove);
    const auto end = lobbylayout::MakeDrop(l, 0, 30, 29, false);
    CHECK(end.first + static_cast<int>(end.rows.size()) == 30);
    CHECK_FALSE(end.moreBelow);
    // The last tile's list keeps inside the panel's right edge.
    const auto last = lobbylayout::MakeDrop(l, 3, 2, 0, false);
    CHECK(last.box.right <= l.banner.right + 0.5f);
    for (bool compact : {false, true}) {
        const auto lc = lobbylayout::Make(intermissionlayout::Make(compact, 1, false), 5, compact, 5);
        const auto dc = lobbylayout::MakeDrop(lc, 4, 12, 11, compact);
        CHECK(dc.box.bottom <= lc.bar.top);
        CHECK(!dc.rows.empty());
    }
}

TEST_CASE("a long list scrolls only as its cursor leaves the rows shown: the mouse's highlight never moves it") {
    using namespace rmre5;
    const auto l = lobbylayout::Make(intermissionlayout::Make(false, 1, false), 5, false, 4);
    const auto opened = lobbylayout::MakeDrop(l, 0, 30, 14, false);
    const int shown = static_cast<int>(opened.rows.size());
    REQUIRE(shown >= 3);
    REQUIRE(shown < 30);
    // The pointer on the second-to-last row shown: its highlight keeps the rows where they are, so a click there sets that row.
    const int under = opened.first + shown - 2;
    const auto pointed = lobbylayout::MakeDrop(l, 0, 30, under, false, opened.first);
    CHECK(pointed.first == opened.first);
    const auto& row = pointed.rows[static_cast<std::size_t>(shown - 2)];
    CHECK(lobbylayout::DropAt(pointed, (row.left + row.right) * 0.5f, (row.top + row.bottom) * 0.5f) == under);
    // Down past the last row shown: one row on; up past the first: one row back.
    CHECK(lobbylayout::MakeDrop(l, 0, 30, opened.first + shown, false, opened.first).first == opened.first + 1);
    CHECK(lobbylayout::MakeDrop(l, 0, 30, opened.first - 1, false, opened.first).first == opened.first - 1);
    CHECK(lobbylayout::DropFirst(-1, 0, 7, 30) == 0);
    CHECK(lobbylayout::DropFirst(-1, 14, 7, 30) == 11);  // opened: the cursor in the middle
    CHECK(lobbylayout::DropFirst(5, 3, 7, 4) == 0);      // all shown
    CHECK(lobbylayout::DropFirst(25, 29, 7, 30) == 23);  // never past the end
}

TEST_CASE("the line's prompts follow the pad, the keyboard and the mouse") {
    using rmre5::prompts::Glyph;
    using rmre5::prompts::Input;
    struct Hint {
        std::string button, label;
    };
    const std::vector<Hint> tile = {{"LR", "MOVE"}, {"UD", "ROWS"}, {"A", "CHANGE"}};
    const auto pad = nav::HintPrompts(tile, Input::Pad, false, "Enter", "Esc");
    REQUIRE(pad.size() == 3);
    CHECK(pad[0].glyph == Glyph::DPadLeftRight);
    CHECK(pad[1].glyph == Glyph::DPadUpDown);
    CHECK(pad[2].glyph == Glyph::A);
    CHECK(pad[2].label == "CHANGE");
    CHECK(nav::HintPrompts(tile, Input::Pad, true, "Enter", "Esc")[2].glyph == Glyph::B);  // the game's confirm is B
    const auto keys = nav::HintPrompts(tile, Input::Keyboard, false, "Space", "Esc");
    REQUIRE(keys.size() == 3);
    CHECK(keys[0].glyph == Glyph::Arrows);
    CHECK(keys[1].glyph == Glyph::ArrowsUpDown);
    CHECK(keys[2].glyph == Glyph::Key);
    CHECK(keys[2].key == "Space");
    const std::vector<Hint> list = {{"UD", "CHOOSE"}, {"A", "SET"}, {"B", "KEEP"}, {"VIEW", "FRIENDS ONLY"}};
    const auto mouse = nav::HintPrompts(list, Input::Mouse, false, "Enter", "Esc");
    REQUIRE(mouse.size() == 3);  // the mouse points: no moves
    CHECK(mouse[0].key == "Click");
    CHECK(mouse[1].key == "Right click");
    CHECK(mouse[2].key == "M");
}
