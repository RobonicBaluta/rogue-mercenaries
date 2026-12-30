// The Rogue lobby's screen (Lobby B, the canvas "Your picks, refined", 2026-11-29): the arena's banner across the top,
// a row of player cards under it, the action bar along the foot (its buttons from the left, a note after them). The
// same boxes draw the lobby and take the mouse. With the run's strip (the Online view's pick "strip", 2026-12-24) the
// banner is a title line, the strip's tiles under it (ARENA with its picture) and the line that explains them.
#pragma once

#include <algorithm>
#include <array>
#include <vector>

#include "intermission_layout.h"

namespace rmre5::lobbylayout {

using intermissionlayout::Rect;

struct Layout {
    Rect banner;              // the arena's banner; with a strip, the title line
    Rect strip;               // the run's tiles (none: empty)
    std::vector<Rect> tiles;  // left to right
    Rect stripLine;           // the line under them
    std::array<Rect, 4> cards{};
    Rect bar;
    std::vector<Rect> actions;  // left to right, one per action
    Rect note;                  // after the last action
};

// The panel's inside between its header and its bottom edge (the bar takes the footer's place).
// The strip's tiles' shares of its width: ARENA (its picture) the widest, ASCENSION (its debuffs' credits) next.
inline float TileShare(int index) { return index == 0 ? 1.35f : index == 2 ? 1.15f : 1.0f; }

inline Layout Make(const intermissionlayout::Layout& panel, int actions, bool compact, int tiles = 0, int cardCount = 2) {
    Layout l;
    const float left = panel.list.left, right = panel.help.right;
    const float top = panel.list.top, bottom = panel.footer.bottom;
    const float gap = compact ? 6.0f : 12.0f;
    float below;
    if (tiles > 0) {
        l.banner = {left, top, right, top + (compact ? 26.0f : 40.0f)};
        l.strip = {left, l.banner.bottom + gap * 0.5f, right, l.banner.bottom + gap * 0.5f + (compact ? 48.0f : 92.0f)};
        const float tileGap = compact ? 5.0f : 10.0f;
        float shares = 0.0f;
        for (int i = 0; i < tiles; ++i) shares += TileShare(i);
        const float room = l.strip.Width() - tileGap * static_cast<float>(tiles - 1);
        float x = left;
        for (int i = 0; i < tiles; ++i) {
            const float w = room * TileShare(i) / shares;
            l.tiles.push_back({x, l.strip.top, x + w, l.strip.bottom});
            x += w + tileGap;
        }
        l.stripLine = {left, l.strip.bottom + gap * 0.5f, right, l.strip.bottom + gap * 0.5f + (compact ? 22.0f : 30.0f)};
        below = l.stripLine.bottom;
    } else {
        l.banner = {left, top, right, top + (compact ? 52.0f : 116.0f)};
        below = l.banner.bottom;
    }
    l.bar = {left, bottom - (compact ? 30.0f : 44.0f), right, bottom};
    const float cardsTop = below + gap, cardsBottom = std::max(cardsTop, l.bar.top - gap);
    cardCount = std::clamp(cardCount, 2, static_cast<int>(l.cards.size()));
    const float step = (right - left + gap) / static_cast<float>(cardCount);
    for (int i = 0; i < cardCount; ++i) {
        const float x = left + step * static_cast<float>(i);
        l.cards[i] = {x, cardsTop, i + 1 == cardCount ? right : x + step - gap, cardsBottom};
    }
    const int n = std::max(0, actions);
    // The buttons share three quarters of the bar (each at most 200 wide); the note has the rest.
    const float most = compact ? 150.0f : 200.0f;
    const float width = n > 0 ? std::min(most, (l.bar.Width() * 0.75f - gap * static_cast<float>(n - 1)) / static_cast<float>(n)) : 0.0f;
    float x = left;
    for (int i = 0; i < n; ++i) {
        l.actions.push_back({x, l.bar.top, x + width, l.bar.bottom});
        x += width + gap;
    }
    l.note = {std::min(x, right), l.bar.top, right, l.bar.bottom};
    return l;
}

// The bar's cursor: back (left or up) and forward (right or down) one, stopping at its ends.
inline int BarStep(int at, int count, bool back, bool forward) {
    if (count <= 0) return 0;
    at = std::clamp(at, 0, count - 1);
    if (back == forward) return at;
    return std::clamp(at + (forward ? 1 : -1), 0, count - 1);
}

// The strip's tile under (x, y): its ordinal; -1 elsewhere.
inline int TileAt(const Layout& l, float x, float y) {
    for (std::size_t i = 0; i < l.tiles.size(); ++i) {
        if (l.tiles[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

// Where on a tile (x) a click lands: -1 its left arrow's fifth, +1 its right arrow's, 0 the rest (its A).
inline int TileArrowAt(const Rect& tile, float x) {
    const float fifth = tile.Width() * 0.2f;
    return x < tile.left + fifth ? -1 : x >= tile.right - fifth ? 1 : 0;
}

// A strip tile's open list (Moving in the lobby's "A drop-down of its choices", 2026-12-24): under the line beneath the strip
// (the line keeps the highlighted choice's words), from its tile's left edge (kept inside the panel), over the cards and above
// the bar. As many rows as fit, opened with the cursor's in the middle where it can and scrolled only as the cursor leaves the
// rows shown (DropFirst); a mark at the top and the foot when more are above or below.
struct Drop {
    Rect box;               // the list's panel (empty: no list)
    std::vector<Rect> rows;  // the rows shown, top to bottom
    int first = 0;           // the choice in the first row
    bool moreAbove = false, moreBelow = false;
    float mark = 0.0f;       // the marks' room at the top and the foot
};
// The list's first row shown: `first` kept while the cursor is among the rows shown (so the mouse's highlight never scrolls it
// under the pointer), moved just enough to show the cursor otherwise; -1 (a list just opened): the cursor in the middle.
inline int DropFirst(int first, int cursor, int shown, int count) {
    if (shown <= 0 || count <= shown) return 0;
    if (first < 0) first = cursor - shown / 2;
    first = std::clamp(first, cursor - shown + 1, cursor);
    return std::clamp(first, 0, count - shown);
}

// `first`: the row the list showed first last frame (lobbynav::State::dropFirst; -1 none yet).
inline Drop MakeDrop(const Layout& l, int tile, int count, int cursor, bool compact, int first = -1) {
    Drop d;
    if (tile < 0 || tile >= static_cast<int>(l.tiles.size()) || count <= 0) return d;
    const Rect& t = l.tiles[static_cast<std::size_t>(tile)];
    const float right = l.banner.right;
    const float width = std::min(std::max(t.Width(), compact ? 200.0f : 360.0f), right - l.banner.left);
    const float left = std::max(l.banner.left, std::min(t.left, right - width));
    const float rowH = compact ? 22.0f : 36.0f;
    d.mark = compact ? 9.0f : 14.0f;
    const float top = (l.stripLine.bottom > l.stripLine.top ? l.stripLine.bottom : t.bottom) + (compact ? 2.0f : 4.0f);
    const float room = l.bar.top - (compact ? 4.0f : 8.0f) - top - d.mark * 2.0f;
    const int fit = std::max(1, static_cast<int>(room / rowH));
    const int shown = std::min(count, fit);
    cursor = std::clamp(cursor, 0, count - 1);
    d.first = DropFirst(first, cursor, shown, count);
    d.moreAbove = d.first > 0;
    d.moreBelow = d.first + shown < count;
    d.box = {left, top, left + width, top + d.mark * 2.0f + rowH * static_cast<float>(shown)};
    for (int i = 0; i < shown; ++i) {
        const float y = top + d.mark + rowH * static_cast<float>(i);
        d.rows.push_back({left, y, left + width, y + rowH});
    }
    return d;
}

// The list's choice under (x, y): its ordinal in the whole list; -1 elsewhere (its marks included).
inline int DropAt(const Drop& d, float x, float y) {
    for (std::size_t i = 0; i < d.rows.size(); ++i) {
        if (d.rows[i].Contains(x, y)) return d.first + static_cast<int>(i);
    }
    return -1;
}

// The action under (x, y): its ordinal in the bar; -1 elsewhere.
inline int ActionAt(const Layout& l, float x, float y) {
    for (std::size_t i = 0; i < l.actions.size(); ++i) {
        if (l.actions[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace rmre5::lobbylayout
