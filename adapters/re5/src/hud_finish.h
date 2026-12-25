#pragma once

// The fight screen's material (the Refine the HUD workshop, 2026-12-25, https://claude.ai/artifact/VXAZbNqor3oPwoa4rbvLyf, the
// finish "Kijuju Heat, finished": "the same colours and letters as today and the menus. What changes is the material: plates that
// fall from light to dark with a gold hairline on top and a fine grit, a glow on your health, a mark where it ends, soft shadows
// under every word"). Screen pixels. HudPen (hud_modules.inc) and arenalook (arena_look.h) draw every plate and word of the fight
// screen through it, so the run line, the cards, the boss bar and the mod's own ring share one finish; the menus keep their own.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>

#include "imgui.h"

namespace rmre5::hudfinish {

inline int Channel(ImU32 c, int shift) { return static_cast<int>((c >> shift) & 0xFF); }
inline ImU32 Rgba(int r, int g, int b, int a) {
    return IM_COL32(std::clamp(r, 0, 255), std::clamp(g, 0, 255), std::clamp(b, 0, 255), std::clamp(a, 0, 255));
}
/// `c` with its alpha times `alpha`.
inline ImU32 Faded(ImU32 c, float alpha) {
    const float a = static_cast<float>(Channel(c, IM_COL32_A_SHIFT)) * std::clamp(alpha, 0.0f, 1.0f);
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
}
/// From `a` toward `b` by `t`, its alpha too.
inline ImU32 Mix(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    const auto at = [&](int shift) {
        return static_cast<int>(std::lround(Channel(a, shift) + (Channel(b, shift) - Channel(a, shift)) * t));
    };
    return Rgba(at(IM_COL32_R_SHIFT), at(IM_COL32_G_SHIFT), at(IM_COL32_B_SHIFT), at(IM_COL32_A_SHIFT));
}
/// From `a`'s colour toward `b`'s by `t`, keeping `a`'s alpha.
inline ImU32 Tint(ImU32 a, ImU32 b, float t) { return (Mix(a, b, t) & ~IM_COL32_A_MASK) | (a & IM_COL32_A_MASK); }
/// How light a colour is, 0..255.
inline float Light(ImU32 c) {
    return 0.30f * Channel(c, IM_COL32_R_SHIFT) + 0.59f * Channel(c, IM_COL32_G_SHIFT) + 0.11f * Channel(c, IM_COL32_B_SHIFT);
}
/// A plate (dark: the slabs that carry words) or a colour of its own (the accent's tabs, a red, a gold).
inline bool DarkPlate(ImU32 c) { return Light(c) < 80.0f; }

constexpr ImU32 kHairline = IM_COL32(239, 199, 122, 205);  // the gold line on a plate's top
constexpr ImU32 kUnderline = IM_COL32(0, 0, 0, 150);       // and the dark one under it
constexpr ImU32 kWarmLight = IM_COL32(255, 200, 140, 255); // what a plate's top falls from
constexpr ImU32 kBrightLight = IM_COL32(255, 230, 170, 255);
constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);

/// The top and the bottom of a plate's fall of light: a dark plate from a warm light to deeper, a colour from lighter to deeper
/// (the accent's #ffb24d to #d0621a).
struct Fall {
    ImU32 top, bottom;
};
inline Fall FallOf(ImU32 c) {
    if (DarkPlate(c)) return {Tint(c, kWarmLight, 0.12f), Tint(c, kBlack, 0.35f)};
    return {Tint(c, kBrightLight, 0.28f), Tint(c, kBlack, 0.16f)};
}

/// A quad with a colour at its top (a, b) and another at its bottom (c, d).
inline void Quad(ImDrawList* list, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 top, ImU32 bottom) {
    if (((top | bottom) & IM_COL32_A_MASK) == 0) return;
    const ImVec2 uv = list->_Data->TexUvWhitePixel;
    list->PrimReserve(6, 4);
    const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
    list->PrimWriteVtx(a, uv, top);
    list->PrimWriteVtx(b, uv, top);
    list->PrimWriteVtx(c, uv, bottom);
    list->PrimWriteVtx(d, uv, bottom);
    list->PrimWriteIdx(base);
    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    list->PrimWriteIdx(base);
    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
}

/// The same with ImGui's own feathered edges (AddConvexPolyFilled; the edges of a slab are slanted, and stair-step without them):
/// its vertices take their colour by their height between `y0` and `y1`, the feather's keeping its fade.
inline void Shaded(ImDrawList* list, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 top, ImU32 bottom, float y0, float y1) {
    if (((top | bottom) & IM_COL32_A_MASK) == 0) return;
    const ImVec2 corners[4] = {a, b, c, d};
    const int from = list->VtxBuffer.Size;
    list->AddConvexPolyFilled(corners, 4, IM_COL32(255, 255, 255, 255));
    const float span = y1 - y0;
    for (int i = from; i < list->VtxBuffer.Size; ++i) {
        ImDrawVert& v = list->VtxBuffer[i];
        const float t = span > 0.0f ? (v.pos.y - y0) / span : 0.0f;
        v.col = Faded(Mix(top, bottom, t), static_cast<float>(Channel(v.col, IM_COL32_A_SHIFT)) / 255.0f);
    }
}

/// The grit: a tile of 23 by 17 canvas pixels, light specks and dark ones, as the workshop's plates.
struct Speck {
    float x, y;
    bool light;
};
inline constexpr Speck kGrit[] = {{2, 3, true},   {9, 1, true},   {15, 6, true},  {20, 2, true},   {5, 10, true},  {12, 13, true}, {18, 11, true},
                                  {1, 15, true},  {7, 6, true},   {4, 7, false},  {11, 4, false},  {19, 8, false}, {8, 14, false}, {14, 9, false}};
constexpr float kGritW = 23.0f, kGritH = 17.0f;
constexpr int kGritMost = 700;  // specks on one plate at the most: a larger plate's are further apart

/// A plate leaning right: its corners a (top left), b (top right), c (bottom right), d (bottom left), the top and bottom level.
/// `unit` is one pixel of the 1280x720 canvas on the screen. A dark plate of a dozen canvas pixels or more gets the hairline, the
/// line under and the grit; any plate its fall of light.
inline void Plate(ImDrawList* list, ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d, ImU32 colour, float unit) {
    const int alpha = Channel(colour, IM_COL32_A_SHIFT);
    if (alpha == 0) return;
    const Fall fall = FallOf(colour);
    Shaded(list, a, b, c, d, fall.top, fall.bottom, a.y, d.y);
    const float h = d.y - a.y;
    if (!DarkPlate(colour) || h < 12.0f * unit) return;  // all of it fades with the plate (a part sliding in, quiet's fades)
    const float share = static_cast<float>(alpha) / 255.0f;
    const float px = std::max(1.0f, unit);
    // The edges at a height: the left from a to d, the right from b to c.
    const auto left = [&](float y) { return a.x + (d.x - a.x) * (y - a.y) / h; };
    const auto right = [&](float y) { return b.x + (c.x - b.x) * (y - a.y) / h; };
    // The grit, anchored to the plate (it moves with it).
    const float x0 = std::min(a.x, d.x), x1 = std::max(b.x, c.x);
    float tw = kGritW * unit, th = kGritH * unit;
    const float wanted = (x1 - x0) / tw * (h / th) * static_cast<float>(std::size(kGrit));
    if (wanted > kGritMost) {
        const float spread = std::sqrt(wanted / kGritMost);
        tw *= spread;
        th *= spread;
    }
    int specks = 0;
    const ImU32 lightSpeck = Faded(IM_COL32(255, 255, 255, 18), share), darkSpeck = Faded(IM_COL32(0, 0, 0, 46), share);
    for (float ty = a.y; ty < d.y && specks < kGritMost; ty += th) {
        for (float tx = x0; tx < x1 && specks < kGritMost; tx += tw) {
            for (const Speck& s : kGrit) {
                const float x = tx + s.x / kGritW * tw, y = ty + s.y / kGritH * th;
                if (y < a.y + 2.0f * px || y + px > d.y - 2.0f * px) continue;
                if (x < left(y) + px || x + px > right(y) - px) continue;
                list->AddRectFilled(ImVec2(x, y), ImVec2(x + px, y + px), s.light ? lightSpeck : darkSpeck);
                ++specks;
            }
        }
    }
    // The gold hairline on its top, the dark line along its bottom.
    const float line = std::max(1.0f, 1.2f * unit), under = std::max(1.0f, 1.6f * unit);
    Quad(list, a, b, ImVec2(right(a.y + line), a.y + line), ImVec2(left(a.y + line), a.y + line), Faded(kHairline, share),
         Faded(kHairline, share));
    Quad(list, ImVec2(left(d.y - under), d.y - under), ImVec2(right(d.y - under), d.y - under), c, d, Faded(kUnderline, share),
         Faded(kUnderline, share));
}

/// Words with a soft shadow: a near copy under them and four faint ones spread around it, in place of the old one-pixel shadow.
inline void SoftText(ImDrawList* list, ImFont* font, float px, ImVec2 at, ImU32 colour, const char* text, float alpha, float unit) {
    if (alpha <= 0.0f || (colour & IM_COL32_A_MASK) == 0) return;
    const float o = std::max(1.0f, 1.2f * unit), r = std::max(0.75f, 0.9f * unit);
    const ImU32 soft = Faded(IM_COL32(0, 0, 0, 62), alpha), under = Faded(IM_COL32(0, 0, 0, 135), alpha);  // (`near` is a Windows macro)
    for (const ImVec2 d : {ImVec2(-r, -r), ImVec2(r, -r), ImVec2(-r, r), ImVec2(r, r)}) {
        list->AddText(font, px, ImVec2(at.x + o + d.x, at.y + o + d.y), soft, text);
    }
    list->AddText(font, px, ImVec2(at.x + o, at.y + o), under, text);
    list->AddText(font, px, at, Faded(colour, alpha), text);
}

/// A round disc lit from above its middle: `inner` there, `outer` at its rim (the ring's and the skills' discs).
inline void Disc(ImDrawList* list, ImVec2 mid, float radius, ImU32 inner, ImU32 outer, int segments = 48) {
    if (radius <= 0.0f || segments < 3) return;
    const ImVec2 uv = list->_Data->TexUvWhitePixel;
    list->PrimReserve(segments * 3, segments + 1);
    const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
    list->PrimWriteVtx(ImVec2(mid.x, mid.y - radius * 0.24f), uv, inner);
    for (int i = 0; i < segments; ++i) {
        const float t = 2.0f * IM_PI * static_cast<float>(i) / static_cast<float>(segments);
        list->PrimWriteVtx(ImVec2(mid.x + std::cos(t) * radius, mid.y + std::sin(t) * radius), uv, outer);
    }
    for (int i = 0; i < segments; ++i) {
        list->PrimWriteIdx(base);
        list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
        list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % segments));
    }
    list->AddCircle(mid, radius - 0.5f, outer, segments, 1.0f);  // ImGui's feathered rim (the fan has none)
}

/// Fine, Caution, Danger (ownhud::Shade): green, yellow, orange, red.
inline ImU32 ShadeColour(int shade) {
    switch (shade) {
        case 0: return IM_COL32(113, 207, 69, 255);
        case 1: return IM_COL32(232, 198, 46, 255);
        case 2: return IM_COL32(242, 138, 34, 255);
        default: return IM_COL32(226, 65, 44, 255);
    }
}

}  // namespace rmre5::hudfinish
