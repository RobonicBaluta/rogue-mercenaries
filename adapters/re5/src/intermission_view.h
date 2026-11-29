#pragma once

#include "intermission_navigation.h"
#include "match_ui.h"
#include <utility>

namespace rmre5::matchui {

// Title, lobby and between-arena screens publish the same visible rows.
// Both click handling and drawing use their positions in this exact view.
inline View MenuView(const nativemenu::Screen& screen, int cursor, int& offset, bool compact, int size) {
    View view;
    view.panel = screen.panel;
    view.header = screen.header;
    view.owner = screen.owner;
    view.portrait = screen.portrait;
    view.portraitSlot = screen.portrait >= 0 ||
        std::any_of(screen.items.begin(), screen.items.end(), [](const auto& item) { return item.portrait >= 0; });
    view.textSize = std::clamp(size, 0, 2);
    view.compact = compact;
    view.totalItems = static_cast<int>(screen.items.size());
    view.grid = std::clamp(screen.grid, 0, std::min(9, view.totalItems));
    cursor = std::clamp(cursor, 0, std::max(0, view.totalItems - 1));
    view.help = view.totalItems ? screen.items[cursor].help : screen.empty_help;
    if (view.totalItems && screen.items[cursor].portrait >= 0) view.portrait = screen.items[cursor].portrait;
    view.stage = view.totalItems && screen.items[cursor].stage >= 0 ? screen.items[cursor].stage : screen.stage;
    const auto layout = intermissionlayout::Make(compact, view.textSize, view.grid > 0);
    offset = intermissionnav::FirstListed(offset, cursor, view.grid, view.totalItems, layout.listRows);
    view.firstListed = offset;
    const auto add = [&](int index) {
        const auto& item = screen.items[index];
        ViewRow row;
        row.index = index;
        row.label = item.label;
        row.key = item.key;
        row.icon = item.icon;
        row.detail = item.detail;
        row.stage = item.stage;
        row.argb = item.color;
        row.selected = index == cursor;
        row.locked = item.locked;
        row.cell = index < view.grid;
        view.rows.push_back(std::move(row));
    };
    for (int i = 0; i < view.grid; ++i) add(i);
    for (int i = offset; i < std::min(view.totalItems, offset + layout.listRows); ++i) add(i);
    return view;
}

inline const ViewRow* MenuRowAt(const View& view, float x, float y) {
    const auto layout = intermissionlayout::Make(view.compact, view.textSize, view.grid > 0);
    for (const ViewRow& row : view.rows) {
        const int ordinal = row.cell ? row.index : row.index - view.firstListed;
        if (layout.Row(ordinal, row.cell).Contains(x, y)) return &row;
    }
    return nullptr;
}

inline int MenuHit(const View& view, float x, float y) {
    const auto* row = MenuRowAt(view, x, y);
    return row ? row->index : -1;
}

inline int MenuHit(const View& view, const nativemenu::Screen& current, float x, float y) {
    if (view.panel != current.panel) return -1;
    const auto* row = MenuRowAt(view, x, y);
    return row && intermissionnav::SameRow(current, row->index, row->key, row->label) ? row->index : -1;
}

}  // namespace rmre5::matchui

namespace rmre5::nativemenu {
bool TitleView(matchui::View& view);
}
