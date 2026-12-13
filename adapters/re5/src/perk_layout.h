#pragma once

// PERKS' boxes (nativemenu::PerkPicker; the user's answers on the Easier perk picking workshop, 2026-12-13, perk_picker.h):
// at the left, under the header, the character played (their face, their name, a line) and the cards one under another, as
// tall as the room shares among them (a slot's list of six fits whole at every MENU TEXT size on a full screen; more scroll
// so the cursor's shows); at the right, the cursor's card large. Drawing, the pointer and the scroll all use these.

#include <algorithm>

#include "intermission_layout.h"

namespace rmre5::perklayout {

using intermissionlayout::Rect;

struct Picker {
    Rect head{}, face{}, cards{}, side{};
    float cardH = 72.0f;     // a card's height
    float gap = 8.0f;        // between cards
    float pad = 8.0f;        // inside a card
    float badge = 40.0f;     // its badge's square
    float nameSize = 20.0f;  // its name
    float lineSize = 15.0f;  // what it does
    float kindSize = 12.0f;  // the slot's word in its chip before the name (the slots' screen)
    bool kinds = false;      // the cards carry a slot's word
    int count = 0;           // cards
    int rows = 0;            // how many show at once

    // Card `ordinal` from the first shown.
    Rect Card(int ordinal) const {
        const float y = cards.top + static_cast<float>(ordinal) * (cardH + gap);
        return {cards.left, y, cards.right, y + cardH};
    }
    // The lines of what it does that fit under the name (1 or 2).
    int Lines() const {
        const float room = cardH - pad * 2.0f - nameSize - 2.0f;
        return std::clamp(static_cast<int>(room / (lineSize * 1.15f)), 1, 2);
    }
};

// `base`: the panel's layout (intermissionlayout::Make, no grid, no tabs). `kinds`: the slots' screen (a slot's word in a chip
// before each name, on its line).
inline Picker Make(const intermissionlayout::Layout& base, int textSize, bool compact, int count, bool kinds) {
    const float k = static_cast<float>(std::clamp(textSize, 0, 2));
    Picker p;
    p.count = std::max(0, count);
    p.kinds = kinds;
    p.gap = compact ? 4.0f : 8.0f;
    p.pad = compact ? 4.0f : 8.0f;
    p.nameSize = base.rowSize * (compact ? 0.82f : 0.88f);
    p.lineSize = base.detailSize * (compact ? 0.72f : 0.78f);
    p.kindSize = base.detailSize * (compact ? 0.55f : 0.6f);
    const float headH = (compact ? 28.0f : 46.0f) + k * (compact ? 2.0f : 4.0f);
    p.head = {base.list.left, base.list.top, base.list.right, base.list.top + headH};
    p.face = {p.head.left, p.head.top, p.head.left + headH, p.head.bottom};
    p.cards = {base.list.left, p.head.bottom + p.gap * (compact ? 1.0f : 1.5f), base.list.right - 8.0f, base.list.bottom};
    p.side = {base.help.left, base.list.top, base.help.right, base.list.bottom};
    const float least = p.pad * 2.0f + p.nameSize + 2.0f + p.lineSize * 1.15f;
    const float most = p.pad * 2.0f + p.nameSize + 2.0f + p.lineSize * 1.15f * 2.0f + (compact ? 0.0f : 10.0f);
    const float room = p.cards.Height();
    const float share = p.count > 0 ? (room - p.gap * static_cast<float>(p.count - 1)) / static_cast<float>(p.count) : most;
    p.cardH = std::clamp(share, least, std::max(least, most));
    p.rows = std::max(1, static_cast<int>((room + p.gap + 0.5f) / (p.cardH + p.gap)));
    p.badge = std::min(p.cardH - p.pad * 2.0f, compact ? 30.0f : 48.0f + k * 4.0f);
    return p;
}

// The first card shown: as it was while the cursor's card shows, else the nearest that shows it; never so far down that room
// is left empty under the last card.
inline int FirstRow(int first, int cursor, const Picker& p) {
    const int most = std::max(0, p.count - p.rows);
    first = std::clamp(first, 0, most);
    if (cursor < first) first = cursor;
    if (cursor >= first + p.rows) first = cursor - p.rows + 1;
    return std::clamp(first, 0, most);
}

// The card under the pointer (its item), -1 none.
inline int ItemAt(const Picker& p, int first, float x, float y) {
    for (int i = 0; i < p.rows && first + i < p.count; ++i) {
        const Rect r = p.Card(i);
        if (Rect{r.left, r.top - p.gap * 0.5f, r.right, r.bottom + p.gap * 0.5f}.Contains(x, y)) return first + i;
    }
    return -1;
}

}  // namespace rmre5::perklayout
