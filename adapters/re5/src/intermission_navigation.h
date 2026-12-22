#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <initializer_list>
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
        // PERKS' CHOOSE A CHARACTER (perk_picker.h kCharactersKey) gone: a character was chosen from it, and the cursor goes
        // where PERKS opens, on the first empty slot.
        if (key == "perks/characters" && !screen.focus.empty()) {
            for (std::size_t i = 0; i < screen.items.size(); ++i) {
                if (screen.items[i].key == screen.focus) return static_cast<int>(i);
            }
        }
        // LEADERBOARDS (board_menus.h): a board's row or its placeholder gone ("lb/3" loaded, "lb/3/<player>" off the new
        // period's page): the cursor stays on that board, on its placeholder or its first row.
        if (key.rfind("lb/", 0) == 0) {
            const std::string board = key.substr(0, key.find('/', 3));
            for (std::size_t i = 0; i < screen.items.size(); ++i) {
                const std::string& k = screen.items[i].key;
                if (k == board || k.rfind(board + "/", 0) == 0) return static_cast<int>(i);
            }
        }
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

// The items one screenful is of: all of them, or only the cursor's tab's (Screen::oneTab; each tab's items are together).
struct Span {
    int from = 0, to = 0;
};
inline Span ListSpan(const nativemenu::Screen& screen, int cursor) {
    const int n = static_cast<int>(screen.items.size());
    if (!screen.oneTab || n == 0) return {0, n};
    const auto tab = [&](int i) -> const std::string& { return screen.items[static_cast<std::size_t>(i)].category; };
    cursor = std::clamp(cursor, 0, n - 1);
    Span s{cursor, cursor + 1};
    while (s.from > 0 && tab(s.from - 1) == tab(cursor)) --s.from;
    while (s.to < n && tab(s.to) == tab(cursor)) ++s.to;
    return s;
}

// The first item of the screen's `tab`-th category (a click on its name); -1 none.
inline int CategoryFirst(const nativemenu::Screen& screen, int tab) {
    std::vector<std::string> seen;
    for (std::size_t i = 0; i < screen.items.size(); ++i) {
        const std::string& name = screen.items[i].category;
        if (name.empty() || std::find(seen.begin(), seen.end(), name) != seen.end()) continue;
        if (static_cast<int>(seen.size()) == tab) return static_cast<int>(i);
        seen.push_back(name);
    }
    return -1;
}

// The animation over a screen that a press ends instead of going on (the next press goes on): the one of this screen's that
// the panel draws now (`drawn`: matchui::PlayingNow, the last one it marked playing), else none (0). The panel draws a refine's
// card over a stop's reveal, so an open card takes the press first. A card that has closed stays on the screens between
// arenas, and a fixed order (the refine's card before the stop's reveal) asked whether the closed card played: the press meant
// to end a stop's result picked the route's first road under it (the user, 2026-12-18: "if there's a "?" that doesn't get you
// to any location you don't get to choose in the map and you get the first option, specially bad when you have to choose
// boss").
inline std::uint32_t PressTarget(const nativemenu::Screen& screen, std::uint32_t drawn) {
    if (drawn == 0) return 0;
    for (const std::uint32_t id : {screen.runEnd.id, screen.stageClear.id, screen.roulette.id, screen.refineReveal.id, screen.stopReveal.id,
                                     screen.randomDraw.id}) {
        if (id == drawn) return id;
    }
    return 0;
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

// The portrait tiles (CHARACTERS, SKINS): left and right one tile (on past a row's end), up and down a row; down from a
// row over a shorter last row goes to the last tile.
inline int PortraitStep(int cursor, int count, int columns, Direction direction) {
    if (count <= 0) return 0;
    columns = std::max(1, columns);
    cursor = std::clamp(cursor, 0, count - 1);
    switch (direction) {
        case Direction::Left: return cursor > 0 ? cursor - 1 : cursor;
        case Direction::Right: return cursor + 1 < count ? cursor + 1 : cursor;
        case Direction::Up: return cursor >= columns ? cursor - columns : cursor;
        case Direction::Down:
            if (cursor + columns < count) return cursor + columns;
            return cursor / columns < (count - 1) / columns ? count - 1 : cursor;
    }
    return cursor;
}

// The item a screen starts on (nativemenu::Screen::focus: the character or skin worn now); -1 for none.
inline int FocusIndex(const nativemenu::Screen& screen) {
    if (screen.focus.empty()) return -1;
    for (std::size_t i = 0; i < screen.items.size(); ++i) {
        if (screen.items[i].key == screen.focus) return static_cast<int>(i);
    }
    return -1;
}

// Outcome::BackPast: how many of a stack's levels stay. `next` and the levels above it go (the first level always stays);
// the top alone goes when `next` is not open above the first. A one-level stack keeps it (its host leaves instead).
template <class Levels>
std::size_t KeepAfterBackPast(const Levels& stack, nativemenu::ScreenId next) {
    if (stack.size() <= 1) return stack.size();
    for (std::size_t i = stack.size(); i-- > 1;) {
        if (stack[i].id == next) return i;
    }
    return stack.size() - 1;
}

// Outcome::BackTo: how many of a stack's levels stay, `next` the top of them (the nearest one); 0 when `next` is not open (the
// top level then becomes `next`).
template <class Levels>
std::size_t KeepAfterBackTo(const Levels& stack, nativemenu::ScreenId next) {
    for (std::size_t i = stack.size(); i-- > 0;) {
        if (stack[i].id == next) return i + 1;
    }
    return 0;
}

// Outcome::BackTo on a stack: back to `next`, or the top level replaced by it. False for an empty stack.
template <class Levels>
bool ApplyBackTo(Levels& stack, nativemenu::ScreenId next) {
    if (stack.empty()) return false;
    if (const std::size_t keep = KeepAfterBackTo(stack, next); keep > 0) stack.resize(keep);
    else stack.back() = typename Levels::value_type{next};
    return true;
}

}  // namespace rmre5::intermissionnav
