#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>

#include "intermission_layout.h"
#include "intermission_navigation.h"

// Split screen's character select, both players at once (the user's pick in the Smaller Improvements workshop, 2026-12-09,
// U7 "Both on one screen": "Both players pick at once on the character select. Player 1's cursor is orange and player 2's
// is blue, and each pad moves its own. Skins open on each player's half."). One CHARACTERS screen: the tiles across the top,
// each player's card under them (player 1 left, player 2 right). A on a tile picks that player's character and opens its
// skins on their card; A on a skin wears it and closes the skins; B closes the skins, and on the tiles either player's B
// leaves the screen. One pad alone moves both players in turn; it is player 2's own only beside the keyboard as player 1
// (the user, 2026-12-13: "any of the two users should be able to go back and close that, when I entered since I only had
// a controller it autodetected it as second player and I couldn't go back"). The title host (native_menu.cpp) moves the
// cursors; the model (mod.cpp) keeps the picks; intermission_panel.cpp draws it.
namespace rmre5::splitpick {

using intermissionlayout::Rect;

enum class Stage : std::uint8_t { Tiles, Skins };

struct State {
    std::array<int, 2> tile{0, 0};                 // each player's cursor on the character tiles
    std::array<Stage, 2> stage{Stage::Tiles, Stage::Tiles};
    std::array<int, 2> skin{0, 0};                 // each player's cursor on their skins (Stage::Skins)
    int lead = 0;        // the player who moved last: the rows of tiles shown follow their cursor
    bool padTwo = true;  // player 2 has a pad of their own; without one, `main` says whom the menu's input moves
    int main = 0;        // the player the menu's own input (player 1's pad, the keyboard and the mouse) moves
};

enum class Input : std::uint8_t { None, Left, Right, Up, Down, Confirm, Back };

enum class Act : std::uint8_t {
    None,
    Moved,       // a cursor moved
    Pick,        // `index`: the tile chosen: that player's character (the model's "P1:PICK" / "P2:PICK")
    Wear,        // `index`: the skin chosen ("P1:WEAR" / "P2:WEAR")
    CloseSkins,  // back from the skins to the tiles
    Leave,       // a player's B on the tiles (either player's): the screen closes
};

struct Step {
    Act act = Act::None;
    int index = -1;
};

/// The cursors as the screen opens: each on their own character (-1: the first tile).
inline State Start(int one, int two, int tiles) {
    State s;
    const int last = std::max(0, tiles - 1);
    s.tile = {std::clamp(one < 0 ? 0 : one, 0, last), std::clamp(two < 0 ? 0 : two, 0, last)};
    return s;
}

/// One input of `player` (0 or 1). `tiles` the character tiles, `columns` their columns, `skins` the player's skins.
inline Step Apply(State& s, int player, Input in, int tiles, int columns, int skins) {
    if (player < 0 || player > 1 || in == Input::None) return {};
    const auto p = static_cast<std::size_t>(player);
    using intermissionnav::Direction;
    if (s.stage[p] == Stage::Tiles) {
        switch (in) {
            case Input::Confirm:
                if (tiles <= 0) return {};
                return {Act::Pick, std::clamp(s.tile[p], 0, tiles - 1)};
            // B on the tiles leaves the screen, whichever player pressed it (player 2's own pad too, 2026-12-13): the
            // picks are the model's already, so nothing is lost.
            case Input::Back: return {Act::Leave, -1};
            default: break;
        }
        const Direction d = in == Input::Left ? Direction::Left : in == Input::Right ? Direction::Right
                            : in == Input::Up ? Direction::Up : Direction::Down;
        const int to = intermissionnav::PortraitStep(s.tile[p], tiles, columns, d);
        if (to == s.tile[p]) return {};
        s.tile[p] = to;
        s.lead = player;
        return {Act::Moved, to};
    }
    // Their skins: one row, left and right (up and down too, as the D-pad's other way).
    switch (in) {
        case Input::Confirm:
            if (skins <= 0) return {};
            return {Act::Wear, std::clamp(s.skin[p], 0, skins - 1)};
        case Input::Back:
            s.stage[p] = Stage::Tiles;
            return {Act::CloseSkins, -1};
        default: break;
    }
    const int step = in == Input::Left || in == Input::Up ? -1 : 1;
    const int to = std::clamp(s.skin[p] + step, 0, std::max(0, skins - 1));
    if (to == s.skin[p]) return {};
    s.skin[p] = to;
    return {Act::Moved, to};
}

/// A character picked: its skins open on the player's card, the cursor on the one worn (-1: the first).
inline void OpenSkins(State& s, int player, int wearing, int skins) {
    if (player < 0 || player > 1) return;
    const auto p = static_cast<std::size_t>(player);
    s.stage[p] = Stage::Skins;
    s.skin[p] = std::clamp(wearing < 0 ? 0 : wearing, 0, std::max(0, skins - 1));
}

/// A skin worn: back to the tiles.
inline void CloseSkins(State& s, int player) {
    if (player >= 0 && player <= 1) s.stage[static_cast<std::size_t>(player)] = Stage::Tiles;
}

/// Player 2's pad: the first connected XInput user other than player 1's (`primary`; -1 the keyboard); -1 none.
inline int SecondPad(int primary, const bool (&connected)[4]) {
    for (int user = 0; user < 4; ++user) {
        if (user != primary && connected[user]) return user;
    }
    return -1;
}

/// The XInput pads connected.
inline int ConnectedPads(const bool (&connected)[4]) {
    return static_cast<int>(std::count(std::begin(connected), std::end(connected), true));
}

/// Player 2's pad as the screen opens. `opener`: the connected pad whose A, B or START is held as it opens (-1: none seen);
/// `keysOpened`: the keyboard's Enter opened it (a click or a Deck's tap does not count, as START RUN reads it);
/// `firstPlayer`: whose PLAYER row opened it. One pad: player 2's own only when the keyboard opened PLAYER 1's row, the
/// keyboard being player 1 as the game's split screen has it when the keyboard starts a run (mod.cpp AutoCoopLobby,
/// CaptureStartRunInput); otherwise none: the one controller and the keyboard move both players in turn (the user,
/// 2026-12-13, alone with one pad: "it autodetected it as second player and I couldn't go back"). Two or more: a pad that
/// opened PLAYER 2's row is player 2's; one that opened PLAYER 1's is player 1's, player 2's another connected one;
/// without a pad, player 1's is `primary` (the mod's player 1 pad at the title) or else the first connected one, player
/// 2's the next. -1: none.
inline int PadTwo(int opener, bool keysOpened, int firstPlayer, int primary, const bool (&connected)[4]) {
    const bool padOpened = opener >= 0 && opener < 4 && connected[opener];
    const int pads = ConnectedPads(connected);
    if (pads < 2) return pads == 1 && keysOpened && !padOpened && firstPlayer == 0 ? SecondPad(-1, connected) : -1;
    if (padOpened) return firstPlayer == 1 ? opener : SecondPad(opener, connected);
    if (primary < 0 || primary > 3 || !connected[primary]) primary = SecondPad(-1, connected);
    return SecondPad(primary, connected);
}

// XInput's D-pad, A and B bits (and the left stick read as the D-pad).
constexpr unsigned kUp = 0x0001, kDown = 0x0002, kLeft = 0x0004, kRight = 0x0008, kA = 0x1000, kB = 0x2000;

/// The left stick past half its throw as D-pad bits (y up is positive, as XInput has it).
inline unsigned StickBits(int x, int y) {
    constexpr int kThrow = 16384;
    unsigned bits = 0;
    if (x <= -kThrow) bits |= kLeft;
    if (x >= kThrow) bits |= kRight;
    if (y >= kThrow) bits |= kUp;
    if (y <= -kThrow) bits |= kDown;
    return bits;
}

/// Player 2's pad read like a menu: a button pressed acts once; a direction held acts again after 0.4 s, then every 0.12 s.
struct PadRepeat {
    unsigned held = 0;
    double since = 0.0;  // the directions held since
    double fired = 0.0;  // their last repeat
};
inline unsigned Fire(PadRepeat& r, unsigned bits, double now) {
    constexpr unsigned kDirections = kUp | kDown | kLeft | kRight;
    unsigned out = bits & ~r.held;  // pressed now
    const unsigned dirs = bits & kDirections;
    if (dirs != (r.held & kDirections)) {
        r.since = now;
        r.fired = now;
    } else if (dirs != 0 && now - r.since >= 0.4 && now - r.fired >= 0.12) {
        out |= dirs;
        r.fired = now;
    }
    r.held = bits;
    return out;
}

/// One input from fired bits: a direction first (left, right, up, down, as the menu's tiles read them), then A, then B.
/// `swapped`: the game's confirm is B (its own setting): B picks and A goes back.
inline Input FromPad(unsigned fired, bool swapped) {
    if (fired & kLeft) return Input::Left;
    if (fired & kRight) return Input::Right;
    if (fired & kUp) return Input::Up;
    if (fired & kDown) return Input::Down;
    if (fired & (swapped ? kB : kA)) return Input::Confirm;
    if (fired & (swapped ? kA : kB)) return Input::Back;
    return Input::None;
}

// ---- where everything is (1280 x 720 canvas, the whole screen: the Play menu is never split) ----

struct Layout {
    intermissionlayout::PortraitGrid grid;  // the character tiles
    std::array<Rect, 2> card{};             // each player's card: player 1 left, player 2 right
    float head = 30.0f;                     // a card's title band
    float skinTile = 56.0f, skinGap = 10.0f, skinName = 14.0f;
};

/// The tiles a little smaller than the one-player screen's (84, 98, 112 by MENU TEXT) so two rows and the cards fit.
inline Layout Make(const intermissionlayout::Layout& base, int textSize, int tiles) {
    const int step = std::clamp(textSize, 0, 2);
    constexpr float kTile[3] = {84.0f, 98.0f, 112.0f};
    constexpr float kGap[3] = {14.0f, 16.0f, 18.0f};
    constexpr float kName[3] = {15.0f, 17.0f, 19.0f};
    constexpr float kCard[3] = {150.0f, 162.0f, 176.0f};
    Layout l;
    auto& g = l.grid;
    g.tile = kTile[step];
    g.gap = kGap[step];
    g.nameSize = kName[step];
    g.nameGap = 7.0f;
    g.count = std::max(0, tiles);
    const float bottom = base.footer.top - base.gap;
    const float top = bottom - kCard[step];
    const float mid = (base.header.left + base.header.right) * 0.5f;
    l.card[0] = {base.header.left, top, mid - 9.0f, bottom};
    l.card[1] = {mid + 9.0f, top, base.header.right, bottom};
    l.head = 26.0f + step * 3.0f;
    l.skinTile = kTile[step] * 0.62f;
    l.skinGap = 10.0f + step * 2.0f;
    l.skinName = kName[step] * 0.85f;
    g.strip = {};  // no strip: the cards say it
    g.area = {base.header.left + 12.0f, base.header.bottom + 18.0f, base.header.right - 12.0f, top - 12.0f};
    g.pitch = g.tile + g.nameGap + g.nameSize + g.gap;
    g.columns = std::max(1, static_cast<int>((g.area.Width() + g.gap) / (g.tile + g.gap)));
    g.rows = std::max(1, static_cast<int>((g.area.Height() + g.gap) / g.pitch));
    const int shown = std::clamp(g.count, 1, g.columns);
    const float width = static_cast<float>(shown) * g.tile + static_cast<float>(shown - 1) * g.gap;
    g.left = g.area.left + (g.area.Width() - width) * 0.5f;
    return l;
}

/// A card's skins row: skin `index` of `count`, the tiles shrunk to fit the card's width when there are many.
inline Rect SkinTile(const Layout& l, int player, int index, int count) {
    if (player < 0 || player > 1 || index < 0 || index >= count) return {0, 0, 0, 0};
    const Rect& c = l.card[static_cast<std::size_t>(player)];
    const float pad = 18.0f;
    const float room = c.Width() - pad * 2.0f;
    const float size = std::min(l.skinTile, (room - static_cast<float>(count - 1) * l.skinGap) / static_cast<float>(count));
    const float width = static_cast<float>(count) * size + static_cast<float>(count - 1) * l.skinGap;
    const float left = c.left + pad + std::max(0.0f, (room - width) * 0.5f);
    const float top = c.top + l.head + 10.0f;
    const float x = left + static_cast<float>(index) * (size + l.skinGap);
    return {x, top, x + size, top + size};
}

/// The first row of tiles shown: the lead player's cursor in view.
inline int FirstRow(int firstRow, const State& s, const Layout& l) {
    return intermissionlayout::PortraitFirstRow(firstRow, s.tile[static_cast<std::size_t>(std::clamp(s.lead, 0, 1))], l.grid);
}

/// The tile under the pointer (-1 none), with `firstRow` the first row shown.
inline int TileAt(const Layout& l, int firstRow, float x, float y) {
    for (int i = 0; i < l.grid.count; ++i) {
        if (l.grid.Hit(i, firstRow).Contains(x, y)) return i;
    }
    return -1;
}

/// The skin under the pointer on `player`'s card (-1 none).
inline int SkinAt(const Layout& l, int player, int count, float x, float y) {
    for (int i = 0; i < count; ++i) {
        const Rect t = SkinTile(l, player, i, count);
        if (Rect{t.left - l.skinGap * 0.5f, t.top, t.right + l.skinGap * 0.5f, t.bottom + l.skinName + 8.0f}.Contains(x, y)) return i;
    }
    return -1;
}

}  // namespace rmre5::splitpick
