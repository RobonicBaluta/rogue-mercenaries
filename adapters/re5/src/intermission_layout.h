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

// `columns`: the cells' (3 for Organize's grid, 4 for the shop's tiles); `tabs`: a tab row above them (the shop's).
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
        layout.help = {divider + gutter, top, right, bottom};
    }
    layout.listRows = static_cast<int>((layout.list.Height() + layout.gap) / layout.pitch);
    return layout;
}

}  // namespace rmre5::intermissionlayout
