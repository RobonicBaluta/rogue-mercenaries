#include "ui_glyphs.h"

#include <algorithm>
#include <cfloat>

#include "overlay.h"

namespace rmre5::glyphs {
namespace {

using prompts::Glyph;

struct Face {
    ImU32 fill, letter;
    const char* text;
};

// The Xbox colours, darkened so the white letters read (A green, B red, X blue; Y yellow with a dark letter).
bool FaceOf(Glyph g, Face& out) {
    switch (g) {
        case Glyph::A: out = {IM_COL32(46, 125, 50, 255), IM_COL32(255, 255, 255, 255), "A"}; return true;
        case Glyph::B: out = {IM_COL32(198, 40, 40, 255), IM_COL32(255, 255, 255, 255), "B"}; return true;
        case Glyph::X: out = {IM_COL32(30, 91, 184, 255), IM_COL32(255, 255, 255, 255), "X"}; return true;
        case Glyph::Y: out = {IM_COL32(242, 194, 48, 255), IM_COL32(27, 27, 25, 255), "Y"}; return true;
        default: return false;
    }
}

ImFont* LetterFont(float size) {
    ImFont* font = overlay::GlyphFont(size);
    return font ? font : ImGui::GetFont();
}

void Centred(ImDrawList* list, ImFont* font, float size, ImVec2 centre, ImU32 colour, const char* text) {
    const ImVec2 s = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
    list->AddText(font, size, ImVec2(centre.x - s.x * 0.5f, centre.y - s.y * 0.5f), colour, text);
}

}  // namespace

float Width(Glyph glyph, float size) {
    switch (glyph) {
        case Glyph::None: return 0.0f;
        case Glyph::LB:
        case Glyph::RB: return size * 1.45f;
        default: return size;
    }
}

void Draw(ImDrawList* list, ImVec2 at, float size, Glyph glyph) {
    const ImVec2 centre(at.x + Width(glyph, size) * 0.5f, at.y + size * 0.5f);
    Face face{};
    if (FaceOf(glyph, face)) {
        const float r = size * 0.5f;
        list->AddCircleFilled(centre, r, IM_COL32(0, 0, 0, 140), 28);           // its rim
        list->AddCircleFilled(centre, r - size * 0.06f, face.fill, 28);
        list->AddCircleFilled(ImVec2(centre.x, centre.y + size * 0.06f), r - size * 0.12f, IM_COL32(0, 0, 0, 40), 28);
        list->AddCircleFilled(centre, r - size * 0.13f, face.fill, 28);
        Centred(list, LetterFont(size * 0.62f), size * 0.62f, ImVec2(centre.x, centre.y + size * 0.01f), face.letter, face.text);
        return;
    }
    if (glyph == Glyph::LB || glyph == Glyph::RB) {
        const ImVec2 a(at.x, at.y + size * 0.1f), b(at.x + Width(glyph, size), at.y + size * 0.9f);
        list->AddRectFilled(a, b, IM_COL32(52, 55, 47, 255), size * 0.28f, ImDrawFlags_RoundCornersTop);
        list->AddRectFilled(ImVec2(a.x, (a.y + b.y) * 0.5f), b, IM_COL32(52, 55, 47, 255), size * 0.12f, ImDrawFlags_RoundCornersBottom);
        list->AddRect(a, b, IM_COL32(112, 116, 106, 255), size * 0.25f, 0, std::max(1.0f, size * 0.05f));
        Centred(list, LetterFont(size * 0.44f), size * 0.44f, centre, IM_COL32(244, 238, 219, 255), glyph == Glyph::LB ? "LB" : "RB");
        return;
    }
    if (glyph == Glyph::DPad || glyph == Glyph::DPadUpDown || glyph == Glyph::DPadLeftRight) {
        // The cross, its arms dark, the ones that move here lit gold.
        const float arm = size * 0.3f, half = size * 0.5f;
        const ImU32 body = IM_COL32(52, 55, 47, 255), edge = IM_COL32(112, 116, 106, 255), lit = IM_COL32(239, 198, 126, 255);
        list->AddRectFilled(ImVec2(centre.x - arm * 0.5f, centre.y - half), ImVec2(centre.x + arm * 0.5f, centre.y + half), body, size * 0.06f);
        list->AddRectFilled(ImVec2(centre.x - half, centre.y - arm * 0.5f), ImVec2(centre.x + half, centre.y + arm * 0.5f), body, size * 0.06f);
        list->AddRect(ImVec2(centre.x - arm * 0.5f, centre.y - half), ImVec2(centre.x + arm * 0.5f, centre.y + half), edge, size * 0.06f);
        list->AddRect(ImVec2(centre.x - half, centre.y - arm * 0.5f), ImVec2(centre.x + half, centre.y + arm * 0.5f), edge, size * 0.06f);
        const float t = size * 0.11f;
        const bool vertical = glyph != Glyph::DPadLeftRight, horizontal = glyph != Glyph::DPadUpDown;
        if (vertical) {
            list->AddTriangleFilled(ImVec2(centre.x, centre.y - half + t * 0.6f), ImVec2(centre.x - t, centre.y - half + t * 1.9f),
                                    ImVec2(centre.x + t, centre.y - half + t * 1.9f), lit);
            list->AddTriangleFilled(ImVec2(centre.x, centre.y + half - t * 0.6f), ImVec2(centre.x + t, centre.y + half - t * 1.9f),
                                    ImVec2(centre.x - t, centre.y + half - t * 1.9f), lit);
        }
        if (horizontal) {
            list->AddTriangleFilled(ImVec2(centre.x - half + t * 0.6f, centre.y), ImVec2(centre.x - half + t * 1.9f, centre.y + t),
                                    ImVec2(centre.x - half + t * 1.9f, centre.y - t), lit);
            list->AddTriangleFilled(ImVec2(centre.x + half - t * 0.6f, centre.y), ImVec2(centre.x + half - t * 1.9f, centre.y - t),
                                    ImVec2(centre.x + half - t * 1.9f, centre.y + t), lit);
        }
    }
}

float DrawRow(ImDrawList* list, ImFont* font, float size, float left, float right, float centreY,
              const std::vector<prompts::Prompt>& row, ImU32 textColour, bool fromLeft) {
    if (row.empty() || !font) return 0.0f;
    const float glyph = size * 1.15f, inner = size * 0.32f, between = size * 1.1f;
    // Measure first, then draw from the left edge of the whole row.
    float total = 0.0f;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto& p = row[i];
        float w = Width(p.glyph, glyph);
        if (p.second != Glyph::None) w += inner * 0.6f + Width(p.second, glyph);
        if (!p.label.empty()) w += inner + font->CalcTextSizeA(size, FLT_MAX, 0.0f, p.label.c_str()).x;
        total += w + (i + 1 < row.size() ? between : 0.0f);
    }
    float x = fromLeft ? left : std::max(left, right - total);
    for (const auto& p : row) {
        const float top = centreY - glyph * 0.5f;
        Draw(list, ImVec2(x, top), glyph, p.glyph);
        x += Width(p.glyph, glyph);
        if (p.second != Glyph::None) {
            x += inner * 0.6f;
            Draw(list, ImVec2(x, top), glyph, p.second);
            x += Width(p.second, glyph);
        }
        if (!p.label.empty()) {
            x += inner;
            const ImVec2 s = font->CalcTextSizeA(size, FLT_MAX, 0.0f, p.label.c_str());
            list->AddText(font, size, ImVec2(x, centreY - s.y * 0.5f), textColour, p.label.c_str());
            x += s.x;
        }
        x += between;
    }
    return total;
}

}  // namespace rmre5::glyphs
