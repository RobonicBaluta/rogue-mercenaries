#include <catch_amalgamated.hpp>

#include <memory>

#include "../adapters/re5/src/intermission_view.h"
#include "../adapters/re5/src/split_pick.h"

using namespace rmre5;
using splitpick::Act;
using splitpick::Input;
using splitpick::Stage;

// U7, the user's Smaller Improvements pick (2026-12-09): "Both players pick at once on the character select. Player 1's
// cursor is orange and player 2's is blue, and each pad moves its own. Skins open on each player's half."

TEST_CASE("Both players' cursors move on their own over the tiles", "[menu][splitpick]") {
    // 12 tiles, 5 to a row: 0..4, 5..9, 10..11.
    auto s = splitpick::Start(2, 7, 12);
    CHECK(s.tile[0] == 2);
    CHECK(s.tile[1] == 7);
    auto step = splitpick::Apply(s, 0, Input::Right, 12, 5, 4);
    CHECK(step.act == Act::Moved);
    CHECK(s.tile[0] == 3);
    CHECK(s.tile[1] == 7);  // player 2's stays
    CHECK(s.lead == 0);
    step = splitpick::Apply(s, 1, Input::Down, 12, 5, 4);
    CHECK(step.act == Act::Moved);
    CHECK(s.tile[1] == 11);  // down over the shorter last row: its last tile
    CHECK(s.tile[0] == 3);
    CHECK(s.lead == 1);  // the rows shown follow the player who moved last
    // An edge: nothing moves, nothing sounds.
    s.tile[0] = 0;
    CHECK(splitpick::Apply(s, 0, Input::Left, 12, 5, 4).act == Act::None);
    CHECK(splitpick::Apply(s, 0, Input::Up, 12, 5, 4).act == Act::None);
    // Out of range players and no input do nothing.
    CHECK(splitpick::Apply(s, 2, Input::Confirm, 12, 5, 4).act == Act::None);
    CHECK(splitpick::Apply(s, 0, Input::None, 12, 5, 4).act == Act::None);
}

TEST_CASE("A picks the player's own tile and either player's B leaves", "[menu][splitpick]") {
    auto s = splitpick::Start(4, 9, 12);
    auto step = splitpick::Apply(s, 1, Input::Confirm, 12, 5, 3);
    CHECK(step.act == Act::Pick);
    CHECK(step.index == 9);
    step = splitpick::Apply(s, 0, Input::Confirm, 12, 5, 3);
    CHECK(step.act == Act::Pick);
    CHECK(step.index == 4);
    // Player 2's own pad: B on the tiles leaves the screen too (the user, 2026-12-13: "any of the two users should be able
    // to go back and close that").
    CHECK(splitpick::Apply(s, 1, Input::Back, 12, 5, 3).act == Act::Leave);
    CHECK(splitpick::Apply(s, 0, Input::Back, 12, 5, 3).act == Act::Leave);
    // One controller for both: B leaves whichever player it is on, as well.
    s.padTwo = false;
    CHECK(splitpick::Apply(s, 1, Input::Back, 12, 5, 3).act == Act::Leave);
    CHECK(splitpick::Apply(s, 0, Input::Back, 12, 5, 3).act == Act::Leave);
    // No tiles: nothing to pick.
    CHECK(splitpick::Apply(s, 0, Input::Confirm, 0, 5, 3).act == Act::None);
}

TEST_CASE("Skins open on one player's card while the other keeps choosing", "[menu][splitpick]") {
    auto s = splitpick::Start(0, 1, 12);
    splitpick::OpenSkins(s, 0, 2, 4);  // player 1 picked: their skins, the cursor on the one worn
    CHECK(s.stage[0] == Stage::Skins);
    CHECK(s.stage[1] == Stage::Tiles);
    CHECK(s.skin[0] == 2);
    // Player 2 keeps moving over the tiles.
    CHECK(splitpick::Apply(s, 1, Input::Right, 12, 5, 0).act == Act::Moved);
    CHECK(s.tile[1] == 2);
    // Player 1 moves through their skins (one row: left and right, up and down too), clamped at the ends.
    CHECK(splitpick::Apply(s, 0, Input::Right, 12, 5, 4).act == Act::Moved);
    CHECK(s.skin[0] == 3);
    CHECK(splitpick::Apply(s, 0, Input::Down, 12, 5, 4).act == Act::None);
    CHECK(s.tile[0] == 0);  // their tile cursor stays where it was
    CHECK(splitpick::Apply(s, 0, Input::Up, 12, 5, 4).act == Act::Moved);
    CHECK(s.skin[0] == 2);
    // A wears the skin under the cursor; the host closes the skins once the model took it.
    auto step = splitpick::Apply(s, 0, Input::Confirm, 12, 5, 4);
    CHECK(step.act == Act::Wear);
    CHECK(step.index == 2);
    CHECK(s.stage[0] == Stage::Skins);
    splitpick::CloseSkins(s, 0);
    CHECK(s.stage[0] == Stage::Tiles);
    // B on the skins goes back to the tiles (player 2's too), never out of the screen.
    splitpick::OpenSkins(s, 1, -1, 3);
    CHECK(s.skin[1] == 0);  // none worn: the first
    step = splitpick::Apply(s, 1, Input::Back, 12, 5, 3);
    CHECK(step.act == Act::CloseSkins);
    CHECK(s.stage[1] == Stage::Tiles);
    // A worn index past the list is clamped.
    splitpick::OpenSkins(s, 0, 9, 3);
    CHECK(s.skin[0] == 2);
}

TEST_CASE("Player 2's pad is the other controller from the one that opened the screen", "[menu][splitpick]") {
    const bool both[4] = {true, true, false, false};
    const bool one[4] = {true, false, false, false};
    const bool third[4] = {false, true, false, true};
    CHECK(splitpick::SecondPad(0, both) == 1);
    CHECK(splitpick::SecondPad(1, both) == 0);
    CHECK(splitpick::SecondPad(0, one) == -1);
    CHECK(splitpick::SecondPad(-1, one) == 0);  // player 1 on the keyboard
    // PLAYER 1's row opened with pad 1: player 2 is pad 0.
    CHECK(splitpick::PadTwo(1, false, 0, 0, both) == 0);
    // PLAYER 2's row opened with pad 1: pad 1 is player 2's.
    CHECK(splitpick::PadTwo(1, false, 1, 0, both) == 1);
    // The keyboard or the mouse opened it: any pad but player 1's.
    CHECK(splitpick::PadTwo(-1, true, 0, 1, third) == 3);
    // An opener not connected counts as none.
    CHECK(splitpick::PadTwo(2, false, 1, 1, third) == 3);
    // Player 1's pad at the title not connected: the first connected pad is player 1's, the next player 2's.
    CHECK(splitpick::PadTwo(-1, false, 0, 0, third) == 3);
    CHECK(splitpick::PadTwo(-1, true, 1, -1, third) == 3);
    CHECK(splitpick::ConnectedPads(both) == 2);
    CHECK(splitpick::ConnectedPads(one) == 1);
}

TEST_CASE("One pad alone moves both players; beside the keyboard it is player 2's", "[menu][splitpick]") {
    // The user, 2026-12-13: "when I entered since I only had a controller it autodetected it as second player and I couldn't
    // go back". One pad that opened the screen (or none seen): no pad of player 2's own, the menu's input moves both players
    // in turn (X switches).
    const bool one[4] = {true, false, false, false};
    const bool oneOnTwo[4] = {false, true, false, false};  // the only pad on XInput user 1 (Steam Input, a streamed pad)
    const bool none[4] = {false, false, false, false};
    CHECK(splitpick::PadTwo(0, false, 1, 0, one) == -1);        // it opened PLAYER 2's row
    CHECK(splitpick::PadTwo(0, false, 0, 0, one) == -1);        // it opened PLAYER 1's row
    CHECK(splitpick::PadTwo(-1, false, 1, 0, oneOnTwo) == -1);  // its press missed, player 1's pad at the title is user 0
    CHECK(splitpick::PadTwo(1, false, 1, 0, oneOnTwo) == -1);
    CHECK(splitpick::PadTwo(-1, false, 0, -1, oneOnTwo) == -1);
    CHECK(splitpick::PadTwo(-1, false, 0, 0, none) == -1);
    CHECK(splitpick::PadTwo(-1, true, 0, 0, none) == -1);
    // The keyboard's Enter opened PLAYER 1's row: the keyboard is player 1 and the one pad player 2's, as the game's
    // split screen has it when the keyboard starts the run (AutoCoopLobby). Both pick at once.
    CHECK(splitpick::PadTwo(-1, true, 0, 0, one) == 0);
    CHECK(splitpick::PadTwo(-1, true, 0, 0, oneOnTwo) == 1);
    // ... but PLAYER 2's row: the keyboard came for player 2, so both move in turn from there.
    CHECK(splitpick::PadTwo(-1, true, 1, 0, one) == -1);
    // A pad's press seen wins over a key held with it.
    CHECK(splitpick::PadTwo(0, true, 0, 0, one) == -1);
}

TEST_CASE("Player 2's pad acts once a press and repeats a held direction", "[menu][splitpick]") {
    splitpick::PadRepeat r;
    CHECK(splitpick::Fire(r, splitpick::kA, 0.0) == splitpick::kA);
    CHECK(splitpick::Fire(r, splitpick::kA, 0.5) == 0u);  // held: once
    CHECK(splitpick::Fire(r, 0, 0.6) == 0u);
    CHECK(splitpick::Fire(r, splitpick::kRight, 1.0) == splitpick::kRight);
    CHECK(splitpick::Fire(r, splitpick::kRight, 1.2) == 0u);
    CHECK(splitpick::Fire(r, splitpick::kRight, 1.41) == splitpick::kRight);  // 0.4 s held: it repeats
    CHECK(splitpick::Fire(r, splitpick::kRight, 1.45) == 0u);
    CHECK(splitpick::Fire(r, splitpick::kRight, 1.54) == splitpick::kRight);  // then every 0.12 s
    // A press held when the screen opened (held set from it) does not act.
    splitpick::PadRepeat opened;
    opened.held = splitpick::kA;
    CHECK(splitpick::Fire(opened, splitpick::kA, 0.0) == 0u);
    // A and B in the game's own way round.
    CHECK(splitpick::FromPad(splitpick::kA, false) == Input::Confirm);
    CHECK(splitpick::FromPad(splitpick::kB, false) == Input::Back);
    CHECK(splitpick::FromPad(splitpick::kA, true) == Input::Back);
    CHECK(splitpick::FromPad(splitpick::kB, true) == Input::Confirm);
    CHECK(splitpick::FromPad(splitpick::kLeft | splitpick::kA, false) == Input::Left);
    CHECK(splitpick::FromPad(0, false) == Input::None);
    // The stick past half its throw is the D-pad.
    CHECK(splitpick::StickBits(30000, 0) == splitpick::kRight);
    CHECK(splitpick::StickBits(-30000, 30000) == (splitpick::kLeft | splitpick::kUp));
    CHECK(splitpick::StickBits(8000, -8000) == 0u);
}

TEST_CASE("The tiles sit above the two players' cards, the cards side by side", "[menu][splitpick]") {
    for (int size = 0; size < 3; ++size) {
        const auto base = intermissionlayout::Make(false, size, false);
        const auto l = splitpick::Make(base, size, 13);
        INFO("MENU TEXT " << size);
        // Player 1 left, player 2 right, not overlapping, in the panel above its footer.
        CHECK(l.card[0].right < l.card[1].left);
        CHECK(l.card[0].top == l.card[1].top);
        CHECK(l.card[0].bottom <= base.footer.top);
        CHECK(l.card[0].left >= base.panel.left);
        CHECK(l.card[1].right <= base.panel.right);
        // The tiles under the header and above the cards; at least two rows of them and every column inside.
        CHECK(l.grid.area.top >= base.header.bottom);
        CHECK(l.grid.rows >= 2);
        const auto last = l.grid.Tile(std::min(12, l.grid.columns * l.grid.rows - 1), 0);
        CHECK(l.grid.Name(last).bottom <= l.card[0].top);
        CHECK(l.grid.Tile(l.grid.columns - 1, 0).right <= l.grid.area.right);
        // Each card's skins fit inside it, even many of them.
        for (int p = 0; p < 2; ++p) {
            for (const int count : {1, 4, 12}) {
                for (int i = 0; i < count; ++i) {
                    const auto t = splitpick::SkinTile(l, p, i, count);
                    CHECK(t.left >= l.card[static_cast<std::size_t>(p)].left);
                    CHECK(t.right <= l.card[static_cast<std::size_t>(p)].right);
                    CHECK(t.top > l.card[static_cast<std::size_t>(p)].top);
                    CHECK(t.bottom + l.skinName < l.card[static_cast<std::size_t>(p)].bottom);
                    if (i > 0) CHECK(t.left > splitpick::SkinTile(l, p, i - 1, count).right);
                }
            }
        }
        // The pointer: a tile, a skin on a card, nothing between.
        const auto t = l.grid.Tile(3, 0);
        CHECK(splitpick::TileAt(l, 0, (t.left + t.right) * 0.5f, (t.top + t.bottom) * 0.5f) == 3);
        const auto skin = splitpick::SkinTile(l, 1, 2, 5);
        CHECK(splitpick::SkinAt(l, 1, 5, (skin.left + skin.right) * 0.5f, (skin.top + skin.bottom) * 0.5f) == 2);
        CHECK(splitpick::SkinAt(l, 0, 5, (skin.left + skin.right) * 0.5f, (skin.top + skin.bottom) * 0.5f) == -1);
        CHECK(splitpick::TileAt(l, 0, 5.0f, 5.0f) == -1);
    }
    CHECK(splitpick::SkinTile(splitpick::Make(intermissionlayout::Make(false, 0, false), 0, 4), 2, 0, 1).Width() == 0.0f);
}

TEST_CASE("The title's view carries both players' CHARACTERS and its rows follow the lead cursor", "[menu][splitpick]") {
    nativemenu::Screen screen;
    for (int i = 0; i < 30; ++i) screen.items.push_back(nativemenu::Item{"C" + std::to_string(i), "Name\nLine"});
    auto pick = std::make_shared<nativemenu::SplitPick>();
    pick->players[0].character = 1;
    pick->players[1].character = 2;
    screen.splitPick = pick;
    int offset = 0;
    const auto view = matchui::MenuView(screen, 29, offset, false, 0);
    REQUIRE(view.splitPick);
    CHECK(view.rows.size() == 30);  // every tile; the drawer shows the rows from firstListed
    const auto l = splitpick::Make(intermissionlayout::Make(false, 0, false), 0, 30);
    CHECK(offset == 29 / l.grid.columns - l.grid.rows + 1);  // the cursor's row is the last one shown
    CHECK(view.firstListed == offset);
    const auto t = l.grid.Tile(29, offset);
    REQUIRE(t.Width() > 0.0f);
    CHECK(matchui::MenuHit(view, (t.left + t.right) * 0.5f, (t.top + t.bottom) * 0.5f) == 29);
    CHECK(splitpick::FirstRow(0, splitpick::Start(29, 0, 30), l) == offset);
}
