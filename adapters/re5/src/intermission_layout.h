#pragma once

#include <algorithm>

namespace rmre5::intermissionlayout {

// Local to a player's viewport on the game's centred 1280 x 720 canvas.
struct Rect {
    float left, top, right, bottom;
    float Width() const { return right - left; }
    float Height() const { return bottom - top; }
    bool Contains(float x, float y) const {
        return x >= left && x < right && y >= top && y < bottom;
    }
};

inline Rect PortraitSlot(Rect column, bool compact) {
    const float size = std::min({compact ? 96.0f : 196.0f, column.Width(), column.Height() * 0.45f});
    const float left = (column.left + column.right - size) * 0.5f;
    return {left, column.bottom - size, left + size, column.bottom};
}

// Fill the square without stretching. Keep the top of tall portraits so the
// face stays in frame. Wide art is cropped evenly on both sides.
inline Rect SquarePortraitUV(float width, float height) {
    if (width <= 0.0f || height <= 0.0f) return {};
    if (width <= height) return {0.0f, 0.0f, 1.0f, width / height};
    const float inset = (1.0f - height / width) * 0.5f;
    return {inset, 0.0f, 1.0f - inset, 1.0f};
}

struct Layout {
    Rect panel, header, grid, list, help, footer;
    Rect tabs;  // the shop's tab row above its tiles (empty: none)
    float titleSize, rowSize, detailSize, helpSize;
    int listRows;
    float pitch, gap;
    int columns = 3;  // the cells' columns, three rows of them

    // Cells and list entries have independent ordinals. The first shown
    // storage/offer entry is always list ordinal zero, even after scrolling.
    Rect Row(int ordinal, bool cell) const {
        if (cell) {
            const float stepX = (grid.Width() + gap) / static_cast<float>(columns);
            const float stepY = (grid.Height() + gap) / 3.0f;
            const float x = grid.left + static_cast<float>(ordinal % columns) * stepX;
            const float y = grid.top + static_cast<float>(ordinal / columns) * stepY;
            return {x, y, x + stepX - gap, y + stepY - gap};
        }
        const float y = list.top + ordinal * pitch;
        return {list.left, y, list.right, y + pitch - gap};
    }
};

// `columns`: the cells' (3 for Organize's grid, 4 for the shop's tiles); `tabs`: a tab row above them or above the list.
inline Layout Make(bool split, int textSize, bool grid, int columns = 3, bool tabs = false) {
    const int step = std::clamp(textSize, 0, 2);
    Layout layout{};
    layout.columns = std::clamp(columns, 1, 4);
    layout.panel = split ? Rect{24, 7, 1256, 353} : Rect{62, 44, 1218, 676};
    const float inset = split ? 18.0f : 28.0f;
    const float left = layout.panel.left + inset;
    const float right = layout.panel.right - inset;
    layout.header = {left, layout.panel.top + (split ? 6.0f : 14.0f), right,
                     layout.panel.top + (split ? 47.0f : 70.0f)};
    const float top = layout.header.bottom + (split ? 10.0f : 20.0f);
    const float gutter = split ? 20.0f : 24.0f;
    const float divider = left + (right - left) * (grid ? 0.59f : 0.58f);
    layout.gap = split ? 4.0f : 6.0f;
    layout.titleSize = (split ? 25.0f : 34.0f) + step * 3.0f;
    layout.rowSize = (split ? 20.0f : 23.0f) + step * 3.0f;
    layout.detailSize = (split ? 17.0f : 20.0f) + step * 2.0f;
    layout.footer = {left, layout.panel.bottom - layout.detailSize - (split ? 9.0f : 15.0f), right,
                     layout.panel.bottom - (split ? 4.0f : 7.0f)};
    const float bottom = layout.footer.top - layout.gap;
    layout.helpSize = (split ? 18.0f : 22.0f) + step * 2.0f;
    layout.pitch = (split ? 38.0f : 50.0f) + step * 7.0f;
    if (grid) {
        layout.grid = {left, top, divider, bottom};
        if (tabs) {
            const float row = split ? 28.0f : 36.0f;
            layout.tabs = {left, top, divider, top + row};
            layout.grid.top += row + layout.gap * 2.0f;
        }
        const float listEnd = top + (bottom - top) * (split ? 0.52f : 0.54f);
        layout.list = {divider + gutter, top, right, listEnd};
        layout.help = {divider + gutter, listEnd + layout.gap, right, bottom};
    } else {
        layout.list = {left, top, divider, bottom};
        // A list with tabs (the menu's SHOP and LEADERBOARDS, 2026-12-02): the tab row above it.
        if (tabs) {
            const float row = split ? 28.0f : 36.0f;
            layout.tabs = {left, top, divider, top + row};
            layout.list.top += row + layout.gap * 2.0f;
        }
        layout.help = {divider + gutter, top, right, bottom};
    }
    layout.listRows = static_cast<int>((layout.list.Height() + layout.gap) / layout.pitch);
    return layout;
}

// A style stage's roulette (nativemenu::Roulette, 2026-12-01): a band across the panel under its header, the list and the
// help below it. Its height on a whole screen or a split half.
inline float RouletteBand(bool split) { return split ? 72.0f : 136.0f; }
// The band's room: the panel's width from the list's top.
inline Rect RouletteRect(const Layout& l, float band) { return {l.header.left, l.list.top, l.header.right, l.list.top + band - 10.0f}; }
// The layout with `band` taken off the top of its list and its help (the rows the list shows counted again).
inline Layout BelowRoulette(Layout l, float band) {
    l.list.top += band;
    l.help.top += band;
    l.listRows = std::max(1, static_cast<int>((l.list.Height() + l.gap) / l.pitch));
    return l;
}

// The portrait tiles (CHARACTERS and SKINS; the user's design of 2026-11-30, the canvas "Character Select Rework"): square
// tiles across the panel, each with its short name under it, as big as MENU TEXT says; under them a strip with the cursor's
// line. Rows that do not fit scroll so the cursor's row shows.
struct PortraitGrid {
    Rect area{};   // the tiles' room
    Rect strip{};  // the cursor's line
    float tile = 96.0f, gap = 16.0f, nameSize = 15.0f, nameGap = 7.0f, pitch = 0.0f, left = 0.0f;
    int columns = 1, rows = 1, count = 0;
    int TotalRows() const { return (count + columns - 1) / columns; }
    // Item `index`'s tile with `firstRow` the first row shown; empty (0 wide) when its row is not shown.
    Rect Tile(int index, int firstRow) const {
        const int row = index / columns - firstRow;
        if (index < 0 || index >= count || row < 0 || row >= rows) return {0, 0, 0, 0};
        const float x = left + static_cast<float>(index % columns) * (tile + gap);
        const float y = area.top + static_cast<float>(row) * pitch;
        return {x, y, x + tile, y + tile};
    }
    // Its name, under it.
    Rect Name(const Rect& t) const { return {t.left - gap * 0.5f, t.bottom + nameGap, t.right + gap * 0.5f, t.bottom + nameGap + nameSize}; }
    // Where the pointer picks it: the tile and its name.
    Rect Hit(int index, int firstRow) const {
        const Rect t = Tile(index, firstRow);
        if (t.Width() <= 0.0f) return t;
        return {t.left - gap * 0.5f, t.top, t.right + gap * 0.5f, t.bottom + nameGap + nameSize + gap * 0.5f};
    }
};

// Tiles of 96, 124 or 144 units by MENU TEXT (standard, large, extra large; about half on a split screen's half).
inline PortraitGrid MakePortraitGrid(const Layout& base, int textSize, int count, bool split) {
    const int step = std::clamp(textSize, 0, 2);
    constexpr float kTile[3] = {96.0f, 124.0f, 144.0f};
    constexpr float kName[3] = {15.0f, 17.0f, 19.0f};
    PortraitGrid g;
    const float k = split ? 0.55f : 1.0f;
    g.tile = kTile[step] * k;
    g.gap = (16.0f + step * 2.0f) * k;
    g.nameSize = kName[step] * (split ? 0.8f : 1.0f);
    g.nameGap = split ? 4.0f : 7.0f;
    g.count = std::max(0, count);
    const float stripHeight = (split ? 52.0f : 96.0f) + step * (split ? 4.0f : 8.0f);
    g.strip = {base.header.left, base.footer.top - base.gap - stripHeight, base.header.right, base.footer.top - base.gap};
    g.area = {base.header.left + 12.0f, base.header.bottom + (split ? 10.0f : 22.0f), base.header.right - 12.0f,
              g.strip.top - (split ? 8.0f : 14.0f)};
    g.pitch = g.tile + g.nameGap + g.nameSize + g.gap;
    g.columns = std::max(1, static_cast<int>((g.area.Width() + g.gap) / (g.tile + g.gap)));
    g.rows = std::max(1, static_cast<int>((g.area.Height() + g.gap) / g.pitch));
    const int shown = std::clamp(g.count, 1, g.columns);
    const float width = static_cast<float>(shown) * g.tile + static_cast<float>(shown - 1) * g.gap;
    g.left = g.area.left + (g.area.Width() - width) * 0.5f;
    return g;
}

// The first row shown: the last one while the cursor's row is in view, else the nearest that shows it.
inline int PortraitFirstRow(int firstRow, int cursor, const PortraitGrid& g) {
    const int most = std::max(0, g.TotalRows() - g.rows);
    firstRow = std::clamp(firstRow, 0, most);
    const int row = std::max(0, cursor) / g.columns;
    if (row < firstRow) firstRow = row;
    if (row >= firstRow + g.rows) firstRow = row - g.rows + 1;
    return std::clamp(firstRow, 0, most);
}

}  // namespace rmre5::intermissionlayout
