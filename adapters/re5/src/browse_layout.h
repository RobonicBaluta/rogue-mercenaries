// Browse Hosts as the workshop drew it (the user's answers, 2026-12-10, https://claude.ai/artifact/YEEgK7j9SRGRuGwFMLBrdk):
// the hosts' rows on the left, the cursor's host previewed on the right (B1 "list"), the search's and the empty list's status
// across both, and the joining card. The same boxes draw the screen and take the mouse.
#pragma once

#include <algorithm>
#include <vector>

#include "intermission_layout.h"

namespace rmre5::browselayout {

using intermissionlayout::Rect;

struct Layout {
    Rect list;       // the rows
    Rect preview;    // the cursor's host
    float rowHeight = 0.0f, pitch = 0.0f;
    int rows = 1;    // rows that fit the list
    Rect Row(int ordinal) const {
        const float top = list.top + pitch * static_cast<float>(ordinal);
        return {list.left, top, list.right, top + rowHeight};
    }
    Rect Whole() const { return {list.left, list.top, preview.right, std::max(list.bottom, preview.bottom)}; }
};

// A picture of `width` x `height` filling a box of `boxW` x `boxH` without stretching: wide art cropped evenly at both
// sides, tall art keeping its top (a bust's face).
inline Rect CoverUV(float width, float height, float boxW, float boxH) {
    if (width <= 0.0f || height <= 0.0f || boxW <= 0.0f || boxH <= 0.0f) return {0.0f, 0.0f, 1.0f, 1.0f};
    const float art = width / height, box = boxW / boxH;
    if (art > box) {
        const float inset = (1.0f - box / art) * 0.5f;
        return {inset, 0.0f, 1.0f - inset, 1.0f};
    }
    return {0.0f, 0.0f, 1.0f, art / box};
}

// The rows' small text (the character, the run).
inline float Small(const intermissionlayout::Layout& panel) { return panel.detailSize * 0.72f; }

inline Layout Make(const intermissionlayout::Layout& panel) {
    Layout l;
    l.list = panel.list;
    l.preview = panel.help;
    const float smallText = Small(panel);
    // A row: the name, the character's line and the run's line with its chips.
    l.rowHeight = panel.rowSize + smallText * 2.0f + 18.0f;
    l.pitch = l.rowHeight + panel.gap;
    l.rows = std::max(1, static_cast<int>((l.list.Height() + panel.gap) / l.pitch));
    return l;
}

// A row's parts: the arena's strip (none when the row is narrow), the bust, the words, the ping at its right end.
struct RowParts {
    Rect strip, bust, text, ping;
};
// `inset`: the row slab's slant, kept clear at its left.
inline RowParts MakeRow(Rect row, float detailSize, float inset = 0.0f) {
    RowParts p;
    const float h = row.Height();
    const bool roomy = row.Width() > h * 7.0f;
    const float stripW = roomy ? h * 1.45f : 0.0f;
    p.strip = {row.left + inset, row.top, row.left + inset + stripW, row.bottom};
    const float bustLeft = p.strip.right + (roomy ? 6.0f : 4.0f);
    p.bust = {bustLeft, row.top + 3.0f, bustLeft + h - 6.0f, row.bottom - 3.0f};
    const float pingW = detailSize * 4.6f;
    p.ping = {row.right - pingW - 10.0f, row.top, row.right - 10.0f, row.bottom};
    p.text = {p.bust.right + 10.0f, row.top + 5.0f, p.ping.left - 8.0f, row.bottom - 5.0f};
    return p;
}

// The first row shown: the cursor's row stays in sight.
inline int FirstRow(int offset, int cursor, int count, int rows) {
    rows = std::max(1, rows);
    const int last = std::max(0, count - rows);
    offset = std::clamp(offset, 0, last);
    if (cursor < offset) offset = cursor;
    else if (cursor >= offset + rows) offset = cursor - rows + 1;
    return std::clamp(offset, 0, last);
}

// The row under (x, y): its item; -1 elsewhere.
inline int RowAt(const Layout& l, int first, int count, float x, float y) {
    for (int i = first; i < count && i < first + l.rows; ++i) {
        if (l.Row(i - first).Contains(x, y)) return i;
    }
    return -1;
}

// The preview: the arena's picture, the bust with the name beside it, the facts and perks, the JOIN button at its foot.
struct Preview {
    Rect picture, bust, head, body, join;
};
inline Preview MakePreview(const Layout& l, const intermissionlayout::Layout& panel) {
    Preview v;
    const Rect p = l.preview;
    const float pad = 12.0f;
    v.picture = {p.left, p.top, p.right, p.top + std::min(p.Width() / 3.2f, p.Height() * 0.3f)};
    const float side = std::min(p.Width() * 0.3f, panel.rowSize * 4.2f);
    v.bust = {p.left + pad, v.picture.bottom + pad, p.left + pad + side, v.picture.bottom + pad + side};
    v.head = {v.bust.right + 14.0f, v.bust.top, p.right - pad, v.bust.bottom};
    v.join = {p.left + pad, p.bottom - panel.rowSize - 20.0f, p.right - pad, p.bottom - 4.0f};
    v.body = {p.left + pad, v.bust.bottom + 10.0f, p.right - pad, v.join.top - 8.0f};
    return v;
}

// No host to show: the status's words in the middle and its actions under them (A HOST PUBLIC, Y SEARCH NOW), left to right.
struct Status {
    Rect title, line;
    std::vector<Rect> actions;
};
inline Status MakeStatus(const Layout& l, const intermissionlayout::Layout& panel, int actions) {
    Status s;
    const Rect w = l.Whole();
    const float mid = w.top + w.Height() * 0.42f;
    const float big = panel.titleSize * 1.2f;
    s.title = {w.left, mid - big - 8.0f, w.right, mid};
    s.line = {w.left, mid + 6.0f, w.right, mid + panel.detailSize + 12.0f};
    const int n = std::max(0, actions);
    const float bw = 280.0f, bh = panel.rowSize + 20.0f, gap = 18.0f;
    const float total = bw * static_cast<float>(n) + gap * static_cast<float>(std::max(0, n - 1));
    float x = (w.left + w.right - total) * 0.5f;
    const float top = s.line.bottom + 28.0f;
    for (int i = 0; i < n; ++i) {
        s.actions.push_back({x, top, x + bw, top + bh});
        x += bw + gap;
    }
    return s;
}

// The joining card (q-joining, q-quick): the arena's picture across the top, the host's bust and words under it, the steps
// along the foot.
struct Card {
    Rect banner, bust, text, steps;
    Rect Step(int i, int n) const {
        const float gap = 12.0f;
        const float w = (steps.Width() - gap * static_cast<float>(n - 1)) / static_cast<float>(std::max(1, n));
        const float left = steps.left + (w + gap) * static_cast<float>(i);
        return {left, steps.top, left + w, steps.bottom};
    }
};
inline Card MakeCard(const Layout& l, const intermissionlayout::Layout& panel) {
    Card c;
    const Rect w = l.Whole();
    c.banner = {w.left, w.top, w.right, w.top + std::min(180.0f, w.Height() * 0.36f)};
    c.steps = {w.left, w.bottom - panel.rowSize - 22.0f, w.right, w.bottom};
    const float top = c.banner.bottom + 16.0f, bottom = c.steps.top - 16.0f;
    const float side = std::max(0.0f, bottom - top);
    c.bust = {w.left + 24.0f, top, w.left + 24.0f + side, bottom};
    c.text = {c.bust.right + 24.0f, top, w.right - 24.0f, bottom};
    return c;
}

}  // namespace rmre5::browselayout
