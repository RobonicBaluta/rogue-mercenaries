// The refined LEADERBOARDS' boxes (the user's Leaderboards Refined canvas, 2026-12-02, https://claude.ai/artifact/CxsW5tjQMhMTo6h5wRGF8J):
// the board (tabs, chips, the table, the preview and the player's own place), the name's keyboard and the first-time
// card. The same boxes draw the screens (intermission_panel.cpp) and take the mouse (intermission_view.h). Inside the
// panel of intermissionlayout::Make on the whole 1280 x 720 canvas (the Play menu's screens are never split).
#pragma once

#include <algorithm>
#include <array>

#include "intermission_layout.h"

namespace rmre5::boardlayout {

using intermissionlayout::Rect;

// ---- the board ----------------------------------------------------------------------------------------------------
inline constexpr int kTableRows = 11;  // rows the table shows at once

// The table's columns, left to right: PLACE, ASC (the run's Ascension level, the user's pick "A column after PLACE"),
// PLAYER, SCORE, ARENAS, TIME, KILLS, HITS (each a left and right edge).
enum Column { kPlace, kAsc, kPlayer, kScore, kArenas, kTime, kKills, kHits, kColumns };

struct Board {
    Rect tabs;      // the tab strip (LB RB at its ends)
    Rect filters;   // the period chips (Y) and the character chip (X)
    Rect info;      // the tab's strip: the day, the character, the length; its note at the right
    Rect table;     // the header row and the rows
    Rect head;      // the column titles
    float rowsTop = 0.0f, pitch = 32.0f, rowHeight = 28.0f;
    std::array<Rect, kColumns> columns{};  // each column's left and right (top and bottom: the head's)
    Rect preview;   // the cursor's run
    Rect you;       // the player's own place
    Rect Row(int ordinal) const {
        const float y = rowsTop + static_cast<float>(ordinal) * pitch;
        return {table.left, y, table.right, y + rowHeight};
    }
};

inline Board MakeBoard(const intermissionlayout::Layout& panel) {
    Board b;
    const float left = panel.header.left, right = panel.header.right;
    const float top = panel.header.bottom + 12.0f, bottom = panel.footer.top - panel.gap;
    b.tabs = {left, top, right, top + 32.0f};
    b.filters = {left, b.tabs.bottom + 8.0f, right, b.tabs.bottom + 38.0f};
    b.info = {left, b.filters.bottom + 6.0f, right, b.filters.bottom + 30.0f};
    const float split = left + (right - left) * 0.635f;
    b.table = {left, b.info.bottom + 8.0f, split, bottom};
    b.head = {left, b.table.top, split, b.table.top + 22.0f};
    b.rowsTop = b.head.bottom + 4.0f;
    b.pitch = std::max(24.0f, (b.table.bottom - b.rowsTop) / static_cast<float>(kTableRows));
    b.rowHeight = b.pitch - 4.0f;
    // Column edges as shares of the table's width.
    static constexpr float kEdges[kColumns + 1] = {0.0f, 0.075f, 0.155f, 0.48f, 0.62f, 0.71f, 0.82f, 0.91f, 1.0f};
    for (int i = 0; i < kColumns; ++i) {
        const float l = left + (split - left) * kEdges[i], r = left + (split - left) * kEdges[i + 1];
        b.columns[static_cast<std::size_t>(i)] = {l + 6.0f, b.head.top, r - 6.0f, b.head.bottom};
    }
    b.preview = {split + 20.0f, b.table.top, right, bottom - 98.0f};
    b.you = {split + 20.0f, bottom - 88.0f, right, bottom};
    return b;
}

// The table's first row shown (an item index): the cursor's tab runs from `from` to `to` (items), and the window keeps the
// cursor in sight, moving as little as it can from `first`.
inline int FirstRow(int first, int cursor, int from, int to, int shown = kTableRows) {
    if (to <= from) return from;
    const int most = std::max(from, to - shown);
    first = std::clamp(first, from, most);
    if (cursor < first) first = cursor;
    if (cursor >= first + shown) first = cursor - shown + 1;
    return std::clamp(first, from, most);
}

// ---- the run card ---------------------------------------------------------------------------------------------------
struct Card {
    Rect top;     // the name, place and board
    Rect side;    // the character, perks and totals
    Rect arenas;  // every arena's row
    Rect versus;  // the line against the player's best
};

inline Card MakeCard(const intermissionlayout::Layout& panel) {
    Card c;
    const float left = panel.header.left, right = panel.header.right;
    const float top = panel.header.bottom + 12.0f, bottom = panel.footer.top - panel.gap;
    c.top = {left, top, right, top + 50.0f};
    c.side = {left, c.top.bottom + 10.0f, left + 330.0f, bottom};
    c.arenas = {c.side.right + 24.0f, c.top.bottom + 10.0f, right, bottom - 70.0f};
    c.versus = {c.side.right + 24.0f, bottom - 62.0f, right, bottom};
    return c;
}

// ---- the name's keyboard ------------------------------------------------------------------------------------------
struct Keys {
    Rect field;     // the name as typed
    Rect rule;      // the rule under it
    Rect grid;      // the keys
    Rect actions;   // the row under them
    Rect board;     // ON THE BOARD
    Rect controls;  // CONTROLS
    int columns = 10, rows = 4, actionCount = 4;
    float gap = 6.0f;
    Rect Key(int i) const {
        const float w = (grid.Width() - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns);
        const float h = (grid.Height() - gap * static_cast<float>(rows - 1)) / static_cast<float>(rows);
        const float x = grid.left + static_cast<float>(i % columns) * (w + gap);
        const float y = grid.top + static_cast<float>(i / columns) * (h + gap);
        return {x, y, x + w, y + h};
    }
    Rect Action(int i) const {
        const float w = (actions.Width() - gap * static_cast<float>(actionCount - 1)) / static_cast<float>(actionCount);
        const float x = actions.left + static_cast<float>(i) * (w + gap);
        return {x, actions.top, x + w, actions.bottom};
    }
};

inline Keys MakeKeys(const intermissionlayout::Layout& panel, int columns, int keys, int actions) {
    Keys k;
    const float left = panel.header.left, right = panel.header.right;
    const float top = panel.header.bottom + 12.0f, bottom = panel.footer.top - panel.gap;
    const float split = left + (right - left) * 0.64f;
    k.columns = std::max(1, columns);
    k.rows = std::max(1, (keys + k.columns - 1) / k.columns);
    k.actionCount = std::max(1, actions);
    k.field = {left, top, split, top + 64.0f};
    k.rule = {left, k.field.bottom + 4.0f, split, k.field.bottom + 26.0f};
    const float gridTop = k.rule.bottom + 14.0f;
    const float gridH = std::min(bottom - 66.0f - gridTop, static_cast<float>(k.rows) * 60.0f - 6.0f);
    k.grid = {left, gridTop, split, gridTop + gridH};
    k.actions = {left, k.grid.bottom + 12.0f, split, k.grid.bottom + 66.0f};
    k.board = {split + 24.0f, top, right, top + 110.0f};
    k.controls = {split + 24.0f, k.board.bottom + 16.0f, right, bottom};
    return k;
}

// The keyboard's cursor moved one key: the keys in rows of `columns`, then the actions (`count - keys` of them) under the
// last row, each as wide as a share of it. dx -1 left, 1 right; dy -1 up, 1 down. No wrapping.
inline int StepKeys(int cursor, int keys, int count, int columns, int dx, int dy) {
    if (count <= 0) return cursor;
    const int actions = count - keys;
    columns = std::max(1, columns);
    const int rows = (keys + columns - 1) / columns;
    const auto actionUnder = [&](int column) {
        if (actions <= 0) return -1;
        return keys + std::clamp(column * actions / columns, 0, actions - 1);
    };
    if (cursor >= keys) {
        const int a = cursor - keys;
        if (dx != 0) return keys + std::clamp(a + dx, 0, std::max(0, actions - 1));
        if (dy < 0 && keys > 0) {
            // Up to the last row's key over the action's middle.
            const int column = std::clamp((2 * a + 1) * columns / (2 * std::max(1, actions)), 0, columns - 1);
            return std::min(keys - 1, (rows - 1) * columns + column);
        }
        return cursor;
    }
    const int row = cursor / columns, column = cursor % columns;
    if (dx != 0) {
        const int to = row * columns + std::clamp(column + dx, 0, columns - 1);
        return to < keys ? to : cursor;
    }
    if (dy < 0) return row > 0 ? cursor - columns : cursor;
    if (dy > 0) {
        if (row + 1 < rows && cursor + columns < keys) return cursor + columns;
        const int a = actionUnder(column);
        return a >= 0 ? a : cursor;
    }
    return cursor;
}

// ---- the first time ------------------------------------------------------------------------------------------------
struct Welcome {
    Rect card;
    Rect name;
    Rect choices;  // the three choices, one under the other
    Rect notes;
    float choiceHeight = 50.0f, gap = 8.0f;
    Rect Choice(int i) const {
        const float y = choices.top + static_cast<float>(i) * (choiceHeight + gap);
        return {choices.left, y, choices.right, y + choiceHeight};
    }
};

inline Welcome MakeWelcome(const intermissionlayout::Layout& panel) {
    Welcome w;
    const float mid = (panel.header.left + panel.header.right) * 0.5f;
    const float top = panel.header.bottom + 12.0f, bottom = panel.footer.top - panel.gap;
    w.card = {mid - 380.0f, top, mid + 380.0f, bottom};
    w.name = {w.card.left + 30.0f, top + 70.0f, w.card.right - 30.0f, top + 160.0f};
    w.choices = {mid - 230.0f, w.name.bottom + 20.0f, mid + 230.0f, w.name.bottom + 20.0f + 3.0f * 58.0f};
    w.notes = {w.card.left + 30.0f, w.choices.bottom + 14.0f, w.card.right - 30.0f, bottom - 8.0f};
    return w;
}

}  // namespace rmre5::boardlayout
