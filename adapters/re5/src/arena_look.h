#pragma once

#include <algorithm>
#include <cfloat>

#include "arena_tags.h"
#include "hud_finish.h"
#include "imgui.h"
#include "overlay.h"

// Kijuju Heat in the arena (U6 of the Smaller Improvements workshop, 2026-12-09): the menus' palette, faces and slanted
// slabs (intermission_panel.cpp), for the tags and cards drawn over the fight. Screen pixels; arena_tags.h lays them out.
namespace rmre5::arenalook {

inline constexpr ImU32 kPaper = IM_COL32(251, 238, 221, 255);  // text
inline constexpr ImU32 kGold = IM_COL32(240, 138, 36, 255);    // the accent
inline constexpr ImU32 kDust = IM_COL32(233, 193, 112, 255);   // the second accent
inline constexpr ImU32 kMuted = IM_COL32(201, 167, 138, 255);
inline constexpr ImU32 kRule = IM_COL32(106, 68, 48, 230);
inline constexpr ImU32 kGreen = IM_COL32(166, 212, 111, 255);
inline constexpr ImU32 kInk = IM_COL32(29, 15, 2, 255);        // text on the accent
inline constexpr ImU32 kPanel = IM_COL32(28, 18, 11, 236);
inline constexpr ImU32 kRow = IM_COL32(39, 25, 16, 236);
inline constexpr ImU32 kRowLine = IM_COL32(79, 51, 36, 230);
inline constexpr ImU32 kCell = IM_COL32(20, 13, 8, 235);
inline constexpr ImU32 kRed = IM_COL32(226, 65, 44, 255);      // danger: a last enemy, the form's accent, health
inline constexpr ImU32 kSteel = IM_COL32(170, 190, 230, 240);  // an armored mini-boss's armor

inline ImU32 Fade(ImU32 c, float alpha) {
    const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
}

/// The display's scale on the 1280x720 canvas.
inline float DisplayScale() {
    const ImVec2 d = ImGui::GetIO().DisplaySize;
    return std::max(0.01f, std::min(d.x / 1280.0f, d.y / 720.0f));
}

/// Barlow (the menus' text) and Anton (their names and numbers) at `px` pixels; ImGui's own when missing.
inline ImFont* Body(float px) {
    ImFont* f = overlay::MenuFont(px);
    return f ? f : ImGui::GetFont();
}
inline ImFont* Display(float px) {
    ImFont* f = overlay::DisplayFont(px);
    return f ? f : Body(px);
}
inline float Width(ImFont* font, float px, const char* text) { return font->CalcTextSizeA(px, FLT_MAX, 0.0f, text).x; }

/// A slab leaning right by `slant` (its top starts `slant` in, its bottom ends `slant` short), as the menus' rows; finished as the
/// fight screen's plates (hud_finish.h, the Refine the HUD workshop).
inline void Slab(ImDrawList* list, const arenatags::Box& b, ImU32 color, float slant) {
    slant = std::min(slant, b.Width() * 0.25f);
    hudfinish::Plate(list, {b.left + slant, b.top}, {b.right, b.top}, {b.right - slant, b.bottom}, {b.left, b.bottom}, color, DisplayScale());
}
inline void SlabFrame(ImDrawList* list, const arenatags::Box& b, ImU32 color, float slant, float thickness) {
    slant = std::min(slant, b.Width() * 0.25f);
    list->AddQuad({b.left + slant, b.top}, {b.right, b.top}, {b.right - slant, b.bottom}, {b.left, b.bottom}, color, thickness);
}

/// Words with a soft shadow (none for ink, the words on the accent), their left top at `at`.
inline void Text(ImDrawList* list, ImFont* font, float px, ImVec2 at, ImU32 color, const char* text, float alpha = 1.0f) {
    if ((color & ~IM_COL32_A_MASK) != (kInk & ~IM_COL32_A_MASK)) {
        hudfinish::SoftText(list, font, px, at, color, text, alpha, DisplayScale());
        return;
    }
    list->AddText(font, px, at, Fade(color, alpha), text);
}
/// Words centred on (x, y).
inline void Centred(ImDrawList* list, ImFont* font, float px, float x, float y, ImU32 color, const char* text, float alpha = 1.0f) {
    const ImVec2 s = font->CalcTextSizeA(px, FLT_MAX, 0.0f, text);
    Text(list, font, px, {x - s.x * 0.5f, y - s.y * 0.5f}, color, text, alpha);
}
/// Words centred in a box.
inline void CentredIn(ImDrawList* list, ImFont* font, float px, const arenatags::Box& b, ImU32 color, const char* text, float alpha = 1.0f) {
    Centred(list, font, px, b.MidX(), b.MidY(), color, text, alpha);
}

/// A bar in its slot: a dark track framed in the rule, filled to `share` in `fill`.
inline void Bar(ImDrawList* list, const arenatags::Box& b, float share, ImU32 fill, float alpha = 1.0f) {
    list->AddRectFilled({b.left - 1.0f, b.top - 1.0f}, {b.right + 1.0f, b.bottom + 1.0f}, Fade(kCell, alpha));
    if (share > 0.0f) list->AddRectFilled({b.left, b.top}, {b.left + b.Width() * std::clamp(share, 0.0f, 1.0f), b.bottom}, Fade(fill, alpha));
    list->AddRect({b.left - 1.0f, b.top - 1.0f}, {b.right + 1.0f, b.bottom + 1.0f}, Fade(kRule, alpha));
}

}  // namespace rmre5::arenalook
