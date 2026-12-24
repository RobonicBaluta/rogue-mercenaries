// ONLINE CO-OP as doors (the Online view workshop's pick "doors", 2026-12-24, https://claude.ai/artifact/Qvk9ryiebWrmuRoYzDcVds):
// a saved run's banner across the top (A goes on, Y abandons), QUICK JOIN, BROWSE HOSTS and HOST as three big doors under it,
// DAILY FOR TWO and A FRIEND'S INVITE as two small ones, and a test build's own rows in a thin line at the foot. BACK is B's
// (no box). The same boxes draw the screen, move its cursor and take the mouse. LEADERBOARDS is a third small door beside
// DAILY FOR TWO (the Online leaderboards workshop's quick pick, 2026-12-24: it opens the boards on ONLINE).
#pragma once

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "intermission_layout.h"

namespace rmre5::doorslayout {

using intermissionlayout::Rect;

enum class Kind {
    Banner,   // the saved run (A)
    Abandon,  // its Y, a button on the banner
    Big,      // QUICK JOIN, BROWSE HOSTS, HOST
    Small,    // DAILY FOR TWO, LEADERBOARDS, A FRIEND'S INVITE
    Extra,    // a test build's rows
    Hidden,   // BACK (B)
};

inline Kind KindOf(std::string_view key) {
    if (key == "online:continue") return Kind::Banner;
    if (key == "online:abandon") return Kind::Abandon;
    if (key == "online:quick" || key == "online:browse" || key == "online:host") return Kind::Big;
    if (key == "online:daily" || key == "online:boards" || key == "online:invite") return Kind::Small;
    if (key == "online:back") return Kind::Hidden;
    return Kind::Extra;
}

struct Layout {
    std::vector<Kind> kinds;  // per item
    std::vector<Rect> boxes;  // per item (Hidden: empty)
    std::vector<int> line;    // per item: its line for the cursor (0 the banner, 1 big, 2 small, 3 extras; -1 none)
};

// `keys`: the screen's items' keys, in order.
inline Layout Make(const intermissionlayout::Layout& panel, const std::vector<std::string>& keys, bool compact) {
    Layout l;
    const float left = panel.list.left, right = panel.help.right;
    const float top = panel.list.top, bottom = panel.footer.top - panel.gap;
    const float gap = compact ? 6.0f : 14.0f;
    int bigCount = 0, smallCount = 0, extraCount = 0;
    bool banner = false;
    for (const std::string& key : keys) {
        const Kind k = KindOf(key);
        l.kinds.push_back(k);
        bigCount += k == Kind::Big;
        smallCount += k == Kind::Small;
        extraCount += k == Kind::Extra;
        banner = banner || k == Kind::Banner;
    }
    const float bannerH = banner ? (compact ? 56.0f : 100.0f) : 0.0f;
    // A small door's name and two lines of help, at every MENU TEXT size.
    const float smallH = smallCount ? (compact ? 46.0f : std::max(84.0f, panel.titleSize * 0.66f + panel.detailSize * 0.72f * 2.5f + 28.0f)) : 0.0f;
    const float extraH = extraCount ? (compact ? 26.0f : 38.0f) : 0.0f;
    const float bigTop = top + (banner ? bannerH + gap : 0.0f);
    const float room = bottom - bigTop - (smallCount ? smallH + gap : 0.0f) - (extraCount ? extraH + gap : 0.0f);
    const float bigH = std::max(0.0f, std::min(room, compact ? 150.0f : 270.0f));
    const float smallTop = bigTop + (bigCount ? bigH + gap : 0.0f);
    const float extraTop = smallTop + (smallCount ? smallH + gap : 0.0f);
    const Rect bannerBox{left, top, right, top + bannerH};
    const auto across = [&](int count, int at, float y, float h, float most) {
        const float w = count > 0 ? std::min(most, (right - left - gap * static_cast<float>(count - 1)) / static_cast<float>(count)) : 0.0f;
        const float x = left + static_cast<float>(at) * (w + gap);
        return Rect{x, y, x + w, y + h};
    };
    int bigAt = 0, smallAt = 0, extraAt = 0;
    for (const Kind k : l.kinds) {
        switch (k) {
            case Kind::Banner:
                l.boxes.push_back(bannerBox);
                l.line.push_back(0);
                break;
            case Kind::Abandon: {
                // Y's button on the banner, in its bottom right corner.
                const float w = compact ? 120.0f : 190.0f, h = compact ? 20.0f : 32.0f;
                l.boxes.push_back({bannerBox.right - w - 12.0f, bannerBox.bottom - h - 8.0f, bannerBox.right - 12.0f, bannerBox.bottom - 8.0f});
                l.line.push_back(-1);
                break;
            }
            case Kind::Big:
                l.boxes.push_back(across(bigCount, bigAt++, bigTop, bigH, 10000.0f));
                l.line.push_back(1);
                break;
            case Kind::Small:
                l.boxes.push_back(across(smallCount, smallAt++, smallTop, smallH, 10000.0f));
                l.line.push_back(2);
                break;
            case Kind::Extra:
                l.boxes.push_back(across(extraCount, extraAt++, extraTop, extraH, compact ? 180.0f : 280.0f));
                l.line.push_back(3);
                break;
            case Kind::Hidden:
                l.boxes.push_back({});
                l.line.push_back(-1);
                break;
        }
    }
    return l;
}

// The item the cursor goes to from `at` (dx -1 left, +1 right; dy -1 up, +1 down): along its line, stopping at the ends; up
// and down to the nearest line that has items, to the item nearest under or over it (two as near: the left one). `at` itself
// when it cannot move.
inline int Step(const Layout& l, int at, int dx, int dy) {
    const int n = static_cast<int>(l.kinds.size());
    if (at < 0 || at >= n || l.line[static_cast<std::size_t>(at)] < 0) {
        for (int i = 0; i < n; ++i) {
            if (l.line[static_cast<std::size_t>(i)] >= 0) return i;  // off the doors (BACK, Y): the first door
        }
        return at;
    }
    const int line = l.line[static_cast<std::size_t>(at)];
    const Rect& from = l.boxes[static_cast<std::size_t>(at)];
    const float mid = (from.left + from.right) * 0.5f;
    if (dx != 0) {
        int best = at;
        float bestGap = 1e9f;
        for (int i = 0; i < n; ++i) {
            if (i == at || l.line[static_cast<std::size_t>(i)] != line) continue;
            const float x = (l.boxes[static_cast<std::size_t>(i)].left + l.boxes[static_cast<std::size_t>(i)].right) * 0.5f;
            const float gap = (x - mid) * static_cast<float>(dx);
            if (gap > 0.0f && gap < bestGap) {
                bestGap = gap;
                best = i;
            }
        }
        return best;
    }
    if (dy != 0) {
        for (int target = line + dy; target >= 0 && target <= 3; target += dy) {
            int best = -1;
            float bestGap = 1e9f;
            for (int i = 0; i < n; ++i) {
                if (l.line[static_cast<std::size_t>(i)] != target) continue;
                const Rect& r = l.boxes[static_cast<std::size_t>(i)];
                const float gap = std::abs((r.left + r.right) * 0.5f - mid);
                if (gap < bestGap - 0.5f) {  // within half a pixel: a tie, the left one (the first) stays
                    bestGap = gap;
                    best = i;
                }
            }
            if (best >= 0) return best;
        }
    }
    return at;
}

// The item under (x, y): Y's button before the banner under it; -1 elsewhere.
inline int At(const Layout& l, float x, float y) {
    for (std::size_t i = 0; i < l.kinds.size(); ++i) {
        if (l.kinds[i] == Kind::Abandon && l.boxes[i].Contains(x, y)) return static_cast<int>(i);
    }
    for (std::size_t i = 0; i < l.kinds.size(); ++i) {
        if (l.kinds[i] != Kind::Hidden && l.kinds[i] != Kind::Abandon && l.boxes[i].Contains(x, y)) return static_cast<int>(i);
    }
    return -1;
}

}  // namespace rmre5::doorslayout
