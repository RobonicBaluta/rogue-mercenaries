#pragma once

// ACHIEVEMENTS' boxes (the user's answers on the Achievements that fit workshop, 2026-12-13,
// https://claude.ai/artifact/4U4p4AMHJPQt65AgzTQmqG: "tiles, four across", like the SHOP's squares, the cursor moving
// square by square): under the tab row, the cursor's tab (the items of its category) as tiles four to a row at the left,
// three rows at a time (two on a split screen's half), more rows scrolling so the cursor's shows; the cursor's card at the
// right (the layout's help column). LB and RB change the tab (intermissionnav::CategoryJump). Drawing, the pointer and the
// D-pad all use these.

#include <algorithm>
#include <string>

#include "intermission_layout.h"
#include "intermission_navigation.h"

namespace rmre5::achlayout {

using intermissionlayout::Rect;
using intermissionnav::Direction;

inline constexpr int kColumns = 4;

// The cursor's tab: the items [from, to) around it that share its category.
struct Tab {
    int from = 0, to = 0;
    int Count() const { return to - from; }
};
template <class Items>
Tab TabOf(const Items& items, int cursor) {
    const int n = static_cast<int>(items.size());
    if (n == 0) return {};
    cursor = std::clamp(cursor, 0, n - 1);
    const std::string& here = items[static_cast<std::size_t>(cursor)].category;
    Tab t{cursor, cursor + 1};
    while (t.from > 0 && items[static_cast<std::size_t>(t.from - 1)].category == here) --t.from;
    while (t.to < n && items[static_cast<std::size_t>(t.to)].category == here) ++t.to;
    return t;
}

struct Shelf {
    Rect grid{};  // the tiles' room
    Rect side{};  // the cursor's card
    float tileW = 150.0f, tileH = 140.0f, gap = 10.0f;
    int rows = 3;  // shown at once
    Tab tab;
    int TotalRows() const { return (tab.Count() + kColumns - 1) / kColumns; }
    // Item `item`'s tile with `firstRow` (of its tab) the first row shown; empty (0 wide) when it is not in the tab or its
    // row is not shown.
    Rect Tile(int item, int firstRow) const {
        const int i = item - tab.from;
        if (i < 0 || item >= tab.to) return {0, 0, 0, 0};
        const int row = i / kColumns - firstRow;
        if (row < 0 || row >= rows) return {0, 0, 0, 0};
        const float x = grid.left + static_cast<float>(i % kColumns) * (tileW + gap);
        const float y = grid.top + static_cast<float>(row) * (tileH + gap);
        return {x, y, x + tileW, y + tileH};
    }
};

// `base`: the panel's layout with its tab row (intermissionlayout::Make(compact, size, false, 3, true)); the tiles take its
// list's room less a scroll bar's, the card its help column.
inline Shelf Make(const intermissionlayout::Layout& base, bool compact, Tab tab) {
    Shelf s;
    s.tab = tab;
    s.gap = compact ? 5.0f : 10.0f;
    s.rows = compact ? 2 : 3;
    s.grid = {base.list.left, base.list.top, base.list.right - (compact ? 6.0f : 10.0f), base.list.bottom};
    s.side = base.help;
    s.tileW = (s.grid.Width() - s.gap * static_cast<float>(kColumns - 1)) / static_cast<float>(kColumns);
    s.tileH = (s.grid.Height() - s.gap * static_cast<float>(s.rows - 1)) / static_cast<float>(s.rows);
    return s;
}

// The first row shown (of the cursor's tab): as it was while the cursor's row is in view, else the nearest that shows it.
inline int FirstRow(int firstRow, int cursor, const Shelf& s) {
    const int most = std::max(0, s.TotalRows() - s.rows);
    firstRow = std::clamp(firstRow, 0, most);
    const int row = std::max(0, cursor - s.tab.from) / kColumns;
    if (row < firstRow) firstRow = row;
    if (row >= firstRow + s.rows) firstRow = row - s.rows + 1;
    return std::clamp(firstRow, 0, most);
}

// The D-pad on the tiles: along a row, up and down a column, inside the cursor's tab (the portraits' way).
inline int Step(const Shelf& s, int cursor, Direction direction) {
    if (s.tab.Count() <= 0) return cursor;
    return s.tab.from + intermissionnav::PortraitStep(cursor - s.tab.from, s.tab.Count(), kColumns, direction);
}

// The item under the pointer (its tile and half the gap around it), -1 none.
inline int ItemAt(const Shelf& s, int firstRow, float x, float y) {
    for (int i = s.tab.from; i < s.tab.to; ++i) {
        const Rect r = s.Tile(i, firstRow);
        if (r.Width() > 0.0f && Rect{r.left - s.gap * 0.5f, r.top - s.gap * 0.5f, r.right + s.gap * 0.5f, r.bottom + s.gap * 0.5f}.Contains(x, y))
            return i;
    }
    return -1;
}

}  // namespace rmre5::achlayout
