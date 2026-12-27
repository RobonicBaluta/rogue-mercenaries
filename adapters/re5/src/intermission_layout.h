#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace rmre5::intermissionlayout {

// Help text wraps to its box at every MENU TEXT size (the Smaller Improvements page, 2026-12-09; the breaks were placed
// by hand for one size): a line break inside a sentence (the next line starts in lower case or with "(", the line before
// ends without . ! ? or :) becomes a space, and the box's wrap places the line ends. A sentence's end, a title line and a
// line starting in capitals keep their break.
inline std::string Reflow(std::string text) {
    constexpr std::string_view kEnds = ".!?:\n";
    for (std::size_t i = 1; i + 1 < text.size(); ++i) {
        if (text[i] != '\n') continue;
        std::size_t p = i;
        while (p > 0 && text[p - 1] == ' ') --p;
        if (p == 0) continue;
        const char after = text[i + 1];
        const bool continues = (after >= 'a' && after <= 'z') || after == '(';
        if (continues && kEnds.find(text[p - 1]) == std::string_view::npos) text[i] = ' ';
    }
    return text;
}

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

// The tabs of a screen that shows one of them at a time (nativemenu::Screen::oneTab), by their order: the tab row less a
// button's room at each end (LB, RB), shared out evenly, so a click finds a name without the font.
inline std::vector<Rect> MakeTabChips(const Layout& l, int tabs) {
    std::vector<Rect> out;
    if (tabs <= 0 || l.tabs.Height() <= 0.0f) return out;
    const float end = l.tabs.Height() * 1.35f, gap = l.gap;
    const float from = l.tabs.left + end, to = l.tabs.right - end;
    const float each = (to - from - gap * static_cast<float>(tabs - 1)) / static_cast<float>(tabs);
    for (int i = 0; i < tabs; ++i) {
        const float x = from + static_cast<float>(i) * (each + gap);
        out.push_back({x, l.tabs.top + 2.0f, x + each, l.tabs.bottom - 2.0f});
    }
    return out;
}

// A value row's "◀ VALUE ▶" (value_rows.h): a fixed share of the row's right end, so a click finds an arrow without the
// font. `row` is the row's box (Layout::Row); the drawer keeps 20 (13 + half the row's slant of 14) inside each end.
struct ValueArrows {
    Rect left, value, right;  // the left arrow's room (and click), the value's, the right arrow's
};
inline ValueArrows MakeValueArrows(Rect row, float detailSize) {
    constexpr float kInset = 20.0f;
    const float end = row.right - kInset;
    const float width = std::min((row.Width() - kInset * 2.0f) * 0.44f, detailSize * 12.0f);
    const float arrow = detailSize * 1.3f;
    const float start = end - width;
    return {{start, row.top, start + arrow, row.bottom},
            {start + arrow, row.top, end - arrow, row.bottom},
            {end - arrow, row.top, row.right, row.bottom}};
}

// A confirm card (nativemenu::Screen::confirm, U5 of the Smaller Improvements workshop): centred on the panel under its
// header, the question's text, then its two buttons side by side, going on at the left and keeping at the right.
struct ConfirmCard {
    Rect card, text, go, keep;
};
inline ConfirmCard MakeConfirmCard(const Layout& l) {
    const float top = l.list.top, bottom = l.footer.top - l.gap * 2.0f;
    const float w = std::min((l.panel.right - l.panel.left) * 0.62f, 780.0f), h = std::min(bottom - top, 330.0f);
    const float cx = (l.panel.left + l.panel.right) * 0.5f, cy = (top + bottom) * 0.5f;
    ConfirmCard c{};
    c.card = {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f};
    const float pad = h < 220.0f ? 14.0f : 26.0f, button = std::min(l.pitch, h * 0.3f);
    c.go = {c.card.left + pad, c.card.bottom - pad - button, cx - pad * 0.5f, c.card.bottom - pad};
    c.keep = {cx + pad * 0.5f, c.go.top, c.card.right - pad, c.go.bottom};
    c.text = {c.card.left + pad, c.card.top + pad + 9.0f, c.card.right - pad, c.go.top - pad * 0.6f};
    return c;
}

// STATISTICS' tiles (nativemenu::Screen::stats; the user's quick pick in the Smaller Improvements workshop, 2026-12-09: "Runs,
// kills, bosses and characters, each in a section with big numbers"): each section a box with its name on top and its tiles
// side by side, the cursor's help under them all. A `wide` section (ACHIEVEMENTS: the user's answer on the Achievements that
// fit workshop, 2026-12-13, "its own row across") has a row of its own; the others share rows in their order, five tiles to a
// row at most (a section with more alone), each as wide as its tiles, so a row's tiles are alike (RUNS and KILLS; BOSSES,
// CHARACTERS, RECORDS and LAST RUN: three rows with ACHIEVEMENTS, where pairs made four and squeezed the numbers to 15 px).
// `counts`: each section's tiles.
struct StatTiles {
    struct Section {
        Rect box, title;
        std::vector<Rect> tiles;
    };
    std::vector<Section> sections;
    Rect help;
};
inline StatTiles MakeStatTiles(const Layout& l, const std::vector<int>& counts, const std::vector<bool>& wide = {}) {
    StatTiles out;
    const float left = l.list.left, right = l.help.right, top = l.list.top;
    const float helpH = l.rowSize * 2.4f;
    const float bottom = l.footer.top - l.gap - helpH;
    out.help = {left, bottom + l.gap, right, l.footer.top - l.gap};
    const int n = static_cast<int>(counts.size());
    const auto isWide = [&](int i) { return i < static_cast<int>(wide.size()) && wide[static_cast<std::size_t>(i)]; };
    const auto weight = [&](int i) { return std::max(1, counts[static_cast<std::size_t>(i)]); };
    constexpr int kRowTiles = 5;
    // The rows: each a list of sections.
    std::vector<std::vector<int>> rows;
    std::vector<int> row;
    int tiles = 0;
    const auto close = [&] {
        if (!row.empty()) rows.push_back(row);
        row.clear();
        tiles = 0;
    };
    for (int i = 0; i < n; ++i) {
        if (isWide(i)) {
            close();
            rows.push_back({i});
            continue;
        }
        if (!row.empty() && tiles + weight(i) > kRowTiles) close();
        row.push_back(i);
        tiles += weight(i);
    }
    close();
    out.sections.resize(static_cast<std::size_t>(n));
    const int rowCount = static_cast<int>(rows.size());
    const float gap = l.gap * 1.5f;
    const float boxH = rowCount > 0 ? (bottom - top - gap * static_cast<float>(rowCount - 1)) / static_cast<float>(rowCount) : 0.0f;
    const float titleH = l.detailSize + 8.0f, pad = 14.0f, tileGap = 10.0f;
    for (int r = 0; r < rowCount; ++r) {
        const auto& line = rows[static_cast<std::size_t>(r)];
        const int across = static_cast<int>(line.size());
        int weights = 0;
        for (const int i : line) weights += weight(i);
        const float room = right - left - gap * static_cast<float>(across - 1);
        const float y = top + static_cast<float>(r) * (boxH + gap);
        float x = left;
        for (int col = 0; col < across; ++col) {
            const int i = line[static_cast<std::size_t>(col)];
            const float boxW = room * static_cast<float>(weight(i)) / static_cast<float>(weights);
            StatTiles::Section s;
            s.box = {x, y, col == across - 1 ? right : x + boxW, y + boxH};
            x += boxW + gap;
            s.title = {s.box.left + pad, s.box.top + 6.0f, s.box.right - pad, s.box.top + 6.0f + titleH};
            const int k = std::max(1, counts[static_cast<std::size_t>(i)]);
            const float tileW = (s.box.Width() - pad * 2.0f - tileGap * static_cast<float>(k - 1)) / static_cast<float>(k);
            for (int t = 0; t < counts[static_cast<std::size_t>(i)]; ++t) {
                const float tx = s.box.left + pad + static_cast<float>(t) * (tileW + tileGap);
                s.tiles.push_back({tx, s.title.bottom + 4.0f, tx + tileW, s.box.bottom - 10.0f});
            }
            out.sections[static_cast<std::size_t>(i)] = std::move(s);
        }
    }
    return out;
}

// A style stage's roulette (nativemenu::Roulette, 2026-12-01): a band across the panel under its header, the list and the
// help below it. Its height on a whole screen or a split half.
// A crate's OPEN 5 (crate_menus.h Wheel): a lane a crate, each lower than one alone.
inline float RouletteBand(bool split, int lanes = 1) {
    if (lanes <= 1) return split ? 72.0f : 136.0f;
    const float lane = split ? 30.0f : 58.0f, gap = split ? 3.0f : 5.0f;
    return 16.0f + static_cast<float>(lanes) * lane + static_cast<float>(lanes - 1) * gap + 10.0f;
}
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
