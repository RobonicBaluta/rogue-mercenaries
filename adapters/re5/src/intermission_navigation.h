#pragma once

#include <algorithm>
#include <cmath>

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

enum class Direction { Up, Down, Left, Right };

// Cross from a grid edge to the visible list (or back) at the nearest row on screen.
inline int Step(int cursor, int count, int grid, int offset, const intermissionlayout::Layout& layout,
                Direction direction) {
    const auto midY = [&](int ordinal, bool cell) {
        const auto rect = layout.Row(ordinal, cell);
        return (rect.top + rect.bottom) * 0.5f;
    };
    const bool cell = cursor < grid;
    if (cell) {
        switch (direction) {
            case Direction::Up: return cursor >= 3 ? cursor - 3 : cursor;
            case Direction::Down: return cursor + 3 < grid ? cursor + 3 : (grid < count ? offset : cursor);
            case Direction::Left: return cursor % 3 > 0 ? cursor - 1 : cursor;
            case Direction::Right:
                if (cursor % 3 < 2 && cursor + 1 < grid) return cursor + 1;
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
        if (!cell && i % 3 != 2 && i + 1 < grid) continue;
        const float d = std::fabs(midY(cell ? i - offset : i, !cell) - from);
        if (nearest == cursor || d < distance) {
            nearest = i;
            distance = d;
        }
    }
    return nearest;
}

}  // namespace rmre5::intermissionnav
