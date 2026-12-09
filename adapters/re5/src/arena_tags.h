#pragma once

#include <algorithm>
#include <cmath>
#include <initializer_list>

// The arena's tags and cards in the menus' look (the user's pick in the Smaller Improvements workshop, 2026-12-09, U6
// "All in the menus' look": "Anton names, Barlow text, the menus' colours and slanted slabs, all sized by MENU TEXT"): the
// mini-bosses' tags, the last enemies' markers, YOUR MOVES, Uroboros' form and the specials' rings. The layout's sums,
// with no drawing (arena_look.h draws them); sizes are in the game's 1280x720 units, times the display's scale and
// MENU TEXT's.
namespace rmre5::arenatags {

/// MENU TEXT (0 standard, 1 large, 2 extra large) as a scale: the HUD's steps (hud_modules.inc), close to the menus' rows
/// (23, 26, 29 units).
inline float TextScale(int menuText) { return 1.0f + 0.12f * static_cast<float>(std::clamp(menuText, 0, 2)); }

// Standard sizes (MENU TEXT standard), in 1280x720 units.
inline constexpr float kTagTitle = 17.0f;   // a tag's name (Anton)
inline constexpr float kTagSmall = 13.0f;   // a tag's distance, a chip's words (Barlow)
inline constexpr float kTagPadX = 9.0f;     // a tag slab's room left and right of its words
inline constexpr float kTagPadY = 3.0f;     // ... above and below them
inline constexpr float kTagSlant = 8.0f;    // the slabs' lean (the menus' chips)
inline constexpr float kBarWidth = 104.0f;  // a mini-boss's health bar
inline constexpr float kBarHeight = 6.0f;
inline constexpr float kBarGap = 3.0f;

struct Box {
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;
    [[nodiscard]] float Width() const { return right - left; }
    [[nodiscard]] float Height() const { return bottom - top; }
    [[nodiscard]] float MidX() const { return (left + right) * 0.5f; }
    [[nodiscard]] float MidY() const { return (top + bottom) * 0.5f; }
};

/// `b` moved (not resized) to lie inside the view (left, top, right, bottom); a box wider or taller than the view keeps its
/// left or top edge on the view's.
inline Box KeepInside(Box b, float left, float top, float right, float bottom) {
    float dx = 0.0f, dy = 0.0f;
    if (b.right > right) dx = right - b.right;
    if (b.left + dx < left) dx = left - b.left;
    if (b.bottom > bottom) dy = bottom - b.bottom;
    if (b.top + dy < top) dy = top - b.top;
    return {b.left + dx, b.top + dy, b.right + dx, b.bottom + dy};
}

/// A mini-boss's tag over its head (screen pixels): `x, y` the projected point over the head, `titleWidth` its name's width
/// at `px` pixels a unit (the display's scale times TextScale), `armor` whether an armor bar shows. From the top: the name's
/// slab, the armor bar, the health bar, whose bottom sits on `y`.
struct EliteTag {
    Box slab, armor, health;
    float title = 0.0f;  // the name's size in pixels
};
inline EliteTag MakeEliteTag(float x, float y, float titleWidth, float px, bool armor) {
    EliteTag t;
    t.title = kTagTitle * px;
    const float barW = std::max(kBarWidth * px, titleWidth + 2.0f * kTagPadX * px);
    const float barH = kBarHeight * px, gap = kBarGap * px;
    t.health = {x - barW * 0.5f, y - barH, x + barW * 0.5f, y};
    float top = t.health.top - gap;
    if (armor) {
        t.armor = {t.health.left, top - barH, t.health.right, top};
        top = t.armor.top - gap;
    }
    const float slabW = titleWidth + 2.0f * kTagPadX * px + kTagSlant * px, slabH = t.title + 2.0f * kTagPadY * px;
    t.slab = {x - slabW * 0.5f, top - slabH, x + slabW * 0.5f, top};
    return t;
}

/// The whole tag's box: its slab and its bars (a short name's bars are wider than its slab).
inline Box Bounds(const EliteTag& t) {
    Box b{std::min(t.slab.left, t.health.left), t.slab.top, std::max(t.slab.right, t.health.right), t.health.bottom};
    if (t.armor.Width() > 0.0f) {
        b.left = std::min(b.left, t.armor.left);
        b.right = std::max(b.right, t.armor.right);
    }
    return b;
}

/// The tag moved whole (its slab and bars together) to lie inside the view.
inline EliteTag KeepTagInside(EliteTag t, float left, float top, float right, float bottom) {
    const Box all = Bounds(t);
    const Box in = KeepInside(all, left, top, right, bottom);
    const float dx = in.left - all.left, dy = in.top - all.top;
    for (Box* b : {&t.slab, &t.health}) *b = {b->left + dx, b->top + dy, b->right + dx, b->bottom + dy};
    if (t.armor.Width() > 0.0f) t.armor = {t.armor.left + dx, t.armor.top + dy, t.armor.right + dx, t.armor.bottom + dy};
    return t;
}

/// A last enemy's marker over it: the pointer's tip at (x, y), its distance's chip above the pointer. `textWidth` the
/// distance's width at kTagSmall * px.
struct Marker {
    Box chip;           // the distance's slab
    float tipX = 0.0f, tipY = 0.0f;  // the pointer's tip (on the enemy)
    float half = 0.0f;  // the pointer's half width
    float tall = 0.0f;  // its height
};
inline Marker MakeMarker(float x, float y, float textWidth, float px) {
    Marker m;
    m.tipX = x;
    m.tipY = y;
    m.half = 10.0f * px;
    m.tall = 17.0f * px;
    const float w = textWidth + 2.0f * kTagPadX * px + kTagSlant * px, h = kTagSmall * px + 2.0f * kTagPadY * px;
    const float bottom = y - m.tall - 3.0f * px;
    m.chip = {x - w * 0.5f, bottom - h, x + w * 0.5f, bottom};
    return m;
}

/// An enemy off the screen: where its arrow sits on the ring round the view's middle (`sx`, `sy`: its way on the screen,
/// right and down positive, of length 1), kept `margin` pixels inside the view's edges.
struct EdgeArrow {
    float x = 0.0f, y = 0.0f;
};
inline EdgeArrow MakeEdgeArrow(float sx, float sy, float viewLeft, float viewTop, float viewWidth, float viewHeight, float margin) {
    const float rx = std::max(0.0f, viewWidth * 0.5f - margin), ry = std::max(0.0f, viewHeight * 0.5f - margin);
    const float len = std::sqrt(sx * sx + sy * sy);
    const float ux = len > 0.0f ? sx / len : 0.0f, uy = len > 0.0f ? sy / len : -1.0f;
    return {viewLeft + viewWidth * 0.5f + ux * std::min(rx, viewWidth * 0.42f), viewTop + viewHeight * 0.5f + uy * std::min(ry, viewHeight * 0.40f)};
}

/// YOUR MOVES (and the form's moves): the card at the right of the 1280x720 canvas, `rows` rows, at MENU TEXT's `scale`.
/// It grows from its top right corner, and shrinks back to fit the canvas's height when it would not.
struct MovesCard {
    Box card;          // the slab
    float head = 0.0f;  // the title's band
    float row = 0.0f;   // a row's pitch
    float scale = 1.0f; // the scale it was laid out at (after fitting)
    [[nodiscard]] Box Row(int i) const {
        const float top = card.top + head + row * static_cast<float>(i);
        return {card.left + 12.0f * scale, top, card.right - 12.0f * scale, top + row - 4.0f * scale};
    }
};
inline MovesCard MakeMovesCard(int rows, float scale) {
    constexpr float kWidth = 440.0f, kHead = 50.0f, kRow = 32.0f, kFoot = 12.0f, kTop = 140.0f, kRight = 1280.0f - 24.0f;
    const float n = static_cast<float>(std::max(0, rows));
    const float room = 720.0f - 20.0f - kTop;
    const float fit = std::min(scale, room / (kHead + kRow * n + kFoot));
    MovesCard c;
    c.scale = std::max(0.5f, fit);
    c.head = kHead * c.scale;
    c.row = kRow * c.scale;
    const float w = kWidth * c.scale, h = c.head + c.row * n + kFoot * c.scale;
    c.card = {kRight - w, kTop, kRight, kTop + h};
    return c;
}

}  // namespace rmre5::arenatags
