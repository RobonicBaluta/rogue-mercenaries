#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "intermission_layout.h"
#include "native_menu.h"

namespace rmre5::intermissionnav {

inline int RestoreCursor(const nativemenu::Screen& screen, int cursor, const std::string& key) {
    if (!key.empty()) {
        const auto found = std::find_if(screen.items.begin(), screen.items.end(),
            [&](const nativemenu::Item& item) { return item.key == key; });
        if (found != screen.items.end()) return static_cast<int>(found - screen.items.begin());
    }
    return std::clamp(cursor, 0, std::max(0, static_cast<int>(screen.items.size()) - 1));
}

inline bool SameRow(const nativemenu::Screen& current, int index, const std::string& key, const std::string& label) {
    if (index < 0 || index >= static_cast<int>(current.items.size())) return false;
    const auto& item = current.items[index];
    return item.key == key && (!key.empty() || item.label == label);
}

inline bool FocusReplaced(const nativemenu::Screen& screen, int restoredCursor, const std::string& lastKey) {
    return !lastKey.empty() && (screen.items.empty() || screen.items[restoredCursor].key != lastKey);
}

// Retain the storage page when focus moves into the grid, including after stash entries disappear.
inline int FirstListed(int offset, int cursor, int grid, int count, int pageSize) {
    const int shown = std::min(count - grid, pageSize);
    offset = std::clamp(offset, grid, count - shown);
    if (cursor >= grid && shown > 0) {
        if (cursor < offset) return cursor;
        if (cursor >= offset + shown) return cursor - shown + 1;
    }
    return offset;
}

// The shop's LB/RB (2026-11-29): the first item of the next (or previous) category after the cursor's, round the list;
// -1 when the screen has no categories.
inline int CategoryJump(const nativemenu::Screen& screen, int cursor, bool forward) {
    std::vector<std::string> order;
    for (const auto& item : screen.items) {
        if (!item.category.empty() && std::find(order.begin(), order.end(), item.category) == order.end()) order.push_back(item.category);
    }
    if (order.empty()) return -1;
    const int n = static_cast<int>(screen.items.size());
    const std::string here = cursor >= 0 && cursor < n ? screen.items[static_cast<std::size_t>(cursor)].category : std::string();
    const auto at = std::find(order.begin(), order.end(), here);
    int k = at == order.end() ? (forward ? -1 : 0) : static_cast<int>(at - order.begin());
    k = (k + (forward ? 1 : -1) + static_cast<int>(order.size())) % static_cast<int>(order.size());
    for (int i = 0; i < n; ++i) {
        if (screen.items[static_cast<std::size_t>(i)].category == order[static_cast<std::size_t>(k)]) return i;
    }
    return -1;
}

enum class Direction { Up, Down, Left, Right };

// Cross from a grid edge to the visible list (or back) at the nearest row on screen.
inline int Step(int cursor, int count, int grid, int offset, const intermissionlayout::Layout& layout,
                Direction direction) {
    const auto midY = [&](int ordinal, bool cell) {
        const auto rect = layout.Row(ordinal, cell);
        return (rect.top + rect.bottom) * 0.5f;
    };
    const bool cell = cursor < grid;
    const int columns = std::max(1, layout.columns);
    if (cell) {
        switch (direction) {
            case Direction::Up: return cursor >= columns ? cursor - columns : cursor;
            case Direction::Down:
                if (cursor + columns < grid) return cursor + columns;
                // The last row's tile under a shorter row: the last tile (the shop's tiles end where they end).
                if (cursor / columns < (grid - 1) / columns) return grid - 1;
                return grid < count ? offset : cursor;
            case Direction::Left: return cursor % columns > 0 ? cursor - 1 : cursor;
            case Direction::Right:
                if (cursor % columns < columns - 1 && cursor + 1 < grid) return cursor + 1;
                break;
        }
    } else {
        switch (direction) {
            case Direction::Up: return cursor > grid ? cursor - 1 : grid - 1;
            case Direction::Down: return std::min(cursor + 1, count - 1);
            case Direction::Right: return cursor;
            case Direction::Left: break;
        }
    }
    const float from = midY(cell ? cursor : cursor - offset, cell);
    int nearest = cursor;
    float distance = 0;
    const int end = cell ? std::min(count, offset + layout.listRows) : grid;
    for (int i = cell ? offset : 0; i < end; ++i) {
        if (!cell && i % columns != columns - 1 && i + 1 < grid) continue;
        const float d = std::fabs(midY(cell ? i - offset : i, !cell) - from);
        if (nearest == cursor || d < distance) {
            nearest = i;
            distance = d;
        }
    }
    return nearest;
}

}  // namespace rmre5::intermissionnav
