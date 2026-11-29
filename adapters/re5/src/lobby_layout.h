// The Rogue lobby's screen (Lobby B, the canvas "Your picks, refined", 2026-11-29): the arena's banner across the top,
// the two players' cards under it, the action bar along the foot (its buttons from the left, a note after them). The
// same boxes draw the lobby and take the mouse.
#pragma once

#include <algorithm>
#include <vector>

#include "intermission_layout.h"

namespace rmre5::lobbylayout {

using intermissionlayout::Rect;

struct Layout {
    Rect banner;
    Rect cards[2];
    Rect bar;
    std::vector<Rect> actions;  // left to right, one per action
    Rect note;                  // after the last action
};

// The panel's inside between its header and its bottom edge (the bar takes the footer's place).
inline Layout Make(const intermissionlayout::Layout& panel, int actions, bool compact) {
    Layout l;
    const float left = panel.list.left, right = panel.help.right;
    const float top = panel.list.top, bottom = panel.footer.bottom;
    const float gap = compact ? 6.0f : 12.0f;
    l.banner = {left, top, right, top + (compact ? 52.0f : 116.0f)};
    l.bar = {left, bottom - (compact ? 30.0f : 44.0f), right, bottom};
    const float cardsTop = l.banner.bottom + gap, cardsBottom = std::max(cardsTop, l.bar.top - gap);
    const float mid = (left + right) * 0.5f;
    l.cards[0] = {left, cardsTop, mid - gap * 0.5f, cardsBottom};
    l.cards[1] = {mid + gap * 0.5f, cardsTop, right, cardsBottom};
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

// The action under (x, y): its ordinal in the bar; -1 elsewhere.
inline int ActionAt(const Layout& l, float x, float y) {
    for (std::size_t i = 0; i < l.actions.size(); ++i) {
        if (l.actions[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace rmre5::lobbylayout
