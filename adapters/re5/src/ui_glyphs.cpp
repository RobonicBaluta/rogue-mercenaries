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
        case Glyph::None:
        case Glyph::Key: return 0.0f;  // KeyWidth, by its text
        case Glyph::LB:
        case Glyph::RB:
        case Glyph::LT:
        case Glyph::RT: return size * 1.45f;
        case Glyph::Arrows: return size * 1.5f;
        default: return size;
    }
}

float KeyWidth(const std::string& text, float size) {
    if (text.empty()) return 0.0f;
    const float letters = size * 0.5f;
    const float w = LetterFont(letters)->CalcTextSizeA(letters, FLT_MAX, 0.0f, text.c_str()).x;
    return std::max(size, w + size * 0.5f);
}

void DrawKey(ImDrawList* list, ImVec2 at, float size, const std::string& text) {
    if (text.empty()) return;
    const float w = KeyWidth(text, size), round = size * 0.18f, edge = std::max(1.0f, size * 0.05f);
    const ImVec2 a(at.x, at.y + size * 0.04f), b(at.x + w, at.y + size * 0.96f);
    // The cap: its side darker under its face, the face, its edge.
    list->AddRectFilled(a, b, IM_COL32(24, 25, 21, 255), round);
    list->AddRectFilled(a, ImVec2(b.x, b.y - size * 0.1f), IM_COL32(228, 223, 205, 255), round);
    list->AddRect(a, b, IM_COL32(20, 20, 18, 255), round, 0, edge);
    Centred(list, LetterFont(size * 0.5f), size * 0.5f, ImVec2((a.x + b.x) * 0.5f, (a.y + b.y - size * 0.1f) * 0.5f),
            IM_COL32(27, 27, 25, 255), text.c_str());
}

void Draw(ImDrawList* list, ImVec2 at, float size, Glyph glyph) {
    const ImVec2 centre(at.x + Width(glyph, size) * 0.5f, at.y + size * 0.5f);
    if (glyph == Glyph::Arrows || glyph == Glyph::ArrowsUpDown) {
        // The arrow keys: up over left, down and right (up over down for a list), each a small cap with its arrow.
        const bool all = glyph == Glyph::Arrows;
        const float cap = size * 0.48f, gap = size * 0.04f;
        const auto key = [&](float x, float y, int dir) {
            const ImVec2 a(x, y), b(x + cap, y + cap);
            list->AddRectFilled(a, b, IM_COL32(228, 223, 205, 255), cap * 0.2f);
            list->AddRect(a, b, IM_COL32(20, 20, 18, 255), cap * 0.2f, 0, std::max(1.0f, size * 0.04f));
            const ImVec2 c((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
            const float t = cap * 0.22f;
            const ImU32 ink = IM_COL32(27, 27, 25, 255);
            if (dir == 0) list->AddTriangleFilled(ImVec2(c.x, c.y - t), ImVec2(c.x - t, c.y + t * 0.7f), ImVec2(c.x + t, c.y + t * 0.7f), ink);
            if (dir == 1) list->AddTriangleFilled(ImVec2(c.x, c.y + t), ImVec2(c.x + t, c.y - t * 0.7f), ImVec2(c.x - t, c.y - t * 0.7f), ink);
            if (dir == 2) list->AddTriangleFilled(ImVec2(c.x - t, c.y), ImVec2(c.x + t * 0.7f, c.y + t), ImVec2(c.x + t * 0.7f, c.y - t), ink);
            if (dir == 3) list->AddTriangleFilled(ImVec2(c.x + t, c.y), ImVec2(c.x - t * 0.7f, c.y - t), ImVec2(c.x - t * 0.7f, c.y + t), ink);
        };
        const float top = at.y + size * 0.02f, bottom = top + cap + gap;
        if (all) {
            const float left = at.x + (Width(glyph, size) - cap * 3.0f - gap * 2.0f) * 0.5f;
            key(left + cap + gap, top, 0);
            key(left, bottom, 2);
            key(left + cap + gap, bottom, 1);
            key(left + (cap + gap) * 2.0f, bottom, 3);
        } else {
            const float left = centre.x - cap * 0.5f;
            key(left, top, 0);
            key(left, bottom, 1);
        }
        return;
    }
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
    if (glyph == Glyph::LT || glyph == Glyph::RT) {
        // A trigger: taller than a bumper, its top rounded deep, its name on it.
        const ImVec2 a(at.x + size * 0.08f, at.y), b(at.x + Width(glyph, size) - size * 0.08f, at.y + size);
        const ImU32 body = IM_COL32(52, 55, 47, 255);
        list->AddRectFilled(a, b, body, size * 0.42f, ImDrawFlags_RoundCornersTop);
        list->AddRectFilled(ImVec2(a.x, (a.y + b.y) * 0.5f), b, body, size * 0.1f, ImDrawFlags_RoundCornersBottom);
        list->AddRect(a, b, IM_COL32(112, 116, 106, 255), size * 0.36f, 0, std::max(1.0f, size * 0.05f));
        Centred(list, LetterFont(size * 0.44f), size * 0.44f, ImVec2(centre.x, centre.y + size * 0.06f), IM_COL32(244, 238, 219, 255),
                glyph == Glyph::LT ? "LT" : "RT");
        return;
    }
    if (glyph == Glyph::L3 || glyph == Glyph::R3) {
        // A stick pressed in: its round cap with the grip's ring, L or R on it, a small press mark under.
        const float r = size * 0.5f;
        list->AddCircleFilled(centre, r, IM_COL32(0, 0, 0, 140), 28);
        list->AddCircleFilled(centre, r - size * 0.06f, IM_COL32(52, 55, 47, 255), 28);
        list->AddCircle(centre, r - size * 0.17f, IM_COL32(112, 116, 106, 255), 28, std::max(1.0f, size * 0.05f));
        Centred(list, LetterFont(size * 0.42f), size * 0.42f, ImVec2(centre.x, centre.y - size * 0.03f), IM_COL32(244, 238, 219, 255),
                glyph == Glyph::L3 ? "L3" : "R3");
        return;
    }
    if (glyph == Glyph::Start) {
        // The Menu (START) button: a small dark round button with its three lines.
        const float r = size * 0.5f;
        list->AddCircleFilled(centre, r, IM_COL32(0, 0, 0, 140), 28);
        list->AddCircleFilled(centre, r - size * 0.06f, IM_COL32(52, 55, 47, 255), 28);
        const ImU32 ink = IM_COL32(244, 238, 219, 255);
        const float w = size * 0.17f, line = std::max(1.0f, size * 0.065f);
        for (int i = -1; i <= 1; ++i) {
            const float y = centre.y + static_cast<float>(i) * size * 0.11f;
            list->AddLine(ImVec2(centre.x - w, y), ImVec2(centre.x + w, y), ink, line);
        }
        return;
    }
    if (glyph == Glyph::View) {
        // The View button: a small dark round button with its two overlapping windows.
        const float r = size * 0.5f;
        list->AddCircleFilled(centre, r, IM_COL32(0, 0, 0, 140), 28);
        list->AddCircleFilled(centre, r - size * 0.06f, IM_COL32(52, 55, 47, 255), 28);
        const ImU32 ink = IM_COL32(244, 238, 219, 255);
        const float w = size * 0.3f, h = size * 0.22f, off = size * 0.09f, line = std::max(1.0f, size * 0.06f);
        const ImVec2 back(centre.x - w * 0.5f + off, centre.y - h * 0.5f - off);
        list->AddRect(back, ImVec2(back.x + w, back.y + h), ink, size * 0.03f, 0, line);
        const ImVec2 front(centre.x - w * 0.5f - off * 0.5f, centre.y - h * 0.5f + off * 0.6f);
        list->AddRectFilled(front, ImVec2(front.x + w, front.y + h), IM_COL32(52, 55, 47, 255), size * 0.03f);
        list->AddRect(front, ImVec2(front.x + w, front.y + h), ink, size * 0.03f, 0, line);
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
    // A keycap's width is its text's; a glyph's its own.
    const auto width = [glyph](Glyph g, const std::string& key) { return g == Glyph::Key ? KeyWidth(key, glyph) : Width(g, glyph); };
    const auto draw = [list, glyph](Glyph g, const std::string& key, float x, float top) {
        if (g == Glyph::Key) DrawKey(list, ImVec2(x, top), glyph, key);
        else Draw(list, ImVec2(x, top), glyph, g);
    };
    float total = 0.0f;
    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto& p = row[i];
        float w = width(p.glyph, p.key);
        if (p.second != Glyph::None) w += inner * 0.6f + width(p.second, p.key2);
        if (!p.label.empty()) w += inner + font->CalcTextSizeA(size, FLT_MAX, 0.0f, p.label.c_str()).x;
        total += w + (i + 1 < row.size() ? between : 0.0f);
    }
    float x = fromLeft ? left : std::max(left, right - total);
    for (const auto& p : row) {
        const float top = centreY - glyph * 0.5f;
        draw(p.glyph, p.key, x, top);
        x += width(p.glyph, p.key);
        if (p.second != Glyph::None) {
            x += inner * 0.6f;
            draw(p.second, p.key2, x, top);
            x += width(p.second, p.key2);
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
