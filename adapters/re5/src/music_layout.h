#pragma once

// The MUSIC screen's boxes (nativemenu::MusicShelf; the user's Music Menu answers, 2026-12-08, "A grid of covers": "Covers
// four across, like the SHOP's tiles ... The right panel shows the cursor's album larger, with its songs and where each one
// plays"). The covers take the left of the panel, four to a row, each with its name under it; three rows show when there
// are more than eight tiles (the game's two and ten albums on one screen), else two larger ones; more rows scroll so the
// cursor's row shows. The cursor's album fills the right. Drawing, the pointer and the D-pad all use these.

#include <algorithm>

#include "intermission_layout.h"
#include "intermission_navigation.h"

namespace rmre5::musiclayout {

using intermissionlayout::Rect;

struct Shelf {
    Rect grid{};  // the covers' room
    Rect side{};  // the cursor's album
    float cover = 120.0f;       // a cover's side
    float column = 150.0f;      // a column's width (the cover centred in it)
    float gap = 14.0f;          // between tiles
    float nameSize = 15.0f;     // the name under a cover
    float nameHeight = 36.0f;   // two lines: the name, or the name and a price
    float pitch = 0.0f;         // a row's height with its gap
    int columns = 4, rows = 2, count = 0;
    int TotalRows() const { return (count + columns - 1) / columns; }
    // Item `index`'s tile (its cover and its name under it) with `firstRow` the first row shown; empty (0 wide) when its
    // row is not shown.
    Rect Tile(int index, int firstRow) const {
        const int row = index / columns - firstRow;
        if (index < 0 || index >= count || row < 0 || row >= rows) return {0, 0, 0, 0};
        const float x = grid.left + static_cast<float>(index % columns) * (column + gap) + (column - cover) * 0.5f;
        const float y = grid.top + static_cast<float>(row) * pitch;
        return {x, y, x + cover, y + cover + 5.0f + nameHeight};
    }
    Rect Cover(const Rect& tile) const { return {tile.left, tile.top, tile.right, tile.top + cover}; }
    Rect Name(const Rect& tile) const { return {tile.left - gap * 0.4f, tile.top + cover + 5.0f, tile.right + gap * 0.4f, tile.bottom}; }
    // Where the pointer picks it: its column's width, its cover and its name.
    Rect Hit(int index, int firstRow) const {
        const Rect t = Tile(index, firstRow);
        if (t.Width() <= 0.0f) return t;
        const float pad = (column - cover) * 0.5f + gap * 0.5f;
        return {t.left - pad, t.top - gap * 0.5f, t.right + pad, t.bottom + gap * 0.5f};
    }
};

// `base`: the panel's layout (intermissionlayout::Make without a grid).
inline Shelf Make(const intermissionlayout::Layout& base, int textSize, int count, bool compact) {
    const int step = std::clamp(textSize, 0, 2);
    Shelf s;
    s.count = std::max(0, count);
    const float top = base.header.bottom + (compact ? 10.0f : 22.0f);
    const float bottom = base.footer.top - base.gap * 2.0f;
    const float left = base.header.left + (compact ? 6.0f : 12.0f);
    const float right = base.header.right;
    const float split = left + (right - left) * 0.57f;
    s.grid = {left, top, split, bottom};
    s.side = {split + (compact ? 16.0f : 26.0f), top, right, bottom};
    s.gap = compact ? 8.0f : 14.0f;
    s.nameSize = (compact ? 11.0f : 14.0f) + static_cast<float>(step) * (compact ? 1.0f : 2.0f);
    s.nameHeight = s.nameSize * 2.0f + 4.0f;
    s.column = (s.grid.Width() - s.gap * static_cast<float>(s.columns - 1)) / static_cast<float>(s.columns);
    const float h = s.grid.Height();
    const auto fits = [&](float cover) { return std::max(1, static_cast<int>((h + s.gap) / (cover + 5.0f + s.nameHeight + s.gap))); };
    int rows = fits(s.column);
    const int wanted = std::clamp((s.count + s.columns - 1) / s.columns, 1, 3);
    rows = std::max(rows, wanted);
    s.rows = rows;
    s.cover = std::max(24.0f, std::min(s.column, (h + s.gap) / static_cast<float>(rows) - s.gap - 5.0f - s.nameHeight));
    s.pitch = s.cover + 5.0f + s.nameHeight + s.gap;
    return s;
}

// The first row shown: as it was while the cursor's row is in view, else the nearest that shows it.
inline int FirstRow(int firstRow, int cursor, const Shelf& s) {
    const int most = std::max(0, s.TotalRows() - s.rows);
    firstRow = std::clamp(firstRow, 0, most);
    const int row = std::max(0, cursor) / s.columns;
    if (row < firstRow) firstRow = row;
    if (row >= firstRow + s.rows) firstRow = row - s.rows + 1;
    return std::clamp(firstRow, 0, most);
}

// The D-pad on the covers: along a row, up and down a column (the portraits' way).
inline int Step(int cursor, int count, intermissionnav::Direction direction) {
    return intermissionnav::PortraitStep(cursor, count, 4, direction);
}

}  // namespace rmre5::musiclayout
