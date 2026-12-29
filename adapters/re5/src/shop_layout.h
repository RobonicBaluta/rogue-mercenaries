#pragma once

// The main menu SHOP's boxes (nativemenu::ShopShelf; the user's Shop Rework answers, 2026-12-12,
// https://claude.ai/artifact/RPmTYhFtrwWwStV427UU3G): under the header, the strip of what the player has on (their face, their
// three perk slots, the skin's build, the worn plate), the tabs with LB and RB at their ends, the tab's filters with LT and RT;
// then the squares four across at the left (a section's header on a line of its own; more lines scroll so the cursor's shows)
// and the cursor's item large at the right. Drawing, the pointer and the D-pad all use these.
// The WARDROBE's locker (ShopShelf::locker; the Wardrobe out of the shop workshop, 2026-12-29, "locker"): the tabs at the top,
// the tab's slots down the left, what fits the open slot three across beside them, the cursor's at the right.

#include <algorithm>
#include <string>
#include <vector>

#include "intermission_layout.h"
#include "intermission_navigation.h"
#include "native_menu.h"

namespace rmre5::shoplayout {

using intermissionlayout::Rect;
using intermissionnav::Direction;

inline constexpr int kColumns = 4;
inline constexpr int kLockerColumns = 3;

// The squares in lines: a section's header on a line of its own, then its squares four to a line.
struct Line {
    int header = -1;  // the square whose section this line names (-1: a line of squares)
    int first = 0;    // a line of squares: its first square
    int count = 0;    // ...and how many
};

inline std::vector<Line> Arrange(const nativemenu::ShopShelf& shelf, int columns = kColumns) {
    std::vector<Line> lines;
    columns = std::max(1, columns);
    const int n = static_cast<int>(shelf.squares.size());
    for (int i = 0; i < n; ++i) {
        const bool header = !shelf.squares[static_cast<std::size_t>(i)].section.empty();
        if (header) lines.push_back({i, 0, 0});
        if (header || lines.empty() || lines.back().header >= 0 || lines.back().count >= columns) lines.push_back({-1, i, 0});
        ++lines.back().count;
    }
    return lines;
}

struct Shelf {
    Rect strip{}, face{}, tabs{}, filters{}, grid{}, side{};
    std::vector<Rect> slots;  // the strip's slots, by item
    std::vector<Line> lines;
    std::vector<int> lineOf;  // by square: its line
    float tile = 150.0f;      // a square's width
    float tileH = 110.0f;     // ...and height
    float gap = 10.0f;
    float headerH = 24.0f;    // a section's header line
    float nameSize = 14.0f;   // a square's name
    float chipW = 92.0f;      // a word filter's chip (a face's is as wide as the row is high)
    int strip_ = 0;           // how many items the strip has (the squares' items follow)
    int squares = 0;
    int columns = kColumns;   // squares to a line
    bool locker = false;      // the WARDROBE's: the strip is a column of slots at the left
    int open = 0;             // ... the slot whose looks the squares are (left from the squares' first column goes back to it)

    float LineHeight(int line) const {
        return lines[static_cast<std::size_t>(line)].header >= 0 ? headerH : tileH + gap;
    }
    // The line's top with `first` the first line shown (lines above it are not shown: their top is above the grid).
    float LineTop(int line, int first) const {
        float y = grid.top;
        if (line >= first) {
            for (int i = first; i < line; ++i) y += LineHeight(i);
        } else {
            for (int i = line; i < first; ++i) y -= LineHeight(i);
        }
        return y;
    }
    bool LineShown(int line, int first) const {
        if (line < first || line >= static_cast<int>(lines.size())) return false;
        return LineTop(line, first) + LineHeight(line) - (lines[static_cast<std::size_t>(line)].header >= 0 ? 0.0f : gap) <= grid.bottom + 0.5f;
    }
    // Square `square`'s box with `first` the first line shown; empty (0 wide) when its line is not shown.
    Rect Square(int square, int first) const {
        if (square < 0 || square >= squares) return {0, 0, 0, 0};
        const int line = lineOf[static_cast<std::size_t>(square)];
        if (!LineShown(line, first)) return {0, 0, 0, 0};
        const int column = square - lines[static_cast<std::size_t>(line)].first;
        const float x = grid.left + static_cast<float>(column) * (tile + gap);
        const float y = LineTop(line, first);
        return {x, y, x + tile, y + tileH};
    }
    // A section's header line, or empty when it is not shown.
    Rect Header(int line, int first) const {
        if (line < 0 || line >= static_cast<int>(lines.size()) || lines[static_cast<std::size_t>(line)].header < 0 || !LineShown(line, first))
            return {0, 0, 0, 0};
        const float y = LineTop(line, first);
        return {grid.left, y, grid.right, y + headerH};
    }
    // The item's box: a strip slot or a square.
    Rect Item(int item, int first) const {
        if (item >= 0 && item < strip_) return slots[static_cast<std::size_t>(item)];
        return Square(item - strip_, first);
    }
};

// `base`: the panel's layout (intermissionlayout::Make without a grid). `shelf` gives the strip's slots, whether the tab has
// filters and the squares' sections.
inline Shelf Make(const intermissionlayout::Layout& base, int textSize, bool compact, const nativemenu::ShopShelf& shelf) {
    const int step = std::clamp(textSize, 0, 2);
    const float k = static_cast<float>(step);
    Shelf s;
    s.strip_ = static_cast<int>(shelf.strip.size());
    s.squares = static_cast<int>(shelf.squares.size());
    s.gap = compact ? 6.0f : 10.0f;
    const float left = base.header.left + (compact ? 4.0f : 10.0f);
    const float right = base.header.right;
    float y = base.header.bottom + (compact ? 4.0f : 8.0f);
    if (shelf.locker) {
        // The tabs, then three columns: the slots (28%), the squares, the cursor's (32%).
        s.locker = true;
        s.columns = kLockerColumns;
        s.open = std::clamp(shelf.open, 0, std::max(0, s.strip_ - 1));
        const float tabsH = (compact ? 24.0f : 32.0f) + k * 3.0f;
        s.tabs = {left, y, right, y + tabsH};
        y = s.tabs.bottom + (compact ? 8.0f : 14.0f);
        const float bottom = base.footer.top - base.gap * 2.0f;
        const float width = right - left;
        const float slotsRight = left + width * 0.27f;
        const float sideLeft = right - width * 0.31f;
        s.strip = {left, y, slotsRight, bottom};
        s.face = {left, y, left, y};  // none
        const float most = (compact ? 40.0f : 62.0f) + k * (compact ? 3.0f : 6.0f);
        const float each = s.strip_ > 0 ? std::min(most, (bottom - y - s.gap * static_cast<float>(s.strip_ - 1)) / static_cast<float>(s.strip_)) : most;
        for (int i = 0; i < s.strip_; ++i) {
            const float top = y + static_cast<float>(i) * (each + s.gap);
            s.slots.push_back({left, top, slotsRight, top + each});
        }
        s.grid = {slotsRight + (compact ? 12.0f : 20.0f), y, sideLeft - (compact ? 10.0f : 16.0f), bottom};
        s.side = {sideLeft, y, right, bottom};
        s.nameSize = (compact ? 11.0f : 14.0f) + k * (compact ? 1.0f : 2.0f);
        s.headerH = s.nameSize * 1.75f;
        s.chipW = (compact ? 64.0f : 92.0f) + k * 12.0f;
        s.tile = (s.grid.Width() - s.gap * static_cast<float>(s.columns - 1)) / static_cast<float>(s.columns);
        s.tileH = std::min(s.tile, (compact ? 72.0f : 108.0f) + k * (compact ? 8.0f : 14.0f));
        s.lines = Arrange(shelf, s.columns);
        s.lineOf.assign(static_cast<std::size_t>(s.squares), 0);
        for (int l = 0; l < static_cast<int>(s.lines.size()); ++l) {
            const Line& line = s.lines[static_cast<std::size_t>(l)];
            if (line.header >= 0) continue;
            for (int i = line.first; i < line.first + line.count; ++i) s.lineOf[static_cast<std::size_t>(i)] = l;
        }
        return s;
    }
    if (s.strip_ > 0) {
        const float h = (compact ? 34.0f : 54.0f) + k * (compact ? 3.0f : 6.0f);
        s.strip = {left, y, right, y + h};
        s.face = {left, y, left + h, y + h};
        const float from = s.face.right + (compact ? 8.0f : 12.0f);
        const float each = (right - from - s.gap * static_cast<float>(s.strip_ - 1)) / static_cast<float>(s.strip_);
        for (int i = 0; i < s.strip_; ++i) {
            const float x = from + static_cast<float>(i) * (each + s.gap);
            s.slots.push_back({x, y, x + each, y + h});
        }
        y = s.strip.bottom + (compact ? 5.0f : 8.0f);
    }
    const float tabsH = (compact ? 24.0f : 32.0f) + k * 3.0f;
    s.tabs = {left, y, right, y + tabsH};
    y = s.tabs.bottom + (compact ? 4.0f : 6.0f);
    if (!shelf.filters.empty()) {
        const float h = (compact ? 20.0f : 26.0f) + k * 2.0f;
        s.filters = {left, y, right, y + h};
        y = s.filters.bottom;
    }
    y += compact ? 6.0f : 10.0f;
    const float bottom = base.footer.top - base.gap * 2.0f;
    const float split = left + (right - left) * 0.6f;
    s.grid = {left, y, split, bottom};
    s.side = {split + (compact ? 14.0f : 22.0f), y, right, bottom};
    s.nameSize = (compact ? 11.0f : 14.0f) + k * (compact ? 1.0f : 2.0f);
    s.headerH = s.nameSize * 1.75f;
    s.chipW = (compact ? 64.0f : 92.0f) + k * 12.0f;
    s.tile = (s.grid.Width() - s.gap * static_cast<float>(kColumns - 1)) / static_cast<float>(kColumns);
    s.tileH = std::min(s.tile, (compact ? 72.0f : 108.0f) + k * (compact ? 8.0f : 14.0f));
    s.lines = Arrange(shelf);
    s.lineOf.assign(static_cast<std::size_t>(s.squares), 0);
    for (int l = 0; l < static_cast<int>(s.lines.size()); ++l) {
        const Line& line = s.lines[static_cast<std::size_t>(l)];
        if (line.header >= 0) continue;
        for (int i = line.first; i < line.first + line.count; ++i) s.lineOf[static_cast<std::size_t>(i)] = l;
    }
    return s;
}

// The first line shown: as it was while the cursor's square shows (its section's header with it when that is the line just
// above), else the nearest that shows it; never so far down that room is left empty under the last line. The strip's cursor
// keeps the lines as they were.
inline int FirstLine(int first, int cursor, const Shelf& s) {
    const int n = static_cast<int>(s.lines.size());
    if (n == 0) return 0;
    // The most it can be: the first line from which the rest fill the grid.
    int most = n - 1;
    float room = s.grid.Height();
    while (most >= 0) {
        const float h = s.LineHeight(most) - (s.lines[static_cast<std::size_t>(most)].header >= 0 ? 0.0f : (most == n - 1 ? s.gap : 0.0f));
        if (h > room + 0.5f) break;
        room -= s.LineHeight(most);
        --most;
    }
    most = std::clamp(most + 1, 0, n - 1);
    first = std::clamp(first, 0, most);
    const int square = cursor - s.strip_;
    if (square < 0 || square >= s.squares) return first;
    const int line = s.lineOf[static_cast<std::size_t>(square)];
    int want = line;
    if (line > 0 && s.lines[static_cast<std::size_t>(line - 1)].header >= 0) want = line - 1;  // its header with it
    if (want < first) first = want;
    while (first < line && !s.LineShown(line, first)) ++first;
    return std::clamp(first, 0, std::max(most, std::min(first, n - 1)));
}

// The D-pad on the shelf: along the strip and along the squares (left and right go on to the next line's), up and down a
// column; up from the first line of squares onto the strip (its slot under that column), down from the strip onto them.
inline int Step(const Shelf& s, int cursor, Direction direction) {
    const int count = s.strip_ + s.squares;
    if (count <= 0) return 0;
    cursor = std::clamp(cursor, 0, count - 1);
    const auto squareLines = [&](int from, int by) {  // the next line of squares from `from` going `by`, or -1
        for (int l = from + by; l >= 0 && l < static_cast<int>(s.lines.size()); l += by) {
            if (s.lines[static_cast<std::size_t>(l)].header < 0) return l;
        }
        return -1;
    };
    // The locker: up and down the slots, right into the squares (the first), left from their first column back to the open slot.
    if (s.locker && cursor < s.strip_) {
        switch (direction) {
            case Direction::Up: return cursor > 0 ? cursor - 1 : cursor;
            case Direction::Down: return cursor + 1 < s.strip_ ? cursor + 1 : cursor;
            case Direction::Right: return s.squares > 0 ? s.strip_ : cursor;
            case Direction::Left: return cursor;
        }
        return cursor;
    }
    if (s.locker && direction == Direction::Left) {
        const int square = cursor - s.strip_;
        const Line& here = s.lines[static_cast<std::size_t>(s.lineOf[static_cast<std::size_t>(square)])];
        if (square == here.first) return s.strip_ > 0 ? s.open : cursor;
    }
    if (cursor < s.strip_) {
        switch (direction) {
            case Direction::Left: return cursor > 0 ? cursor - 1 : cursor;
            case Direction::Right: return cursor + 1 < s.strip_ ? cursor + 1 : cursor;
            case Direction::Up: return cursor;
            case Direction::Down: {
                const int line = squareLines(-1, 1);
                if (line < 0) return cursor;
                const Line& l = s.lines[static_cast<std::size_t>(line)];
                const int column = std::min((2 * cursor + 1) * s.columns / (2 * std::max(1, s.strip_)), l.count - 1);  // the nearest
                return s.strip_ + l.first + std::max(0, column);
            }
        }
        return cursor;
    }
    const int square = cursor - s.strip_;
    const int line = s.lineOf[static_cast<std::size_t>(square)];
    const Line& here = s.lines[static_cast<std::size_t>(line)];
    const int column = square - here.first;
    switch (direction) {
        case Direction::Left: return square > 0 ? cursor - 1 : cursor;
        case Direction::Right: return square + 1 < s.squares ? cursor + 1 : cursor;
        case Direction::Up: {
            const int to = squareLines(line, -1);
            if (to < 0) {
                if (s.strip_ <= 0 || s.locker) return cursor;
                return std::clamp((2 * column + 1) * s.strip_ / (2 * s.columns), 0, s.strip_ - 1);  // the slot nearest the column
            }
            const Line& l = s.lines[static_cast<std::size_t>(to)];
            return s.strip_ + l.first + std::min(column, l.count - 1);
        }
        case Direction::Down: {
            const int to = squareLines(line, 1);
            if (to < 0) return cursor;
            const Line& l = s.lines[static_cast<std::size_t>(to)];
            return s.strip_ + l.first + std::min(column, l.count - 1);
        }
    }
    return cursor;
}

// The item under the pointer (a strip slot or a square), -1 none.
inline int ItemAt(const Shelf& s, int first, float x, float y) {
    for (int i = 0; i < s.strip_; ++i) {
        if (s.slots[static_cast<std::size_t>(i)].Contains(x, y)) return i;
    }
    for (int i = 0; i < s.squares; ++i) {
        const Rect r = s.Square(i, first);
        if (r.Width() > 0.0f && Rect{r.left - s.gap * 0.5f, r.top - s.gap * 0.5f, r.right + s.gap * 0.5f, r.bottom + s.gap * 0.5f}.Contains(x, y))
            return s.strip_ + i;
    }
    return -1;
}

// The tabs' chips: the row less a button's room at each end (LB, RB), shared out evenly.
inline std::vector<Rect> TabBoxes(const Shelf& s, int tabs) {
    std::vector<Rect> out;
    if (tabs <= 0) return out;
    const float end = s.tabs.Height() * 1.6f;
    const float from = s.tabs.left + end, to = s.tabs.right - end;
    const float each = (to - from - s.gap * 0.5f * static_cast<float>(tabs - 1)) / static_cast<float>(tabs);
    for (int i = 0; i < tabs; ++i) {
        const float x = from + static_cast<float>(i) * (each + s.gap * 0.5f);
        out.push_back({x, s.tabs.top, x + each, s.tabs.bottom});
    }
    return out;
}

// The filters' chips from the left after LT's room: a word's chip `chipW` wide, a face's as wide as the row is high; when they
// don't all fit, a window of them that holds the one chosen. By filter (empty boxes for the ones not shown).
inline std::vector<Rect> FilterBoxes(const Shelf& s, const nativemenu::ShopShelf& shelf) {
    const int n = static_cast<int>(shelf.filters.size());
    std::vector<Rect> out(static_cast<std::size_t>(n), Rect{0, 0, 0, 0});
    if (n == 0) return out;
    const float h = s.filters.Height(), gap = s.gap * 0.5f;
    const float end = h * 1.8f;
    const float from = s.filters.left + end, to = s.filters.right - end;
    const auto width = [&](int i) { return shelf.filters[static_cast<std::size_t>(i)].portrait >= 0 ? h : s.chipW; };
    const int chosen = std::clamp(shelf.filter, 0, n - 1);
    int start = 0;
    const auto fits = [&](int a, int b) {  // a..b in the room
        float w = 0.0f;
        for (int i = a; i <= b; ++i) w += width(i) + (i > a ? gap : 0.0f);
        return w <= to - from + 0.5f;
    };
    while (start < chosen && !fits(start, chosen)) ++start;
    float x = from;
    for (int i = start; i < n; ++i) {
        const float w = width(i);
        if (x + w > to + 0.5f) break;
        out[static_cast<std::size_t>(i)] = {x, s.filters.top, x + w, s.filters.bottom};
        x += w + gap;
    }
    return out;
}

inline int TabAt(const Shelf& s, int tabs, float x, float y) {
    const auto boxes = TabBoxes(s, tabs);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        if (boxes[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

inline int FilterAt(const Shelf& s, const nativemenu::ShopShelf& shelf, float x, float y) {
    const auto boxes = FilterBoxes(s, shelf);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        if (boxes[i].Width() > 0.0f && boxes[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace rmre5::shoplayout
