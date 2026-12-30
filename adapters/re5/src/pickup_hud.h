// RE5 puts the ground item's picture under the skill rings, or under the health ring on a mirrored view
// (Discord 1587813007763968165). Keep the affected corner clear from the first prompt, before the player acts.
#pragma once

#include <algorithm>
#include <cstdint>

#include "hud_layout.h"

namespace rmre5::pickuphud {

enum class Side { None, Left, Right };

// The game's prompt draw and the overlay run on different threads. Bridge a missed frame and the picture's
// disappearance without retaining a game pointer or depending on another prompt draw to clear the last one.
inline bool Recent(std::uint32_t drawn, std::uint32_t now) {
    return drawn != 0 && now - drawn < 150u;
}

// In one view 0x00765D9A sets null_item to (128,583) or (1152,583), regardless of the layout file's position.
// The frame around itemget reaches 102 above its centre. Leave a gap for the ring glow and the last label.
constexpr float kClearance = hudlayout::kHeight - (583.0f - 102.0f) + 17.0f;

// Move a group by the same distance, in canvas units after HUD SIZE. Its anchor and the saved layout stay
// intact. Split screen has its own positions (the pictures are inset, at x 320 and 960).
template <class M>
M Above(M m, Side side, const hudlayout::Module& base) {
    if (side == Side::None || !m.on) return m;
    const auto corner = side == Side::Left ? hudlayout::Anchor::BottomLeft : hudlayout::Anchor::BottomRight;
    if (m.anchor != corner) return m;
    const float edge = base.on && base.anchor == corner ? std::min(base.y, m.y) : m.y;
    m.y += std::max(0.0f, kClearance - edge);
    return m;
}

template <class M>
M Above(M m, Side side) {
    return Above(m, side, m);
}

}  // namespace rmre5::pickuphud
