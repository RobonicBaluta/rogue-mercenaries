#include "name_look_draw.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "icons.h"
#include "imgui_internal.h"
#include "look_pictures.h"
#include "overlay.h"

namespace rmre5::namelook {
namespace {

ImU32 Fade(ImU32 c, float alpha) {
    const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5f) << IM_COL32_A_SHIFT);
}

// The slab's point at `u` (0 its left edge, 1 its right) on its top (or bottom) edge.
ImVec2 Top(ImVec2 a, ImVec2 b, float slant, float u) { return {a.x + slant + u * (b.x - a.x - slant), a.y}; }
ImVec2 Bottom(ImVec2 a, ImVec2 b, float slant, float u) { return {a.x + u * (b.x - a.x - slant), b.y}; }

// A four-cornered shape with a colour at each corner (top left, top right, bottom right, bottom left).
void Quad(ImDrawList* d, ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, ImU32 c0, ImU32 c1, ImU32 c2, ImU32 c3) {
    const ImVec2 uv = d->_Data->TexUvWhitePixel;
    d->PrimReserve(6, 4);
    const auto base = static_cast<ImDrawIdx>(d->_VtxCurrentIdx);
    d->PrimWriteIdx(base);
    d->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
    d->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    d->PrimWriteIdx(base);
    d->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
    d->PrimWriteIdx(static_cast<ImDrawIdx>(base + 3));
    d->PrimWriteVtx(p0, uv, c0);
    d->PrimWriteVtx(p1, uv, c1);
    d->PrimWriteVtx(p2, uv, c2);
    d->PrimWriteVtx(p3, uv, c3);
}

}  // namespace

ImU32 Rgb(std::uint32_t rgb, float alpha) {
    const auto a = static_cast<ImU32>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
    return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, a);
}

// A banner: the picture across the slab (cut to cover it), darker to the left where the name sits. False: no picture.
bool DrawBanner(ImDrawList* d, ImVec2 a, ImVec2 b, const Look& look, float slant, float alpha) {
    IDirect3DDevice9* device = overlay::FrameDevice();
    lookpictures::Picture pic;
    if (device == nullptr || look.banner.empty() || !lookpictures::Get(device, look.banner, pic)) return false;
    const float w = b.x - a.x, h = b.y - a.y;
    const lookpictures::Picture cut = lookpictures::Cover(pic, w / h);
    const auto uv = [&](ImVec2 p) {
        return ImVec2(cut.u0 + (cut.u1 - cut.u0) * (p.x - a.x) / w, cut.v0 + (cut.v1 - cut.v0) * (p.y - a.y) / h);
    };
    const ImVec2 p0 = Top(a, b, slant, 0), p1 = Top(a, b, slant, 1), p2 = Bottom(a, b, slant, 1), p3 = Bottom(a, b, slant, 0);
    d->AddImageQuad(static_cast<ImTextureID>(cut.texture), p0, p1, p2, p3, uv(p0), uv(p1), uv(p2), uv(p3), Fade(IM_COL32(255, 255, 255, 255), alpha));
    // The name's side darker (the words stay readable on any picture), fading out by its middle.
    const ImU32 dark = Fade(IM_COL32(12, 8, 5, 190), alpha), clear = IM_COL32(12, 8, 5, 0);
    Quad(d, Top(a, b, slant, 0), Top(a, b, slant, 0.65f), Bottom(a, b, slant, 0.65f), Bottom(a, b, slant, 0), dark, clear, clear, dark);
    return true;
}

void DrawPlate(ImDrawList* d, ImVec2 a, ImVec2 b, const Look& look, float slant, double t, float alpha) {
    if (!look.plate || look.colors.empty() || b.x - a.x < 4.0f || b.y - a.y < 2.0f) return;
    slant = std::min(slant, (b.x - a.x) * 0.25f);
    const std::vector<std::uint32_t>& c = look.colors;
    if (!look.banner.empty() && DrawBanner(d, a, b, look, slant, alpha)) {
        // the banner's picture (its line and shine below)
    } else if (look.stripes && c.size() >= 2) {
        // The second colour under 45-degree bands of the first (Kijuju Heat's hazard stripes), kept inside the slab.
        Quad(d, Top(a, b, slant, 0), Top(a, b, slant, 1), Bottom(a, b, slant, 1), Bottom(a, b, slant, 0), Rgb(c[1], alpha), Rgb(c[1], alpha),
             Rgb(c[1], alpha), Rgb(c[1], alpha));
        const float h = b.y - a.y, step = std::max(10.0f, h * 0.9f);
        d->PushClipRect(ImVec2(a.x + slant * 0.5f, a.y), ImVec2(b.x - slant * 0.5f, b.y), true);
        for (float x = a.x - h; x < b.x + h; x += step) {
            d->AddQuadFilled(ImVec2(x, b.y), ImVec2(x + h, a.y), ImVec2(x + h + step * 0.5f, a.y), ImVec2(x + step * 0.5f, b.y), Rgb(c[0], alpha * 0.9f));
        }
        d->PopClipRect();
    } else if (c.size() == 1) {
        Quad(d, Top(a, b, slant, 0), Top(a, b, slant, 1), Bottom(a, b, slant, 1), Bottom(a, b, slant, 0), Rgb(c[0], alpha), Rgb(c[0], alpha),
             Rgb(c[0], alpha), Rgb(c[0], alpha));
    } else {
        // A gradient through its colours, left to right.
        const float parts = static_cast<float>(c.size() - 1);
        for (std::size_t i = 0; i + 1 < c.size(); ++i) {
            const float u0 = static_cast<float>(i) / parts, u1 = static_cast<float>(i + 1) / parts;
            const ImU32 l = Rgb(c[i], alpha), r = Rgb(c[i + 1], alpha);
            Quad(d, Top(a, b, slant, u0), Top(a, b, slant, u1), Bottom(a, b, slant, u1), Bottom(a, b, slant, u0), l, r, r, l);
        }
    }
    if (look.line != 0) {
        // Its lower edge: a thin line in its colour along the slab's foot.
        const float lh = std::max(1.5f, (b.y - a.y) * 0.07f), lean = slant * lh / (b.y - a.y);
        const ImU32 line = Rgb(look.line, alpha);
        Quad(d, ImVec2(a.x + lean, b.y - lh), ImVec2(b.x - slant + lean, b.y - lh), ImVec2(b.x - slant, b.y), ImVec2(a.x, b.y), line, line, line, line);
    }
    if (look.shine) {
        // A highlight sweeping left to right every 2.4 seconds (then a pause), soft at its edges.
        const float phase = static_cast<float>(std::fmod(t, 2.4) / 2.4) * 1.6f - 0.3f;
        const float w = 0.14f;
        const float u0 = std::clamp(phase - w, 0.0f, 1.0f), um = std::clamp(phase, 0.0f, 1.0f), u1 = std::clamp(phase + w, 0.0f, 1.0f);
        const ImU32 clear = IM_COL32(255, 255, 255, 0), bright = Fade(IM_COL32(255, 250, 225, 120), alpha);
        if (um > u0) Quad(d, Top(a, b, slant, u0), Top(a, b, slant, um), Bottom(a, b, slant, um), Bottom(a, b, slant, u0), clear, bright, bright, clear);
        if (u1 > um) Quad(d, Top(a, b, slant, um), Top(a, b, slant, u1), Bottom(a, b, slant, u1), Bottom(a, b, slant, um), bright, clear, clear, bright);
    }
}

float DrawName(ImDrawList* d, ImFont* font, float px, ImVec2 pos, const std::string& name, const Look& look, ImU32 plain, double t,
               float alpha) {
    if (font == nullptr || name.empty()) return 0.0f;
    const float width = font->CalcTextSizeA(px, FLT_MAX, 0.0f, name.c_str()).x;
    ImU32 color = plain;
    if (look.colour) {
        // Its glow: the name in the glow's colour around it, breathing slowly.
        const float breathe = 0.45f + 0.15f * static_cast<float>(std::sin(t * 2.2));
        const float o = std::max(1.0f, px * 0.06f);
        const ImU32 glow = Rgb(look.glow, alpha * breathe);
        for (const ImVec2 off : {ImVec2(-o, 0), ImVec2(o, 0), ImVec2(0, -o), ImVec2(0, o)})
            d->AddText(font, px, ImVec2(pos.x + off.x, pos.y + off.y), glow, name.c_str());
        color = Rgb(look.color, alpha);
    } else if (look.plate && look.ink != 0) {
        color = Rgb(look.ink, alpha);
    } else {
        d->AddText(font, px, ImVec2(pos.x + 1.0f, pos.y + 1.0f), Fade(IM_COL32(0, 0, 0, 170), alpha), name.c_str());
        color = Fade(plain, alpha);
    }
    d->AddText(font, px, pos, color, name.c_str());
    return width;
}

bool DrawBadge(ImDrawList* d, ImVec2 pos, float px, const Look& look, double t, float alpha) {
    if (look.badge.empty() || px < 2.0f) return false;
    IDirect3DDevice9* device = overlay::FrameDevice();
    lookpictures::Picture pic;
    if (device != nullptr && !look.emblem.empty() && lookpictures::Get(device, look.emblem, pic)) {
        // An emblem: the picture in a frame of its metal (a platinum one gleams).
        const float edge = std::max(1.5f, px * 0.09f);
        float a = alpha;
        if (look.badgeShine) a *= 0.85f + 0.15f * static_cast<float>(std::sin(t * 3.0));
        const ImU32 metal = look.badgeTint != 0 ? Rgb(look.badgeTint, a) : Fade(IM_COL32(226, 178, 58, 255), a);
        const float round = px * 0.18f;
        d->AddRectFilled(pos, ImVec2(pos.x + px, pos.y + px), metal, round);
        const lookpictures::Picture cut = lookpictures::Cover(pic, 1.0f);
        const ImVec2 in0(pos.x + edge, pos.y + edge), in1(pos.x + px - edge, pos.y + px - edge);
        d->AddRectFilled(in0, in1, Fade(IM_COL32(12, 8, 5, 255), alpha), round * 0.6f);
        d->AddImageRounded(static_cast<ImTextureID>(cut.texture), in0, in1, ImVec2(cut.u0, cut.v0), ImVec2(cut.u1, cut.v1),
                           Fade(IM_COL32(255, 255, 255, 255), alpha), round * 0.6f);
        d->AddRect(pos, ImVec2(pos.x + px, pos.y + px), Fade(IM_COL32(255, 250, 225, 110), a), round, 0, 1.0f);
        return true;
    }
    const auto tex = device ? icons::Texture(device, look.badge) : 0;
    if (!tex) return false;
    float a = alpha;
    if (look.badgeShine) a *= 0.8f + 0.2f * static_cast<float>(std::sin(t * 3.0));
    d->AddImage(static_cast<ImTextureID>(tex), pos, ImVec2(pos.x + px, pos.y + px), ImVec2(0, 0), ImVec2(1, 1),
                look.badgeTint != 0 ? Rgb(look.badgeTint, a) : Fade(IM_COL32(255, 255, 255, 255), a));
    return true;
}

float DrawMetal(ImDrawList* d, ImFont* font, ImVec2 pos, float px, const Look& look, float alpha) {
    if (look.metal.size() < 3 || font == nullptr || look.metalName.empty()) return 0.0f;
    const float text = px * 0.62f, pad = px * 0.42f, slant = px * 0.28f;
    const float w = font->CalcTextSizeA(text, FLT_MAX, 0.0f, look.metalName.c_str()).x + pad * 2.0f + slant;
    const ImVec2 a = pos, b{pos.x + w, pos.y + px};
    // Dark at its edges, light in its middle: a metal's sheen.
    const ImU32 dark = Rgb(look.metal[0], alpha), mid = Rgb(look.metal[1], alpha), light = Rgb(look.metal[2], alpha);
    Quad(d, Top(a, b, slant, 0.0f), Top(a, b, slant, 0.5f), Bottom(a, b, slant, 0.5f), Bottom(a, b, slant, 0.0f), mid, light, light, mid);
    Quad(d, Top(a, b, slant, 0.5f), Top(a, b, slant, 1.0f), Bottom(a, b, slant, 1.0f), Bottom(a, b, slant, 0.5f), light, mid, mid, light);
    d->AddQuad(Top(a, b, slant, 0.0f), Top(a, b, slant, 1.0f), Bottom(a, b, slant, 1.0f), Bottom(a, b, slant, 0.0f), dark, 1.0f);
    d->AddText(font, text, ImVec2(a.x + pad + slant * 0.5f, a.y + (px - text) * 0.5f), dark, look.metalName.c_str());
    return w;
}

float PlateWidth(ImFont* font, float px, float h, const std::string& name, const Look& look, bool title) {
    if (font == nullptr) return 0.0f;
    const bool under = title && !look.title.empty() && h >= px * 1.6f;
    const float slant = std::min(h * 0.45f, 14.0f);
    const float titlePx = px * 0.62f;
    float need = slant + px * 0.5f + font->CalcTextSizeA(px, FLT_MAX, 0.0f, name.c_str()).x + px * 0.6f;
    if (!look.badge.empty()) need += px * 1.15f;
    if (!look.metal.empty()) need += px * 0.4f + font->CalcTextSizeA(px * 0.62f, FLT_MAX, 0.0f, look.metalName.c_str()).x + px;
    if (title && !look.title.empty()) {
        const float tw = font->CalcTextSizeA(titlePx, FLT_MAX, 0.0f, look.title.c_str()).x;
        need = under ? std::max(need, slant + px * 0.5f + tw + px * 0.6f) : need + px * 0.5f + tw;
    }
    return need;
}

float DrawLine(ImDrawList* d, ImFont* font, ImVec2 a, ImVec2 b, float px, const std::string& name, const Look& look, ImU32 plain,
               double t, bool title, float alpha, float plateTo) {
    if (font == nullptr) return a.x;
    const float h = b.y - a.y;
    const bool under = title && !look.title.empty() && h >= px * 1.6f;
    const float slant = std::min(h * 0.45f, 14.0f);
    if (look.plate) {
        // A banner fills the line (its picture is the point), a plate only what it carries (and no wider than the box); either
        // on to `plateTo` when it is asked to carry more.
        float right = look.banner.empty() ? std::min(b.x, a.x + PlateWidth(font, px, h, name, look, title)) : b.x;
        if (plateTo > 0.0f && plateTo > right) right = plateTo;
        DrawPlate(d, a, ImVec2(right, b.y), look, slant, t, alpha);
    }
    float x = a.x + (look.plate ? slant * 0.5f + px * 0.35f : 0.0f);
    const float nameTop = under ? a.y + (h - px - px * 0.62f) * 0.5f : a.y + (h - px) * 0.5f;
    if (DrawBadge(d, ImVec2(x, nameTop + px * 0.02f), px * 0.96f, look, t, alpha)) x += px * 1.15f;
    d->PushClipRect(a, b, true);
    x += DrawName(d, font, px, ImVec2(x, nameTop), name, look, plain, t, alpha);
    if (!look.metal.empty()) {
        x += px * 0.4f;
        x += DrawMetal(d, font, ImVec2(x, nameTop + px * 0.12f), px * 0.8f, look, alpha);
    }
    if (title && !look.title.empty()) {
        const float titlePx = px * 0.62f;
        // An achievement's title in its metal; a season one in dust gold (on a plate with an ink: that ink).
        const ImU32 dust = look.titleInk != 0                ? Rgb(look.titleInk, alpha)
                           : look.plate && look.ink != 0 ? Rgb(look.ink, alpha * 0.85f)
                                                         : Fade(IM_COL32(233, 193, 112, 255), alpha);
        if (under) {
            const float tx = a.x + (look.plate ? slant * 0.5f + px * 0.35f : 0.0f) + (look.badge.empty() ? 0.0f : px * 1.15f);
            d->AddText(font, titlePx, ImVec2(tx, nameTop + px + px * 0.02f), dust, look.title.c_str());
            // A title longer than the name above it: what comes after (the boards' tags) goes past it, not over it.
            x = std::max(x, tx + font->CalcTextSizeA(titlePx, FLT_MAX, 0.0f, look.title.c_str()).x);
        } else {
            x += px * 0.5f;
            d->AddText(font, titlePx, ImVec2(x, nameTop + (px - titlePx) * 0.6f), dust, look.title.c_str());
            x += font->CalcTextSizeA(titlePx, FLT_MAX, 0.0f, look.title.c_str()).x;
        }
    }
    d->PopClipRect();
    return x;
}

}  // namespace rmre5::namelook
