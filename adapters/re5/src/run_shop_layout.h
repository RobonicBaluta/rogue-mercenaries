#pragma once

// The run's shop's boxes (nativemenu::RunShop; the user's Refine shop answers, 2026-12-25, run_shop.h): under the header the
// strip of what the player carries (each gun, the skill, the reroll tokens); then the shelves at the left, five squares across,
// each shelf's name on a line above its squares (split screen: in a column at their left); under them the bar of buttons
// (RESTOCK, ORGANIZE, GIVE online, LEAVE SHOP at the right); the cursor's offer large at the right (the side panel as it was).
// Drawing, the pointer and the D-pad all use these. The squares are the screen's first items, the bar's buttons the rest.

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "intermission_layout.h"
#include "intermission_navigation.h"
#include "native_menu.h"

namespace rmre5::runshoplayout {

using intermissionlayout::Rect;
using intermissionnav::Direction;

inline constexpr int kColumns = 5;

// A line of squares: its shelf, its first square and how many; `head` the shelf's first line (its name above it or beside it).
struct Line {
    int shelf = 0;
    int first = 0;
    int count = 0;
    bool head = false;
};

// Each shelf's squares five to a line, in the squares' order (they come sorted by shelf). By square: its shelf.
inline std::vector<Line> Arrange(const std::vector<int>& shelves) {
    std::vector<Line> lines;
    for (int i = 0; i < static_cast<int>(shelves.size()); ++i) {
        const int shelf = shelves[static_cast<std::size_t>(i)];
        const bool fresh = lines.empty() || lines.back().shelf != shelf;
        if (fresh || lines.back().count >= kColumns) lines.push_back({shelf, i, 0, fresh});
        ++lines.back().count;
    }
    return lines;
}

inline std::vector<int> ShelvesOf(const nativemenu::RunShop& shop) {
    std::vector<int> out;
    out.reserve(shop.squares.size());
    for (const auto& sq : shop.squares) out.push_back(sq.shelf);
    return out;
}

// The bar's buttons' shares of its width, left to right ([from, to) of 1): the one that leaves the widest (at the right), the
// first (RESTOCK, with its price) a little wider than the others.
inline std::vector<std::pair<float, float>> BarShares(int buttons, int leave) {
    std::vector<std::pair<float, float>> out;
    if (buttons <= 0) return out;
    std::vector<float> weight(static_cast<std::size_t>(buttons), 1.0f);
    const int others = buttons - (leave >= 0 && leave < buttons ? 1 : 0);
    if (buttons > 1) weight[0] = 1.25f;
    if (leave >= 0 && leave < buttons) {
        weight[static_cast<std::size_t>(leave)] = 0.0f;
        float rest = 0.0f;
        for (const float w : weight) rest += w;
        // LEAVE SHOP: 38% of the bar beside two others, a little less beside three.
        const float share = others <= 0 ? 1.0f : others <= 2 ? 0.38f : 0.30f;
        weight[static_cast<std::size_t>(leave)] = others <= 0 ? 1.0f : rest * share / (1.0f - share);
    }
    float total = 0.0f;
    for (const float w : weight) total += w;
    float at = 0.0f;
    for (const float w : weight) {
        out.push_back({at / total, (at + w) / total});
        at += w;
    }
    return out;
}

struct Layout {
    Rect strip{}, grid{}, bar{}, side{};
    Rect carry{};             // the strip's "YOU CARRY" (empty: none)
    std::vector<Rect> slots;  // the strip's: each gun, then the skill (when it has one), then the tokens (when shown)
    std::vector<Line> lines;
    std::vector<int> lineOf;  // by square: its line
    std::vector<Rect> buttons;
    float tile = 120.0f, tileH = 100.0f, gap = 8.0f;
    float headH = 22.0f;      // a shelf's name line (full screen)
    float labelW = 0.0f;      // the shelves' names' column at the left of the squares (split screen; full screen when tight)
    float nameSize = 14.0f;
    bool compact = false;
    int squares = 0;

    bool Labels() const { return labelW > 0.0f; }
    // Its shelf's name on a line above it: a shelf's first line, and the first line shown (full screen).
    bool HeadAbove(int line, int first) const {
        return !Labels() && (line == first || lines[static_cast<std::size_t>(line)].head);
    }
    float BlockHeight(int line, int first) const { return (HeadAbove(line, first) ? headH : 0.0f) + tileH + gap; }
    // The line's block's top (its shelf's name first, when it has one above it) with `first` the first line shown.
    float LineTop(int line, int first) const {
        float y = grid.top;
        for (int i = first; i < line; ++i) y += BlockHeight(i, first);
        return y;
    }
    // The squares' top in their line.
    float SquaresTop(int line, int first) const { return LineTop(line, first) + (HeadAbove(line, first) ? headH : 0.0f); }
    bool LineShown(int line, int first) const {
        if (line < first || line >= static_cast<int>(lines.size())) return false;
        return SquaresTop(line, first) + tileH <= grid.bottom + 0.5f;
    }
    Rect Square(int square, int first) const {
        if (square < 0 || square >= squares) return {0, 0, 0, 0};
        const int line = lineOf[static_cast<std::size_t>(square)];
        if (!LineShown(line, first)) return {0, 0, 0, 0};
        const int column = square - lines[static_cast<std::size_t>(line)].first;
        const float x = grid.left + labelW + static_cast<float>(column) * (tile + gap);
        const float y = SquaresTop(line, first);
        return {x, y, x + tile, y + tileH};
    }
    // A shelf's name: on the line above its first line (full screen; the first shown line's above the squares), or in the
    // column at its left (split screen). Empty when the line is not shown or names no shelf.
    Rect Head(int line, int first) const {
        if (line < 0 || line >= static_cast<int>(lines.size()) || !LineShown(line, first)) return {0, 0, 0, 0};
        const Line& l = lines[static_cast<std::size_t>(line)];
        if (!(l.head || line == first)) return {0, 0, 0, 0};
        const float y = SquaresTop(line, first);
        if (Labels()) return {grid.left, y, grid.left + labelW - gap, y + tileH};
        return {grid.left, y - headH, grid.right, y};
    }
    // The item's box: a square, or a button of the bar.
    Rect Item(int item, int first) const {
        if (item < squares) return Square(item, first);
        const int b = item - squares;
        return b >= 0 && b < static_cast<int>(buttons.size()) ? buttons[static_cast<std::size_t>(b)] : Rect{0, 0, 0, 0};
    }
};

// `base`: the panel's layout (intermissionlayout::Make without a grid); `items` the screen's (squares, then the bar's buttons).
inline Layout Make(const intermissionlayout::Layout& base, int textSize, bool compact, const nativemenu::RunShop& shop, int items) {
    const int step = std::clamp(textSize, 0, 2);
    const float k = static_cast<float>(step);
    Layout s;
    s.compact = compact;
    s.squares = std::min(static_cast<int>(shop.squares.size()), std::max(0, items));
    s.gap = compact ? 5.0f : 8.0f;
    const float left = base.header.left + (compact ? 0.0f : 2.0f);
    const float right = base.header.right;
    const float bottom = base.footer.top - base.gap;
    float y = base.header.bottom + (compact ? 5.0f : 8.0f);
    s.nameSize = (compact ? 11.0f : 14.0f) + k * (compact ? 1.0f : 2.0f);
    // The strip: YOU CARRY, each gun, the skill, the tokens.
    {
        const float h = (compact ? 30.0f : 54.0f) + k * (compact ? 3.0f : 6.0f);
        s.strip = {left, y, right, y + h};
        float x = left;
        if (!compact) {
            s.carry = {left, y, left + 40.0f + k * 4.0f, y + h};
            x = s.carry.right + 4.0f;
        }
        const int guns = static_cast<int>(shop.guns.size());
        const bool skill = !shop.skill.empty();
        const bool tokens = shop.tokens >= 0;
        const float skillW = skill ? (compact ? 132.0f : 150.0f) + k * 8.0f : 0.0f;
        const float tokenMin = tokens ? (compact ? 112.0f : 140.0f) + k * 8.0f : 0.0f;
        const float extras = skillW + tokenMin + s.gap * static_cast<float>((skill ? 1 : 0) + (tokens ? 1 : 0));
        const float room = right - x - extras;
        const float gunW = guns > 0 ? std::min((compact ? 150.0f : 170.0f) + k * 8.0f,
                                               (room - s.gap * static_cast<float>(guns - 1)) / static_cast<float>(guns))
                                    : 0.0f;
        for (int i = 0; i < guns; ++i) {
            s.slots.push_back({x, y, x + gunW, y + h});
            x += gunW + s.gap;
        }
        if (skill) {
            s.slots.push_back({x, y, x + skillW, y + h});
            x += skillW + s.gap;
        }
        if (tokens) s.slots.push_back({x, y, std::max(x + tokenMin, right), y + h});
        y = s.strip.bottom + (compact ? 6.0f : 10.0f);
    }
    // Split screen gives the shelves a little more of its width (its squares are wide and low).
    const float split = left + (right - left) * (compact ? 0.64f : 0.6f);
    const float barH = (compact ? 26.0f : 40.0f) + k * (compact ? 2.0f : 4.0f);
    s.bar = {left, bottom - barH, split, bottom};
    s.grid = {left, y, split, s.bar.top - (compact ? 6.0f : 10.0f)};
    s.side = {split + (compact ? 14.0f : 22.0f), y, right, bottom};
    s.headH = s.nameSize * 1.7f;
    // The bar's buttons.
    const int buttons = std::max(0, items - s.squares);
    for (const auto& [from, to] : BarShares(buttons, shop.leave)) {
        const float x0 = s.bar.left + s.bar.Width() * from, x1 = s.bar.left + s.bar.Width() * to;
        s.buttons.push_back({x0 + (from > 0.0f ? s.gap * 0.5f : 0.0f), s.bar.top, x1 - (to < 1.0f ? s.gap * 0.5f : 0.0f), s.bar.bottom});
    }
    // The lines, as tall as fit them all (never shorter than a picture with its words; more lines than that scroll).
    std::vector<int> shelves = ShelvesOf(shop);
    shelves.resize(static_cast<std::size_t>(s.squares));
    s.lines = Arrange(shelves);
    s.lineOf.assign(static_cast<std::size_t>(s.squares), 0);
    int heads = 0;
    for (int l = 0; l < static_cast<int>(s.lines.size()); ++l) {
        const Line& line = s.lines[static_cast<std::size_t>(l)];
        if (line.head) ++heads;
        for (int i = line.first; i < line.first + line.count; ++i) s.lineOf[static_cast<std::size_t>(i)] = l;
    }
    const int n = std::max(1, static_cast<int>(s.lines.size()));
    const float least = compact ? 46.0f + k * 4.0f : 78.0f + k * 8.0f;
    const auto fitFor = [&](bool labels) {
        const float headRoom = labels ? 0.0f : s.headH * static_cast<float>(std::max(1, heads));
        return (s.grid.Height() - headRoom) / static_cast<float>(n) - s.gap;
    };
    // The shelves' names in a column at their left: split screen's always; full screen's when lines under names of their own
    // would not fit (the largest MENU TEXT), so the shelves still show at once.
    if (compact || fitFor(false) < least) s.labelW = (compact ? 54.0f : 84.0f) + k * 6.0f;
    s.tile = (s.grid.Width() - s.labelW - s.gap * static_cast<float>(kColumns - 1)) / static_cast<float>(kColumns);
    const float most = compact ? 66.0f + k * 4.0f : std::min(s.tile * 1.02f, 132.0f + k * 8.0f);
    s.tileH = std::clamp(fitFor(s.Labels()), least, std::max(least, most));
    return s;
}

// The first line shown: as it was while the cursor's square shows, else the nearest that shows it; never so far down that room
// is left empty under the last line. The bar's cursor keeps the lines as they were.
inline int FirstLine(int first, int cursor, const Layout& s) {
    const int n = static_cast<int>(s.lines.size());
    if (n == 0) return 0;
    int most = 0;
    while (most < n - 1 && !s.LineShown(n - 1, most)) ++most;
    first = std::clamp(first, 0, most);
    if (cursor < 0 || cursor >= s.squares) return first;
    const int line = s.lineOf[static_cast<std::size_t>(cursor)];
    if (line < first) first = line;
    while (first < line && !s.LineShown(line, first)) ++first;
    return std::clamp(first, 0, std::max(most, first));
}

// The centre of a column of squares and of a button, as shares of the shelves' width: the D-pad crosses between them at the
// nearest.
inline float ColumnMiddle(int column) { return (static_cast<float>(column) + 0.5f) / static_cast<float>(kColumns); }
inline float ButtonMiddle(const std::vector<std::pair<float, float>>& shares, int b) {
    return (shares[static_cast<std::size_t>(b)].first + shares[static_cast<std::size_t>(b)].second) * 0.5f;
}

// The D-pad: along the squares (left and right go on to the next line's) and up and down a column; down from the last line
// onto the bar's button nearest that column, along the bar, up from it onto the last line. `items` the screen's; `shelves` by
// square; `leave` the bar's button that leaves (RunShop::leave).
inline int Step(const std::vector<int>& shelves, int items, int leave, int cursor, Direction direction) {
    const int squares = std::min(static_cast<int>(shelves.size()), items);
    const int buttons = items - squares;
    if (items <= 0) return 0;
    cursor = std::clamp(cursor, 0, items - 1);
    const auto lines = Arrange(std::vector<int>(shelves.begin(), shelves.begin() + squares));
    const auto shares = BarShares(buttons, leave);
    const auto lineOf = [&](int square) {
        for (int l = 0; l < static_cast<int>(lines.size()); ++l) {
            const Line& line = lines[static_cast<std::size_t>(l)];
            if (square >= line.first && square < line.first + line.count) return l;
        }
        return 0;
    };
    const auto nearestButton = [&](float middle) {
        int best = 0;
        for (int b = 1; b < buttons; ++b) {
            if (std::abs(ButtonMiddle(shares, b) - middle) < std::abs(ButtonMiddle(shares, best) - middle)) best = b;
        }
        return best;
    };
    if (cursor >= squares) {
        const int b = cursor - squares;
        switch (direction) {
            case Direction::Left: return b > 0 ? cursor - 1 : cursor;
            case Direction::Right: return b + 1 < buttons ? cursor + 1 : cursor;
            case Direction::Down: return cursor;
            case Direction::Up: {
                if (lines.empty()) return cursor;
                const Line& last = lines.back();
                int best = 0;
                for (int c = 1; c < last.count; ++c) {
                    if (std::abs(ColumnMiddle(c) - ButtonMiddle(shares, b)) < std::abs(ColumnMiddle(best) - ButtonMiddle(shares, b))) best = c;
                }
                return last.first + best;
            }
        }
        return cursor;
    }
    const int line = lineOf(cursor);
    const Line& here = lines[static_cast<std::size_t>(line)];
    const int column = cursor - here.first;
    switch (direction) {
        case Direction::Left: return cursor > 0 ? cursor - 1 : cursor;
        case Direction::Right: return cursor + 1 < squares ? cursor + 1 : cursor;
        case Direction::Up: {
            if (line == 0) return cursor;
            const Line& to = lines[static_cast<std::size_t>(line - 1)];
            return to.first + std::min(column, to.count - 1);
        }
        case Direction::Down: {
            if (line + 1 < static_cast<int>(lines.size())) {
                const Line& to = lines[static_cast<std::size_t>(line + 1)];
                return to.first + std::min(column, to.count - 1);
            }
            return buttons > 0 ? squares + nearestButton(ColumnMiddle(column)) : cursor;
        }
    }
    return cursor;
}

// LB and RB: the first square of the previous or next shelf that has any, going round (the bar: RB the first shelf, LB the
// last); the cursor's column kept where that shelf's first line has one.
inline int JumpShelf(const std::vector<int>& shelves, int items, int cursor, bool forward) {
    const int squares = std::min(static_cast<int>(shelves.size()), items);
    if (squares <= 0) return cursor;
    const auto lines = Arrange(std::vector<int>(shelves.begin(), shelves.begin() + squares));
    std::vector<int> heads;  // each shelf's first line
    for (int l = 0; l < static_cast<int>(lines.size()); ++l) {
        if (lines[static_cast<std::size_t>(l)].head) heads.push_back(l);
    }
    if (heads.empty()) return cursor;
    if (cursor < 0 || cursor >= squares) return lines[static_cast<std::size_t>(forward ? heads.front() : heads.back())].first;
    int line = 0, column = 0;
    for (int l = 0; l < static_cast<int>(lines.size()); ++l) {
        const Line& x = lines[static_cast<std::size_t>(l)];
        if (cursor >= x.first && cursor < x.first + x.count) {
            line = l;
            column = cursor - x.first;
        }
    }
    int at = 0;
    for (int h = 0; h < static_cast<int>(heads.size()); ++h) {
        if (lines[static_cast<std::size_t>(heads[static_cast<std::size_t>(h)])].shelf == lines[static_cast<std::size_t>(line)].shelf) at = h;
    }
    const int n = static_cast<int>(heads.size());
    if (n == 1) return cursor;
    const Line& to = lines[static_cast<std::size_t>(heads[static_cast<std::size_t>(((at + (forward ? 1 : -1)) % n + n) % n)])];
    return to.first + std::min(column, to.count - 1);
}

// B on the shop leaves at once (the user's answers, 2026-12-25: "B leaves at once"). For a moment after a shop comes on screen
// (opened, come back to from ORGANIZE, MUSIC, an element's choice or the game's item box, or the next player's shop on one
// screen in turns) a B stays: a Back tapped twice on the way out of another screen doesn't leave a shop not seen yet.
struct BackGuard {
    static constexpr double kSettle = 0.35;  // seconds
    std::string shown;                       // the shop on screen at the last build ("shop/" + whose), "" none
    double since = -1.0;                     // when it came on screen

    // After each build of the screen: `shop` (a run shop) and `owner` (whose: the screen's owner line).
    void Built(bool shop, const std::string& owner, double now) {
        std::string key = shop ? "shop/" + owner : std::string();
        if (shop && key != shown) since = now;
        shown = std::move(key);
    }
    // B now stays.
    bool Holds(double now) const { return !shown.empty() && since >= 0.0 && now - since < kSettle; }
};

// The item under the pointer (a square or a button), -1 none.
inline int ItemAt(const Layout& s, int first, float x, float y) {
    for (int i = 0; i < s.squares; ++i) {
        const Rect r = s.Square(i, first);
        if (r.Width() > 0.0f && Rect{r.left - s.gap * 0.5f, r.top - s.gap * 0.5f, r.right + s.gap * 0.5f, r.bottom + s.gap * 0.5f}.Contains(x, y))
            return i;
    }
    for (int b = 0; b < static_cast<int>(s.buttons.size()); ++b) {
        if (s.buttons[static_cast<std::size_t>(b)].Contains(x, y)) return s.squares + b;
    }
    return -1;
}

}  // namespace rmre5::runshoplayout
