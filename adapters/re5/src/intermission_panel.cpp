#include "intermission_panel.h"

#include "board_layout.h"
#include "browse_layout.h"
#include "gun_looks.h"
#include "gun_stock_read.h"
#include "icons.h"
#include "imgui.h"
#include "aim_draw.h"
#include "intermission_layout.h"
#include "intermission_view.h"
#include "lobby_layout.h"
#include "lobby_nav.h"
#include "match_ui.h"
#include "music_layout.h"
#include "music_player.h"
#include "name_look_draw.h"
#include "overlay.h"
#include "portraits.h"
#include "rm/achievements.h"
#include "rm/albums.h"
#include "rm/economy.h"
#include "rm/leaderboard.h"
#include "run_map_layout.h"
#include "shop_layout.h"
#include "stage_clear.h"
#include "ui_glyphs.h"
#include "ui_prompts.h"
#include "vote_draw.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

namespace rmre5::matchui {
namespace {
using intermissionlayout::Layout;
using intermissionlayout::Rect;
using prompts::Glyph;
using prompts::Prompt;

// Kijuju Heat, the user's pick on the Menu Style Board (2026-11-29, https://claude.ai/artifact/JTLw2t2aJka66xhdCzbHbm):
// sun-baked umber panels, rust lines, a sun-orange accent and dust gold, slanted slabs, hazard stripes, Anton titles.
constexpr ImU32 kPaper = IM_COL32(251, 238, 221, 255);  // text
constexpr ImU32 kGold = IM_COL32(240, 138, 36, 255);    // the accent: titles, the cursor's slab
constexpr ImU32 kDust = IM_COL32(233, 193, 112, 255);   // the second accent: Naira, prices, levels
constexpr ImU32 kMuted = IM_COL32(201, 167, 138, 255);
constexpr ImU32 kRule = IM_COL32(106, 68, 48, 230);
constexpr ImU32 kGreen = IM_COL32(166, 212, 111, 255);
constexpr ImU32 kShort = IM_COL32(242, 140, 110, 255);
constexpr ImU32 kInk = IM_COL32(29, 15, 2, 255);        // text on the accent
constexpr ImU32 kPanel = IM_COL32(28, 18, 11, 248);
constexpr ImU32 kRow = IM_COL32(39, 25, 16, 236);
constexpr ImU32 kRowLine = IM_COL32(79, 51, 36, 230);
constexpr ImU32 kCell = IM_COL32(20, 13, 8, 255);
constexpr ImU32 kBox = IM_COL32(39, 25, 16, 240);
constexpr float kPanelSlant = 30.0f;  // the panel's slant, in 1280x720 units; rows', tiles' and chips' below
constexpr float kRowSlant = 14.0f;
constexpr float kTileSlant = 10.0f;
constexpr float kChipSlant = 8.0f;
// Split screen's vote on one map: each player's colour (player 1 the accent of the single screen's cursor, player 2 blue).
constexpr ImU32 kSeatColour[4] = {IM_COL32(240, 138, 36, 255), IM_COL32(110, 186, 255, 255),
                                IM_COL32(122, 224, 152, 255), IM_COL32(237, 158, 232, 255)};
// A map's tier colours (1..3; 0 a boss's).
constexpr ImU32 kTier[4] = {IM_COL32(226, 65, 44, 255), IM_COL32(201, 167, 138, 255), IM_COL32(233, 193, 112, 255),
                            IM_COL32(226, 65, 44, 255)};
// A Nightmare boss's (the Boss Alternative workshop): a deep crimson, apart from the bosses' rust.
constexpr ImU32 kNightmare = IM_COL32(196, 28, 58, 255);

ImU32 Fade(ImU32 c, float alpha) {
    const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * alpha;
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(a, 0.0f, 255.0f)) << IM_COL32_A_SHIFT);
}

// The vertices from `start` (screen pixels): scaled by sx and sy about (cx, cy), turned by `angle` radians, moved by (dx, dy),
// their alpha times `alpha`: a glyph's pop, flip, rock and fade (the "?" stops' motion, 2026-12-02).
void TransformVertices(ImDrawList* d, int start, ImVec2 c, float sx, float sy, float angle, float dx, float dy, float alpha) {
    const float cs = std::cos(angle), sn = std::sin(angle);
    for (int i = start; i < d->VtxBuffer.Size; ++i) {
        ImDrawVert& v = d->VtxBuffer[i];
        const float x = (v.pos.x - c.x) * sx, y = (v.pos.y - c.y) * sy;
        v.pos.x = c.x + x * cs - y * sn + dx;
        v.pos.y = c.y + x * sn + y * cs + dy;
        if (alpha < 1.0f) {
            const float a = static_cast<float>((v.col >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
            v.col = (v.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
        }
    }
}

struct Canvas {
    ImDrawList* draw;
    float scale, x, y;
    ImVec2 At(float u, float v) const { return {x + scale * u, y + scale * v}; }
    ImFont* Font(float size) const {
        ImFont* font = overlay::MenuFont(size * scale);
        return font ? font : ImGui::GetFont();
    }
    void Fill(Rect r, ImU32 color) const { draw->AddRectFilled(At(r.left, r.top), At(r.right, r.bottom), color); }
    // Kijuju Heat's slab: `r` leaning right by `slant` (its top edge starts `slant` in, its bottom ends `slant` short).
    void Slab(Rect r, ImU32 color, float slant) const {
        slant = std::min(slant, r.Width() * 0.25f);
        draw->AddQuadFilled(At(r.left + slant, r.top), At(r.right, r.top), At(r.right - slant, r.bottom), At(r.left, r.bottom), color);
    }
    void SlabFrame(Rect r, ImU32 color, float slant, float thickness = 1.0f) const {
        slant = std::min(slant, r.Width() * 0.25f);
        draw->AddQuad(At(r.left + slant, r.top), At(r.right, r.top), At(r.right - slant, r.bottom), At(r.left, r.bottom), color,
                      thickness * scale);
    }
    // A slab whose colour runs from `left` at its left end to `right` at its right end.
    void SlabShade(Rect r, ImU32 left, ImU32 right, float slant) const {
        slant = std::min(slant, r.Width() * 0.25f);
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        draw->PrimReserve(6, 4);
        const auto base = static_cast<ImDrawIdx>(draw->_VtxCurrentIdx);
        draw->PrimWriteVtx(At(r.left + slant, r.top), uv, left);
        draw->PrimWriteVtx(At(r.right, r.top), uv, right);
        draw->PrimWriteVtx(At(r.right - slant, r.bottom), uv, right);
        draw->PrimWriteVtx(At(r.left, r.bottom), uv, left);
        for (const int i : {0, 1, 2, 0, 2, 3}) draw->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
    }
    // A strip `wide` along a slab's left end, leaning with it (the earned card's metal band).
    void SlabEdge(Rect r, ImU32 color, float slant, float wide) const {
        slant = std::min(slant, r.Width() * 0.25f);
        draw->AddQuadFilled(At(r.left + slant, r.top), At(r.left + slant + wide, r.top), At(r.left + wide, r.bottom), At(r.left, r.bottom),
                            color);
    }
    // Hazard stripes across `r` (the accent and the panel's umber at 45 degrees), clipped to it.
    void Stripes(Rect r, ImU32 color) const {
        draw->PushClipRect(At(r.left, r.top), At(r.right, r.bottom), true);
        const float h = r.Height(), step = 24.0f;
        for (float sx = r.left - h; sx < r.right + h; sx += step) {
            draw->AddQuadFilled(At(sx, r.bottom), At(sx + h, r.top), At(sx + h + step * 0.5f, r.top), At(sx + step * 0.5f, r.bottom), color);
        }
        draw->PopClipRect();
    }
    ImFont* Display(float size) const {
        ImFont* font = overlay::DisplayFont(size * scale);
        return font ? font : Font(size);
    }
    // A title in the display face (Anton), shortened with "..." when too long.
    void Title(const std::string& text, Rect r, float size, ImU32 color) const {
        if (text.empty() || r.Width() < 1.0f) return;
        ImFont* font = Display(size);
        std::string shown = text;
        const auto width = [&](const std::string& t) { return font->CalcTextSizeA(size, FLT_MAX, 0, t.c_str()).x; };
        while (shown.size() > 1 && width(shown) > r.Width()) {
            shown.pop_back();
            while (!shown.empty() && shown.back() == ' ') shown.pop_back();
            if (width(shown + "...") <= r.Width()) {
                shown += "...";
                break;
            }
        }
        draw->AddText(font, size * scale, At(r.left, (r.top + r.bottom - size) * 0.5f), color, shown.c_str());
    }
    void Frame(Rect r, ImU32 color, float thickness = 1.0f) const {
        draw->AddRect(At(r.left, r.top), At(r.right, r.bottom), color, 0, 0, thickness * scale);
    }
    float Width(const std::string& text, float size) const {
        return Font(size)->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
    }
    // A list row keeps its trailing price or count visible. The detail pane has room
    // for the selected item's full name when the row needs an ellipsis.
    void Line(const std::string& text, Rect r, float size, ImU32 color, bool rightAlign = false) const {
        if (text.empty() || r.Width() < 1.0f) return;
        ImFont* font = Font(size);
        float width = Width(text, size);
        const char* begin = text.c_str();
        const char* end = nullptr;
        std::string shortened;
        if (width > r.Width()) {
            const float budget = r.Width() - Width("...", size);
            if (budget <= 0.0f) return;
            font->CalcTextSizeA(size, budget, 0, begin, nullptr, &end);
            shortened.assign(begin, end);
            shortened += "...";
            width = Width(shortened, size);
            begin = shortened.c_str();
        }
        const float left = rightAlign ? r.right - width : r.left;
        draw->AddText(font, size * scale, At(left, (r.top + r.bottom - size) * 0.5f), color, begin);
    }
    // One line centred in `r` (shortened with "..." when too long).
    void Centred(const std::string& text, Rect r, float size, ImU32 color) const {
        if (text.empty()) return;
        const float width = std::min(Width(text, size), r.Width());
        const float left = (r.left + r.right - width) * 0.5f;
        Line(text, {left, r.top, left + width + 0.5f, r.bottom}, size, color);
    }
    // At most `lines` lines centred in `r`, wrapped at its width (the last one shortened).
    void CentredLines(const std::string& raw, Rect r, float size, ImU32 color, int lines) const {
        ImFont* font = Font(size);
        const std::string text = intermissionlayout::Reflow(raw);  // help wraps to its box, not where it was broken by hand
        const char* p = text.c_str();
        const char* end = p + text.size();
        std::vector<std::string> out;
        while (p < end && static_cast<int>(out.size()) < lines) {
            const char* wrap = font->CalcWordWrapPositionA(size / font->FontSize, p, end, r.Width());
            if (wrap == p) wrap = p + 1;
            if (static_cast<int>(out.size()) == lines - 1) wrap = end;
            std::string line(p, wrap);
            while (!line.empty() && line.back() == ' ') line.pop_back();
            out.push_back(line);
            p = wrap;
            while (p < end && *p == ' ') ++p;
        }
        const float total = size * static_cast<float>(out.size());
        float top = (r.top + r.bottom - total) * 0.5f;
        for (const auto& line : out) {
            Centred(line, {r.left, top, r.right, top + size}, size, color);
            top += size;
        }
    }
    float WrappedHeight(const std::string& text, float size, float width) const {
        return Font(size)->CalcTextSizeA(size, FLT_MAX, width, intermissionlayout::Reflow(text).c_str()).y;
    }
    // A paragraph wrapped to `r` (its hand-placed breaks inside sentences undone: intermissionlayout::Reflow).
    void Block(const std::string& raw, Rect r, float size, ImU32 color, float scroll = 0.0f) const {
        if (raw.empty() || r.Height() <= 0 || r.Width() <= 0) return;
        const std::string text = intermissionlayout::Reflow(raw);
        const ImVec2 a = At(r.left, r.top), b = At(r.right, r.bottom);
        const ImVec4 clip(a.x, a.y, b.x, b.y);
        draw->AddText(Font(size), size * scale, At(r.left, r.top - scroll), color, text.c_str(), nullptr, r.Width() * scale, &clip);
    }
    bool Icon(const std::string& name, float left, float top, float size, ImU32 tint) const {
        if (name.empty()) return false;
        auto* device = overlay::FrameDevice();
        auto tex = device ? icons::Texture(device, name) : 0;
        if (!tex && device && name.ends_with("_case")) {
            static const std::string box = "box";
            tex = icons::Texture(device, box);  // older icon packs still have the shop's generic box
        }
        if (!tex) return false;
        draw->AddImage(static_cast<ImTextureID>(tex), At(left, top), At(left + size, top + size), {0, 0}, {1, 1}, tint);
        return true;
    }
    // An item's own picture (the game's, from its item sheet; a named gun's own first, while its mod is found) in a square;
    // false when it has none (its icon then). The pictures are drawn as the game draws them: a little larger than their
    // square's middle, no tint but the fade.
    bool ItemPicture(std::uint32_t item, const std::string& named, float left, float top, float size,
                     ImU32 tint = IM_COL32(255, 255, 255, 255)) const {
        gunlooks::MenuPicture p;
        if (named.empty() || !gunlooks::MenuPictureOfNamed(overlay::FrameDevice(), named, p)) {
            if (item == 0 || !gunlooks::MenuPictureOf(overlay::FrameDevice(), item, p)) return false;
        }
        draw->AddImage(static_cast<ImTextureID>(p.texture), At(left, top), At(left + size, top + size), {p.u0, p.v0}, {p.u1, p.v1}, tint);
        return true;
    }
    // The row's picture if it is an item, else its icon.
    bool ItemOrIcon(const ViewRow& row, float left, float top, float size, ImU32 iconTint, ImU32 pictureTint = IM_COL32(255, 255, 255, 255)) const {
        if (ItemPicture(row.gameItem, row.namedGun, left, top, size, pictureTint)) return true;
        return Icon(row.icon, left, top, size, iconTint);
    }
    void Glyph(prompts::Glyph g, float left, float top, float size) const { glyphs::Draw(draw, At(left, top), size * scale, g); }
    // A name as the Season Shop dresses it (name_look_draw.h) in `r`, `size` high: its plate, badge, colour, metal and title
    // (under it when `r` is tall enough); a plain name with no look (`display`: in the titles' face). Its right edge.
    // `plateTo` (0 none): the plate reaches at least that far, so the tags drawn after the name sit on it.
    float Named(const std::string& name, const namelook::Look* look, Rect r, float size, ImU32 plain, bool title = true,
                bool display = false, float plateTo = 0.0f) const {
        if (look == nullptr || look->Plain()) {
            const float w = std::min((display ? Display(size)->CalcTextSizeA(size, FLT_MAX, 0, name.c_str()).x : Width(name, size)) + 2.0f, r.Width());
            if (display) Title(name, {r.left, r.top, r.left + w, r.bottom}, size, plain);
            else Line(name, {r.left, r.top, r.left + w, r.bottom}, size, plain);
            return r.left + w;
        }
        const float right = namelook::DrawLine(draw, display ? Display(size) : Font(size), At(r.left, r.top), At(r.right, r.bottom), size * scale,
                                               name, *look, plain, ImGui::GetTime(), title, 1.0f, plateTo > 0.0f ? At(plateTo, 0).x : 0.0f);
        return (right - x) / scale;
    }
    // How wide Named's plate is for what it carries in `r` (0: no plate).
    float PlateWidth(const std::string& name, const namelook::Look* look, Rect r, float size, bool title = true, bool display = false) const {
        if (look == nullptr || look->Plain() || !look->plate) return 0.0f;
        return namelook::PlateWidth(display ? Display(size) : Font(size), size * scale, r.Height() * scale, name, *look, title) / scale;
    }
    // A screen's button ("X", "RB", "A") as its player sees it now: the pad's glyph or the keyboard's key (the mouse's
    // Click for A). Its width; 0 for none. `right`: `left` is the button's right edge.
    // The width Button would draw `name` at (0: none), without drawing it.
    float ButtonWidth(const View& v, const std::string& name, float size) const {
        if (v.input == prompts::Input::Pad) {
            const prompts::Glyph g = prompts::ButtonGlyph(name, v.confirmIsB);
            return g == prompts::Glyph::None ? 0.0f : glyphs::Width(g, size);
        }
        const std::string cap = prompts::KeyCap(name, v.input, v.confirmKey, v.backKey);
        return cap.empty() ? 0.0f : glyphs::KeyWidth(cap, size * scale) / scale;
    }
    float Button(const View& v, const std::string& name, float left, float top, float size, bool right = false) const {
        if (v.input == prompts::Input::Pad) {
            const prompts::Glyph g = prompts::ButtonGlyph(name, v.confirmIsB);
            if (g == prompts::Glyph::None) return 0.0f;
            const float w = glyphs::Width(g, size);
            glyphs::Draw(draw, At(right ? left - w : left, top), size * scale, g);
            return w;
        }
        const std::string cap = prompts::KeyCap(name, v.input, v.confirmKey, v.backKey);
        if (cap.empty()) return 0.0f;
        const float w = glyphs::KeyWidth(cap, size * scale) / scale;
        glyphs::DrawKey(draw, At(right ? left - w : left, top), size * scale, cap);
        return w;
    }
    // A row of button prompts in `r`, right-aligned (or from its left); its width.
    float Prompts(const std::vector<Prompt>& row, Rect r, float size, ImU32 color, bool fromLeft = false) const {
        return glyphs::DrawRow(draw, Font(size), size * scale, At(r.left, 0).x, At(r.right, 0).x, At(0, (r.top + r.bottom) * 0.5f).y,
                               row, color, fromLeft) / scale;
    }
    // A map's picture as it fills `r`: its texture and uv, cut to r's shape; false when it has none.
    struct StageCut {
        ImTextureID texture{};
        float u0 = 0, u1 = 1, v0 = 0, v1 = 1;
    };
    bool CutStage(int stage, Rect r, StageCut& cut) const {
        if (stage < 0 || r.Width() <= 0.0f || r.Height() <= 0.0f) return false;
        const auto p = portraits::Stage(overlay::FrameDevice(), stage);
        if (!p.texture) return false;
        // The picture is kStageAspect wide; a box of another shape takes its middle.
        const float want = r.Width() / r.Height();
        cut = {static_cast<ImTextureID>(p.texture), p.u0, p.u1, p.v0, p.v1};
        if (want < portraits::kStageAspect) {
            const float keep = want / portraits::kStageAspect, mid = (cut.u0 + cut.u1) * 0.5f, half = (cut.u1 - cut.u0) * keep * 0.5f;
            cut.u0 = mid - half;
            cut.u1 = mid + half;
        } else {
            const float keep = portraits::kStageAspect / want, mid = (cut.v0 + cut.v1) * 0.5f, half = (cut.v1 - cut.v0) * keep * 0.5f;
            cut.v0 = mid - half;
            cut.v1 = mid + half;
        }
        return true;
    }
    // A map's picture filling `r` (its uv cut to r's shape); false when it has none.
    bool Picture(int stage, Rect r, ImU32 tint) const {
        StageCut cut;
        if (!CutStage(stage, r, cut)) return false;
        draw->AddImage(cut.texture, At(r.left, r.top), At(r.right, r.bottom), {cut.u0, cut.v0}, {cut.u1, cut.v1}, tint);
        MapMaker(stage, r, static_cast<float>(tint >> IM_COL32_A_SHIFT & 0xFF) / 255.0f);
        return true;
    }
    // A fan-made map's maker in its picture's bottom right corner ("by Cixon64"; the Things I've Noticed page, 2026-12-16: "I'd
    // keep the maker's name beside each"). Not in one too small to read it in.
    void MapMaker(int stage, Rect r, float alpha = 1.0f) const {
        const std::string& by = portraits::MapCredit(stage);
        if (by.empty() || r.Height() < 26.0f || alpha <= 0.0f) return;
        const float size = std::clamp(r.Height() * 0.17f, 8.0f, 14.0f);
        const float w = std::min(Width(by, size) + 8.0f, r.Width());
        const Rect tag{r.right - w, r.bottom - size - 4.0f, r.right, r.bottom};
        Fill(tag, Fade(IM_COL32(20, 13, 8, 215), alpha));
        Line(by, {tag.left + 4.0f, tag.top, tag.right - 3.0f, tag.bottom}, size, Fade(kPaper, alpha));
    }
    // The part of a map's picture (as it fills `r`) right of the slanted edge from (xTop, r.top) to (xBottom, r.bottom):
    // the vote draw's second map. False when it has no picture.
    bool PictureRightOf(int stage, Rect r, float xTop, float xBottom, ImU32 tint) const {
        StageCut cut;
        if (!CutStage(stage, r, cut)) return false;
        xTop = std::clamp(xTop, r.left, r.right);
        xBottom = std::clamp(xBottom, r.left, r.right);
        if (xTop >= r.right && xBottom >= r.right) return true;  // all of it is left of the edge
        const auto u = [&](float x) { return cut.u0 + (cut.u1 - cut.u0) * (x - r.left) / r.Width(); };
        draw->AddImageQuad(cut.texture, At(xTop, r.top), At(r.right, r.top), At(r.right, r.bottom), At(xBottom, r.bottom),
                           {u(xTop), cut.v0}, {cut.u1, cut.v0}, {cut.u1, cut.v1}, {u(xBottom), cut.v1}, tint);
        return true;
    }
};

// A shop's money as its screen counts it: Naira between arenas, Credits in the menu's SHOP (View::credits); `caps` for the
// header beside the title ("1,080 CREDITS").
std::string MoneyText(const View& v, std::int64_t amount, bool caps = false) {
    if (!v.credits) return rm::NairaText(amount);
    std::string text = rm::CreditsText(amount);
    if (caps) {
        for (char& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    }
    return text;
}

ImU32 LabelColor(const ViewRow& row) {
    if (row.locked) return row.cell ? kMuted : kShort;
    const unsigned rgb = row.argb & 0xffffff;
    if (rgb == 0 || rgb == 0xffffff) return kPaper;
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

// An upgrade's or a refine's gun picture carries a small star in its top right corner (the Shop Upgrade workshop, 2026-12-07:
// "the gun's own picture with a small star in its corner"): `right` and `top` are the picture's corner, `side` its size.
template <typename Row>
void StarBadge(const Canvas& c, const Row& row, float right, float top, float side) {
    if (row.icon != "star" || !row.gameItem) return;
    const float s = std::clamp(side * 0.36f, 12.0f, 30.0f);
    c.Icon("star", right - s * 0.85f, top - s * 0.1f, s, IM_COL32(255, 255, 255, 255));
}

ImU32 FromArgb(std::uint32_t argb, ImU32 fallback);
ImU32 Mix2(ImU32 a, ImU32 b, float k);

// An ACHIEVEMENTS metal (ViewRow::metal: 1 bronze, 2 silver, 3 gold, 4 platinum): its face, or its light; the colours the
// earned card and the stage clear use (rm::achievements).
ImU32 MetalCol(int metal, bool light) {
    const auto m = static_cast<rm::achievements::Metal>(std::clamp(metal, 1, 4) - 1);
    const std::uint32_t rgb = light ? rm::achievements::MetalLight(m) : rm::achievements::MetalColour(m);
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

// An ACHIEVEMENTS row cast in its metal, its rarity (desk card achievements-2, the user 2026-12-11: "they all have the same
// color, I have majini killer III ... it doesn't clearly show it by rarity"): the metal's strip at the row's left end as on
// the earned card (dimmed until earned); earned, the row warmed by the metal from the left, stronger up the ladder, and
// framed in it, platinum's shine crossing it every few seconds. The cursor's row keeps the gold slab, with the strip.
void MetalSlab(const Canvas& c, const ViewRow& row, Rect box, bool lit) {
    const ImU32 face = MetalCol(row.metal, false);
    const float rank = static_cast<float>(std::clamp(row.metal, 1, 4));
    const bool cast = row.cast;
    if (cast && !lit) {
        c.SlabShade(box, Mix2(kRow, face, 0.16f + 0.05f * rank), kRow, kRowSlant);
        c.SlabFrame(box, face, kRowSlant, rank >= 3.0f ? 2.0f : 1.5f);
    }
    c.SlabEdge(box, cast ? face : Fade(face, 0.4f), kRowSlant, 7.0f);
    if (cast && row.metal >= 4) {
        // The shine: a slanted streak of light from left to right, 1.1 s of every 3.6 (each row its own moment).
        const double period = 3.6, sweep = 1.1;
        const double t = std::fmod(ImGui::GetTime() + static_cast<double>(row.index) * 0.45, period) / sweep;
        if (t < 1.0) {
            const float w = box.Width(), h = box.Height(), band = std::max(24.0f, w * 0.08f);
            const float x = box.left - band - h + static_cast<float>(t) * (w + band + h);
            c.draw->PushClipRect(c.At(box.left + kRowSlant, box.top), c.At(box.right - kRowSlant, box.bottom), true);
            c.draw->AddQuadFilled(c.At(x + h, box.top), c.At(x + h + band, box.top), c.At(x + band, box.bottom), c.At(x, box.bottom),
                                  IM_COL32(255, 255, 255, lit ? 60 : 44));
            c.draw->PopClipRect();
        }
    }
}

// An achievement's icon as a medal: earned, on a disc of its metal's dark ringed in the metal, the icon in the metal's
// light; not earned, the icon dark (row.tint) with no disc. `left`, `top` and `size`: the icon's square.
void Medal(const Canvas& c, const ViewRow& row, float left, float top, float size) {
    if (!row.cast || row.metal <= 0) {
        c.Icon(row.icon, left, top, size, FromArgb(row.tint, IM_COL32(255, 255, 255, 255)));
        return;
    }
    const ImU32 face = MetalCol(row.metal, false);
    const ImVec2 centre = c.At(left + size * 0.5f, top + size * 0.5f);
    c.draw->AddCircleFilled(centre, size * 0.62f * c.scale, Mix2(kCell, face, 0.35f));
    c.draw->AddCircle(centre, size * 0.62f * c.scale, face, 0, 2.0f * c.scale);
    const float in = size * 0.12f;
    c.Icon(row.icon, left + in, top + in, size - in * 2.0f, MetalCol(row.metal, true));
}

// CAREER's tiers (a character's five masteries) as small diamonds from `left`, centred on `cy`, each in its metal: filled
// when earned, an outline while not (ViewRow::pips).
void TierPips(const Canvas& c, const ViewRow& row, float left, float cy, float s, bool lit) {
    const float gap = s * 0.9f;
    float cx = left + s;
    for (const int pip : row.pips) {
        const int metal = pip < 0 ? -pip : pip;
        const ImU32 face = MetalCol(metal, false);
        const ImVec2 a = c.At(cx, cy - s), b = c.At(cx + s, cy), d = c.At(cx, cy + s), e = c.At(cx - s, cy);
        if (pip > 0) {
            c.draw->AddQuadFilled(a, b, d, e, face);
            c.draw->AddQuad(a, b, d, e, lit ? kInk : MetalCol(metal, true), 1.0f * c.scale);
        } else {
            c.draw->AddQuad(a, b, d, e, lit ? Fade(kInk, 0.45f) : Fade(face, 0.6f), 1.0f * c.scale);
        }
        cx += s * 2.0f + gap;
    }
}

// A card's colour by its metal number: 1..4 the metal's light, 0 `plain`, -1 the green.
ImU32 CardInk(int metal, ImU32 plain) {
    if (metal < 0) return kGreen;
    if (metal == 0) return plain;
    return MetalCol(metal, true);
}

// One line shrunk to fit `r` (to 78% of `size`), then shortened.
void FitLine(const Canvas& c, const std::string& text, Rect r, float size, ImU32 color, bool right = false) {
    if (text.empty()) return;
    float s = size;
    while (s > size * 0.78f && c.Width(text, s) > r.Width()) s -= 0.5f;
    c.Line(text, r, s, color, right);
}
// The same, centred in `r`.
void FitCentred(const Canvas& c, const std::string& text, Rect r, float size, ImU32 color) {
    if (text.empty()) return;
    float s = size;
    while (s > size * 0.78f && c.Width(text, s) > r.Width()) s -= 0.5f;
    c.Centred(text, r, s, color);
}

// A diamond of a metal centred on (cx, cy), `s` its half size: filled when earned, an outline while not.
void Diamond(const Canvas& c, float cx, float cy, float s, int metal, bool filled, bool lit) {
    const ImU32 face = MetalCol(std::max(1, metal), false);
    const ImVec2 a = c.At(cx, cy - s), b = c.At(cx + s, cy), d = c.At(cx, cy + s), e = c.At(cx - s, cy);
    if (filled) {
        c.draw->AddQuadFilled(a, b, d, e, face);
        c.draw->AddQuad(a, b, d, e, lit ? kInk : MetalCol(std::max(1, metal), true), 1.0f * c.scale);
    } else {
        c.draw->AddQuad(a, b, d, e, lit ? Fade(kInk, 0.45f) : Fade(face, 0.6f), 1.0f * c.scale);
    }
}

// A tick in `r` (a tier earned).
void Tick(const Canvas& c, Rect r, ImU32 color) {
    const ImVec2 pts[3] = {c.At(r.left, r.top + r.Height() * 0.55f), c.At(r.left + r.Width() * 0.38f, r.bottom),
                           c.At(r.right, r.top + r.Height() * 0.1f)};
    c.draw->AddPolyline(pts, 3, color, 0, 2.0f * c.scale);
}

// A medal in the square (left, top, side): Medal()'s disc of its metal fills it; one not earned keeps a faint ring.
void MedalIn(const Canvas& c, const ViewRow& row, float left, float top, float side) {
    const float size = side / 1.24f, in = (side - size) * 0.5f;
    if (!row.cast || row.metal <= 0) {
        const ImVec2 centre = c.At(left + side * 0.5f, top + side * 0.5f);
        c.draw->AddCircle(centre, side * 0.5f * c.scale, Fade(kRowLine, 0.9f), 0, 1.5f * c.scale);
    }
    Medal(c, row, left + in, top + in, size);
}

// The platinum shine: a slanted streak crossing `box` 1.1 s of every 3.6 (each tile its own moment).
void Shine(const Canvas& c, Rect box, float slant, int index, bool lit) {
    const double period = 3.6, sweep = 1.1;
    const double t = std::fmod(ImGui::GetTime() + static_cast<double>(index) * 0.45, period) / sweep;
    if (t >= 1.0) return;
    const float w = box.Width(), h = box.Height(), band = std::max(18.0f, w * 0.18f);
    const float x = box.left - band - h + static_cast<float>(t) * (w + band + h);
    c.draw->PushClipRect(c.At(box.left + slant, box.top), c.At(box.right - slant, box.bottom), true);
    c.draw->AddQuadFilled(c.At(x + h, box.top), c.At(x + h + band, box.top), c.At(x + band, box.bottom), c.At(x, box.bottom),
                          IM_COL32(255, 255, 255, lit ? 60 : 44));
    c.draw->PopClipRect();
}

// A gun for sale between arenas, online or not ("offer/weapon/..."): its numbers from the game's own tables (gun_stock.h; the
// Shop Rework's "the run's shop gets the same frame", 2026-12-12: data on its squares). Each PC reads its own game's tables,
// so nothing goes between them. Null for any other row, or without the tables.
const gunstock::Numbers* OfferGun(const ViewRow& row) {
    if (row.gameItem == 0 || row.key.rfind("offer/weapon/", 0) != 0) return nullptr;
    static std::map<std::uint32_t, std::optional<gunstock::Numbers>> known;  // none: a gun the tables say nothing of (a launcher)
    if (const auto it = known.find(row.gameItem); it != known.end()) return it->second ? &*it->second : nullptr;
    gunstock::Raw raw;
    if (!gunstock::ReadRaw(row.gameItem, raw)) return nullptr;
    const gunstock::Numbers n = gunstock::FromRaw(raw);
    auto& slot = known[row.gameItem];
    if (n.power > 0 || n.rounds > 0 || n.fire > 0.0f) slot = n;
    return slot ? &*slot : nullptr;
}
void GunBars(const Canvas& c, const std::array<float, 3>& bars, Rect r, bool lit);

// The shop's tile (Shop B): its icon over its name, an upgrade's levels, its price; a shortcut's button in its corner.
// A health bar (health_bar.h; the QoL Ideas workshop, 2026-12-14): the health now (green, gold under 60%, red under 30%), a
// heal's gain striped on top of it up to full, a hurt's share striped red at its end.
ImU32 HealthColour(float share) { return share < 0.3f ? kShort : share < 0.6f ? kGold : kGreen; }
void HealthBar(const Canvas& c, Rect bar, const healthbar::Change& h) {
    c.Fill(bar, IM_COL32(58, 42, 28, 255));
    const float w = bar.Width(), now = std::clamp(h.now, 0.0f, 1.0f), keep = std::clamp(now - h.hurt, 0.0f, 1.0f);
    c.Fill({bar.left, bar.top, bar.left + w * keep, bar.bottom}, HealthColour(now));
    if (h.hurt > 0.0f) {
        const Rect lost{bar.left + w * keep, bar.top, bar.left + w * now, bar.bottom};
        c.Fill(lost, IM_COL32(226, 65, 44, 120));
        c.Stripes(lost, IM_COL32(226, 65, 44, 255));
    }
    if (h.gain > 0.0f) {
        const Rect gain{bar.left + w * now, bar.top, bar.left + w * std::min(1.0f, now + h.gain), bar.bottom};
        c.Fill(gain, IM_COL32(166, 212, 111, 90));
        c.Stripes(gain, IM_COL32(166, 212, 111, 255));
    }
    c.Frame(bar, kRowLine);
}

// What the most health is worth against the usual 1,000, boxed ("x1.2"), as the fight's HUD has it (own_hud.h; the Custom UI
// workshop, 2026-12-20): its right end at `right` in `line`. The width it took, with the gap before it; 0 at the usual.
float HealthTag(const Canvas& c, int max, float right, Rect line, float size) {
    const std::string tag = max > 0 ? ownhud::MaxTag(max) : std::string();
    if (tag.empty()) return 0.0f;
    const float s = size * 0.72f, w = c.Width(tag, s) + s * 0.8f, h = s * 1.35f, top = (line.top + line.bottom - h) * 0.5f;
    const Rect box{right - w, top, right, top + h};
    c.Frame(box, kGold);
    c.Centred(tag, box, s, kGold);
    return w + size * 0.45f;
}

// "HEALTH 700 x0.7", "WITH PREDATOR 595 x0.6" (nativemenu::Item::healthRows) at `box`'s foot, each over a line as the ring's
// whole lap, then what the usual is; `box` ends above them. Where the words over them, `text` high, would not have their
// room left, the rows alone, closer together; nothing where even those would take more than half the box.
void HealthRows(const Canvas& c, Rect& box, const std::vector<healthbar::MaxRow>& rows, float size, float text) {
    if (rows.empty()) return;
    const float n = static_cast<float>(rows.size()), foot = size * 1.1f;
    float rowH = size * 1.3f + 8.0f, h = rowH * n + foot + 8.0f;
    const bool whole = h + 6.0f + text <= box.Height();
    if (!whole) {
        rowH = size * 1.3f;
        h = rowH * n + 8.0f;
        if (h > box.Height() * 0.55f) return;
    }
    float y = box.bottom - h;
    box.bottom = y - 6.0f;
    c.Fill({box.left, y, box.right, y + 1.0f}, kRule);
    y += 8.0f;
    for (const healthbar::MaxRow& row : rows) {
        const Rect line{box.left, y, box.right, y + size * 1.3f};
        const float tagW = HealthTag(c, row.max, line.right, line, size);
        const std::string points = ownhud::Points(row.max);
        const float w = c.Width(points, size) + 2.0f;
        c.Line(points, {line.left, line.top, line.right - tagW, line.bottom}, size, kPaper, true);
        FitLine(c, row.label, {line.left, line.top, line.right - tagW - w - 8.0f, line.bottom}, size * 0.8f, kDust);
        if (whole) c.Fill({line.left, line.bottom + 1.0f, line.right, line.bottom + 4.0f}, kGreen);
        y += rowH;
    }
    if (whole) c.Line(healthbar::UsualLine(), {box.left, y, box.right, y + foot}, size * 0.78f, kMuted);
}

void DrawTile(const Canvas& c, const Layout& layout, const View& v, const ViewRow& row, Rect box) {
    // A season tile's rarity (its border in its price's colour: the Season Shop Rework's quick pick) and a pinned goal's share
    // saved (a bar along its foot).
    std::uint32_t rarity = 0;
    float goal = -1.0f;
    if (v.season && row.index >= 0) {
        const auto i = static_cast<std::size_t>(row.index);
        if (i < v.season->rarity.size()) rarity = v.season->rarity[i];
        if (i < v.season->goals.size()) goal = v.season->goals[i];
    }
    const ImU32 rarityCol = rarity != 0 ? FromArgb(0xFF000000u | rarity, kRowLine) : kRowLine;
    c.Slab(box, row.selected ? kGold : kCell, kTileSlant);
    c.SlabFrame(box, row.selected ? kGold : rarityCol, kTileSlant, row.selected || rarity != 0 ? 2.0f : 1.0f);
    if (row.selected && rarity != 0) {
        // On the cursor's gold slab the rarity stays as an inner line.
        const Rect inner{box.left + 3.0f, box.top + 3.0f, box.right - 3.0f, box.bottom - 3.0f};
        c.SlabFrame(inner, rarityCol, kTileSlant - 2.0f, 2.0f);
    }
    const bool bought = row.detail == "BOUGHT";
    const ImU32 name = row.selected ? kInk : bought ? kMuted : row.locked ? kShort : LabelColor(row);
    const float h = box.Height(), pad = std::max(4.0f, h * 0.06f);
    const float icon = row.gameItem ? std::min(h * 0.42f, 62.0f) : std::min(h * 0.3f, 44.0f);
    // ACHIEVEMENTS' icons are cast in their metal, dark until earned (row.tint): on the cursor's gold slab a dark one keeps
    // its colour, so it still reads as not earned.
    // One that can't be had now dimmed (the Shop Rework's "dim what you can't afford", its price red as before).
    const bool dim = bought || (row.locked && v.panel == nativemenu::Panel::Shop && row.price >= 0 && !row.selected);
    const ImU32 iconTint = dim ? IM_COL32(255, 255, 255, 110) : row.tint ? FromArgb(row.tint, IM_COL32(255, 255, 255, 255)) : IM_COL32(255, 255, 255, 255);
    if (c.ItemOrIcon(row, (box.left + box.right - icon) * 0.5f, box.top + pad * (row.gameItem ? 0.8f : 1.4f), icon, iconTint,
                     dim ? IM_COL32(255, 255, 255, 110) : IM_COL32(255, 255, 255, 255)) &&
        row.gameItem)
        StarBadge(c, row, (box.left + box.right + icon) * 0.5f, box.top + pad * 0.8f, icon);
    if (!row.badge.empty()) {
        // A tile's tag ("NEW", "PINNED") in its top left corner, past the slant.
        const float size = std::max(9.0f, layout.detailSize * 0.56f);
        const float w = c.Width(row.badge, size) + 10.0f;
        const Rect chip{box.left + kTileSlant * 0.5f + 3.0f, box.top + 4.0f, box.left + kTileSlant * 0.5f + 3.0f + w, box.top + 6.0f + size};
        c.Fill(chip, row.badge == "NEW" ? kGold : row.badge == "GOAL" ? IM_COL32(255, 199, 77, 255) : kDust);
        c.Centred(row.badge, chip, size, kInk);
    }
    if (goal >= 0.0f) {
        // The goal's bar (olive on dark), inside the tile's foot clear of the slant.
        const float barH = std::max(4.0f, box.Height() * 0.035f);
        const Rect bar{box.left + kTileSlant + 2.0f, box.bottom - barH - 3.0f, box.right - 6.0f, box.bottom - 3.0f};
        c.Fill(bar, IM_COL32(58, 42, 28, 255));
        c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(goal, 0.0f, 1.0f), bar.bottom}, IM_COL32(166, 212, 111, 255));
        box.bottom = bar.top - 1.0f;
    }
    if (row.health.Shown()) {
        // The heal's square (the QoL Ideas workshop): the health now and what the heal adds, along its foot.
        const float barH = std::max(5.0f, box.Height() * 0.045f);
        const Rect bar{box.left + kTileSlant + 2.0f, box.bottom - barH - 3.0f, box.right - 6.0f, box.bottom - 3.0f};
        HealthBar(c, bar, row.health);
        box.bottom = bar.top - 1.0f;
    }
    const float nameSize = std::max(12.0f, layout.rowSize * 0.68f), small = std::max(11.0f, layout.detailSize * 0.68f);
    const float nameTop = box.top + pad * 1.6f + icon;
    const float priceSize = layout.detailSize * 0.8f;
    const float priceTop = box.bottom - pad - priceSize;
    const gunstock::Numbers* gun = v.shop ? nullptr : OfferGun(row);
    // A split screen's small heal square has no room for YOU 744 / 1,200 under its name: its bar and the panel say it.
    const bool level = !row.level.empty() && !(row.health.Shown() && priceTop - small - 1.0f - nameTop < nameSize);
    const float levelTop = !level && gun == nullptr ? priceTop : priceTop - small - 1.0f;
    c.CentredLines(row.label, {box.left + pad, nameTop, box.right - pad, levelTop}, nameSize, name, 2);
    if (gun != nullptr) {
        // A gun's three bars (damage, rounds, fire rate) over its price, as the main menu SHOP's squares have them.
        const float w = std::min(box.Width() * 0.5f, 70.0f);
        GunBars(c, gunstock::Bars(*gun), {(box.left + box.right - w) * 0.5f, levelTop + 1.0f, (box.left + box.right + w) * 0.5f, priceTop - 1.0f},
                row.selected);
    }
    if (level) c.Centred(row.level, {box.left + pad, levelTop, box.right - pad, levelTop + small}, small, row.selected ? kInk : kGreen);
    const ImU32 price = row.selected ? kInk : bought ? kMuted : row.locked ? kShort : kDust;
    c.Centred(row.detail, {box.left + pad, priceTop, box.right - pad, box.bottom - pad}, priceSize, price);
    if (!row.button.empty()) {
        const float size = std::min(22.0f, h * 0.17f);
        c.Button(v, row.button, box.right - 4.0f, box.top + 4.0f, size, true);
    }
}

bool DrawBust(const Canvas& c, int portrait, Rect r, ImU32 tint);

void DrawRow(const Canvas& c, const Layout& layout, const View& v, const ViewRow& row, Rect box) {
    if (row.cell && v.panel == nativemenu::Panel::Shop) {
        DrawTile(c, layout, v, row, box);
        return;
    }
    const float slant = row.cell ? kTileSlant : kRowSlant;
    const Rect whole = box;
    // Every row the player's (View::takeAll): each framed in the accent, none filled as the one chosen; the cursor's frame
    // only thicker, for its details.
    const bool owned = v.takeAll && !row.cell;
    const bool lit = row.selected && !owned;
    // An ACHIEVEMENTS row: its metal, its tier's pips, NEW or PINNED (achievements_menus.h).
    const bool achievement = !row.cell && (row.metal > 0 || !row.pips.empty());
    c.Slab(box, lit ? kGold : row.cell ? kCell : kRow, slant);
    c.SlabFrame(box, lit || owned ? kGold : kRowLine, slant, owned && row.selected ? 3.0f : 1.0f);
    if (achievement && row.metal > 0) MetalSlab(c, row, box, lit);
    if (row.held > 0.0f) {
        // A row chosen by holding A (hold_press.h): its bar fills along the row's foot.
        const float from = box.left + slant * 0.5f + 6.0f, to = box.right - slant * 0.5f - 6.0f;
        c.Fill({from, box.bottom - 7.0f, to, box.bottom - 3.0f}, lit ? IM_COL32(29, 15, 2, 70) : kRule);
        c.Fill({from, box.bottom - 7.0f, from + (to - from) * std::clamp(row.held, 0.0f, 1.0f), box.bottom - 3.0f}, lit ? kInk : kGold);
    }
    // The cursor's row is the accent's slab, its words dark on it.
    const ImU32 color = lit ? kInk : LabelColor(row);
    const float inset = (row.cell ? 10.0f : 13.0f) + slant * 0.5f;
    box.left += inset;
    box.right -= inset;
    if (row.cell) {
        // The icon and text have their own space. Long item names can wrap
        // without squeezing the icon or moving it away from the cell center.
        const float iconSize = row.gameItem ? std::min(48.0f, box.Height() - 6.0f) : 32.0f;
        if (c.ItemOrIcon(row, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize, color))
            box.left += iconSize + 9.0f;
        const float detailHeight = row.detail.empty() ? 0.0f : layout.detailSize + 3.0f;
        const float lines = box.Height() - detailHeight >= layout.rowSize * 2.0f + 4.0f ? 2.0f : 1.0f;
        const float nameHeight = std::min(layout.rowSize * lines, c.WrappedHeight(row.label, layout.rowSize, box.Width()));
        const float y = box.top + (box.Height() - nameHeight - detailHeight) * 0.5f;
        c.Block(row.label, {box.left, y, box.right, y + nameHeight}, layout.rowSize, color);
        if (!row.detail.empty()) {
            c.Line(row.detail, {box.left, y + nameHeight + 2.0f, box.right, y + nameHeight + detailHeight}, layout.detailSize,
                   row.selected ? kInk : kDust);
        }
        return;
    }
    const float iconSize = std::min(box.Height() - 8.0f, layout.rowSize + 1.0f);
    // A map's row: its panorama as a strip (2026-11-29, the user: "add icon for each map instead of the text only").
    // A map with no picture yet keeps its icon.
    const auto stage = row.stage >= 0 ? portraits::Stage(overlay::FrameDevice(), row.stage) : portraits::StagePicture{};
    const bool reward = v.panel == nativemenu::Panel::Reward;
    if (stage.texture) {
        const float height = box.Height() - 6.0f, width = height * portraits::kStageAspect;
        const float top = (box.top + box.bottom - height) * 0.5f;
        c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(box.left, top), c.At(box.left + width, top + height),
                         {stage.u0, stage.v0}, {stage.u1, stage.v1},
                         row.locked ? IM_COL32(150, 150, 150, 255) : IM_COL32(255, 255, 255, 255));
        box.left += width + 11.0f;
    } else if (reward && (!row.icon.empty() || row.gameItem)) {
        // Reward A refined: the icon in its own tile.
        const float tile = box.Height() - 8.0f, top = (box.top + box.bottom - tile) * 0.5f;
        c.Fill({box.left, top, box.left + tile, top + tile}, kCell);
        c.Frame({box.left, top, box.left + tile, top + tile}, kRowLine);
        const bool face = row.key.rfind("give/", 0) == 0 && row.portrait >= 0 &&
            DrawBust(c, row.portrait, {box.left + 1.0f, top + 1.0f, box.left + tile - 1.0f, top + tile - 1.0f}, IM_COL32(255, 255, 255, 255));
        if (!face) {
            if (!c.ItemPicture(row.gameItem, row.namedGun, box.left + 1.0f, top + 1.0f, tile - 2.0f))
                c.Icon(row.icon, box.left + tile * 0.15f, top + tile * 0.15f, tile * 0.7f, IM_COL32(255, 255, 255, 255));
            else
                StarBadge(c, row, box.left + tile, top, tile);
        }
        box.left += tile + 12.0f;
    } else if (achievement && row.metal > 0 && !row.icon.empty()) {
        Medal(c, row, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize);
        box.left += iconSize + 9.0f;
    } else if (c.ItemOrIcon(row, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize, color)) {
        box.left += iconSize + 9.0f;
    }
    // A shortcut's button at the row's end.
    if (!row.button.empty()) {
        const float size = std::min(26.0f, box.Height() * 0.55f);
        const float w = c.Button(v, row.button, box.right, (box.top + box.bottom - size) * 0.5f, size, true);
        if (w > 0.0f) box.right -= w + 10.0f;
    }
    if (!row.value.empty()) {
        // A value row (value_rows.h, the user's pick of 2026-12-09): "◀ LARGE ▶" at the row's end, the arrow that goes
        // nowhere dimmed; where a click finds the arrows (intermissionlayout::MakeValueArrows).
        const auto arrows = intermissionlayout::MakeValueArrows(whole, layout.detailSize);
        const ImU32 on = lit ? kInk : kGold, off = lit ? IM_COL32(29, 15, 2, 80) : kRule;
        const float half = layout.detailSize * 0.36f, deep = layout.detailSize * 0.42f;
        const float mid = (whole.top + whole.bottom) * 0.5f;
        const float lx = (arrows.left.left + arrows.left.right) * 0.5f;
        c.draw->AddTriangleFilled(c.At(lx - deep * 0.5f, mid), c.At(lx + deep * 0.5f, mid - half), c.At(lx + deep * 0.5f, mid + half),
                                  row.valueAtStart ? off : on);
        const float rx = (arrows.right.left + (whole.right - 20.0f)) * 0.5f;
        c.draw->AddTriangleFilled(c.At(rx + deep * 0.5f, mid), c.At(rx - deep * 0.5f, mid - half), c.At(rx - deep * 0.5f, mid + half),
                                  row.valueAtEnd ? off : on);
        const float room = arrows.value.Width() - 4.0f, wide = c.Width(row.value, layout.detailSize);
        const float size = wide > room && wide > 0.0f ? layout.detailSize * room / wide : layout.detailSize;
        c.Centred(row.value, arrows.value, size, lit ? kInk : kPaper);
        box.right = std::min(box.right, arrows.left.left - 10.0f);
    }
    if (!row.detail.empty()) {
        if (reward) {
            // The rarity as a framed chip in its colour.
            const float size = layout.detailSize * 0.72f, w = c.Width(row.detail, size) + 16.0f, hgt = size + 8.0f;
            const Rect chip{box.right - w, (box.top + box.bottom - hgt) * 0.5f, box.right, (box.top + box.bottom + hgt) * 0.5f};
            c.Frame(chip, color);
            c.Centred(row.detail, chip, size, color);
            box.right -= w + 12.0f;
        } else {
            // At most half the row, or what a short label leaves (the main menu's PERKS row and its three perks: the Easier perk
            // picking quick pick "IRON GRIP · AMMO BELT · FIELD MEDIC").
            const float room = std::max(box.Width() * 0.48f, box.Width() - c.Width(row.label, layout.rowSize) - 28.0f);
            const float detailWidth = std::min(c.Width(row.detail, layout.detailSize) + 1.0f, room);
            c.Line(row.detail, {box.right - detailWidth, box.top, box.right, box.bottom}, layout.detailSize, color, true);
            box.right -= detailWidth + 12.0f;
        }
    }
    if ((achievement || (v.panel == nativemenu::Panel::Menu && !row.cell && !v.shop && !v.achievements)) && !row.badge.empty()) {
        // An achievement's tag ("NEW", "PINNED") before its count; a menu row's NEW before its detail (the main menu's DAILY
        // RUN from midnight until it is opened: the QoL Ideas workshop).
        const float size = std::max(10.0f, layout.detailSize * 0.6f), w = c.Width(row.badge, size) + 12.0f, hgt = size + 6.0f;
        const Rect chip{box.right - w, (box.top + box.bottom - hgt) * 0.5f, box.right, (box.top + box.bottom + hgt) * 0.5f};
        c.Fill(chip, lit ? kInk : row.badge == "NEW" ? kGold : kDust);
        c.Centred(row.badge, chip, size, lit ? kGold : kInk);
        box.right -= w + 10.0f;
    }
    if (!row.level.empty() && box.Height() >= layout.rowSize + layout.detailSize * 0.7f) {
        // A second small line under the name (a reward's kind; an achievement's metal or tier, in that metal: its light once
        // earned, dimmed before; CAREER's five tiers after it as pips).
        const float small = layout.detailSize * 0.66f, top = (box.top + box.bottom - layout.rowSize - small - 2.0f) * 0.5f;
        c.Line(row.label, {box.left, top, box.right, top + layout.rowSize}, layout.rowSize, color);
        const ImU32 levelColour = !achievement || row.metal <= 0 ? (lit && achievement ? kInk : kMuted)
                                  : lit                          ? kInk
                                  : row.cast                     ? MetalCol(row.metal, true)
                                                                 : Fade(Mix2(kMuted, MetalCol(row.metal, false), 0.6f), 0.9f);
        const Rect levelBox{box.left, top + layout.rowSize + 2.0f, box.right, top + layout.rowSize + 2.0f + small};
        c.Line(row.level, levelBox, small, levelColour);
        if (achievement && !row.pips.empty()) {
            const float s = std::max(3.0f, small * 0.3f);
            const float from = box.left + std::min(c.Width(row.level, small) + 10.0f, box.Width() * 0.6f);
            TierPips(c, row, from, (levelBox.top + levelBox.bottom) * 0.5f, s, lit);
        }
        return;
    }
    c.Line(row.label, box, layout.rowSize, color);
}

// ---- an upgrade's and a refine's lines (the user's Shop Upgrade workshop, 2026-12-07: "weapon upgrades should tell you what
// statistics upgadre you get so basically now -> after"; nativemenu::StatSection) ----

// "+8%" -> "+16%" at k: the first number of each, from one to the other, written as `after` writes it; text without a number
// turns at the end.
ImU32 Mix2(ImU32 a, ImU32 b, float k) {
    const auto channel = [&](unsigned shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::clamp(x + (y - x) * k, 0.0f, 255.0f)) << shift;
    };
    return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | channel(IM_COL32_A_SHIFT);
}

std::string LerpStat(const std::string& now, const std::string& after, float k) {
    if (k >= 1.0f) return after;
    const auto number = [](const std::string& s, std::size_t& at, std::size_t& len, int& decimals) {
        for (std::size_t i = 0; i < s.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(s[i]))) continue;
            std::size_t from = i, to = i;
            if (from > 0 && (s[from - 1] == '-' || s[from - 1] == '+')) --from;
            while (to < s.size() && (std::isdigit(static_cast<unsigned char>(s[to])) || s[to] == '.')) ++to;
            const std::size_t dot = s.find('.', i);
            decimals = dot != std::string::npos && dot < to ? static_cast<int>(to - dot - 1) : 0;
            at = from;
            len = to - from;
            return true;
        }
        return false;
    };
    std::size_t na = 0, nl = 0, aa = 0, al = 0;
    int nd = 0, ad = 0;
    if (!number(now, na, nl, nd) || !number(after, aa, al, ad)) return k < 1.0f ? now : after;
    const double a = std::atof(now.substr(na, nl).c_str()), b = std::atof(after.substr(aa, al).c_str());
    const double v = a + (b - a) * k;
    char buf[32];
    std::snprintf(buf, sizeof(buf), after[aa] == '+' && v >= 0.0 ? "+%.*f" : "%.*f", ad, v);
    return after.substr(0, aa) + buf + after.substr(aa + al);
}

// An arrow pointing right, `w` wide, in the middle of `r`'s height.
void StatArrow(const Canvas& c, float left, float w, float top, float bottom, ImU32 colour) {
    const float y = (top + bottom) * 0.5f, head = std::min(w * 0.45f, (bottom - top) * 0.35f);
    c.draw->AddLine(c.At(left, y), c.At(left + w - head * 0.6f, y), colour, std::max(1.0f, 1.6f * c.scale));
    c.draw->AddTriangleFilled(c.At(left + w - head, y - head * 0.7f), c.At(left + w, y), c.At(left + w - head, y + head * 0.7f), colour);
}

ImU32 Argb(std::uint32_t argb, ImU32 fallback) {
    if (argb == 0) return fallback;
    return IM_COL32((argb >> 16) & 255, (argb >> 8) & 255, argb & 255, 255);
}

float SectionsHeight(const Canvas& c, const std::vector<nativemenu::StatSection>& sections, float size, float width) {
    float h = 0.0f;
    for (std::size_t i = 0; i < sections.size(); ++i) {
        const auto& s = sections[i];
        if (i > 0) h += size * 0.45f;
        if (!s.title.empty()) h += size * 0.72f + 7.0f;
        h += static_cast<float>(s.rows.size()) * size * 1.28f;
        if (!s.text.empty()) h += c.WrappedHeight(s.text, size * 0.9f, width);
    }
    return h;
}

// The rows in `box`: a title in small capitals over a rule, each row its label left and now -> after right (after green); a
// secret row "? ? ?" and its hint. `done`: the item is bought, its rows show after alone; `tick` (0..1, -1 none) while they tick
// over to it.
void DrawSections(const Canvas& c, Rect box, const std::vector<nativemenu::StatSection>& sections, float size, bool done, float tick) {
    float h = SectionsHeight(c, sections, size, box.Width());
    if (h > box.Height() && h > 0.0f) {
        size *= std::max(0.7f, box.Height() / h);  // a long refine: smaller rows before any is cut
        h = SectionsHeight(c, sections, size, box.Width());
    }
    c.draw->PushClipRect(c.At(box.left, box.top), c.At(box.right, box.bottom), true);
    float y = box.top;
    const float label = size * 0.8f, value = size;
    const ImU32 flash = tick >= 0.0f && tick < 1.0f ? Mix2(kGreen, kPaper, 0.5f * std::sin(tick * 3.14159f)) : kGreen;
    for (std::size_t i = 0; i < sections.size(); ++i) {
        const auto& s = sections[i];
        if (i > 0) y += size * 0.45f;
        if (!s.title.empty()) {
            c.Line(s.title, {box.left, y, box.right, y + size * 0.72f}, size * 0.62f, kGold);
            c.Fill({box.left, y + size * 0.72f + 2.0f, box.right, y + size * 0.72f + 3.0f}, kRule);
            y += size * 0.72f + 7.0f;
        }
        for (const nativemenu::StatRow& r : s.rows) {
            const Rect row{box.left, y, box.right, y + size * 1.28f};
            y = row.bottom;
            if (r.secret) {
                // "? ? ?" and what reveals it.
                const float w = c.Width(r.now, value) + 1.0f;
                c.Line(r.now, {row.left, row.top, row.left + w, row.bottom}, value, kGold);
                c.Line(r.after, {row.left + w + 12.0f, row.top, row.right, row.bottom}, label, kMuted, true);
                continue;
            }
            const ImU32 nowColour = Argb(r.nowArgb, kPaper), afterColour = Argb(r.afterArgb, kGreen);
            if (r.after.empty()) {
                // One value: a label and it, or it alone across the row.
                if (r.label.empty()) {
                    c.Line(r.now, row, value, Argb(r.nowArgb, kPaper));
                    continue;
                }
                const float w = std::min(c.Width(r.now, value) + 1.0f, row.Width() * 0.6f);
                c.Line(r.now, {row.right - w, row.top, row.right, row.bottom}, value, nowColour, true);
                c.Line(r.label, {row.left, row.top, row.right - w - 10.0f, row.bottom}, label, kMuted);
                continue;
            }
            float right = row.right;
            if (done) {
                // Bought: its new value alone, ticking over to it as it is bought.
                const std::string shown = tick >= 0.0f ? LerpStat(r.now, r.after, tick) : r.after;
                const float w = std::max(c.Width(shown, value), c.Width(r.after, value)) + 1.0f;
                c.Line(shown, {right - w, row.top, right, row.bottom}, value, r.afterArgb ? afterColour : flash, true);
                right -= w;
            } else {
                const float wa = c.Width(r.after, value) + 1.0f, arrow = value * 0.9f, wn = c.Width(r.now, value) + 1.0f;
                c.Line(r.after, {right - wa, row.top, right, row.bottom}, value, afterColour, true);
                right -= wa + 7.0f;
                StatArrow(c, right - arrow, arrow, row.top, row.bottom, kMuted);
                right -= arrow + 7.0f;
                c.Line(r.now, {right - wn, row.top, right, row.bottom}, value, nowColour, true);
                right -= wn;
            }
            c.Line(r.label, {row.left, row.top, right - 10.0f, row.bottom}, label, kMuted);
        }
        if (!s.text.empty()) {
            const float th = c.WrappedHeight(s.text, size * 0.9f, box.Width());
            c.Block(s.text, {box.left, y, box.right, y + th}, size * 0.9f, kPaper);
            y += th;
        }
    }
    c.draw->PopClipRect();
}

// An upgrade bought (the workshop's "Numbers tick over"): the cursor's item going from not bought to bought ticks its lines over
// for kTickSeconds, its tile keeping its price until they are done, then BOUGHT.
struct BuyTick {
    std::string key;     // the cursor's item last frame
    bool bought = false;  // ...whether it was bought then
    std::string price;   // ...and its tile's price
    std::string ticking;  // the item ticking ("" none)
    std::string tickPrice;
    double at = -10.0;
};
BuyTick g_buyTick[2];
constexpr float kTickSeconds = 0.85f;

void UpdateBuyTick(const View& v, int seat, double now) {
    BuyTick& t = g_buyTick[seat == 1 ? 1 : 0];
    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    if (selected == nullptr || v.panel != nativemenu::Panel::Shop) {
        t.key.clear();
        return;
    }
    const bool bought = selected->detail == "BOUGHT";
    if (selected->key == t.key && !t.bought && bought && !v.sections.empty() && selected->key.rfind("offer/upgrade/", 0) == 0) {
        t.ticking = selected->key;
        t.tickPrice = t.price;
        t.at = now;
    }
    t.key = selected->key;
    t.bought = bought;
    t.price = selected->detail;
}

// The tick of `key` now (0..1), or -1 when it is not ticking.
float BuyTickAt(int seat, const std::string& key, double now) {
    const BuyTick& t = g_buyTick[seat == 1 ? 1 : 0];
    if (key.empty() || t.ticking != key) return -1.0f;
    const float k = static_cast<float>((now - t.at) / kTickSeconds);
    if (k >= 1.0f || k < 0.0f) return -1.0f;
    return 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k);
}

// The tile's price while its lines tick over (empty: as it is).
std::string BuyTickPrice(int seat, const ViewRow& row, double now) {
    return BuyTickAt(seat, row.key, now) >= 0.0f ? g_buyTick[seat == 1 ? 1 : 0].tickPrice : std::string();
}

// Paging retains the user's chosen type size even on one couch viewport.
// Each controller owns its page; changing items starts the new description at the top.
struct DetailPage {
    std::string owner, header, text;
    unsigned buttons = 0;
    int page = 0;
};
DetailPage g_detailPages[2];

// A "?" stop's screen (nativemenu::StopScene; the user, 2026-12-02: "refine the "?" with some nice animations"): its clock
// (from its first frame, per player), the map's picture drifting slowly closer and back, and the big "?" over it: it pops in,
// flips like a coin, and settles small and faint, breathing.
struct StopClock {
    std::uint32_t id = 0;
    double at = 0.0;
    int oddsItem = -1;
    double oddsAt = 0.0;
};
StopClock g_stopClock[2];

float StopSceneSeconds(const View& v, int seat) {
    StopClock& clock = g_stopClock[seat == 1 ? 1 : 0];
    const double now = ImGui::GetTime();
    if (clock.id != v.stopScene.id) clock = {v.stopScene.id, now, -1, now};
    return static_cast<float>(now - clock.at);
}

void DrawStopPicture(const Canvas& c, Rect r, const portraits::StagePicture& stage, float t) {
    const float zoom = 0.06f * (0.5f - 0.5f * std::cos(t * 0.35f));
    const float du = (stage.u1 - stage.u0) * zoom * 0.5f, dv = (stage.v1 - stage.v0) * zoom * 0.5f;
    c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(r.left, r.top), c.At(r.right, r.bottom), {stage.u0 + du, stage.v0 + dv},
                     {stage.u1 - du, stage.v1 - dv});
    c.draw->AddRectFilled(c.At(r.left, r.top), c.At(r.right, r.bottom), IM_COL32(20, 12, 6, 70));
    // The "?": pops in (0..0.45 s), flips twice (to 1.1 s), then settles to a faint mark (to 1.7 s) that breathes.
    const float size = r.Height() * 0.78f;
    ImFont* font = c.Display(size);
    const float w = font->CalcTextSizeA(size, FLT_MAX, 0, "?").x;
    const ImVec2 mid = c.At((r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f);
    const int start = c.draw->VtxBuffer.Size;
    c.draw->AddText(font, size * c.scale, ImVec2(mid.x - w * 0.5f * c.scale, mid.y - size * 0.5f * c.scale), kGold, "?");
    float s = 1.0f, flip = 1.0f, alpha = 1.0f;
    if (t < 0.45f) {
        const float k = t / 0.45f, u = k - 1.0f;
        s = 1.0f + 2.70158f * u * u * u + 1.70158f * u * u;  // ease out, overshooting
    } else if (t < 1.1f) {
        flip = std::fabs(std::cos((t - 0.45f) / 0.65f * 6.28318f));
    } else {
        const float k = std::clamp((t - 1.1f) / 0.6f, 0.0f, 1.0f);
        s = 1.0f - 0.25f * k + 0.03f * std::sin(t * 2.2f) * k;
        alpha = 1.0f - 0.72f * k;
    }
    TransformVertices(c.draw, start, mid, s * std::max(flip, 0.04f), s, 0.0f, 0.0f, 0.0f, alpha);
}

// A stop choice's odds (its chance; 1: sure, no bar): CHANCE and a bar filling to it when the cursor comes to it.
void DrawStopOdds(const Canvas& c, Rect r, float chance, float t, float size) {
    const float k = std::clamp(t / 0.35f, 0.0f, 1.0f), shown = chance * (1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k));
    const ImU32 colour = chance >= 0.65f ? kGreen : chance >= 0.35f ? kGold : IM_COL32(226, 65, 44, 255);
    c.Line("CHANCE", {r.left, r.top, r.right, r.top + size}, size * 0.8f, kMuted);
    const float barTop = r.top + size + 3.0f, barBottom = barTop + 7.0f;
    c.Fill({r.left, barTop, r.right, barBottom}, IM_COL32(255, 255, 255, 30));
    c.Fill({r.left, barTop, r.left + r.Width() * shown, barBottom}, colour);
    // Its mark on the far side: what is risked.
    c.Fill({r.left + r.Width() * chance - 1.0f, barTop - 3.0f, r.left + r.Width() * chance + 1.0f, barBottom + 3.0f}, kPaper);
}

// The SEASON tab's look on the cursor's item: the player's name wearing it (Y's try-on: their board row and their HUD name,
// larger) and a gun finish's picture large; `box`'s top moves under them. `i`: the item's index (SeasonShop's arrays).
float Tag(const Canvas& c, const std::string& text, float left, float top, float h, ImU32 fill, ImU32 ink);  // the boards' tags (below)

void SeasonLooks(const Canvas& c, Rect& box, const View& v, const ViewRow& item, std::size_t i, float pad) {
    const nativemenu::SeasonShop& s = *v.season;
    const ViewRow* selected = &item;
    if (i < s.looks.size() && s.looks[i]) {
        const namelook::Look& look = *s.looks[i];
        const std::string name = s.name.empty() ? std::string("YOUR NAME") : s.name;
        if (s.tryOn) {
            // Y: as the boards show it (a row) and as the partner's HUD does (over a health bar), with the help under them.
            const float rowH = 34.0f;
            Rect r{box.left, box.top, box.right, box.top + rowH};
            c.Line("ON THE BOARDS", {r.left, r.top, r.right, r.top + 16.0f}, 12.0f, kDust);
            r.top += 18.0f;
            r.bottom = r.top + rowH;
            c.Slab(r, kRow, kChipSlant);
            c.SlabFrame(r, kGold, kChipSlant, 2.0f);
            c.Line("1", {r.left + 12.0f, r.top, r.left + 40.0f, r.bottom}, 16.0f, kDust);
            // As the board's own row: the plate across the name's column, STEAM (when linked) and YOU on it.
            const float tagH = 15.0f, tagTop = (r.top + r.bottom - tagH) * 0.5f, nameRight = r.right - 96.0f;
            float tags = c.Width("YOU", tagH * 0.62f) + tagH * 0.9f + 6.0f;
            if (s.linked) tags += c.Width("STEAM", tagH * 0.62f) + tagH * 0.9f + 6.0f;
            float x = c.Named(name, &look, {r.left + 44.0f, r.top + 3.0f, nameRight - tags - 6.0f, r.bottom - 3.0f}, 15.0f, kPaper, true, false,
                              nameRight + 4.0f) + 6.0f;
            x = std::min(x, nameRight - tags);
            if (s.linked) x += Tag(c, "STEAM", x, tagTop, tagH, kGreen, kInk) + 6.0f;
            Tag(c, "YOU", x, tagTop, tagH, kGold, kInk);
            c.Line("98,225", {r.right - 88.0f, r.top, r.right - 12.0f, r.bottom}, 15.0f, kDust, true);
            float y = r.bottom + 10.0f;
            c.Line("YOUR PARTNER'S HUD", {box.left, y, box.right, y + 16.0f}, 12.0f, kDust);
            y += 18.0f;
            const Rect hud{box.left, y, std::min(box.right, box.left + 300.0f), y + 44.0f};
            c.Fill(hud, IM_COL32(0, 0, 0, 120));
            c.Named(name, &look, {hud.left + 8.0f, hud.top + 2.0f, hud.right - 8.0f, hud.top + 26.0f}, 16.0f, kPaper, false);
            c.Fill({hud.left + 8.0f, hud.top + 30.0f, hud.right - 8.0f, hud.top + 38.0f}, kCell);
            c.Fill({hud.left + 8.0f, hud.top + 30.0f, hud.left + 8.0f + (hud.Width() - 16.0f) * 0.72f, hud.top + 38.0f}, kGreen);
            box.top = hud.bottom + pad;
        } else {
            const bool titled = !look.title.empty();
            const float h = titled ? 46.0f : 32.0f;
            const Rect strip{box.left, box.top, box.right, box.top + h};
            c.Fill(strip, IM_COL32(15, 9, 5, 200));
            c.Named(name, &look, {strip.left + 6.0f, strip.top + 3.0f, strip.right - 6.0f, strip.bottom - 3.0f}, 18.0f, kPaper, true);
            box.top = strip.bottom + pad * 0.7f;
        }
    }
    // Y on a gun finish: its picture large (the player's own picture of the gun, painted as its model is), framed in its
    // rarity.
    if (s.tryOn && selected->namedGun.rfind("finish:", 0) == 0) {
        const float side = std::min(box.Width(), v.compact ? 150.0f : 230.0f);
        const Rect pic{box.left + (box.Width() - side) * 0.5f, box.top, box.left + (box.Width() + side) * 0.5f, box.top + side};
        c.Fill(pic, kCell);
        const std::uint32_t rarity = i < s.rarity.size() ? s.rarity[i] : 0u;
        c.Frame(pic, rarity != 0 ? FromArgb(0xFF000000u | rarity, kGold) : kGold);
        c.ItemPicture(selected->gameItem, selected->namedGun, pic.left + 3.0f, pic.top + 3.0f, side - 6.0f);
        box.top = pic.bottom + pad;
    }
}

// The WARDROBE's try-on (w-preview "three": "your card where others see it"): the name the cursor's look makes, on the lobby
// card (the portrait and its name strip), the partner's HUD (over a health bar) and a leaderboard row; TRYING ON over them
// while it is not worn. `box`'s top moves under them. `i`: the item's index (SeasonShop's arrays).
bool Bust(const Canvas& c, int portrait, Rect box);  // a character's face (below)
void WardrobeTryOn(const Canvas& c, Rect& box, const View& v, std::size_t i, bool trying, int portrait, float pad) {
    const nativemenu::SeasonShop& s = *v.season;
    if (i >= s.looks.size() || !s.looks[i]) return;
    const namelook::Look& look = *s.looks[i];
    const std::string name = s.name.empty() ? std::string("YOUR NAME") : s.name;
    const float label = v.compact ? 10.0f : 12.0f, labelH = label + 5.0f;
    if (trying) {
        Tag(c, "TRYING ON", box.left, box.top, label * 1.5f, kGold, kInk);
        box.top += label * 1.5f + 6.0f;
    }
    // Your lobby card: the face and the name strip under it, as the lobby draws them.
    c.Line("YOUR LOBBY CARD", {box.left, box.top, box.right, box.top + labelH}, label, kDust);
    box.top += labelH;
    const float cardH = v.compact ? 40.0f : 56.0f;
    const Rect card{box.left, box.top, box.right, box.top + cardH};
    c.Fill(card, IM_COL32(20, 13, 8, 230));
    const Rect face{card.left + 3.0f, card.top + 3.0f, card.left + cardH - 3.0f, card.bottom - 3.0f};
    c.Fill(face, kCell);
    if (!Bust(c, portrait, face)) c.Centred("?", face, face.Height() * 0.5f, kMuted);
    c.Frame(face, kRule);
    c.Named(name, &look, {face.right + 8.0f, card.top + 3.0f, card.right - 6.0f, card.bottom - 3.0f}, (v.compact ? 14.0f : 18.0f), kGold, true, true);
    box.top = card.bottom + pad * 0.6f;
    // Your partner's HUD.
    if (box.Height() > labelH + 44.0f) {
        c.Line("YOUR PARTNER'S HUD", {box.left, box.top, box.right, box.top + labelH}, label, kDust);
        box.top += labelH;
        const Rect hud{box.left, box.top, std::min(box.right, box.left + 300.0f), box.top + (v.compact ? 34.0f : 42.0f)};
        c.Fill(hud, IM_COL32(0, 0, 0, 120));
        c.Named(name, &look, {hud.left + 8.0f, hud.top + 2.0f, hud.right - 8.0f, hud.top + hud.Height() * 0.6f}, v.compact ? 13.0f : 16.0f, kPaper, false);
        const float barTop = hud.top + hud.Height() * 0.68f;
        c.Fill({hud.left + 8.0f, barTop, hud.right - 8.0f, barTop + 7.0f}, kCell);
        c.Fill({hud.left + 8.0f, barTop, hud.left + 8.0f + (hud.Width() - 16.0f) * 0.72f, barTop + 7.0f}, kGreen);
        box.top = hud.bottom + pad * 0.6f;
    }
    // A leaderboard row (the boards show the season's and the achievements' looks: a crate's shows on this PC alone).
    const float rowH = v.compact ? 26.0f : 32.0f;
    if (box.Height() > labelH + rowH) {
        c.Line("THE LEADERBOARDS", {box.left, box.top, box.right, box.top + labelH}, label, kDust);
        box.top += labelH;
        const Rect r{box.left, box.top, box.right, box.top + rowH};
        c.Slab(r, kRow, kChipSlant);
        c.SlabFrame(r, kRowLine, kChipSlant);
        c.Line("1", {r.left + 12.0f, r.top, r.left + 34.0f, r.bottom}, v.compact ? 13.0f : 15.0f, kDust);
        const float nameRight = r.right - 82.0f;
        c.Named(name, &look, {r.left + 38.0f, r.top + 3.0f, nameRight - 6.0f, r.bottom - 3.0f}, v.compact ? 13.0f : 15.0f, kPaper, true, false, nameRight + 4.0f);
        c.Line("98,225", {r.right - 76.0f, r.top, r.right - 10.0f, r.bottom}, v.compact ? 13.0f : 15.0f, kDust, true);
        box.top = r.bottom + pad;
    }
}

void DrawDescription(const Canvas& c, const Layout& layout, const View& v, const ViewRow* selected, int listed, int seat) {
    Rect box = layout.help;
    if (v.totalItems == 0) {
        box.left = layout.list.left;
        box.top = layout.list.top;
    }
    // Empty storage leaves the entire right column for the selected cell.
    if (v.grid > 0) box.top = listed > 0 ? layout.Row(listed - 1, false).bottom + layout.gap * 2.0f : layout.list.top;
    c.Slab(box, kBox, kRowSlant);
    c.SlabFrame(box, kRowLine, kRowSlant);
    const float pad = (v.compact ? 10.0f : 17.0f) + kRowSlant * 0.5f;
    box = {box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    // The cursor row's map, wide across the top of the description.
    const float stopT = v.stopScene.id != 0 ? StopSceneSeconds(v, seat) : -1.0f;
    if (v.stage >= 0) {
        if (const auto stage = portraits::Stage(overlay::FrameDevice(), v.stage); stage.texture) {
            const float height = std::min(box.Width() / portraits::kStageAspect, box.Height() * 0.45f);
            if (stopT >= 0.0f) {
                DrawStopPicture(c, {box.left, box.top, box.right, box.top + height}, stage, stopT);
            } else {
                c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(box.left, box.top), c.At(box.right, box.top + height),
                                 {stage.u0, stage.v0}, {stage.u1, stage.v1});
                c.MapMaker(v.stage, {box.left, box.top, box.right, box.top + height});
            }
            c.draw->AddRect(c.At(box.left, box.top), c.At(box.right, box.top + height), kRule, 0, 0, c.scale);
            box.top += height + pad;
        }
    }
    if (v.portraitSlot || v.portrait >= 0) {
        const Rect column{layout.help.left + pad, layout.help.top + pad,
                          layout.help.right - pad, layout.help.bottom - pad};
        const Rect slot = intermissionlayout::PortraitSlot(column, v.compact);
        box.bottom = slot.top - pad;
        if (const auto portrait = portraits::Get(overlay::FrameDevice(), v.portrait); portrait.texture) {
            const Rect uv = intermissionlayout::SquarePortraitUV(static_cast<float>(portrait.width), static_cast<float>(portrait.height));
            c.draw->AddImage(static_cast<ImTextureID>(portrait.texture), c.At(slot.left, slot.top), c.At(slot.right, slot.bottom),
                             {uv.left, uv.top}, {uv.right, uv.bottom});
        }
    }
    // A shop item's price and what is left after it, at the foot of the description (Shop B refined).
    if (v.panel == nativemenu::Panel::Shop && selected && selected->price >= 0 && v.money >= 0 && selected->detail != "BOUGHT") {
        const float size = layout.detailSize, lineH = size + 6.0f;
        const Rect keep{box.left, box.bottom - lineH, box.right, box.bottom};
        const Rect price{box.left, keep.top - lineH, box.right, keep.top};
        c.Fill({box.left, price.top - 4.0f, box.right, price.top - 3.0f}, kRule);
        c.Line("Price", price, size, kMuted);
        c.Line(MoneyText(v, selected->price), price, size, kGold, true);
        const bool afford = selected->price <= v.money;
        c.Line(afford ? "You keep" : "Short by", keep, size, kMuted);
        c.Line(MoneyText(v, afford ? v.money - selected->price : selected->price - v.money), keep, size, afford ? kPaper : kShort, true);
        box.bottom = price.top - 10.0f;
    }
    // What the cursor's row does to the player's health (the QoL Ideas workshop, 2026-12-14: the run's shop's heal, a "?" stop's
    // choice): "62% > 100%", the bar before and after, what it gives now and what is lost past full.
    if (selected && selected->health.Shown() && box.Height() > layout.detailSize * 5.0f) {
        const healthbar::Change& h = selected->health;
        const float size = layout.detailSize, lineH = size + 6.0f, barH = std::max(8.0f, size * 0.5f);
        const Rect words{box.left, box.bottom - lineH, box.right, box.bottom};
        const Rect bar{box.left, words.top - barH - 4.0f, box.right, words.top - 4.0f};
        const Rect head{box.left, bar.top - lineH - 2.0f, box.right, bar.top - 2.0f};
        c.Fill({box.left, head.top - 4.0f, box.right, head.top - 3.0f}, kRule);
        // "Your health of 1,200 x1.2", then the points now and after.
        const std::string own = h.max > 0 ? "Your health of " + ownhud::Points(h.max) : std::string("Your health");
        c.Line(own, head, size, kMuted);
        if (const std::string tag = h.max > 0 ? ownhud::MaxTag(h.max) : std::string(); !tag.empty()) {
            const float end = head.left + c.Width(own, size) + size * 0.45f + c.Width(tag, size * 0.72f) + size * 0.58f;
            HealthTag(c, h.max, end, head, size);
        }
        const std::string from = healthbar::Amount(h.now, h.max);
        const bool moves = h.gain > 0.0f || h.hurt > 0.0f;
        const std::string to = healthbar::Amount(healthbar::After(h), h.max);
        const float toW = moves ? c.Width(to, size) + 2.0f : 0.0f;
        if (moves) {
            // The fonts have no arrow: a small triangle between the two numbers.
            c.Line(to, head, size, HealthColour(healthbar::After(h)), true);
            const float mid = (head.top + head.bottom) * 0.5f, half = size * 0.28f, tip = head.right - toW - 8.0f;
            c.draw->AddTriangleFilled(c.At(tip - half * 1.4f, mid - half), c.At(tip, mid), c.At(tip - half * 1.4f, mid + half), kMuted);
            c.Line(from, {head.left, head.top, tip - half * 1.4f - 8.0f, head.bottom}, size, HealthColour(h.now), true);
        } else {
            c.Line(from, head, size, HealthColour(h.now), true);
        }
        HealthBar(c, bar, h);
        c.Line(healthbar::Summary(h), words, size * 0.85f, h.gain > 0.0f ? kGreen : h.hurt > 0.0f || h.lost > 0.0f ? kShort : kMuted);
        box.bottom = head.top - 10.0f;
    }
    // A gun for sale: its numbers as it comes, each with its bar, over its price.
    if (const gunstock::Numbers* gun = v.panel == nativemenu::Panel::Shop && selected && !v.shop ? OfferGun(*selected) : nullptr) {
        const auto facts = gunstock::Facts(*gun);
        const float size = layout.detailSize * 0.85f, lineH = size + 5.0f;
        float y = box.bottom - lineH * static_cast<float>(facts.size());
        if (y > box.top + lineH * 3.0f) {
            box.bottom = y - 8.0f;
            for (const nativemenu::ShopShelf::Fact& f : facts) {
                const float labelW = box.Width() * 0.32f, valueW = box.Width() * 0.28f;
                c.Line(f.label, {box.left, y, box.left + labelW, y + lineH}, size * 0.85f, kDust);
                c.Line(f.value, {box.right - valueW, y, box.right, y + lineH}, size, kPaper, true);
                if (f.bar >= 0.0f) {
                    const Rect bar{box.left + labelW, y + lineH * 0.38f, box.right - valueW - 8.0f, y + lineH * 0.62f};
                    c.Fill(bar, IM_COL32(58, 42, 28, 255));
                    c.Fill({bar.left, bar.top, bar.left + bar.Width() * f.bar, bar.bottom}, kGold);
                }
                y += lineH;
            }
        }
    }
    // The SEASON tab's price in BOUNTY, and the player's name wearing the cursor's item (the Season Shop's try-on; Y: their board
    // row and their HUD name, larger).
    if (v.season && selected && selected->index >= 0) {
        const auto i = static_cast<std::size_t>(selected->index);
        const nativemenu::SeasonShop& s = *v.season;
        if (i < s.prices.size() && s.prices[i] >= 0 && s.bounty >= 0) {
            const std::int64_t price = s.prices[i];
            const float size = layout.detailSize, lineH = size + 6.0f;
            const Rect keep{box.left, box.bottom - lineH, box.right, box.bottom};
            const Rect line{box.left, keep.top - lineH, box.right, keep.top};
            c.Fill({box.left, line.top - 4.0f, box.right, line.top - 3.0f}, kRule);
            c.Line("Price", line, size, kMuted);
            c.Line(rm::season::Amount(price) + " BOUNTY", line, size, kGold, true);
            const bool afford = price <= s.bounty;
            c.Line(afford ? "You keep" : "Short by", keep, size, kMuted);
            c.Line(rm::season::Amount(afford ? s.bounty - price : price - s.bounty) + " BOUNTY", keep, size, afford ? kPaper : kShort, true);
            box.bottom = line.top - 10.0f;
        }
        SeasonLooks(c, box, v, *selected, i, pad);
    }
    // A reward's or a shop item's icon, large, beside its name.
    float iconSide = 0.0f;
    if ((v.panel == nativemenu::Panel::Reward || v.panel == nativemenu::Panel::Shop || v.panel == nativemenu::Panel::Inventory) && selected &&
        (!selected->icon.empty() || selected->gameItem) && v.stage < 0) {
        iconSide = selected->gameItem ? (v.compact ? 56.0f : 96.0f) : (v.compact ? 40.0f : 64.0f);
        c.Fill({box.left, box.top, box.left + iconSide, box.top + iconSide}, kCell);
        c.Frame({box.left, box.top, box.left + iconSide, box.top + iconSide}, LabelColor(*selected));
        if (!c.ItemPicture(selected->gameItem, selected->namedGun, box.left + 2.0f, box.top + 2.0f, iconSide - 4.0f))
            c.Icon(selected->icon, box.left + iconSide * 0.14f, box.top + iconSide * 0.14f, iconSide * 0.72f, IM_COL32(255, 255, 255, 255));
        else
            StarBadge(c, *selected, box.left + iconSide, box.top, iconSide);
    }
    if (v.totalItems == 0 && !v.help.empty()) {
        const float inset = box.Width() * 0.08f;
        box.left += inset;
        box.right -= inset;
        const float height = c.WrappedHeight(v.help, layout.helpSize, box.Width());
        box.top += std::max(0.0f, (box.Height() - height) * 0.36f);
    }
    Rect nameBox = box;
    if (iconSide > 0.0f) nameBox.left += iconSide + 12.0f;
    const float labelHeight = selected ? c.WrappedHeight(selected->label, layout.rowSize, nameBox.Width()) : 0.0f;
    float nameHeight = labelHeight;
    if (iconSide > 0.0f) {
        // The name and its second line beside the icon; the help under both.
        nameHeight = std::max(labelHeight + (selected->level.empty() ? 0.0f : layout.detailSize), iconSide);
    }
    // An upgrade's or a refine's lines in place of its help (they shrink to fit rather than page).
    const bool statLines = !v.sections.empty();
    const float gap = selected && (!v.help.empty() || statLines) ? (v.compact ? 7.0f : 13.0f) : 0.0f;
    // Help too long for its box (the Achievements that fit workshop, 2026-12-13): a little smaller first (to 86%), then in pages
    // under the name, which stays beside its icon and is shown once. A stop's scene keeps the room of its odds under it.
    const float oddsHeight = layout.detailSize * 0.8f + 14.0f;
    const float reserve = stopT >= 0.0f ? oddsHeight : 0.0f;
    float helpSize = layout.helpSize;
    float helpHeight = statLines || v.help.empty() ? 0.0f : c.WrappedHeight(v.help, helpSize, box.Width());
    while (helpHeight > 0.0f && nameHeight + gap + helpHeight + reserve > box.Height() && helpSize > layout.helpSize * 0.86f) {
        helpSize -= 1.0f;
        helpHeight = c.WrappedHeight(v.help, helpSize, box.Width());
    }
    auto& state = g_detailPages[seat];
    if (selected) {
        c.Block(selected->label, {nameBox.left, nameBox.top, nameBox.right, nameBox.top + labelHeight}, layout.rowSize, LabelColor(*selected));
        if (iconSide > 0.0f && !selected->level.empty()) {
            const float top = nameBox.top + labelHeight + 2.0f;
            c.Line(selected->level, {nameBox.left, top, nameBox.right, top + layout.detailSize}, layout.detailSize * 0.8f,
                   v.panel == nativemenu::Panel::Shop ? kGreen : kMuted);
        }
    }
    if (nameHeight + gap + helpHeight + reserve > box.Height()) {
        const Rect text{box.left, box.top + nameHeight + gap, box.right, box.bottom};
        const float footerHeight = layout.detailSize + 5.0f;
        const int lines = std::max(1, static_cast<int>((text.Height() - footerHeight) / helpSize));
        const float pageHeight = static_cast<float>(lines) * helpSize;
        const int count = std::max(1, static_cast<int>(std::ceil(c.WrappedHeight(v.help, helpSize, text.Width()) / pageHeight)));
        // A screen whose LB and RB change its tab pages with LT and RT; the others with the bumpers; the keyboard's PgUp, PgDn.
        const bool tabs = !v.categories.empty();
        const unsigned buttons = DetailButtons(v.pad, v.keyboard, tabs);
        if (state.owner != v.owner || state.header != v.header || state.text != v.help) {
            state = {v.owner, v.header, v.help, buttons, 0};
        }
        const unsigned press = buttons & ~state.buttons;
        state.buttons = buttons;
        state.page = std::clamp(state.page + (press == 2) - (press == 1), 0, count - 1);
        c.Block(v.help, {text.left, text.top, text.right, text.top + pageHeight}, helpSize, kPaper, static_cast<float>(state.page) * pageHeight);
        if (count > 1) {
            const Rect foot{box.left, box.bottom - footerHeight, box.right, box.bottom};
            const std::string pageText = std::to_string(state.page + 1) + " / " + std::to_string(count);
            std::vector<Prompt> paging;
            if (v.input == prompts::Input::Pad && v.pad != -1) paging.push_back({tabs ? Glyph::LT : Glyph::LB, tabs ? Glyph::RT : Glyph::RB, pageText});
            else if (v.keyboard && v.input != prompts::Input::Pad) paging.push_back({Glyph::Key, Glyph::Key, pageText, "PgUp", "PgDn"});
            else paging.push_back({Glyph::None, Glyph::None, pageText});
            c.Prompts(paging, foot, layout.detailSize * 0.85f, kGold);
        }
        return;
    }
    state.text.clear();
    if (selected) box.top += nameHeight + gap;
    if (stopT < 0.0f) {
        if (statLines) {
            const bool bought = selected != nullptr && selected->detail == "BOUGHT";
            DrawSections(c, box, v.sections, layout.helpSize, bought, BuyTickAt(seat, selected ? selected->key : std::string(), ImGui::GetTime()));
            return;
        }
        c.Block(v.help, box, helpSize, kPaper);
        return;
    }
    // A stop: its scene typed out once as the screen comes (75 letters a second, from 0.5 s), the cursor choice's odds under it.
    std::size_t letters = static_cast<std::size_t>(std::max(0.0f, (stopT - 0.5f) * 75.0f));
    while (letters < v.help.size() && (static_cast<unsigned char>(v.help[letters]) & 0xC0) == 0x80) ++letters;
    c.Block(v.help.substr(0, std::min(letters, v.help.size())), {box.left, box.top, box.right, box.bottom - oddsHeight}, helpSize, kPaper);
    StopClock& clock = g_stopClock[seat == 1 ? 1 : 0];
    const int item = selected ? selected->index : -1;
    if (item != clock.oddsItem) {
        clock.oddsItem = item;
        clock.oddsAt = ImGui::GetTime();
    }
    if (item >= 0 && static_cast<std::size_t>(item) < v.stopScene.chances.size() && v.stopScene.chances[static_cast<std::size_t>(item)] < 0.999f) {
        DrawStopOdds(c, {box.left, box.bottom - oddsHeight, box.right, box.bottom}, v.stopScene.chances[static_cast<std::size_t>(item)],
                     static_cast<float>(ImGui::GetTime() - clock.oddsAt), layout.detailSize);
    }
}

// The shop's tab row (Shop B): LB, the categories (the cursor's lit), RB.
void DrawTabs(const Canvas& c, const Layout& layout, const View& v, const ViewRow* selected) {
    const Rect r = layout.tabs;
    if (r.Height() <= 0.0f || v.categories.empty()) return;
    const float glyph = r.Height() * 0.78f, size = std::min(layout.detailSize * 0.78f, r.Height() * 0.55f);
    const std::string current = selected ? selected->category : std::string();
    if (v.oneTab) {
        // One tab at a time (MOD SETTINGS): their names share the row evenly, the one that shows lit.
        const float top = (r.top + r.bottom - glyph) * 0.5f;
        c.Button(v, "LB", r.left, top, glyph);
        c.Button(v, "RB", r.right, top, glyph, true);
        const auto chips = intermissionlayout::MakeTabChips(layout, static_cast<int>(v.categories.size()));
        // One size for all of them, as large as the widest name leaves room for.
        float name = std::min(layout.detailSize * 0.95f, r.Height() * 0.64f);
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const float w = c.Width(v.categories[i], name), room = chips[i].Width() - kChipSlant * 2.0f - 4.0f;
            if (w > room && w > 0.0f) name *= room / w;
        }
        name = std::max(name, size * 0.8f);
        for (std::size_t i = 0; i < chips.size(); ++i) {
            const bool on = v.categories[i] == current;
            c.Slab(chips[i], on ? kGold : kCell, kChipSlant);
            c.SlabFrame(chips[i], on ? kGold : kRowLine, kChipSlant);
            c.Centred(v.categories[i], chips[i], name, on ? kInk : kPaper);
        }
        return;
    }
    float x = r.left;
    x += c.Button(v, "LB", x, (r.top + r.bottom - glyph) * 0.5f, glyph) + 8.0f;
    for (const std::string& name : v.categories) {
        const float w = c.Width(name, size) + 22.0f;
        if (x + w > r.right - glyph * 1.5f - 8.0f) break;
        const Rect chip{x, r.top + 2.0f, x + w, r.bottom - 2.0f};
        const bool on = name == current;
        c.Slab(chip, on ? kGold : kCell, kChipSlant);
        c.SlabFrame(chip, on ? kGold : kRowLine, kChipSlant);
        c.Centred(name, chip, size, on ? kInk : kMuted);
        x += w + 6.0f;
    }
    c.Button(v, "RB", x + 2.0f, (r.top + r.bottom - glyph) * 0.5f, glyph);
}

// NEXT ROUTE as the run's map (Route C refined): the legend, the arenas' numbers, the roads, the nodes, the chosen
// arena's details with the other road beside them.
// `second`: split screen's one map, player 2's cursor (in blue; `selected` is player 1's); `details`: the chosen arena's
// box under the map (split screen draws a half per player instead).
// A boss arena's choice as two posters under the run (the Boss Alternative workshop's look "posters", 2026-12-17): each the
// arena's picture, the boss's name, a Nightmare's mutators as chips, what makes it one, what it pays and where it leads. The
// cursor's poster framed gold; a Nightmare's in its red.
void DrawBossPosters(const Canvas& c, const Layout& panel, const runmaplayout::Layout& l, const View& v, const ViewRow* selected) {
    const float small = std::max(10.0f, panel.detailSize * 0.62f);
    const int cursor = selected ? selected->index : -1;
    for (std::size_t i = 0; i < l.posters.size() && i < v.map.posters.size(); ++i) {
        const nativemenu::BossPoster& p = v.map.posters[i];
        const Rect r = l.posters[i];
        const bool lit = p.item == cursor;
        const ImU32 accent = p.nightmare ? kNightmare : IM_COL32(255, 180, 160, 255);
        if (lit) c.Slab({r.left - 4.0f, r.top - 4.0f, r.right + 4.0f, r.bottom + 4.0f}, IM_COL32(240, 138, 36, 50), kPanelSlant * 0.5f);
        c.Slab(r, p.nightmare ? IM_COL32(34, 9, 12, 240) : Fade(kCell, 0.95f), kPanelSlant * 0.5f);
        c.SlabFrame(r, lit ? kGold : Fade(accent, 0.7f), kPanelSlant * 0.5f, lit ? 2.0f : 1.0f);
        const float pad = v.compact ? 6.0f : 10.0f;
        // The arena's picture across the poster's top, darkened under a Nightmare.
        const float picH = std::min(r.Height() * 0.36f, (r.Width() - 2.0f * pad) / portraits::kStageAspect);
        const Rect pic{r.left + pad + kPanelSlant * 0.25f, r.top + pad, r.right - pad - kPanelSlant * 0.25f, r.top + pad + picH};
        if (!c.Picture(p.stage, pic, p.nightmare ? IM_COL32(200, 150, 150, 255) : IM_COL32(255, 255, 255, 255))) c.Fill(pic, kCell);
        if (p.nightmare) c.Fill(pic, IM_COL32(60, 0, 10, 70));
        {
            // Its kind in the picture's top left: NIGHTMARE or BOSS.
            const char* kind = p.nightmare ? "NIGHTMARE" : "BOSS";
            const float size = std::max(9.0f, small * 0.9f), w = c.Width(kind, size) + 12.0f;
            const Rect chip{pic.left, pic.top, pic.left + w, pic.top + size + 6.0f};
            c.Fill(chip, p.nightmare ? kNightmare : IM_COL32(20, 13, 8, 225));
            c.Centred(kind, chip, size, p.nightmare ? kPaper : IM_COL32(255, 180, 160, 255));
            c.Icon(p.nightmare ? "skull" : "crown", pic.right - size - 10.0f, pic.top + 4.0f, size + 4.0f, accent);
        }
        const Rect words{pic.left, pic.bottom + 6.0f, pic.right, r.bottom - pad};
        float top = words.top;
        const float nameSize = panel.rowSize;
        c.Line(p.title, {words.left, top, words.right, top + nameSize + 2.0f}, nameSize, lit ? kGold : accent);
        top += nameSize + 4.0f;
        if (!p.place.empty()) {
            c.Line(p.place, {words.left, top, words.right, top + small + 2.0f}, small, kMuted);
            top += small + 6.0f;
        }
        if (!p.chips.empty()) {
            float x = words.left;
            const float size = std::max(9.0f, small * 0.85f);
            for (const std::string& chip : p.chips) {
                const float w = c.Width(chip, size) + 14.0f;
                if (x + w > words.right) break;
                const Rect box{x, top, x + w, top + size + 6.0f};
                c.Slab(box, IM_COL32(20, 13, 8, 220), kChipSlant);
                c.SlabFrame(box, kNightmare, kChipSlant);
                c.Centred(chip, box, size, kPaper);
                x += w + 6.0f;
            }
            top += size + 12.0f;
        }
        const float helpSize = panel.helpSize * 0.78f;
        // What it pays and where it leads at the bottom; what it does above them.
        float bottom = words.bottom;
        if (!p.leads.empty()) {
            c.Line(p.leads, {words.left, bottom - small - 2.0f, words.right, bottom}, small, kMuted);
            bottom -= small + 6.0f;
        }
        if (!p.pays.empty()) {
            const float h = std::min(c.WrappedHeight(p.pays, helpSize, words.Width()), std::max(0.0f, bottom - top));
            c.Block(p.pays, {words.left, bottom - h, words.right, bottom}, helpSize, kGreen);
            bottom -= h + 6.0f;
        }
        if (!p.does.empty() && bottom > top) c.Block(p.does, {words.left, top, words.right, bottom}, helpSize, kPaper);
    }
}

void DrawRunMap(const Canvas& c, const Layout& panel, const View& v, const ViewRow* selected, const ViewRow* second = nullptr,
                bool details = true, const runmaplayout::Layout* given = nullptr) {
    using nativemenu::MapNode;
    const bool split = second != nullptr || !details;
    const auto l = given ? *given : runmaplayout::Make(panel, v.map, split ? false : v.compact);
    const float small = std::max(10.0f, panel.detailSize * 0.62f);
    // The legend.
    {
        float x = l.legend.left;
        const float mid = (l.legend.top + l.legend.bottom) * 0.5f;
        const auto swatch = [&](ImU32 colour, const char* name) {
            c.Fill({x, mid - 5.0f, x + 10.0f, mid + 5.0f}, colour);
            x += 15.0f;
            c.Line(name, {x, l.legend.top, x + c.Width(name, small) + 1.0f, l.legend.bottom}, small, kMuted);
            x += c.Width(name, small) + 18.0f;
        };
        swatch(kTier[1], "TIER 1");
        swatch(kTier[2], "TIER 2");
        swatch(kTier[3], "TIER 3");
        const auto road = [&](ImU32 colour, float thick, const char* name) {
            c.draw->AddLine(c.At(x, mid), c.At(x + 22.0f, mid), colour, thick * c.scale);
            x += 28.0f;
            c.Line(name, {x, l.legend.top, x + c.Width(name, small) + 1.0f, l.legend.bottom}, small, kMuted);
            x += c.Width(name, small) + 18.0f;
        };
        road(IM_COL32(150, 98, 60, 255), 2.0f, split ? "THE ROAD" : "YOUR ROAD");
        if (split) {
            road(kSeatColour[0], 3.0f, "PLAYER 1");
            road(kSeatColour[1], 3.0f, "PLAYER 2");
        } else {
            road(kGold, 3.0f, "YOUR CHOICES");
        }
        c.Icon("crown", x, mid - 7.0f, 14.0f, IM_COL32(255, 180, 160, 255));
        x += 19.0f;
        c.Line("BOSS", {x, l.legend.top, x + c.Width("BOSS", small) + 1.0f, l.legend.bottom}, small, kMuted);
        x += c.Width("BOSS", small) + 18.0f;
        // A Nightmare boss on the map (the Boss Alternative workshop): its skull.
        const bool nightmares = std::any_of(v.map.layers.begin(), v.map.layers.end(), [](const auto& layer) {
            return std::any_of(layer.begin(), layer.end(), [](const MapNode& n) { return n.nightmare; });
        });
        if (nightmares) {
            c.Icon("skull", x, mid - 7.0f, 14.0f, kNightmare);
            x += 19.0f;
            c.Line("NIGHTMARE", {x, l.legend.top, x + c.Width("NIGHTMARE", small) + 1.0f, l.legend.bottom}, small, kMuted);
            x += c.Width("NIGHTMARE", small) + 18.0f;
        }
        // A loan's tag (Irving's Loan) right-aligned, the note before it when both fit after the legend; the tag alone when not.
        float right = l.legend.right;
        if (!v.map.debt.empty()) {
            const float w = c.Width(v.map.debt, small) + 16.0f;
            const Rect tag{std::max(x, right - w), l.legend.top + 1.0f, right, l.legend.bottom - 1.0f};
            c.Slab(tag, kTier[0], kChipSlant);  // the rust of the boss crown's arenas
            c.Centred(v.map.debt, tag, small, kPaper);
            right = tag.left - 10.0f;
        }
        if (!v.map.note.empty() && (v.map.debt.empty() || right - c.Width(v.map.note, small) >= x)) {
            c.Line(v.map.note, {l.legend.left, l.legend.top, right, l.legend.bottom}, small, kMuted, true);
        }
    }
    // Which layer holds the choices, for the numbers' row.
    int choiceLayer = -1;
    for (std::size_t i = 0; i < v.map.layers.size() && choiceLayer < 0; ++i) {
        for (const auto& node : v.map.layers[i]) {
            if (node.state == MapNode::State::Choice) choiceLayer = static_cast<int>(i);
        }
    }
    const auto boxOf = [&](int layer, int index) -> const runmaplayout::NodeBox* {
        for (const auto& b : l.nodes) {
            if (b.layer == layer && b.index == index) return &b;
        }
        return nullptr;
    };
    for (std::size_t i = 0; i < v.map.layers.size(); ++i) {
        const auto* first = boxOf(static_cast<int>(i), 0);
        if (!first) continue;
        const bool boss = !v.map.layers[i].empty() && v.map.layers[i][0].boss;
        std::string label = std::to_string(i + 1);
        if (static_cast<int>(i) == choiceLayer) label += "  NEXT";
        else if (boss) label += "  BOSS";
        c.Centred(label, {first->rect.left - 20.0f, l.labels.top, first->rect.right + 20.0f, l.labels.bottom}, small,
                  static_cast<int>(i) == choiceLayer ? kGold : boss ? kTier[3] : kMuted);
    }
    const int cursorItem = selected ? selected->index : -1;
    const int cursorItem2 = second ? second->index : -1;
    // The roads first, under the nodes.
    for (std::size_t i = 0; i + 1 < v.map.layers.size(); ++i) {
        for (std::size_t k = 0; k < v.map.layers[i].size(); ++k) {
            const MapNode& from = v.map.layers[i][k];
            const auto* a = boxOf(static_cast<int>(i), static_cast<int>(k));
            for (const int next : from.next) {
                if (next < 0 || static_cast<std::size_t>(next) >= v.map.layers[i + 1].size() || !a) continue;
                const MapNode& to = v.map.layers[i + 1][static_cast<std::size_t>(next)];
                const auto* b = boxOf(static_cast<int>(i + 1), next);
                if (!b) continue;
                const bool fromPlayed = from.state == MapNode::State::Done || from.state == MapNode::State::Here;
                const bool toPlayed = to.state == MapNode::State::Done || to.state == MapNode::State::Here;
                ImU32 colour = IM_COL32(92, 62, 45, 255);
                float thick = 1.0f;
                if (fromPlayed && toPlayed) {
                    colour = IM_COL32(150, 98, 60, 255);
                    thick = 2.0f;
                } else if (from.state == MapNode::State::Here && to.state == MapNode::State::Choice) {
                    const bool lit = to.item == cursorItem, lit2 = to.item == cursorItem2;
                    colour = lit ? kSeatColour[0] : lit2 ? kSeatColour[1] : kDust;
                    thick = lit || lit2 ? 3.0f : 2.0f;
                } else if (from.state == MapNode::State::Skipped || to.state == MapNode::State::Skipped || fromPlayed) {
                    colour = IM_COL32(52, 34, 23, 255);
                }
                const float ay = (a->rect.top + a->rect.bottom) * 0.5f, by = (b->rect.top + b->rect.bottom) * 0.5f;
                c.draw->AddLine(c.At(a->rect.right, ay), c.At(b->rect.left, by), colour, thick * c.scale);
            }
        }
    }
    // The nodes.
    for (const auto& b : l.nodes) {
        const MapNode& node = v.map.layers[static_cast<std::size_t>(b.layer)][static_cast<std::size_t>(b.index)];
        const bool cursor = node.state == MapNode::State::Choice && node.item == cursorItem;
        const bool cursor2 = node.state == MapNode::State::Choice && node.item == cursorItem2;
        float alpha = 1.0f;
        switch (node.state) {
            case MapNode::State::Done: alpha = 0.55f; break;
            case MapNode::State::Here: alpha = 0.85f; break;
            case MapNode::State::Skipped: alpha = 0.3f; break;
            case MapNode::State::Later: alpha = 0.7f; break;
            case MapNode::State::Choice: alpha = 1.0f; break;
        }
        const Rect r = b.rect;
        if (cursor) c.Fill({r.left - 4.0f, r.top - 4.0f, r.right + 4.0f, r.bottom + 4.0f}, IM_COL32(240, 138, 36, 56));
        if (cursor2) c.Fill({r.left - 7.0f, r.top - 7.0f, r.right + 7.0f, r.bottom + 7.0f}, IM_COL32(110, 186, 255, 48));
        c.Fill(r, Fade(kCell, std::max(alpha, 0.6f)));
        const Rect picture{r.left, r.top + 3.0f, r.right, r.top + 3.0f + l.pictureH};
        if (node.stop) {
            // A "?" stop: what waits there is a surprise (the user's Run Events Workshop answer: just "?"). One that can be
            // taken breathes, a glow behind it and a light passing over it now and then; under the cursor it rocks; one
            // further on bobs (the user, 2026-12-02: "refine the "?" with some nice animations").
            const double t = ImGui::GetTime() + 0.37 * b.layer + 0.21 * b.index;
            const bool live = node.state == MapNode::State::Choice;
            c.Fill(picture, Fade(IM_COL32(48, 30, 14, 255), alpha));
            const float midX = (r.left + r.right) * 0.5f, midY = (picture.top + picture.bottom) * 0.5f;
            const float breath = live ? 0.5f + 0.5f * static_cast<float>(std::sin(t * 2.6)) : 0.0f;
            if (live) {
                const float radius = picture.Height() * (0.42f + 0.1f * breath);
                c.draw->AddCircleFilled(c.At(midX, midY), radius * c.scale, Fade(kGold, 0.10f + 0.16f * breath), 28);
                const double cycle = std::fmod(t, 3.4);
                if (cycle < 0.7) {
                    // The light: a slanted band crossing the picture left to right.
                    const float k = static_cast<float>(cycle / 0.7), band = 10.0f, lean = picture.Height() * 0.5f;
                    const float x = picture.left - band - lean + (picture.Width() + 2.0f * band + lean) * k;
                    c.draw->PushClipRect(c.At(picture.left, picture.top), c.At(picture.right, picture.bottom), true);
                    c.draw->AddQuadFilled(c.At(x + lean, picture.top), c.At(x + lean + band, picture.top), c.At(x + band, picture.bottom),
                                          c.At(x, picture.bottom), Fade(IM_COL32(255, 236, 200, 255), 0.22f * std::sin(k * 3.14159f)));
                    c.draw->PopClipRect();
                }
            }
            const float size = std::min(picture.Height() * 0.8f, 40.0f);
            ImFont* font = c.Display(size);
            const float w = font->CalcTextSizeA(size, FLT_MAX, 0, "?").x;
            const int glyph = c.draw->VtxBuffer.Size;
            c.draw->AddText(font, size * c.scale, c.At(midX - w * 0.5f, midY - size * 0.5f), Fade(live ? kGold : kDust, alpha), "?");
            const float grow = live ? 1.0f + 0.08f * breath + (cursor || cursor2 ? 0.1f : 0.0f) : 1.0f;
            const float rock = cursor || cursor2 ? 0.2f * static_cast<float>(std::sin(t * 7.0)) : 0.0f;
            const float bob = node.state == MapNode::State::Later ? 1.6f * static_cast<float>(std::sin(t * 1.7)) * c.scale : 0.0f;
            TransformVertices(c.draw, glyph, c.At(midX, midY), grow, grow, rock, 0.0f, bob, 1.0f);
        } else if (node.boss) {
            c.Fill(picture, Fade(node.nightmare ? IM_COL32(44, 8, 14, 255) : IM_COL32(70, 22, 12, 255), alpha));
            const float s = std::min(picture.Height() * 0.62f, 26.0f);
            c.Icon(node.nightmare ? "skull" : "crown", (r.left + r.right - s) * 0.5f, (picture.top + picture.bottom - s) * 0.5f, s,
                   Fade(node.nightmare ? kNightmare : IM_COL32(255, 210, 190, 255), alpha));
        } else if (!c.Picture(node.stage, picture, Fade(IM_COL32(255, 255, 255, 255), alpha))) {
            c.Fill(picture, Fade(kCell, alpha));
            c.Icon("flag", (r.left + r.right - 18.0f) * 0.5f, (picture.top + picture.bottom - 18.0f) * 0.5f, 18.0f, Fade(kMuted, alpha * 0.6f));
        }
        const ImU32 tier = node.boss ? kTier[3] : kTier[std::clamp(node.tier, 1, 3)];
        c.Fill({r.left, r.top, r.right, r.top + 3.0f}, Fade(tier, alpha));
        const ImU32 border = cursor ? kGold : node.state == MapNode::State::Here ? IM_COL32(150, 98, 60, 255)
                           : node.state == MapNode::State::Choice ? kRowLine : kRowLine;
        c.Frame(r, Fade(border, std::max(alpha, 0.6f)), cursor ? 2.0f : 1.0f);
        if (cursor2) c.Frame({r.left - 4.0f, r.top - 4.0f, r.right + 4.0f, r.bottom + 4.0f}, kSeatColour[1], 2.0f);
        if ((split || v.map.voters > 2 || v.map.votes[0] >= 0 || v.map.votes[1] >= 0) && node.state == MapNode::State::Choice) {
            // Each player's vote under the arena it is for (online: the partner's, 2026-11-30, the user: "map vote online is
            // not a vote, host always has last word").
            if (v.map.TiedLeader(node.item))
                c.Frame({r.left - 3.0f, r.top - 3.0f, r.right + 3.0f, r.bottom + 3.0f}, kGold, 2.0f);
            float chipX = r.left;
            for (int s = 0; s < v.map.voters && s < 4; ++s) {
                if (v.map.votes[s] != node.item || node.item < 0) continue;
                const std::string tag = "P" + std::to_string(s + 1) + (v.map.voters > 2 ? "" : " VOTED");
                const float w = c.Width(tag, small * 0.85f) + 10.0f;
                const Rect chip{chipX, r.bottom + 4.0f, chipX + w, r.bottom + 6.0f + small};
                c.Fill(chip, kSeatColour[s]);
                c.Centred(tag, chip, small * 0.85f, kInk);
                chipX += w + 4.0f;
            }
        }
        const ImU32 text = node.boss ? IM_COL32(255, 180, 160, 255) : cursor ? kGold : kPaper;
        c.Line(node.name, {r.left + 4.0f, picture.bottom, r.right - 4.0f, r.bottom}, std::max(9.0f, small * 0.95f), Fade(text, alpha));
        if (!node.rating.empty()) {
            const float d = std::min(18.0f, l.pictureH * 0.45f);
            const ImVec2 centre = c.At(r.right - d * 0.5f - 3.0f, picture.top + d * 0.5f + 3.0f);
            c.draw->AddCircleFilled(centre, d * 0.5f * c.scale, IM_COL32(20, 13, 8, 235), 18);
            c.draw->AddCircle(centre, d * 0.5f * c.scale, kGreen, 18, c.scale);
            c.Centred(node.rating, {r.right - d - 3.0f, picture.top + 3.0f, r.right - 3.0f, picture.top + 3.0f + d}, d * 0.66f, kGreen);
        }
        float tagLeft = r.left;  // where the picture's next top tag starts
        if (node.fresh) {
            // A new pack's map, until this player's first win there: its tag in the picture's top left corner.
            const float size = std::max(8.0f, small * 0.8f), w = c.Width("NEW", size) + 8.0f;
            const Rect chip{r.left, picture.top, r.left + w, picture.top + size + 4.0f};
            c.Fill(chip, Fade(kGold, std::max(alpha, 0.85f)));
            c.Centred("NEW", chip, size, kInk);
            tagLeft = chip.right;
        }
        // A played arena's letter keeps its corner: the tag stops short of it.
        const float tagRight = node.rating.empty() ? r.right : r.right - std::min(18.0f, l.pictureH * 0.45f) - 5.0f;
        if (!node.event.empty() && tagLeft + 12.0f < tagRight) {
            // Los Iluminados' arena: their tag after NEW, in the Leader's wine red, shortened to the room there is.
            const float size = std::max(8.0f, small * 0.8f), w = c.Width(node.event, size) + 8.0f;
            const Rect chip{tagLeft, picture.top, std::min(tagRight, tagLeft + w), picture.top + size + 4.0f};
            c.Fill(chip, Fade(IM_COL32(114, 24, 48, 255), std::max(alpha, 0.85f)));
            c.Centred(node.event, {chip.left + 2.0f, chip.top, chip.right - 2.0f, chip.bottom}, size, Fade(kPaper, std::max(alpha, 0.85f)));
        }
        if (node.nightmare) {
            // A Nightmare boss (the Boss Alternative workshop): its tag in the picture's top left corner.
            const float size = std::max(8.0f, small * 0.8f), w = c.Width("NIGHTMARE", size) + 8.0f;
            const Rect chip{r.left, picture.top, std::min(r.right, r.left + w), picture.top + size + 4.0f};
            c.Fill(chip, Fade(kNightmare, std::max(alpha, 0.85f)));
            c.Centred("NIGHTMARE", chip, size, kPaper);
        }
        if (!node.look.empty()) {
            // Fought at night or in fog (rm/map_looks.h): its tag in the picture's bottom left corner, over the name.
            const float size = std::max(8.0f, small * 0.8f), w = c.Width(node.look, size) + 8.0f;
            const Rect chip{r.left, picture.bottom - size - 4.0f, r.left + w, picture.bottom};
            c.Fill(chip, Fade(IM_COL32(20, 13, 8, 255), std::max(alpha, 0.85f)));
            c.Centred(node.look, chip, size, Fade(kPaper, std::max(alpha, 0.85f)));
        }
        if (node.state == MapNode::State::Here) {
            const char* you = "YOU ARE HERE";
            const float w = c.Width(you, small * 0.9f) + 10.0f, top = r.top - small - 6.0f;
            const Rect chip{(r.left + r.right - w) * 0.5f, top, (r.left + r.right + w) * 0.5f, top + small + 3.0f};
            c.Fill(chip, kGold);
            c.Centred(you, chip, small * 0.9f, kInk);
        }
    }
    if (!details) return;
    if (!l.posters.empty()) {
        DrawBossPosters(c, panel, l, v, selected);
        return;
    }
    // The details: the chosen arena's picture, its name, tier and help; the other road beside them.
    const Rect d = l.details;
    c.Fill({d.left, d.top - 1.0f, d.right, d.top}, kRule);
    const float pad = v.compact ? 6.0f : 12.0f;
    float left = d.left;
    const float picH = d.Height() - pad, picW = std::min(picH * portraits::kStageAspect, d.Width() * 0.3f);
    if (selected && picH > 10.0f && v.stage >= 0) {
        const Rect pic{d.left, d.top + pad, d.left + picW, d.top + pad + picW / portraits::kStageAspect};
        if (c.Picture(v.stage, pic, IM_COL32(255, 255, 255, 255))) {
            c.Frame(pic, kGold, 2.0f);
            left = pic.right + 18.0f;
        }
    }
    const float otherW = std::min(260.0f, d.Width() * 0.24f);
    const Rect words{left, d.top + pad, d.right - otherW - 18.0f, d.bottom};
    if (selected) {
        const float nameSize = panel.rowSize;
        c.Line(selected->label, {words.left, words.top, words.right, words.top + nameSize + 2.0f}, nameSize, kGold);
        float top = words.top + nameSize + 6.0f;
        if (!selected->detail.empty()) {
            c.Line(selected->detail, {words.left, top, words.right, top + small + 2.0f}, small, kMuted);
            top += small + 6.0f;
        }
        c.Block(v.help, {words.left, top, words.right, words.bottom}, panel.helpSize * 0.8f, kPaper);
    }
    // The other choices.
    const Rect other{d.right - otherW, d.top + pad, d.right, d.bottom};
    c.Fill({other.left - 9.0f, other.top, other.left - 8.0f, other.bottom}, kRowLine);
    float top = other.top;
    c.Line("THE OTHER ROAD", {other.left, top, other.right, top + small + 2.0f}, small, kMuted);
    top += small + 6.0f;
    for (const ViewRow& row : v.rows) {
        if (row.selected) continue;
        c.Line(row.label, {other.left, top, other.right, top + panel.detailSize}, panel.detailSize * 0.85f, kPaper);
        top += panel.detailSize;
        if (!row.detail.empty()) {
            c.Line(row.detail, {other.left, top, other.right, top + small + 2.0f}, small, kMuted);
            top += small + 6.0f;
        }
    }
}

ImU32 FromArgb(std::uint32_t argb, ImU32 fallback) {
    const unsigned rgb = argb & 0xffffff;
    if (rgb == 0) return fallback;
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

// A framed word ("READY", "PRIVATE LOBBY"); its width.
float Chip(const Canvas& c, const std::string& text, float left, float top, float size, ImU32 color) {
    const float w = c.Width(text, size) + 18.0f;
    const Rect r{left, top, left + w, top + size + 8.0f};
    c.Slab(r, IM_COL32(20, 13, 8, 210), kChipSlant);
    c.SlabFrame(r, color, kChipSlant);
    c.Centred(text, r, size, color);
    return w;
}

// A bust filling `r` (cropped, never stretched); false when it has none.
bool DrawBust(const Canvas& c, int portrait, Rect r, ImU32 tint = IM_COL32(255, 255, 255, 255)) {
    if (portrait < 0) return false;
    const auto p = portraits::Get(overlay::FrameDevice(), portrait);
    if (!p.texture) return false;
    const Rect uv = browselayout::CoverUV(static_cast<float>(p.width), static_cast<float>(p.height), r.Width(), r.Height());
    c.draw->AddImage(static_cast<ImTextureID>(p.texture), c.At(r.left, r.top), c.At(r.right, r.bottom), {uv.left, uv.top},
                     {uv.right, uv.bottom}, tint);
    return true;
}

// An empty seat's silhouette (q-seat): a head and shoulders in the seat's box.
void DrawSilhouette(const Canvas& c, Rect r, ImU32 color) {
    const float w = r.Width(), h = r.Height();
    const float cx = (r.left + r.right) * 0.5f;
    c.draw->AddCircleFilled(c.At(cx, r.top + h * 0.38f), w * 0.17f * c.scale, color, 32);
    c.draw->AddRectFilled(c.At(cx - w * 0.3f, r.top + h * 0.62f), c.At(cx + w * 0.3f, r.bottom), color, w * 0.14f * c.scale,
                          ImDrawFlags_RoundCornersTop);
}

// The ping's colour: olive under 80 ms, yellow under 150, the accent under 250, rust beyond; muted when not known.
ImU32 PingColour(int ms) {
    return ms < 0 ? kMuted : ms < 80 ? kGreen : ms < 150 ? IM_COL32(242, 194, 48, 255) : ms < 250 ? kGold : IM_COL32(226, 65, 44, 255);
}

// The ping's bars and number (B3 "bars and the number"), at the right of `r`; the width it took.
float DrawPing(const Canvas& c, int ms, Rect r, float size) {
    const ImU32 color = PingColour(ms);
    const std::string text = ms >= 0 ? std::to_string(ms) + " ms" : "-- ms";
    const float textW = c.Width(text, size) + 2.0f;
    c.Line(text, {r.right - textW, r.top, r.right, r.bottom}, size, color, true);
    const float barW = std::max(3.0f, size * 0.22f), gap = std::max(2.0f, barW * 0.5f), h = size * 0.9f;
    const float barsW = barW * 4.0f + gap * 3.0f;
    float x = r.right - textW - 8.0f - barsW;
    const float base = (r.top + r.bottom + h) * 0.5f;
    const int lit = ms < 0 ? 0 : ms < 80 ? 4 : ms < 150 ? 3 : ms < 250 ? 2 : 1;  // online_lobby::PingBars
    constexpr float kHeights[4] = {0.3f, 0.55f, 0.78f, 1.0f};
    for (int k = 0; k < 4; ++k) {
        c.Fill({x, base - h * kHeights[k], x + barW, base}, k < lit ? color : kRowLine);
        x += barW + gap;
    }
    return textW + 8.0f + barsW;
}

// Group lobbies keep every seat in native order. The gold border stays on this PC's seat
// while the selection moves between the arena strip and the buttons.
void DrawPartyCard(const Canvas& c, const View& v, const Layout& panel, const nativemenu::LobbyCard& card, Rect box) {
    const bool compact = v.compact;
    const float pad = compact ? 6.0f : 10.0f;
    const float small = panel.detailSize * 0.72f;
    const float nameSize = panel.titleSize * (compact ? 0.67f : 0.74f);
    const Rect in{box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    c.Fill(box, card.empty ? kCell : kRow);
    c.Frame(box, card.mine ? kGold : kRowLine, card.mine ? 3.0f : 1.5f);
    const float head = in.top + small + 8.0f;
    float right = in.right;
    if (!card.empty && !card.state.empty()) {
        right -= c.Width(card.state, small) + 18.0f;
        Chip(c, card.state, right, in.top, small, card.ready ? kGreen : IM_COL32(255, 199, 77, 255));
    }
    c.Line(card.who, {in.left, in.top, right - 4.0f, head}, small, card.mine ? kGold : kMuted);
    const float mid = (in.left + in.right) * 0.5f;
    const float top = head + 4.0f;
    const float side = compact ? std::min(in.Height() * 0.7f, in.bottom - top)
                               : std::min(in.Width() * 0.78f, in.bottom - top - nameSize - 2.0f * small - 16.0f);
    const float x = compact ? in.left : mid - side * 0.5f;
    const Rect portrait{x, top, x + side, top + side};
    c.Fill(portrait, kCell);
    if (card.empty || !DrawBust(c, card.portrait, portrait)) DrawSilhouette(c, portrait, kRowLine);
    c.Frame(portrait, kRowLine);
    const float left = compact ? portrait.right + pad : in.left;
    const float y = compact ? top : portrait.bottom + 3.0f;
    const Rect name{left, y, in.right, y + nameSize + 4.0f};
    if (card.empty) {
        c.Title(card.state == "RESERVED" ? "RESERVED" : "OPEN SEAT", name, nameSize, kMuted);
        float at = name.bottom + 1.0f;
        for (const auto& action : card.actions) {
            const float size = small + 4.0f;
            if (at + size > in.bottom + 1.0f) break;
            const float w = c.Button(v, action.button, left, at, size);
            c.Line(action.label, {left + w + 6.0f, at, in.right, at + size}, small, action.dim ? kMuted : kGold);
            at += size + 1.0f;
        }
        return;
    }
    const ImU32 ink = card.mine ? kGold : kPaper;
    if (card.look && !card.look->Plain()) c.Named(card.name, card.look.get(), name, nameSize * 0.8f, ink, true, true);
    else c.Title(card.name, name, nameSize, ink);
    std::string pick = card.character;
    if (!card.skin.empty()) pick += " · " + card.skin;
    const Rect costume{left, name.bottom, in.right, name.bottom + small + 3.0f};
    c.Line(pick, costume, small, kDust);
    Rect foot{left, costume.bottom, in.right, in.bottom};
    if (!card.mine) foot.right -= DrawPing(c, card.ping, foot, small) + 6.0f;
    if (!card.missing.empty()) c.Line("MODEL MISSING", foot, small, kGold);
    else if (!card.bingo.empty()) FitLine(c, card.bingo, foot, small, kMuted);
    else if (!card.perks.empty()) FitLine(c, card.perks.front().name, foot, small, kGold);
    if (!card.seenAs.empty() || (!card.perks.empty() && (!card.missing.empty() || !card.bingo.empty()))) {
        const Rect seen{portrait.left, portrait.bottom - small - 6.0f, portrait.right, portrait.bottom};
        c.Fill(seen, IM_COL32(20, 13, 8, 215));
        FitLine(c, card.seenAs.empty() ? card.perks.front().name : card.seenAs, seen, small, kPaper);
    }
}

// A player's card in the face-off (L2, the user's answers 2026-12-10): the portrait big on the card's inner side, facing the
// other card's, the Steam name as the big title in the strip under it (L1); beside it who and their state, the character and
// skin, MODEL MISSING when this PC lacks the mod (L3, L4), the ping between the two, the perks and a line at the foot. An
// empty seat (q-seat) shows a silhouette, WAITING FOR A PARTNER, the time waited and how the lobby is listed; the host's, its
// shoulder buttons too (better join: LB POST ON DISCORD, RB's invite), each its button, word and the line under it.
void DrawLobbyCard(const Canvas& c, const View& v, const Layout& panel, const nativemenu::LobbyCard& card, Rect box, bool compact, bool right) {
    c.Slab(box, kRow, kRowSlant);
    // No gold on your own card (Moving in the lobby, 2026-12-24: the cards are no stops, and gold is the cursor's); its name says it.
    c.SlabFrame(box, kRowLine, kRowSlant, 2.0f);
    const float pad = compact ? 8.0f : 14.0f;
    const Rect in{box.left + pad + kRowSlant * 0.5f, box.top + pad, box.right - pad - kRowSlant * 0.5f, box.bottom - pad};
    const float nameSize = panel.titleSize * (compact ? 0.62f : 0.8f), nameH = nameSize + 12.0f;
    const float side = std::max(0.0f, std::min(in.Height() - nameH - 4.0f, in.Width() * 0.5f));
    const Rect portrait = right ? Rect{in.left, in.top, in.left + side, in.top + side} : Rect{in.right - side, in.top, in.right, in.top + side};
    const Rect strip{portrait.left, portrait.bottom + 4.0f, portrait.right, portrait.bottom + 4.0f + nameH};
    const float small = panel.detailSize * 0.72f;
    // The portrait: what this PC shows (L3 "fallback"), or the empty seat's silhouette.
    c.Fill(portrait, kCell);
    if (card.empty) {
        DrawSilhouette(c, portrait, kRowLine);
    } else if (!DrawBust(c, card.portrait, portrait)) {
        c.Centred("?", portrait, side * 0.4f, kRule);
    }
    if (!card.seenAs.empty()) {
        const Rect label{portrait.left, portrait.bottom - small - 10.0f, portrait.right, portrait.bottom};
        c.Fill(label, IM_COL32(20, 13, 8, 215));
        c.Centred(card.seenAs, label, small, kPaper);
    }
    c.Frame(portrait, kRule);
    // The name strip: the player's Steam name as the card's title.
    c.Fill(strip, IM_COL32(20, 13, 8, 230));
    const std::string name = card.empty ? std::string("WAITING FOR A PARTNER") : card.name;
    if (!card.empty && card.look && !card.look->Plain()) {
        c.Named(name, card.look.get(), {strip.left + 6.0f, strip.top + 2.0f, strip.right - 6.0f, strip.bottom - 2.0f}, nameSize * 0.8f,
                card.mine ? kGold : kPaper, true, true);
    } else {
        c.Title(name, {strip.left + 10.0f, strip.top, strip.right - 10.0f, strip.bottom}, card.empty ? nameSize * 0.7f : nameSize,
                card.empty ? kMuted : card.mine ? kGold : kPaper);
    }
    // The words beside it.
    const Rect text = right ? Rect{portrait.right + pad, in.top, in.right, in.bottom} : Rect{in.left, in.top, portrait.left - pad, in.bottom};
    const ImU32 stateColor = card.ready ? kGreen : IM_COL32(255, 199, 77, 255);
    float chipLeft = text.right;
    if (!card.state.empty()) {
        const float w = c.Width(card.state, small) + 18.0f;
        chipLeft = text.right - w;
        Chip(c, card.state, chipLeft, text.top, small, stateColor);
    }
    c.Line(card.who, {text.left, text.top, chipLeft - 6.0f, text.top + small + 8.0f}, small, kMuted);
    float y = text.top + small + (compact ? 12.0f : 18.0f);
    if (card.empty) {
        if (!card.listing.empty()) {
            Chip(c, card.listing, text.left, y, small, kGold);
            y += small + 16.0f;
        }
        if (!card.waited.empty()) {
            c.Line(card.waited, {text.left, y, text.right, y + panel.detailSize + 2.0f}, panel.detailSize * 0.9f, kPaper);
            y += panel.detailSize + 8.0f;
        }
        // The shoulder buttons (better join): above the line at the foot, each only while it fits.
        const float foot = card.footnote.empty() ? 0.0f : c.WrappedHeight(card.footnote, small, text.Width()) + 6.0f;
        const float label = panel.detailSize * 0.85f, glyph = label + 4.0f, each = glyph + small + (compact ? 6.0f : 12.0f);
        y += compact ? 2.0f : 6.0f;
        for (const nativemenu::SeatAction& a : card.actions) {
            if (y + each > in.bottom - foot) break;
            const float w = c.Button(v, a.button, text.left, y, glyph);
            const float x = text.left + (w > 0.0f ? w + 8.0f : 0.0f);
            c.Line(a.label, {x, y, text.right, y + glyph}, label, a.dim ? kMuted : kGold);
            c.Line(a.detail, {x, y + glyph + 2.0f, text.right, y + glyph + small + 4.0f}, small, a.dim ? kMuted : kDust);
            y += each;
        }
    }
    if (!card.character.empty()) {
        const float big = panel.rowSize * 1.05f;
        c.Line(card.character, {text.left, y, text.right, y + big + 2.0f}, big, kPaper);
        y += big + 4.0f;
        if (!card.skin.empty()) {
            c.Line(card.skin, {text.left, y, text.right, y + small + 2.0f}, small, kMuted);
            y += small + 4.0f;
        }
        y += compact ? 4.0f : 8.0f;
    }
    if (!card.record.empty()) {
        // The partner's record (the Online view's q-record): their highest Ascension, runs and best arena.
        c.Line(card.record, {text.left, y, text.right, y + small + 4.0f}, small, kDust);
        y += small + (compact ? 6.0f : 12.0f);
    }
    if (!card.bingo.empty()) {
        // Project Bingo online (desk project-bingo-online): this player's part of it, ready or what is missing.
        const bool ready = card.bingo.find("READY") != std::string::npos && card.bingo.find("NO ") == std::string::npos;
        c.Line("PROJECT BINGO   " + card.bingo, {text.left, y, text.right, y + small + 4.0f}, small, ready ? kGreen : kDust);
        y += small + (compact ? 6.0f : 12.0f);
    }
    if (!card.missing.empty()) {
        Chip(c, "MODEL MISSING", text.left, y, small, IM_COL32(226, 65, 44, 255));
        y += small + 14.0f;
        const float h = c.WrappedHeight(card.missing, small, text.Width());
        c.Block(card.missing, {text.left, y, text.right, y + h + 2.0f}, small, kShort);
        y += h + 8.0f;
    }
    if (card.ping >= 0) {
        c.Line("PING", {text.left, y, text.right, y + small + 4.0f}, small, kMuted);
        DrawPing(c, card.ping, {text.left, y, text.right, y + small + 4.0f}, small);
        y += small + 12.0f;
    }
    const float footH = card.footnote.empty() ? 0.0f : c.WrappedHeight(card.footnote, small, text.Width());
    const float footTop = in.bottom - footH;
    const float perkSize = panel.detailSize * 0.8f, icon = perkSize + 4.0f, lineH = icon + (compact ? 3.0f : 7.0f);
    for (const nativemenu::LobbyPerk& perk : card.perks) {
        if (y + icon > footTop - 4.0f) break;
        c.Icon(perk.icon, text.left, y, icon, IM_COL32(255, 255, 255, 255));
        const float rarityW = text.Width() > 200.0f ? c.Width(perk.rarity, small) + 2.0f : 0.0f;
        if (rarityW > 0.0f) c.Line(perk.rarity, {text.right - rarityW, y, text.right, y + icon}, small, FromArgb(perk.color, kMuted), true);
        c.Line(perk.name, {text.left + icon + 8.0f, y, text.right - rarityW - 8.0f, y + icon}, perkSize,
               rarityW > 0.0f ? kPaper : FromArgb(perk.color, kPaper));
        y += lineH;
    }
    if (footH > 0.0f) c.Block(card.footnote, {text.left, footTop, text.right, in.bottom + 2.0f}, small, kMuted);
}

// The Rogue lobby (Lobby B refined): the first arena's picture with its name and chips, the two cards, the action bar.
// A strip tile's value arrows (an editable tile's, under the cursor): a triangle each side of `r`'s middle, dim at an end.
void DrawTileArrows(const Canvas& c, Rect r, float size, bool atStart, bool atEnd) {
    const float mid = (r.top + r.bottom) * 0.5f, half = size * 0.32f, deep = size * 0.42f;
    const float lx = r.left + 4.0f, rx = r.right - 4.0f;
    c.draw->AddTriangleFilled(c.At(lx, mid), c.At(lx + deep, mid - half), c.At(lx + deep, mid + half), atStart ? kRule : kGold);
    c.draw->AddTriangleFilled(c.At(rx, mid), c.At(rx - deep, mid - half), c.At(rx - deep, mid + half), atEnd ? kRule : kGold);
}

// The run's strip (the Online view's pick "strip", 2026-12-24): its tiles, the cursor's framed (with its arrows for the mouse when
// the host may change it and no list is open), each tile's tag (THE HOST'S, a change's CHANGED a » b, ABOVE YOUR HIGHEST), and
// the line under them: the cursor's help on the left, its moves as prompts on the right (Moving in the lobby, 2026-12-24).
void DrawLobbyStrip(const Canvas& c, const Layout& panel, const View& v, const lobbylayout::Layout& l) {
    const float small = panel.detailSize * 0.72f, label = panel.detailSize * 0.66f;
    const float valueSize = panel.titleSize * (v.compact ? 0.55f : 0.74f);
    const int cursor = v.lobby.stripCursor;
    for (std::size_t i = 0; i < l.tiles.size() && i < v.lobby.strip.size(); ++i) {
        const nativemenu::LobbyTile& t = v.lobby.strip[i];
        const Rect r = l.tiles[i];
        const bool on = static_cast<int>(i) == cursor;
        c.Slab(r, on ? IM_COL32(61, 36, 18, 245) : kRow, kTileSlant);
        if (t.stage >= 0 && c.Picture(t.stage, r, IM_COL32(255, 255, 255, 150))) {
            // ARENA's picture clear on the right, dark under the words.
            c.draw->AddRectFilledMultiColor(c.At(r.left, r.top), c.At(r.right, r.bottom), IM_COL32(39, 25, 16, 245), IM_COL32(39, 25, 16, 90),
                                            IM_COL32(39, 25, 16, 90), IM_COL32(39, 25, 16, 245));
        }
        const float pad = v.compact ? 6.0f : 12.0f;
        const Rect in{r.left + pad + kTileSlant * 0.5f, r.top + (v.compact ? 3.0f : 8.0f), r.right - pad - kTileSlant * 0.5f, r.bottom - 4.0f};
        // The label, and the tag at the right of its line.
        float tagLeft = in.right;
        if (!t.tag.empty()) {
            const ImU32 tagColour = t.flash || t.warn ? IM_COL32(226, 65, 44, 255) : kMuted;
            const float w = std::min(c.Width(t.tag, small) + 14.0f, in.Width() * 0.75f);
            tagLeft = in.right - w;
            const Rect tag{tagLeft, in.top, in.right, in.top + small + 6.0f};
            if (t.flash || t.warn) {
                c.Slab(tag, tagColour, kChipSlant * 0.6f);
                c.Centred(t.tag, tag, small, kPaper);
            } else {
                c.Line(t.tag, tag, small, tagColour, true);
            }
        }
        c.Line(t.label, {in.left, in.top, tagLeft - 6.0f, in.top + small + 6.0f}, label, on ? kGold : kMuted);
        // The value, between its arrows on an editable tile under the cursor.
        const float valueTop = in.top + small + (v.compact ? 6.0f : 10.0f);
        Rect value{in.left, valueTop, in.right, valueTop + valueSize + 4.0f};
        if (on && v.lobby.stripEditable && v.input == prompts::Input::Mouse && v.lobby.dropTile < 0) {
            DrawTileArrows(c, {r.left + kTileSlant * 0.5f, value.top, r.right - kTileSlant * 0.5f, value.bottom}, valueSize, t.atStart, t.atEnd);
            value.left += valueSize * 0.5f;
            value.right -= valueSize * 0.5f;
        }
        c.Title(t.value, value, valueSize, t.flash ? IM_COL32(255, 199, 77, 255) : kPaper);
        if (!v.compact && !t.sub.empty())
            c.Line(t.sub, {in.left, value.bottom + 2.0f, in.right, value.bottom + small + 6.0f}, small, kDust);
        c.SlabFrame(r, on ? kGold : t.flash ? IM_COL32(226, 65, 44, 255) : kRowLine, kTileSlant, on || t.flash ? 2.0f : 1.0f);
    }
    // The line: the cursor's help (its driver's words: the tile's, the list's highlighted choice's, the bar's action's, LEAVE?),
    // a warning tile's edge in red; the moves the cursor has there at its right, as the player's pad, keys or mouse show them.
    const bool onTile = cursor >= 0 && cursor < static_cast<int>(v.lobby.strip.size());
    const std::string& line = v.lobby.stripLine;
    const bool warn = onTile && v.lobby.dropTile < 0 && v.lobby.strip[static_cast<std::size_t>(cursor)].warn;
    const auto hints = lobbynav::HintPrompts(v.lobby.hints, v.input, v.confirmIsB, v.confirmKey, v.backKey);
    if (!line.empty() || !hints.empty()) {
        const float size = panel.detailSize * (v.compact ? 0.66f : 0.78f);
        c.Fill(l.stripLine, IM_COL32(18, 12, 7, 235));
        c.Fill({l.stripLine.left, l.stripLine.top, l.stripLine.left + 4.0f, l.stripLine.bottom}, warn ? IM_COL32(226, 65, 44, 255) : kGold);
        const float prompts = hints.empty() ? 0.0f
                                            : c.Prompts(hints, {l.stripLine.left + 14.0f, l.stripLine.top, l.stripLine.right - 8.0f, l.stripLine.bottom},
                                                        size, kMuted);
        std::string words = intermissionlayout::Reflow(line);
        std::replace(words.begin(), words.end(), '\n', ' ');
        c.Line(words, {l.stripLine.left + 14.0f, l.stripLine.top, l.stripLine.right - 8.0f - (prompts > 0.0f ? prompts + 18.0f : 0.0f), l.stripLine.bottom},
               size, kPaper);
    }
}

// A strip tile's open list (Moving in the lobby's "A drop-down of its choices", 2026-12-24; lobby_layout.h MakeDrop): its rows
// over the cards, the highlighted one gold, the value now marked NOW, a mark at the top and the foot while more are above or
// below. Drawn after everything else in the lobby.
void DrawLobbyDrop(const Canvas& c, const Layout& panel, const View& v, const lobbylayout::Layout& l) {
    const int tile = v.lobby.dropTile;
    if (tile < 0 || tile >= static_cast<int>(v.lobby.strip.size())) return;
    const nativemenu::LobbyTile& t = v.lobby.strip[static_cast<std::size_t>(tile)];
    const auto d = lobbylayout::MakeDrop(l, tile, static_cast<int>(t.choices.size()), v.lobby.dropCursor, v.compact, v.lobby.dropFirst);
    if (d.rows.empty()) return;
    c.Fill({d.box.left + 6.0f, d.box.top + 6.0f, d.box.right + 6.0f, d.box.bottom + 6.0f}, IM_COL32(0, 0, 0, 120));
    c.Fill(d.box, IM_COL32(24, 16, 10, 250));
    // Its tile's edge carried down to it: the list is that tile's.
    const Rect& from = l.tiles[static_cast<std::size_t>(tile)];
    c.Fill({std::max(from.left, d.box.left) + 10.0f, from.bottom, std::max(from.left, d.box.left) + 13.0f, d.box.top}, kGold);
    c.Frame(d.box, kGold);
    const float valueSize = panel.rowSize * (v.compact ? 0.78f : 0.9f), small = panel.detailSize * 0.72f;
    const float pad = v.compact ? 8.0f : 14.0f;
    for (std::size_t i = 0; i < d.rows.size(); ++i) {
        const int at = d.first + static_cast<int>(i);
        if (at < 0 || at >= static_cast<int>(t.choices.size())) break;
        const nativemenu::LobbyChoice& ch = t.choices[static_cast<std::size_t>(at)];
        const Rect r = d.rows[i];
        const bool on = at == v.lobby.dropCursor;
        if (on) c.Fill({r.left + 3.0f, r.top + 1.0f, r.right - 3.0f, r.bottom - 1.0f}, kGold);
        float right = r.right - pad;
        if (ch.now) {
            const float w = c.Width("NOW", small) + 4.0f;
            c.Line("NOW", {right - w, r.top, right, r.bottom}, small, on ? kInk : kGold, true);
            right -= w + 12.0f;
        }
        const float valueW = std::min(c.Width(ch.value, valueSize) + 2.0f, (right - r.left - pad) * 0.62f);
        c.Line(ch.value, {r.left + pad, r.top, r.left + pad + valueW, r.bottom}, valueSize, on ? kInk : kPaper);
        if (!ch.detail.empty())
            c.Line(ch.detail, {r.left + pad + valueW + 12.0f, r.top, right, r.bottom}, small, on ? kInk : kDust, true);
    }
    // More above or below: a small triangle in the list's top or foot.
    const float mid = (d.box.left + d.box.right) * 0.5f, half = d.mark * 0.45f;
    if (d.moreAbove) {
        const float y = d.box.top + d.mark * 0.5f;
        c.draw->AddTriangleFilled(c.At(mid, y - half * 0.6f), c.At(mid + half, y + half * 0.6f), c.At(mid - half, y + half * 0.6f), kGold);
    }
    if (d.moreBelow) {
        const float y = d.box.bottom - d.mark * 0.5f;
        c.draw->AddTriangleFilled(c.At(mid - half, y - half * 0.6f), c.At(mid + half, y - half * 0.6f), c.At(mid, y + half * 0.6f), kGold);
    }
}

// The lobby's countdown on the whole screen (the Countdown workshop, answered 2026-12-25: "C · The whole screen", "A · Each
// number pops, the bar runs down"; lobby_countdown.h decides what shows): the lobby darkens, STARTING IN over a huge number
// that lands big and settles each second, both players' names under it, the bar draining over the whole count and how to stop
// it (Y UNREADY TO STOP); then GO, STARTING THE ARENA, or COUNT STOPPED and who stopped it. Grows with MENU TEXT.
void DrawLobbyCount(const Canvas& c, const Layout& panel, const View& v) {
    const nativemenu::LobbyCount& n = v.lobby.count;
    if (!n.shown) return;
    constexpr ImU32 kStop = IM_COL32(226, 65, 44, 255);  // the warning red (kRust)
    const float grow = panel.detailSize / 20.0f, mid = 640.0f;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    c.draw->PushClipRectFullScreen();
    c.draw->AddRectFilled({0.0f, 0.0f}, display, IM_COL32(12, 7, 3, 214));
    // A hazard band across the top and the bottom of the block (Kijuju Heat's stripes), red while stopped; edge to edge on a
    // screen wider (or taller) than the menus' 16:9.
    const ImU32 band = Fade(n.stopped ? kStop : kGold, 0.55f);
    const float edgeL = -c.x / c.scale, edgeR = (display.x - c.x) / c.scale;
    c.Stripes({edgeL, 118.0f, edgeR, 124.0f}, band);
    c.Stripes({edgeL, 640.0f, edgeR, 646.0f}, band);
    // Over the number.
    const float topSize = 44.0f * grow;
    if (!n.top.empty()) {
        ImFont* font = c.Display(topSize);
        const float w = font->CalcTextSizeA(topSize, FLT_MAX, 0, n.top.c_str()).x;
        c.draw->AddText(font, topSize * c.scale, c.At(mid - w * 0.5f, 196.0f - topSize), kDust, n.top.c_str());
    }
    // The number (or GO, LOADING, COUNT STOPPED): its own large face for the digits and GO, the titles' for the words.
    const bool digits = !n.big.empty() && n.big.find_first_not_of("0123456789") == std::string::npos;
    const bool go = n.go;
    float bigSize = digits ? 300.0f : go ? 230.0f : n.stopped ? 104.0f : 120.0f;
    bigSize *= 0.9f + 0.1f * grow;
    const float bigMid = digits || go ? 352.0f : 344.0f;
    if (!n.big.empty()) {
        ImFont* font = (digits || go) && overlay::CountFont() ? overlay::CountFont() : c.Display(bigSize);
        float w = font->CalcTextSizeA(bigSize, FLT_MAX, 0, n.big.c_str()).x;
        float size = bigSize;
        if (w > 1180.0f) {  // a long word at the biggest MENU TEXT: fit the screen
            size *= 1180.0f / w;
            w = 1180.0f;
        }
        const ImU32 colour = n.stopped ? kStop : go ? kGreen : digits ? kGold : kPaper;
        // Anton's capitals fill about 0.74 of the size from the top's line: centre that on bigMid.
        const float top = bigMid - size * 0.5f - size * 0.06f;
        const ImVec2 at = c.At(mid, bigMid);
        const int start = c.draw->VtxBuffer.Size;
        // A dark copy under it, a little lower, so the number stands off the lobby behind.
        c.draw->AddText(font, size * c.scale, c.At(mid - w * 0.5f + 6.0f, top + 8.0f), IM_COL32(0, 0, 0, 150), n.big.c_str());
        c.draw->AddText(font, size * c.scale, c.At(mid - w * 0.5f, top), colour, n.big.c_str());
        // The pop: lands 1.45 times as big and settles in 0.32 s (easing out, a touch past 1), fading in over its first 0.1 s.
        const float t = std::max(n.age, 0.0f);
        float s = 1.0f, alpha = 1.0f;
        if (t < 0.32f) {
            const float k = t / 0.32f, u = k - 1.0f;
            s = 1.0f + 0.45f * (1.0f - (1.0f + 2.70158f * u * u * u + 1.70158f * u * u));
            alpha = std::clamp(t / 0.1f, 0.0f, 1.0f);
        }
        if (s != 1.0f || alpha < 1.0f) TransformVertices(c.draw, start, at, s, s, 0.0f, 0.0f, 0.0f, alpha);
    }
    // Under the number: both players' names, the stop's who or the start's wait (closer under a word than under a number).
    float y = digits || go ? 488.0f : std::min(488.0f, bigMid + bigSize * 0.5f + 40.0f);
    const float lineSize = 30.0f * grow;
    if (!n.line.empty()) {
        c.Centred(n.line, {0.0f, y, 1280.0f, y + lineSize + 6.0f}, lineSize, n.stopped ? kPaper : kMuted);
        y += lineSize + 18.0f;
    } else if (v.lobby.cards.size() > 2 && !n.stopped) {
        std::string names;
        for (const auto& card : v.lobby.cards) {
            if (card.empty) continue;
            if (!names.empty()) names += "   +   ";
            names += card.name;
        }
        c.Centred(names, {64.0f, y, 1216.0f, y + lineSize + 6.0f}, lineSize, kPaper);
        y += lineSize + 18.0f;
    } else if (v.lobby.cards.size() == 2 && !n.stopped) {
        const auto name = [](const nativemenu::LobbyCard& card) {
            std::string out = card.name.empty() ? (card.mine ? std::string("YOU") : std::string("PARTNER")) : card.name;
            for (char& ch : out) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
            return out;
        };
        const std::string a = name(v.lobby.cards[0]), b = name(v.lobby.cards[1]);
        const float gap = 22.0f, plus = c.Width("+", lineSize), wa = c.Width(a, lineSize), wb = c.Width(b, lineSize);
        float x = mid - (wa + gap * 2.0f + plus + wb) * 0.5f;
        const Rect row{0.0f, y, 1280.0f, y + lineSize + 6.0f};
        c.Line(a, {x, row.top, x + wa + 1.0f, row.bottom}, lineSize, kPaper);
        x += wa + gap;
        c.Line("+", {x, row.top, x + plus + 1.0f, row.bottom}, lineSize, kGold);
        x += plus + gap;
        c.Line(b, {x, row.top, x + wb + 1.0f, row.bottom}, lineSize, kPaper);
        y += lineSize + 18.0f;
    }
    // The bar: the whole count's length, draining to the left.
    if (n.left >= 0.0f) {
        const float half = 300.0f, h = 12.0f;
        const Rect track{mid - half, y, mid + half, y + h};
        c.Slab(track, IM_COL32(58, 38, 22, 255), kChipSlant);
        const float k = std::clamp(n.left, 0.0f, 1.0f);
        if (k > 0.0f) c.Slab({track.left, track.top, track.left + std::max(track.Width() * k, kChipSlant * 2.0f), track.bottom}, kGold, kChipSlant);
        y += h + 16.0f;
    }
    // How to stop it: Y UNREADY TO STOP (the pad's glyph, or the key the player uses).
    if (n.hint) {
        const float size = 22.0f * grow, button = size * 1.25f;
        const std::string words = "UNREADY TO STOP";
        const float ww = c.Width(words, size), bw = c.ButtonWidth(v, "Y", button);
        const float left = mid - (bw + (bw > 0.0f ? 10.0f : 0.0f) + ww) * 0.5f;
        const float drawn = c.Button(v, "Y", left, y, button);
        const float wordsLeft = left + (drawn > 0.0f ? drawn + 10.0f : 0.0f);
        c.Line(words, {wordsLeft, y, wordsLeft + ww + 1.0f, y + button}, size, kMuted);
    }
    c.draw->PopClipRect();
}

void DrawLobby(const Canvas& c, const Layout& panel, const View& v) {
    const auto actions = LobbyActions(v);
    const bool strip = !v.lobby.strip.empty();
    const auto l = lobbylayout::Make(panel, static_cast<int>(actions.size()), v.compact,
                                     static_cast<int>(v.lobby.strip.size()), static_cast<int>(v.lobby.cards.size()));
    const float pad = v.compact ? 8.0f : 18.0f;
    const float titleSize = panel.titleSize * (v.compact ? 0.62f : 0.78f), small = panel.detailSize * 0.72f;
    if (strip) {
        // The title line: the lobby's title, its chips after it (the arena's picture is ARENA's tile's).
        const float lineTitle = std::min(titleSize, l.banner.Height() - 6.0f);
        const float titleW = std::min(c.Width(v.lobby.title, lineTitle) * 1.1f + 8.0f, l.banner.Width() * 0.5f);
        c.Title(v.lobby.title, {l.banner.left, l.banner.top, l.banner.left + titleW, l.banner.bottom}, lineTitle, kPaper);
        float x = l.banner.left + titleW + 14.0f;
        const float chipTop = (l.banner.top + l.banner.bottom - small - 8.0f) * 0.5f;
        for (const std::string& chip : v.lobby.chips) {
            if (x + c.Width(chip, small) + 18.0f > l.banner.right) break;
            x += Chip(c, chip, x, chipTop, small, kGold) + 8.0f;
        }
        DrawLobbyStrip(c, panel, v, l);
    } else {
        c.Fill(l.banner, kCell);
        if (c.Picture(v.lobby.stage, l.banner, IM_COL32(255, 255, 255, 190))) {
            // Dark on the left for the words, the picture clear on the right.
            c.draw->AddRectFilledMultiColor(c.At(l.banner.left, l.banner.top), c.At(l.banner.right, l.banner.bottom), IM_COL32(14, 9, 5, 235),
                                            IM_COL32(14, 9, 5, 30), IM_COL32(14, 9, 5, 30), IM_COL32(14, 9, 5, 235));
        }
        c.Frame(l.banner, kRule);
        c.Line(v.lobby.title, {l.banner.left + pad, l.banner.top + pad * 0.7f, l.banner.right - pad, l.banner.top + pad * 0.7f + titleSize + 4.0f},
               titleSize, kPaper);
        float x = l.banner.left + pad;
        const float chipTop = l.banner.bottom - pad * 0.7f - small - 8.0f;
        for (const std::string& chip : v.lobby.chips) {
            if (x + c.Width(chip, small) + 18.0f > l.banner.right - pad) break;
            x += Chip(c, chip, x, chipTop, small, kGold) + 8.0f;
        }
    }
    for (std::size_t i = 0; i < std::min(l.cards.size(), v.lobby.cards.size()); ++i) {
        if (v.lobby.cards.size() > 2) DrawPartyCard(c, v, panel, v.lobby.cards[i], l.cards[i]);
        else DrawLobbyCard(c, v, panel, v.lobby.cards[i], l.cards[i], v.compact, i == 1);
    }
    if (v.lobby.cards.size() == 2) {
        // The face-off's mark between the two portraits.
        const float size = panel.detailSize * 0.8f, mid = (l.cards[0].right + l.cards[1].left) * 0.5f;
        const float w = c.Width("CO-OP", size) + 22.0f, y = l.cards[0].top + l.cards[0].Height() * 0.42f;
        const Rect mark{mid - w * 0.5f, y - size * 0.5f - 6.0f, mid + w * 0.5f, y + size * 0.5f + 6.0f};
        c.Slab(mark, IM_COL32(20, 13, 8, 245), kChipSlant);
        c.SlabFrame(mark, kGold, kChipSlant, 2.0f);
        c.Centred("CO-OP", mark, size, kGold);
    }
    // The bar: each action's button and word; one that is done or closed now is dimmed.
    const float word = panel.detailSize * 0.82f;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const ViewRow& row = *actions[i];
        const Rect r = l.actions[i];
        const bool selected = row.selected && v.lobby.stripCursor < 0;  // the strip has the cursor: no action is lit
        c.Slab(r, selected ? kGold : kRow, kChipSlant);
        c.SlabFrame(r, selected ? kGold : kRowLine, kChipSlant, selected ? 2.0f : 1.0f);
        const float size = r.Height() * 0.6f;
        float left = r.left + 9.0f + kChipSlant * 0.5f;
        if (const float w = c.Button(v, row.button, left, (r.top + r.bottom - size) * 0.5f, size); w > 0.0f) left += w + 10.0f;
        c.Line(row.label, {left, r.top, r.right - 8.0f, r.bottom}, word, row.locked ? kMuted : selected ? kInk : kPaper);
        if (row.locked) c.Slab(r, IM_COL32(20, 13, 8, 130), kChipSlant);
    }
    c.Line(v.lobby.note, {l.note.left + 8.0f, l.note.top, l.note.right, l.note.bottom}, small, kMuted, true);
    if (strip) DrawLobbyDrop(c, panel, v, l);
    DrawLobbyCount(c, panel, v);
}

// ONLINE CO-OP's doors (the Online view's pick "doors", 2026-12-24; doors_layout.h): the saved run's banner (A, and Y's
// ABANDON on it), the three big doors with their icon, name, line and count, the two small ones, a test build's thin rows.
void DrawDoors(const Canvas& c, const Layout& panel, const View& v) {
    const auto l = doorslayout::Make(panel, DoorKeys(v), v.compact);
    const float small = panel.detailSize * 0.72f, line = panel.detailSize * (v.compact ? 0.66f : 0.8f);
    for (std::size_t i = 0; i < v.rows.size() && i < l.kinds.size(); ++i) {
        const ViewRow& row = v.rows[i];
        const Rect r = l.boxes[i];
        const bool on = row.selected;
        const ImU32 words = row.locked ? kMuted : kPaper;
        switch (l.kinds[i]) {
            case doorslayout::Kind::Banner: {
                c.Slab(r, on ? IM_COL32(61, 36, 18, 245) : kRow, kRowSlant);
                if (c.Picture(row.stage, r, IM_COL32(255, 255, 255, 160))) {
                    c.draw->AddRectFilledMultiColor(c.At(r.left, r.top), c.At(r.right, r.bottom), IM_COL32(39, 25, 16, 250), IM_COL32(39, 25, 16, 70),
                                                    IM_COL32(39, 25, 16, 70), IM_COL32(39, 25, 16, 250));
                }
                const float pad = v.compact ? 8.0f : 18.0f;
                const Rect in{r.left + pad + kRowSlant * 0.5f, r.top + pad * 0.6f, r.right - pad, r.bottom - pad * 0.6f};
                c.Line(row.label, {in.left, in.top, in.right, in.top + small + 6.0f}, small, on ? kGold : kMuted);
                const float big = panel.titleSize * (v.compact ? 0.6f : 0.92f);
                const float bigTop = in.top + small + (v.compact ? 4.0f : 8.0f);
                c.Title(row.detail.empty() ? row.label : row.detail, {in.left, bigTop, in.right - 200.0f, bigTop + big + 4.0f}, big, words);
                if (!v.compact) c.Line(intermissionlayout::Reflow(row.help), {in.left, bigTop + big + 8.0f, in.right - 220.0f, in.bottom}, small, kMuted);
                // A on the banner itself (top right), Y's ABANDON under it.
                const float size = v.compact ? 16.0f : 24.0f;
                float x = in.right;
                const float w = c.Width("CONTINUE", line) + 6.0f;  // a little room: no "CONTIN..." at the smallest size
                c.Line("CONTINUE", {x - w, in.top, x, in.top + size}, line, kPaper, true);
                c.Button(v, "A", x - w - 8.0f, in.top, size, true);
                c.SlabFrame(r, on ? kGold : kRowLine, kRowSlant, on ? 2.0f : 1.0f);
                break;
            }
            case doorslayout::Kind::Abandon: {
                const float size = r.Height() * 0.7f;
                const float w = c.Width(row.label, line) + 6.0f;
                c.Line(row.label, {r.right - w, r.top, r.right, r.bottom}, line, kPaper, true);
                c.Button(v, "Y", r.right - w - 8.0f, (r.top + r.bottom - size) * 0.5f, size, true);
                break;
            }
            case doorslayout::Kind::Big: {
                c.Slab(r, on ? IM_COL32(61, 36, 18, 245) : kRow, kTileSlant);
                if (row.stage >= 0 && c.Picture(row.stage, {r.left, r.top + r.Height() * 0.45f, r.right, r.bottom}, IM_COL32(255, 255, 255, 90))) {
                    // HOST's last arena, faint under its foot.
                    c.draw->AddRectFilledMultiColor(c.At(r.left, r.top + r.Height() * 0.45f), c.At(r.right, r.bottom), IM_COL32(39, 25, 16, 255),
                                                    IM_COL32(39, 25, 16, 255), IM_COL32(39, 25, 16, 120), IM_COL32(39, 25, 16, 120));
                }
                const float pad = v.compact ? 8.0f : 20.0f;
                const Rect in{r.left + pad + kTileSlant * 0.5f, r.top + pad, r.right - pad - kTileSlant * 0.5f, r.bottom - pad * 0.8f};
                const float icon = v.compact ? 26.0f : 52.0f;
                c.Icon(row.icon, in.left, in.top, icon, row.locked ? kMuted : on ? kGold : kDust);
                const float name = panel.titleSize * (v.compact ? 0.62f : 0.9f);
                const float nameTop = in.top + icon + (v.compact ? 4.0f : 12.0f);
                c.Title(row.label, {in.left, nameTop, in.right, nameTop + name + 4.0f}, name, on ? kGold : words);
                const float detailH = row.detail.empty() ? 0.0f : small + 8.0f;
                if (!v.compact)
                    c.Block(row.help, {in.left, nameTop + name + 10.0f, in.right, in.bottom - detailH - 4.0f}, line, row.locked ? kMuted : kPaper);
                if (!row.detail.empty()) c.Line(row.detail, {in.left, in.bottom - small - 6.0f, in.right, in.bottom}, small, kDust);
                c.SlabFrame(r, on ? kGold : kRowLine, kTileSlant, on ? 2.0f : 1.0f);
                if (row.locked) c.Slab(r, IM_COL32(20, 13, 8, 120), kTileSlant);
                break;
            }
            case doorslayout::Kind::Small: {
                c.Slab(r, on ? IM_COL32(61, 36, 18, 245) : kRow, kTileSlant);
                const float pad = v.compact ? 6.0f : 16.0f;
                const Rect in{r.left + pad + kTileSlant * 0.5f, r.top + pad * 0.6f, r.right - pad - kTileSlant * 0.5f, r.bottom - pad * 0.6f};
                const float icon = std::min(in.Height(), v.compact ? 24.0f : 44.0f);
                c.Icon(row.icon, in.left, (in.top + in.bottom - icon) * 0.5f, icon, row.locked ? kMuted : on ? kGold : kDust);
                const float x = in.left + icon + (v.compact ? 8.0f : 16.0f);
                const float name = panel.titleSize * (v.compact ? 0.5f : 0.66f);
                const float detailW = row.detail.empty() ? 0.0f : c.Width(row.detail, small) + 12.0f;
                c.Title(row.label, {x, in.top, in.right - detailW, in.top + name + 4.0f}, name, on ? kGold : words);
                if (!row.detail.empty()) c.Line(row.detail, {in.right - detailW, in.top, in.right, in.top + name + 4.0f}, small, kDust, true);
                if (!v.compact)
                    c.Line(intermissionlayout::Reflow(row.help), {x, in.top + name + 8.0f, in.right, in.bottom}, small, kMuted);
                c.SlabFrame(r, on ? kGold : kRowLine, kTileSlant, on ? 2.0f : 1.0f);
                if (row.locked) c.Slab(r, IM_COL32(20, 13, 8, 120), kTileSlant);
                break;
            }
            case doorslayout::Kind::Extra: {
                c.Slab(r, on ? kGold : kRow, kChipSlant);
                c.SlabFrame(r, on ? kGold : kRowLine, kChipSlant);
                const std::string value = !row.value.empty() ? row.value : row.detail;
                const float valueW = value.empty() ? 0.0f : c.Width(value, small) + 10.0f;
                const Rect in{r.left + 10.0f + kChipSlant * 0.5f, r.top, r.right - 8.0f - kChipSlant * 0.5f, r.bottom};
                c.Line(row.label, {in.left, in.top, in.right - valueW, in.bottom}, small, row.locked ? kMuted : on ? kInk : kPaper);
                if (!value.empty()) c.Line(value, {in.right - valueW, in.top, in.right, in.bottom}, small, on ? kInk : kDust, true);
                break;
            }
            case doorslayout::Kind::Hidden: break;
        }
    }
}

// The route vote's draw on the loading card (votedraw; the user's pick C "Slant Split" on the canvas "Split Vote
// Animation", 2026-11-30): where it is now. Played once a draw (its id), from the first frame the card shows it.
struct VoteDrawNow {
    bool active = false;      // a draw for this card (its stage is one of the two votes)
    bool agreed = false;      // both voted for this map
    bool done = false;        // the winner fills the card
    int winner = 0;           // the seat whose vote won
    float x = 0.5f;           // the divider, a share of the width (P2's map right of it)
    float since = 0.0f;       // seconds since the draw began
    float doneSince = -1.0f;  // seconds since the winner filled the card, or since an agreed draw's stamp is due
};
VoteDrawNow VoteDrawOf(const View& v) {
    VoteDrawNow s;
    const auto& d = v.draw;
    if (!d.id || d.stages[0] < 0 || d.stages[1] < 0 || v.stage < 0 || (v.stage != d.stages[0] && v.stage != d.stages[1])) return s;
    static std::uint32_t shownId = 0;
    static double startedAt = 0.0;
    const double now = ImGui::GetTime();
    if (d.id != shownId) {
        shownId = d.id;
        startedAt = now;
    }
    s.active = true;
    s.since = static_cast<float>(now - startedAt);
    s.agreed = d.stages[0] == d.stages[1];
    s.winner = v.stage == d.stages[1] && !s.agreed ? 1 : 0;
    if (s.agreed) {
        s.done = true;
        s.doneSince = s.since - votedraw::kAgreedStampAt;
        return s;
    }
    s.x = votedraw::Divider(s.since, s.winner == 1, s.done);
    if (s.done) s.doneSince = s.since - votedraw::Length();
    return s;
}

std::string UpperText(std::string text) {
    for (auto& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    return text;
}

// The loading card (2026-11-29): the arena's picture across the panel, its name over it, the help, a turning ring and a
// tip about the run. After a route vote online the card first plays its draw (VoteDrawOf).
void DrawLoading(const Canvas& c, const Layout& panel, const View& v) {
    const float left = panel.list.left, right = panel.help.right, top = panel.list.top;
    const float pictureH = std::min((right - left) / portraits::kStageAspect, 360.0f);
    const Rect picture{left, top, right, top + pictureH};
    const VoteDrawNow draw = VoteDrawOf(v);
    const bool splitting = draw.active && !draw.done;
    const ImU32 tint = IM_COL32(255, 255, 255, 235);
    const float slant = pictureH * 0.088f;  // the divider's lean: half of it either side of its middle
    const float divider = picture.left + draw.x * picture.Width();
    c.Fill(picture, kCell);
    bool pictured = false;
    if (splitting) {
        // Both votes: P1's map whole, P2's right of the slanted divider.
        pictured = c.Picture(v.draw.stages[0], picture, tint);
        pictured = c.PictureRightOf(v.draw.stages[1], picture, divider + slant, divider - slant, tint) || pictured;
    } else {
        pictured = c.Picture(v.stage, picture, tint);
    }
    if (pictured) {
        c.draw->AddRectFilledMultiColor(c.At(picture.left, picture.top + pictureH * 0.45f), c.At(picture.right, picture.bottom),
                                        IM_COL32(14, 9, 5, 0), IM_COL32(14, 9, 5, 0), IM_COL32(14, 9, 5, 235), IM_COL32(14, 9, 5, 235));
    }
    if (splitting) {
        // The divider: a glow and a hot bar along its lean.
        constexpr float kGlow[3][2] = {{11.0f, 0.18f}, {6.0f, 0.35f}, {2.5f, 1.0f}};
        c.draw->PushClipRect(c.At(picture.left, picture.top - 8.0f), c.At(picture.right, picture.bottom + 8.0f), true);
        for (const auto& g : kGlow) {
            const ImU32 col = g[1] < 1.0f ? Fade(kGold, g[1]) : IM_COL32(255, 208, 138, 255);
            c.draw->AddQuadFilled(c.At(divider + slant - g[0], picture.top - 6.0f), c.At(divider + slant + g[0], picture.top - 6.0f),
                                  c.At(divider - slant + g[0], picture.bottom + 6.0f), c.At(divider - slant - g[0], picture.bottom + 6.0f), col);
        }
        c.draw->PopClipRect();
    }
    c.Frame(picture, draw.active && draw.done ? (draw.agreed ? kGreen : kGold) : kRule, draw.active && draw.done ? 3.0f : 1.0f);
    // A vote's chip: "P1 VOTED" in its seat's colour, from `x` (or ending at it).
    const float chipSize = panel.detailSize * 0.8f;
    const auto chip = [&](int seat, float x, float y, bool fromRight) {
        const std::string text = seat == 0 ? "P1 VOTED" : "P2 VOTED";
        const float w = c.Width(text, chipSize) + 24.0f, h = chipSize + 8.0f;
        const Rect r = fromRight ? Rect{x - w, y, x, y + h} : Rect{x, y, x + w, y + h};
        c.Slab(r, kSeatColour[seat], kChipSlant);
        c.Centred(text, r, chipSize, kInk);
        return w;
    };
    const float nameSize = panel.titleSize * 1.1f;
    if (splitting) {
        chip(0, picture.left + 22.0f, picture.top + 14.0f, false);
        chip(1, picture.right - 22.0f, picture.top + 14.0f, true);
        // Each vote's name at its side's foot.
        const float small = nameSize * 0.7f, foot = picture.bottom - small - 20.0f;
        c.Line(UpperText(v.draw.names[0]), {picture.left + 22.0f, foot, picture.left + picture.Width() * 0.45f, picture.bottom - 16.0f}, small, kPaper);
        c.Line(UpperText(v.draw.names[1]), {picture.right - picture.Width() * 0.45f, foot, picture.right - 22.0f, picture.bottom - 16.0f}, small,
               kPaper, true);
    } else {
        if (draw.active) {
            // The winner's vote (both, agreed) and the stamp: drawn at random, and whose pick; or YOU BOTH CHOSE.
            const float w = chip(draw.agreed ? 0 : draw.winner, picture.left + 22.0f, picture.top + 14.0f, false);
            if (draw.agreed) chip(1, picture.left + 22.0f + w + 8.0f, picture.top + 14.0f, false);
            if (draw.doneSince >= 0.0f) {
                const float s = votedraw::StampScale(draw.doneSince);
                const float alpha = std::clamp(draw.doneSince / 0.2f, 0.0f, 1.0f);
                const std::string big = draw.agreed ? "YOU BOTH CHOSE" : "DRAWN AT RANDOM";
                const std::string small = draw.agreed ? "NO DRAW NEEDED"
                                          : v.draw.shared ? (draw.winner == 0 ? "P1'S PICK" : "P2'S PICK")
                                          : draw.winner == v.draw.local ? "YOUR PICK" : "YOUR PARTNER'S PICK";
                const float bigSize = panel.titleSize * 0.8f * s, smallSize = panel.detailSize * 0.8f * s;
                const float bigWidth = c.Display(bigSize)->CalcTextSizeA(bigSize, FLT_MAX, 0, big.c_str()).x;
                const float w2 = std::max(bigWidth, c.Width(small, smallSize)) + 44.0f * s, h = bigSize + smallSize + 24.0f * s;
                const Rect r{picture.right - 24.0f - w2, picture.top + 16.0f, picture.right - 24.0f, picture.top + 16.0f + h};
                c.Slab(r, Fade(draw.agreed ? kGreen : kGold, alpha), 12.0f * s);
                c.Title(big, {r.left + 24.0f * s, r.top + 8.0f * s, r.right - 12.0f * s, r.top + 8.0f * s + bigSize}, bigSize, Fade(kInk, alpha));
                c.Line(small, {r.left + 20.0f * s, r.top + 12.0f * s + bigSize, r.right - 20.0f * s, r.bottom - 6.0f * s}, smallSize,
                       Fade(kInk, alpha), true);
            }
        }
        // The arena's name over the picture's foot (the help's "Loading The Mines." names it).
        std::string name = v.help;
        if (name.rfind("Loading ", 0) == 0) name = name.substr(8);
        if (name.rfind("Getting both players ready for ", 0) == 0) name = name.substr(31);
        if (!name.empty() && name.back() == '.') name.pop_back();
        c.Line(UpperText(name), {picture.left + 22.0f, picture.bottom - nameSize - 22.0f, picture.right - 22.0f, picture.bottom - 18.0f}, nameSize,
               kPaper);
    }
    // The help (during a draw, how the vote goes) and a turning ring.
    std::string help = v.help;
    if (draw.active) {
        const std::string winName = v.draw.names[static_cast<std::size_t>(draw.winner)];
        const std::string whose = v.draw.shared ? (draw.winner == 0 ? "player 1's pick, " : "player 2's pick, ")
                                  : draw.winner == v.draw.local ? "your pick, " : "your partner's pick, ";
        if (draw.agreed && draw.since < votedraw::kAgreedStampAt + 2.0f) help = "You both voted for " + winName + ".";
        else if (splitting) help = "Split vote: drawing between " + v.draw.names[0] + " and " + v.draw.names[1] + ".";
        else if (!draw.agreed && draw.doneSince < 2.0f) help = "Split vote, drawn at random: " + whose + winName + ".";
    }
    // Online: both players under the map, each name in its look (a banner fills its strip; qp-loading).
    float below = picture.bottom;
    const bool dressed = std::any_of(v.loadingPlayers.begin(), v.loadingPlayers.end(), [](const auto& p) { return p.look && !p.look->Plain(); });
    if (v.loadingPlayers.size() >= 3 && v.loadingPlayers.size() <= 4) {
        const float gap = 8.0f, w = (right - left + gap) / static_cast<float>(v.loadingPlayers.size()) - gap;
        for (std::size_t i = 0; i < v.loadingPlayers.size(); ++i) {
            const auto& p = v.loadingPlayers[i];
            const float x = left + static_cast<float>(i) * (w + gap);
            const Rect card{x, below + 6, x + w, below + 66};
            c.Slab(card, kCell, kChipSlant);
            const Rect face{x + 6, below + 8, x + 60, below + 62};
            if (!DrawBust(c, p.portrait, face)) DrawSilhouette(c, face, kRowLine);
            FitLine(c, p.name, {x + 64, below + 8, x + w - 8, below + 37}, panel.detailSize, kPaper);
            FitLine(c, p.status, {x + 64, below + 37, x + w - 8, below + 63}, panel.detailSize * 0.8f, kGold);
        }
        below += 66;
    } else if (v.loadingPlayers.size() == 2 && dressed) {
        const float h = std::max(44.0f, panel.rowSize * 2.2f), gap = 14.0f, w = (right - left - gap) * 0.5f;
        const float bannerName = std::min(h * 0.42f, panel.rowSize * 1.05f);
        for (std::size_t i = 0; i < 2; ++i) {
            const auto& p = v.loadingPlayers[i];
            const Rect r{left + static_cast<float>(i) * (w + gap), below + 12.0f, left + static_cast<float>(i) * (w + gap) + w, below + 12.0f + h};
            c.Slab(r, Fade(kCell, 0.92f), kChipSlant);
            const float tag = panel.detailSize * 0.7f;
            c.Named(UpperText(p.name), p.look.get(), {r.left + 4.0f, r.top + 2.0f, r.right - 4.0f, r.bottom - 2.0f}, bannerName, kPaper);
            c.Line(i == 0 ? "P1" : "P2", {r.right - kChipSlant - 34.0f, r.bottom - tag - 6.0f, r.right - kChipSlant - 6.0f, r.bottom - 4.0f}, tag,
                   kSeatColour[i], true);
        }
        below += 12.0f + h;
    }
    const float y = below + 18.0f;
    const ImVec2 centre = c.At(left + 16.0f, y + 14.0f);
    const float turn = static_cast<float>(ImGui::GetTime() * 4.0);
    c.draw->PathArcTo(centre, 11.0f * c.scale, turn, turn + 4.4f, 24);
    c.draw->PathStroke(kGold, 0, 3.0f * c.scale);
    c.Line(help, {left + 40.0f, y, right, y + 28.0f}, panel.rowSize, kPaper);
    // A tip about the run, one for each few seconds.
    static constexpr const char* kTips[] = {
        "Kills in a row multiply their points, up to x2 at a chain of ten.",
        "Every 10 seconds without a hit adds 10 percent to what each kill pays, up to 50.",
        "Clear an arena without a hit: Untouched adds a quarter of your score.",
        "Finish the last enemy in melee for a Finisher bonus.",
        "Under par time pays a Quick bonus: 1 percent for every second.",
        "S+ needs chains, a clean streak and speed together.",
    };
    const auto tip = kTips[static_cast<std::size_t>(ImGui::GetTime() / 6.0) % (sizeof(kTips) / sizeof(kTips[0]))];
    c.Line(std::string("TIP   ") + tip, {left, y + 40.0f, right, y + 40.0f + panel.detailSize + 4.0f}, panel.detailSize * 0.85f, kMuted);
}

// The footer's prompts for this screen (ui_prompts.h).
// `skipping`: an animation plays (the box reel): A ends it.
// A waiting screen's card: a large turning ring in the middle of the panel, what it waits for under it, then the seconds
// waited ("WAITING 0:12").
struct WaitClock {
    std::string key;  // the screen (its header, owner and panel): a new one starts the count again
    double at = 0.0;
};
WaitClock g_wait[2];

void DrawWaiting(const Canvas& c, const Layout& layout, const View& v, float waited) {
    const float left = layout.list.left, right = layout.help.right;
    const float top = layout.list.top, bottom = layout.footer.top - layout.gap;
    const float cx = (left + right) * 0.5f;
    const float radius = std::clamp((bottom - top) * 0.16f, 18.0f, 46.0f);
    const float cy = top + (bottom - top) * 0.34f;
    const float turn = static_cast<float>(ImGui::GetTime() * 3.2);
    const ImVec2 centre = c.At(cx, cy);
    // The track, then the turning arc and a second, shorter one going the other way.
    c.draw->AddCircle(centre, radius * c.scale, kRowLine, 48, 4.0f * c.scale);
    c.draw->PathArcTo(centre, radius * c.scale, turn, turn + 2.2f, 32);
    c.draw->PathStroke(kGold, 0, 5.0f * c.scale);
    c.draw->PathArcTo(centre, (radius - 10.0f) * c.scale, -turn * 1.4f, -turn * 1.4f + 1.2f, 20);
    c.draw->PathStroke(Fade(kDust, 0.8f), 0, 3.0f * c.scale);
    float y = cy + radius + 22.0f;
    if (!v.help.empty()) {
        const float size = layout.rowSize;
        c.Centred(v.help, {left + 30.0f, y, right - 30.0f, y + size + 6.0f}, size, kPaper);
        y += size + 14.0f;
    }
    const int seconds = std::max(0, static_cast<int>(waited));
    char clockText[32];
    std::snprintf(clockText, sizeof(clockText), "WAITING   %d:%02d", seconds / 60, seconds % 60);
    c.Centred(clockText, {left + 30.0f, y, right - 30.0f, y + layout.detailSize + 6.0f}, layout.detailSize, kMuted);
}

std::vector<Prompt> FooterPrompts(const View& v, const ViewRow* selected, bool skipping = false) {
    prompts::Footer f;
    f.confirmIsB = v.confirmIsB;
    f.input = v.input;
    f.confirmKey = v.confirmKey;
    f.backKey = v.backKey;
    f.back = v.backAction;
    const bool open = selected && !selected->locked;
    using nativemenu::Panel;
    switch (v.panel) {
        case Panel::Shop:
            f.choose = open ? (selected->price >= 0 ? "Buy" : "Select") : "";
            f.tabs = !v.categories.empty();
            if (v.grid > 0) f.move = Glyph::DPad;
            break;
        case Panel::Reward:
            f.choose = !open ? "" : selected->key.rfind("give/", 0) == 0 ? "Give" : v.takeAll ? "Take all" : "Take";
            break;
        case Panel::Route:
            f.choose = open ? (v.header.rfind("VOTE", 0) == 0 ? "Vote" : "Go") : "";
            if (!v.map.layers.empty()) {
                f.move = Glyph::DPadUpDown;
                f.moveLabel = "Choose";
            }
            break;
        case Panel::Inventory:
            f.choose = open ? "Select" : "";
            f.move = Glyph::DPad;
            break;
        default: f.choose = open ? "Select" : ""; break;
    }
    if (v.portraits) f.move = Glyph::DPad;  // the tiles go four ways
    if (v.oneTab) {
        f.tabs = true;
        f.tabsLabel = "Tab";
    }
    // A row chosen by holding A (hold_press.h): "Hold to sell"; SELL with the mouse, which a click sells: "Sell".
    if (open && selected->hold > 0.0f) {
        std::string what = selected->label.substr(0, selected->label.find("   "));
        for (char& ch : what) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (v.input == prompts::Input::Mouse && selected->clickChooses && !what.empty()) {
            what[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])));
            f.choose = what;
        } else {
            f.choose = "Hold to " + what;
        }
    }
    // A value row (value_rows.h): left and right change it, A steps on.
    if (open && selected->stepper && !selected->value.empty() && f.move == Glyph::None) {
        f.move = Glyph::DPadLeftRight;
        f.moveLabel = "Change";
        f.choose = "Next";
    }
    // A shortcut's own row chooses with its button, not with A.
    if (selected && !selected->button.empty()) f.choose.clear();
    const auto word = [](std::string s) {
        // Rows are capitals; a prompt reads as a word: "NEW STOCK" -> "New stock".
        for (std::size_t i = 1; i < s.size(); ++i) s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
        return s;
    };
    for (const ViewRow& row : v.rows) {
        if (row.locked) continue;
        if (row.button == "X" && f.x.empty()) f.x = word(row.label);
        if (row.button == "Y" && f.y.empty()) f.y = word(row.label);
    }
    // MOD SETTINGS' KEYS rows (the Sound and keys workshop): A takes a new key, X picks the controller's combo (the fixed ones none).
    if (open && selected->key.rfind("key/", 0) == 0 && selected->key != "key/reset") {
        f.choose = "New key";
        if (selected->key != "key/taunt" && selected->key != "key/scope" && selected->key != "key/run_card") f.x = "Combo";
    }
    // The screen's own words (TESTS: A worked, X didn't, Y not tried).
    if (open && !v.chooseWord.empty()) f.choose = v.chooseWord;
    if (open && f.x.empty()) f.x = v.xWord;
    if (open && f.y.empty()) f.y = v.yWord;
    // The SHOP's SEASON, FINISHES and WARDROBE rows (the Season Shop and its rework): A buys or wears, Y tries it on, X pins the
    // goal (inside Y's try-on: gives it to the last partner).
    if (v.season && selected && (selected->category == "SEASON" || selected->category == "FINISHES" || selected->category == "WARDROBE")) {
        const auto i = static_cast<std::size_t>(std::max(0, selected->index));
        const bool finish = selected->namedGun.rfind("finish:", 0) == 0;
        const bool look = (i < v.season->looks.size() && v.season->looks[i] != nullptr) || (finish && selected->category != "WARDROBE");
        const bool priced = i < v.season->prices.size() && v.season->prices[i] >= 0;
        if (selected->category != "WARDROBE") {
            f.choose = open && priced ? "Buy" : "";
            f.y = look ? (v.season->tryOn ? "Close" : "Try on") : "";
            const bool gift = i < v.season->gifts.size() && v.season->gifts[i];
            const bool pin = i < v.season->pins.size() && v.season->pins[i];
            const bool pinned = i < v.season->goals.size() && v.season->goals[i] >= 0.0f;
            f.x = v.season->tryOn ? (gift ? v.season->give : "") : pin ? (pinned ? "Unpin goal" : "Set as goal") : "";
        } else {
            f.choose = open ? (selected->detail == "WEARING" ? "Take off" : "Wear") : "";
            f.y = look && v.season->tryOn ? "Close" : look ? "Try on" : "";
            f.x.clear();
        }
    }
    // The View button's MUSIC (the user's Music Menu answers, 2026-12-08: "the dedicated button").
    if (v.musicButton && !skipping) f.view = "Music";
    if (skipping) {
        f.choose = "Skip";
        f.x.clear();
        f.y.clear();
        f.tabs = false;
        f.move = Glyph::None;
    }
    return prompts::Build(f);
}

// The mod's newest message in a strip above the footer's buttons for 4 s (the user's pick in the Smaller Improvements
// workshop, 2026-12-09, U1; before it, ORGANIZE's "Sold for ..." and the like went to the HUD, which a menu hides): a dark
// slab with the accent's bar at its left, the words in capitals; it slides up as it comes and fades as it goes.
void DrawMessageStrip(const Canvas& c, const Layout& layout) {
    const MenuMessage m = CurrentMenuMessage();
    if (m.text.empty() || m.age < 0.0f || m.age >= kMenuMessageSeconds) return;
    const float in = std::clamp(m.age / 0.18f, 0.0f, 1.0f), out = std::clamp((kMenuMessageSeconds - m.age) / 0.35f, 0.0f, 1.0f);
    const float alpha = std::min(in, out);
    std::string text = m.text;
    for (char& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
    const float size = layout.detailSize * 0.9f, h = size + 12.0f;
    const float bottom = layout.footer.top - 3.0f + (1.0f - in) * 8.0f;
    const float left = layout.header.left + kPanelSlant * 0.6f;
    const float right = std::min(layout.header.right - kPanelSlant * 1.25f, left + c.Width(text, size) + 34.0f);
    const Rect strip{left, bottom - h, std::max(right, left + 120.0f), bottom};
    c.Fill(strip, Fade(kCell, alpha));
    c.Frame(strip, Fade(kRowLine, alpha));
    c.Fill({strip.left, strip.top, strip.left + 4.0f, strip.bottom}, Fade(kGold, alpha));
    c.Line(text, {strip.left + 14.0f, strip.top, strip.right - 10.0f, strip.bottom}, size, Fade(kDust, alpha));
}

// A confirm card (View::confirm, U5): a slab framed in the accent with its stripes, what is lost in words, then the two
// buttons, the cursor's lit; each button carries its glyph (A goes on, B keeps).
void DrawConfirmCard(const Canvas& c, const Layout& layout, const View& v) {
    const auto card = intermissionlayout::MakeConfirmCard(layout);
    c.Slab(card.card, kBox, kRowSlant);
    c.SlabFrame(card.card, kGold, kRowSlant, 2.0f);
    c.Stripes({card.card.left + kRowSlant, card.card.top, card.card.right, card.card.top + 7.0f}, Fade(kGold, 0.85f));
    c.Block(v.help, card.text, layout.helpSize, kPaper);
    for (const ViewRow& row : v.rows) {
        if (row.index > 1) break;
        const Rect box = row.index == 0 ? card.go : card.keep;
        const bool lit = row.selected;
        c.Slab(box, lit ? kGold : kRow, kRowSlant);
        c.SlabFrame(box, lit ? kGold : kRowLine, kRowSlant);
        const float glyph = std::min(26.0f, box.Height() * 0.55f);
        const float w = c.Button(v, row.index == 0 ? "A" : "B", box.left + kRowSlant + 8.0f, (box.top + box.bottom - glyph) * 0.5f, glyph);
        c.Centred(row.label, {box.left + kRowSlant + w + 14.0f, box.top, box.right - kRowSlant, box.bottom}, layout.rowSize,
                  lit ? kInk : kPaper);
    }
}

// STATISTICS in sections (the user's quick pick in the Smaller Improvements workshop, 2026-12-09: "Runs, kills, bosses and
// characters, each in a section with big numbers"): a box per section with its name, its tiles side by side, each a big
// number in the display face over its caption; the cursor's tile lit gold and its help under them all.
void DrawStats(const Canvas& c, const Layout& layout, const View& v) {
    const auto groups = matchui::StatGroups(v);
    const auto tiles = intermissionlayout::MakeStatTiles(layout, matchui::StatCounts(groups), matchui::StatWide(groups));
    const float caption = std::max(11.0f, layout.detailSize * 0.8f);
    for (std::size_t s = 0; s < groups.size() && s < tiles.sections.size(); ++s) {
        const auto& box = tiles.sections[s];
        c.Slab(box.box, kBox, kRowSlant * 0.6f);
        c.SlabFrame(box.box, kRowLine, kRowSlant * 0.6f);
        c.Line(groups[s].name.empty() ? groups[s].rows.front()->label : groups[s].name, box.title, layout.detailSize, kGold);
        for (std::size_t t = 0; t < groups[s].rows.size() && t < box.tiles.size(); ++t) {
            const ViewRow& row = *groups[s].rows[t];
            const Rect r = box.tiles[t];
            const bool lit = row.selected;
            // A pinned achievement (achievements_menus.h ProfileTiles) in its metal: the tile warmed by it, its frame, the
            // icon and the metal's name in it.
            const bool cast = row.metal > 0 && row.cast;
            const ImU32 face = cast ? MetalCol(row.metal, false) : kGold;
            c.Fill(r, lit ? Fade(kGold, 0.18f) : cast ? Mix2(kRow, face, 0.18f) : kRow);
            c.Frame(r, lit ? kGold : cast ? face : kRowLine, lit ? 2.0f : cast ? 1.5f : 1.0f);
            const Rect numberBox{r.left + 8.0f, r.top + 4.0f, r.right - 8.0f, r.bottom - caption - 10.0f};
            if (cast) {
                // A pinned achievement: its medal, its name under it (the Achievements that fit workshop: "you see what you've
                // pinned").
                const float side = std::max(16.0f, std::min(numberBox.Height() - 4.0f, numberBox.Width()));
                MedalIn(c, row, (numberBox.left + numberBox.right - side) * 0.5f, numberBox.top + (numberBox.Height() - side) * 0.5f, side);
                FitCentred(c, row.tileCaption, {r.left + 6.0f, r.bottom - caption - 8.0f, r.right - 6.0f, r.bottom - 4.0f}, caption,
                           lit ? kPaper : MetalCol(row.metal, true));
                continue;
            }
            const float icon = std::min(22.0f, r.Height() * 0.3f);
            c.Icon(row.icon, r.left + 6.0f, r.top + 6.0f, icon, lit ? kGold : kDust);
            // The number as big as the tile allows (the caption keeps its line under it); the title worn in its own ink.
            const std::string number = row.tileNumber.empty() ? row.label : row.tileNumber;
            float size = std::min(56.0f, numberBox.Height());
            ImFont* font = c.Display(size);
            while (size > 14.0f && font->CalcTextSizeA(size, FLT_MAX, 0, number.c_str()).x > numberBox.Width()) size -= 2.0f;
            const float w = font->CalcTextSizeA(size, FLT_MAX, 0, number.c_str()).x;
            const float left = (numberBox.left + numberBox.right - w) * 0.5f;
            c.Title(number, {left, numberBox.top, left + w + 1.0f, numberBox.bottom}, size,
                    row.tint != 0 ? FromArgb(row.tint, kPaper) : lit ? kGold : kPaper);
            FitCentred(c, row.tileCaption, {r.left + 6.0f, r.bottom - caption - 8.0f, r.right - 6.0f, r.bottom - 4.0f}, caption,
                       lit ? kPaper : kMuted);
        }
    }
    c.Fill({tiles.help.left, tiles.help.top - layout.gap * 0.5f, tiles.help.right, tiles.help.top - layout.gap * 0.5f + 1.0f}, kRule);
    c.Block(v.help, {tiles.help.left + 4.0f, tiles.help.top, tiles.help.right - 4.0f, tiles.help.bottom}, layout.helpSize, kPaper);
}

}  // namespace

// Split screen's vote on one map (2026-11-29): the map across the whole screen, both players' cursors on it, each
// player's slab under it with the arena they look at (or have voted for) and their own buttons. Restyled 2026-12-09 (the
// user's quick pick in the Smaller Improvements workshop: "Slabs and Anton like every other screen, with the map as big as
// each player's half allows"): the menus' slanted panel and Anton header, slim slabs, the map down to them.
void DrawSplitRoute(const View* first, const View* second) {
    const View* seats[2] = {first, second};
    const View* any = first && !first->map.layers.empty() ? first : second && !second->map.layers.empty() ? second : nullptr;
    if (!any) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f) return;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, (display.x - 1280.0f * k) * 0.5f, (display.y - 720.0f * k) * 0.5f};
    View map = *any;
    map.compact = false;
    const auto split = runmaplayout::MakeSplitRoute(any->textSize, map.map);
    const Layout& panel = split.panel;
    c.draw->PushClipRect(c.At(0, 0), c.At(1280.0f, 720.0f), true);
    c.Fill({0, 0, 1280, 720}, IM_COL32(0, 0, 0, 130));
    c.Slab(panel.panel, kPanel, kPanelSlant);
    c.SlabFrame(panel.panel, kRule, kPanelSlant);
    c.Stripes({panel.panel.left + kPanelSlant, panel.panel.top, panel.panel.right, panel.panel.top + 9.0f}, Fade(kGold, 0.85f));
    // The header: NEXT ROUTE in Anton, the vote's count at the right.
    int voted = 0;
    for (const int vote : map.map.votes) voted += vote >= 0 ? 1 : 0;
    Rect title = panel.header;
    title.left += kPanelSlant * 0.6f;
    const std::string count = "VOTE   " + std::to_string(voted) + " OF 2 VOTED";
    const float countWidth = c.Width(count, panel.detailSize) + 2.0f;
    c.Line(count, {title.right - countWidth, title.top, title.right, title.bottom}, panel.detailSize, voted == 2 ? kGreen : kMuted, true);
    title.right -= countWidth + 16.0f;
    c.Title("NEXT ROUTE", title, panel.titleSize * 1.12f, kGold);
    c.Fill({panel.header.left + kPanelSlant * 0.6f, title.bottom, panel.header.right, title.bottom + 3.0f}, kRule);
    const auto selectedOf = [](const View* v) -> const ViewRow* {
        if (!v || v->panel != nativemenu::Panel::Route || v->map.layers.empty()) return nullptr;
        for (const ViewRow& row : v->rows) {
            if (row.selected) return &row;
        }
        return nullptr;
    };
    const ViewRow* cursors[2] = {selectedOf(first), selectedOf(second)};
    // A player who voted has no cursor: their vote's chip shows on the map.
    DrawRunMap(c, panel, map, cursors[0], cursors[1], false, &split.map);
    const float small = std::max(11.0f, panel.detailSize * 0.7f);
    for (int s = 0; s < 2; ++s) {
        const Rect h = split.seat[s];
        const View* v = seats[s];
        const ViewRow* row = cursors[s];
        const int vote = map.map.votes[s];
        const bool hasVoted = vote >= 0;
        c.Slab(h, kBox, kRowSlant);
        c.SlabFrame(h, Fade(kSeatColour[s], 0.85f), kRowSlant, 2.0f);
        c.Stripes({h.left + kRowSlant, h.top, h.right, h.top + 5.0f}, Fade(kSeatColour[s], 0.7f));
        const float pad = 12.0f;
        const Rect body{h.left + kRowSlant + 4.0f, h.top + pad, h.right - kRowSlant * 0.5f - pad, h.bottom - pad * 0.7f};
        // The arena: the player's cursor, or the one they voted for.
        std::string name, detail, help;
        int stage = -1;
        if (row) {
            name = row->label;
            detail = row->detail;
            help = v->help;
            stage = v->stage;
        } else if (hasVoted) {
            for (const auto& layer : map.map.layers) {
                for (const auto& node : layer) {
                    if (node.item == vote) {
                        name = node.name;
                        stage = node.stage;
                    }
                }
            }
            help = "Waiting for player " + std::to_string(2 - s) + " to vote.";
        } else {
            help = "Waiting for this player.";
        }
        const float picH = body.Height(), picW = picH * portraits::kStageAspect;
        float textLeft = body.left;
        if (stage >= 0 && picW < body.Width() * 0.4f) {
            const Rect pic{body.left, body.top, body.left + picW, body.top + picH};
            if (c.Picture(stage, pic, IM_COL32(255, 255, 255, 255))) {
                c.Frame(pic, kSeatColour[s], 2.0f);
                textLeft = pic.right + 14.0f;
            }
        }
        float top = body.top;
        // The arena in Anton; PLAYER 1 and the vote's state at the line's right.
        const float nameH = panel.rowSize * 1.15f;
        const std::string state = hasVoted ? "VOTED" : "CHOOSING";
        const std::string who = "PLAYER " + std::to_string(s + 1);
        const float stateW = c.Width(state, small) + 2.0f, whoW = c.Width(who, small) + 2.0f;
        const Rect line{textLeft, top, body.right, top + nameH};
        c.Line(state, line, small, hasVoted ? kGreen : kMuted, true);
        c.Line(who, {line.right - stateW - 12.0f - whoW, line.top, line.right - stateW - 12.0f, line.bottom}, small, kSeatColour[s]);
        if (!name.empty()) c.Title(name, {line.left, line.top, line.right - stateW - whoW - 30.0f, line.bottom}, nameH, kPaper);
        top += nameH + 4.0f;
        if (!detail.empty()) c.Line(detail, {textLeft, top, body.right, top + small + 2.0f}, small, kMuted);
        top += small + 4.0f;
        const float footH = panel.detailSize * 0.8f + 4.0f;
        c.Block(help, {textLeft, top, body.right, body.bottom - footH}, panel.helpSize * 0.75f, kPaper);
        if (v && row) c.Prompts(FooterPrompts(*v, row), {textLeft, body.bottom - footH, body.right, body.bottom}, panel.detailSize * 0.8f, kMuted);
    }
    c.draw->PopClipRect();
}

// Kijuju Heat's motion (standard on the Menu Style Board): a new screen rises in, its rows 40 ms apart, with a small
// overshoot; the cursor's slab slides in from the left when it moves. Done on the vertices just drawn, so every part of a
// row (its slab, words, picture) moves together.
struct Motion {
    std::string screen;
    double shownAt = -10.0;
    double cursorAt = -10.0;
    int selected = -1;
};
Motion g_motion[2];

float EaseOutBack(float t) {
    const float c1 = 1.70158f, c3 = c1 + 1.0f, u = t - 1.0f;
    return 1.0f + c3 * u * u * u + c1 * u * u;
}

void MoveVertices(const Canvas& c, int start, float dx, float dy, float alpha) {
    ImDrawList* d = c.draw;
    for (int i = start; i < d->VtxBuffer.Size; ++i) {
        ImDrawVert& vert = d->VtxBuffer[i];
        vert.pos.x += dx;
        vert.pos.y += dy;
        if (alpha < 1.0f) {
            const float a = static_cast<float>((vert.col >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0f, 1.0f);
            vert.col = (vert.col & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a) << IM_COL32_A_SHIFT);
        }
    }
}

// The vertices from `start` rise `distance` units into place, `order` x 40 ms after the screen came.
void Rise(const Canvas& c, int start, const Motion& m, double now, int order, float distance) {
    const float t = static_cast<float>((now - m.shownAt - order * 0.04) / 0.32);
    if (t >= 1.0f) return;
    const float k = std::clamp(t, 0.0f, 1.0f);
    MoveVertices(c, start, 0.0f, (1.0f - EaseOutBack(k)) * distance * c.scale, std::clamp(k * 1.6f, 0.0f, 1.0f));
}

// The cursor's row slides in from the left after the cursor moved (0.23 s).
void Slide(const Canvas& c, int start, const Motion& m, double now) {
    const float t = static_cast<float>((now - m.cursorAt) / 0.23);
    if (t >= 1.0f || t < 0.0f) return;
    MoveVertices(c, start, -(1.0f - EaseOutBack(t)) * 14.0f * c.scale, 0.0f, 1.0f);
}

// ---- the portrait tiles (CHARACTERS and SKINS; the user's design, 2026-11-30, the canvas "Character Select Rework") ----
// Each item a square tile with its portrait, its top-left and bottom-right corners cut as the look's slabs are, and its short
// name under it; the cursor's tile framed in the accent and standing a little higher. Under them a strip: the cursor's help,
// its first line a title and the rest under it, and its detail as a tag on the right.

// The words of `text` that fit `width`: a long skin name keeps its first words ("DARKSIDE CHRONICLES" -> "DARKSIDE").
std::string FitWords(const Canvas& c, std::string text, float width, float size) {
    while (c.Width(text, size) > width) {
        const auto space = text.find_last_of(' ');
        if (space == std::string::npos || space == 0) break;
        text.resize(space);
        while (!text.empty() && text.back() == ' ') text.pop_back();
    }
    return text;
}

// A locked tile's padlock, in a dark square at (left, top).
void Padlock(const Canvas& c, float left, float top, float size) {
    c.Fill({left, top, left + size, top + size}, kInk);
    c.Frame({left, top, left + size, top + size}, kMuted);
    const float bodyTop = top + size * 0.48f;
    c.Fill({left + size * 0.27f, bodyTop, left + size * 0.73f, top + size * 0.8f}, kDust);
    constexpr float kPi = 3.14159265f;  // the shackle: the upper half of a ring
    c.draw->PathArcTo(c.At(left + size * 0.5f, bodyTop), size * 0.16f * c.scale, kPi, 2.0f * kPi, 10);
    c.draw->PathStroke(kDust, 0, std::max(1.0f, size * 0.09f * c.scale));
}

void DrawPortraitTile(const Canvas& c, const intermissionlayout::PortraitGrid& g, const ViewRow& row, Rect t) {
    const bool on = row.selected;
    if (on) {
        t.top -= 4.0f;
        t.bottom -= 4.0f;
    }
    const float cut = std::round(g.tile * 0.14f);
    const ImU32 frame = on ? kGold : kRowLine;
    const auto hex = [&](const Rect& r, float k, ImVec2* out) {
        out[0] = c.At(r.left + k, r.top);
        out[1] = c.At(r.right, r.top);
        out[2] = c.At(r.right, r.bottom - k);
        out[3] = c.At(r.right - k, r.bottom);
        out[4] = c.At(r.left, r.bottom);
        out[5] = c.At(r.left, r.top + k);
    };
    ImVec2 outer[6];
    hex(t, cut, outer);
    c.draw->AddConvexPolyFilled(outer, 6, frame);
    const float inset = on ? 3.0f : 2.0f;
    const Rect in{t.left + inset, t.top + inset, t.right - inset, t.bottom - inset};
    ImVec2 inner[6];
    hex(in, std::max(1.0f, cut - inset), inner);
    c.draw->AddConvexPolyFilled(inner, 6, kCell);
    bool pictured = false;
    if (row.portrait >= 0) {
        if (const auto p = portraits::Get(overlay::FrameDevice(), row.portrait); p.texture) {
            const Rect uv = intermissionlayout::SquarePortraitUV(static_cast<float>(p.width), static_cast<float>(p.height));
            c.draw->AddImage(static_cast<ImTextureID>(p.texture), c.At(in.left, in.top), c.At(in.right, in.bottom), {uv.left, uv.top},
                             {uv.right, uv.bottom},
                             row.locked ? IM_COL32(130, 122, 114, 255) : FromArgb(row.tint, IM_COL32(255, 255, 255, 255)));  // tint: OUT of RANDOM
            pictured = true;
        }
    }
    if (row.locked) c.draw->AddConvexPolyFilled(inner, 6, IM_COL32(15, 9, 5, 130));
    if (pictured) {
        // The picture's two corners: the frame's band up to the inner cut, the panel beyond the outer one.
        const float k = cut + inset;
        c.draw->AddTriangleFilled(c.At(t.left, t.top), c.At(t.left + k, t.top), c.At(t.left, t.top + k), frame);
        c.draw->AddTriangleFilled(c.At(t.right, t.bottom), c.At(t.right - k, t.bottom), c.At(t.right, t.bottom - k), frame);
        c.draw->AddTriangleFilled(c.At(t.left, t.top), c.At(t.left + cut, t.top), c.At(t.left, t.top + cut), kPanel);
        c.draw->AddTriangleFilled(c.At(t.right, t.bottom), c.At(t.right - cut, t.bottom), c.At(t.right, t.bottom - cut), kPanel);
    }
    c.draw->AddPolyline(outer, 6, frame, ImDrawFlags_Closed, (on ? 2.0f : 1.0f) * c.scale);
    if (!row.badge.empty()) {
        const float size = std::max(10.0f, g.nameSize * 0.72f);
        const float w = c.Width(row.badge, size) + 12.0f;
        const Rect chip{(t.left + t.right - w) * 0.5f, t.bottom - size - 14.0f, (t.left + t.right + w) * 0.5f, t.bottom - 8.0f};
        c.Fill(chip, kDust);
        c.Centred(row.badge, chip, size, kInk);
    }
    if (row.locked) Padlock(c, t.right - inset - 22.0f, t.top + inset + 4.0f, 18.0f);
    if (!row.ascension.empty()) {
        // Ascension: the highest level the character won, top left past the cut corner, in the rust of the skull.
        const float size = std::max(10.0f, g.nameSize * 0.72f);
        const float w = c.Width(row.ascension, size) + 12.0f;
        const float left = t.left + cut + 2.0f, top = t.top + inset + 3.0f;
        const Rect chip{left, top, left + w, top + size + 6.0f};
        c.Fill(chip, IM_COL32(176, 64, 40, 235));
        c.Centred(row.ascension, chip, size, kPaper);
    }
    const Rect name = g.Name(t);
    c.Centred(FitWords(c, row.label, name.Width(), g.nameSize), name, g.nameSize, on ? kGold : row.locked ? kMuted : kPaper);
}

void DrawPortraitStrip(const Canvas& c, const Layout& layout, const intermissionlayout::PortraitGrid& g, const View& v,
                       const ViewRow* selected) {
    const Rect s = g.strip;
    c.Slab(s, kRow, kRowSlant);
    const float pad = 22.0f;
    float right = s.right - pad - kRowSlant;
    if (selected && !selected->detail.empty()) {
        // Its tag: the accent when it is the one worn, dark otherwise (LOCKED, GET THE MOD, MOD).
        const bool worn = selected->detail == "SELECTED" || selected->detail == "WEARING";
        const float size = layout.detailSize;
        const float w = c.Width(selected->detail, size) + 34.0f;
        const float mid = (s.top + s.bottom) * 0.5f;
        const Rect tag{right - w, mid - size * 0.5f - 9.0f, right, mid + size * 0.5f + 9.0f};
        c.Slab(tag, worn ? kGold : kInk, kChipSlant);
        if (!worn) c.SlabFrame(tag, kRowLine, kChipSlant);
        c.Centred(selected->detail, tag, size, worn ? kInk : kDust);
        right = tag.left - 18.0f;
    }
    const std::string& help = v.help;
    const auto nl = help.find('\n');
    const std::string title = help.substr(0, nl);
    std::string rest = nl == std::string::npos ? std::string() : help.substr(nl + 1);
    std::replace(rest.begin(), rest.end(), '\n', ' ');
    const float left = s.left + pad + kRowSlant * 0.5f;
    const float titleSize = layout.titleSize * 0.78f;
    float titleRight = right;
    if (!v.healthRows.empty()) {
        // Its health, and with the perks worn, at the title's line's end: "HEALTH 700 x0.7   WITH PREDATOR 595 x0.6".
        const float hs = layout.detailSize * 0.86f;
        const Rect line{left, s.top + 10.0f, right, s.top + 10.0f + titleSize};
        const float room = (right - left) * 0.62f;
        for (std::size_t i = v.healthRows.size(); i-- > 0;) {
            const healthbar::MaxRow& row = v.healthRows[i];
            const std::string points = ownhud::Points(row.max);
            const float w = c.Width(row.label, hs * 0.78f) + 7.0f + c.Width(points, hs) + 4.0f;
            if (right - titleRight + w + hs * 4.0f > room) break;  // the last (what you would have) before the skin's own
            titleRight -= HealthTag(c, row.max, titleRight, line, hs);
            const float pw = c.Width(points, hs) + 2.0f;
            c.Line(points, {titleRight - pw, line.top, titleRight, line.bottom}, hs, kPaper, true);
            titleRight -= pw + 6.0f;
            const float lw = c.Width(row.label, hs * 0.78f) + 2.0f;
            c.Line(row.label, {titleRight - lw, line.top, titleRight, line.bottom}, hs * 0.78f, kDust, true);
            titleRight -= lw + 18.0f;
        }
    }
    c.Title(title, {left, s.top + 10.0f, titleRight, s.top + 10.0f + titleSize}, titleSize, kPaper);
    // The rest under it, two lines at most (the last one shortened).
    const float size = layout.helpSize * 0.92f;
    ImFont* font = c.Font(size);
    const char* p = rest.c_str();
    const char* end = p + rest.size();
    float y = s.top + 16.0f + titleSize;
    for (int line = 0; line < 2 && p < end; ++line) {
        const char* wrap = line == 1 ? end : font->CalcWordWrapPositionA(size / font->FontSize, p, end, right - left);
        if (wrap == p) wrap = p + 1;
        c.Line(std::string(p, wrap), {left, y, right, y + size * 1.2f}, size, kMuted);
        y += size * 1.2f;
        p = wrap;
        while (p < end && *p == ' ') ++p;
    }
}

// The cursor tile's moves under the tiles shown (the Wesker rework canvas, 2026-11-30: "his moves under the build"): each
// its icon, its name, its buttons as the player's device shows them (a pad's combo, or the keyboard's key) and what it
// does; as many as the room under the tiles holds.
void DrawPortraitMoves(const Canvas& c, const Layout& layout, const intermissionlayout::PortraitGrid& g, const View& v) {
    if (v.moves.empty()) return;
    const int shownRows = std::clamp(g.TotalRows() - v.firstListed, 1, g.rows);
    const float top = g.area.top + static_cast<float>(shownRows) * g.pitch;
    const float size = layout.helpSize * 0.92f;
    const float head = layout.detailSize * 1.7f;
    // A move with levels (the Skills Upgrade workshop, 2026-12-27) has its Lv 2 and Lv 3 on a second line, while every move
    // still fits with it; else one line each, as before.
    const bool levelled = std::any_of(v.moves.begin(), v.moves.end(), [](const nativemenu::MoveLine& m) { return !m.levels.empty(); });
    const float oneRow = std::max(size * 1.75f, 28.0f);
    const float room = (g.area.bottom - top - head) / static_cast<float>(v.moves.size());  // each move's share of the room
    const float tallRow = std::min(std::max(size * 2.9f, 44.0f), room);
    const bool tall = levelled && tallRow >= size * 1.95f;
    const float levelsSize = tallRow < size * 2.6f ? size * 0.74f : size * 0.82f;  // smaller when the room is tight (LARGE text)
    const float rowH = tall ? tallRow : oneRow;
    const int fit = std::min(static_cast<int>((g.area.bottom - top - head) / rowH), static_cast<int>(v.moves.size()));
    if (fit < 1) return;
    const float left = g.area.left + 24.0f, right = g.area.right - 24.0f;
    c.Line("MOVES", {left, top, right, top + head}, layout.detailSize, kDust);
    c.Fill({left, top + head - 3.0f, right, top + head - 1.0f}, kRule);
    const float iconSize = rowH * 0.78f;
    const float nameLeft = left + iconSize + 12.0f;
    const float nameWidth = std::max(150.0f, (right - left) * 0.2f);
    const float chipsLeft = nameLeft + nameWidth;
    const float chip = size * 1.05f;
    const float textLeft = chipsLeft + std::max(150.0f, (right - left) * 0.18f);
    for (int i = 0; i < fit; ++i) {
        const nativemenu::MoveLine& m = v.moves[static_cast<std::size_t>(i)];
        const float y = top + head + static_cast<float>(i) * rowH;
        const float lineH = tall ? rowH * 0.56f : rowH;  // its first line: the name, the buttons and the text
        c.Icon(m.icon, left, y + (rowH - iconSize) * 0.5f, iconSize, kPaper);
        c.Line(m.name, {nameLeft, y, chipsLeft - 8.0f, y + lineH}, size, kPaper);
        if (tall && !m.levels.empty()) FitLine(c, m.levels, {nameLeft, y + lineH - size * 0.2f, right, y + rowH - size * 0.1f}, levelsSize, kDust);
        // Its buttons: the pad's combo ("LB" "+" "RB"; a stick's click as a cap), or its key.
        float x = chipsLeft;
        const float chipTop = y + (lineH - chip) * 0.5f;
        if (v.input == prompts::Input::Pad) {
            for (std::size_t b = 0; b < m.pad.size(); ++b) {
                if (b > 0) {
                    c.Line("+", {x, y, x + size, y + lineH}, size * 0.9f, kMuted);
                    x += size * 0.7f;
                }
                const prompts::Glyph glyph = prompts::ButtonGlyph(m.pad[b], v.confirmIsB);
                if (glyph != prompts::Glyph::None) {
                    glyphs::Draw(c.draw, c.At(x, chipTop), chip * c.scale, glyph);
                    x += glyphs::Width(glyph, chip) + 4.0f;
                } else {
                    glyphs::DrawKey(c.draw, c.At(x, chipTop), chip * c.scale, m.pad[b]);
                    x += glyphs::KeyWidth(m.pad[b], chip * c.scale) / c.scale + 4.0f;
                }
            }
        } else if (!m.key.empty()) {
            glyphs::DrawKey(c.draw, c.At(x, chipTop), chip * c.scale, m.key);
        }
        c.Line(m.text, {textLeft, y, right, y + lineH}, size * 0.95f, kMuted);
        if (i + 1 < fit) c.Fill({nameLeft, y + rowH - 1.0f, right, y + rowH}, IM_COL32(58, 38, 24, 200));
    }
}

void DrawPortraits(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const auto g = intermissionlayout::MakePortraitGrid(layout, v.textSize, v.totalItems, v.compact);
    const ViewRow* selected = nullptr;
    int order = 1;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
        const Rect t = g.Tile(row.index, v.firstListed);
        if (t.Width() <= 0.0f) continue;
        const int start = c.draw->VtxBuffer.Size;
        DrawPortraitTile(c, g, row, t);
        Rise(c, start, motion, now, std::min(order++, 10), 18.0f);
    }
    // More rows than shown: a bar at the right with the rows shown in the accent.
    if (const int total = g.TotalRows(); total > g.rows) {
        const float x = g.area.right + 6.0f, unit = g.area.Height() / static_cast<float>(total);
        c.Fill({x, g.area.top, x + 3.0f, g.area.bottom}, kRule);
        c.Fill({x, g.area.top + static_cast<float>(v.firstListed) * unit, x + 3.0f,
                g.area.top + static_cast<float>(v.firstListed + g.rows) * unit}, kGold);
    }
    const int start = c.draw->VtxBuffer.Size;
    DrawPortraitMoves(c, layout, g, v);
    DrawPortraitStrip(c, layout, g, v, selected);
    Rise(c, start, motion, now, 2, 18.0f);
}

// ---- split screen's CHARACTERS with both players at once (split_pick.h; the user's U7 pick, 2026-12-09: "Both players
// pick at once on the character select. Player 1's cursor is orange and player 2's is blue, and each pad moves its own.
// Skins open on each player's half.") ---------------------------------------------------------------------------------

// A portrait tile's outline (its two cut corners) `grow` units outside `t`, in a player's colour.
void SplitCursor(const Canvas& c, Rect t, float cut, float grow, ImU32 colour) {
    t = {t.left - grow, t.top - grow, t.right + grow, t.bottom + grow};
    cut += grow * 0.4f;
    const ImVec2 p[6] = {c.At(t.left + cut, t.top), c.At(t.right, t.top), c.At(t.right, t.bottom - cut),
                         c.At(t.right - cut, t.bottom), c.At(t.left, t.bottom), c.At(t.left, t.top + cut)};
    c.draw->AddPolyline(p, 6, colour, ImDrawFlags_Closed, 3.0f * c.scale);
}

// A player's tag ("P1", "P2") in their colour, its middle at (x, y).
void SplitTag(const Canvas& c, int player, float x, float y, float size) {
    const std::string text = "P" + std::to_string(player + 1);
    const float w = c.Width(text, size) + 12.0f;
    const Rect tag{x - w * 0.5f, y - size * 0.5f - 3.0f, x + w * 0.5f, y + size * 0.5f + 3.0f};
    c.Slab(tag, kSeatColour[player], 4.0f);
    c.Centred(text, tag, size, kInk);
}

// Each player's card under the tiles: their pick (picture and name) and the tile their cursor is on; their skins while
// they choose one; their buttons. With one controller the card the menu's input is on is lit, the other one's X switches.
void DrawSplitCard(const Canvas& c, const Layout& layout, const splitpick::Layout& l, const View& v, int p) {
    const nativemenu::SplitPick& pick = *v.splitPick;
    const splitpick::State& s = v.splitState;
    const auto pi = static_cast<std::size_t>(p);
    const nativemenu::SplitPick::Player& me = pick.players[pi];
    const Rect card = l.card[pi];
    const ImU32 colour = kSeatColour[p];
    const bool active = s.padTwo || s.main == p;
    const bool skins = s.stage[pi] == splitpick::Stage::Skins;
    c.Slab(card, kBox, kRowSlant);
    c.SlabFrame(card, Fade(colour, active ? 0.95f : 0.35f), kRowSlant, active ? 2.0f : 1.0f);
    const float small = std::max(11.0f, layout.detailSize * 0.8f);
    const Rect band{card.left + kRowSlant + 6.0f, card.top + 4.0f, card.right - 14.0f, card.top + l.head};
    c.Title("PLAYER " + std::to_string(p + 1), band, l.head * 0.82f, colour);
    c.Line(skins ? "SKINS" : me.wearing >= 0 ? "READY" : "CHOOSING", band, small, skins ? colour : me.wearing >= 0 ? kGreen : kMuted, true);
    // Its buttons along the bottom: the menu's own device for the menu's player, a pad for player 2's own.
    prompts::Footer f;
    f.confirmIsB = v.confirmIsB;
    f.input = p == 1 && s.padTwo ? prompts::Input::Pad : v.input;
    f.confirmKey = v.confirmKey;
    f.backKey = v.backKey;
    if (!active) {
        f.x = "Switch here";
    } else if (skins) {
        f.move = Glyph::DPadLeftRight;
        f.moveLabel = "Skin";
        f.choose = "Wear";
        f.back = "Back";
    } else {
        f.move = Glyph::DPad;
        f.choose = "Pick";
        f.back = "Back";  // either player's B leaves the screen (2026-12-13)
    }
    const float promptH = small + 8.0f;
    const Rect foot{card.left + 16.0f, card.bottom - promptH - 4.0f, card.right - 16.0f - kRowSlant * 0.5f, card.bottom - 4.0f};
    c.Prompts(prompts::Build(f), foot, small, kMuted);
    const float top = card.top + l.head + 10.0f;
    if (skins) {
        // Their character's skins in a row: the cursor's outline in their colour, a bar under the one worn.
        const int count = static_cast<int>(me.skins.size());
        intermissionlayout::PortraitGrid tiles;
        tiles.gap = l.skinGap;
        tiles.nameSize = l.skinName;
        tiles.nameGap = 4.0f;
        float lineTop = top;
        for (int i = 0; i < count; ++i) {
            const Rect t = splitpick::SkinTile(l, p, i, count);
            tiles.tile = t.Width();
            const nativemenu::Item& item = me.skins[static_cast<std::size_t>(i)];
            ViewRow row;
            row.label = item.label;
            row.portrait = item.portrait;
            row.locked = item.locked;
            row.badge = item.badge;
            DrawPortraitTile(c, tiles, row, t);
            const float cut = std::round(t.Width() * 0.14f);
            if (i == me.wearing) c.Fill({t.left, t.bottom + 1.0f, t.right, t.bottom + 3.0f}, colour);
            if (i == s.skin[pi]) SplitCursor(c, t, cut, 3.0f, colour);
            lineTop = std::max(lineTop, tiles.Name(t).bottom + 4.0f);
        }
        if (count > 0) {
            const nativemenu::Item& on = me.skins[static_cast<std::size_t>(std::clamp(s.skin[pi], 0, count - 1))];
            const std::string title = on.help.substr(0, on.help.find('\n'));
            std::string line = on.detail.empty() ? title : title + "   " + on.detail;
            if (!on.healthRows.empty()) {
                // What they would have with the perks worn: "HEALTH 595 x0.6".
                const int most = on.healthRows.back().max;
                const std::string tag = ownhud::MaxTag(most);
                line += "   HEALTH " + ownhud::Points(most) + (tag.empty() ? tag : " " + tag);
            }
            c.Line(line, {card.left + 18.0f, lineTop, card.right - 18.0f - kRowSlant, std::min(lineTop + small + 4.0f, foot.top)}, small, kPaper);
        } else {
            c.Line("No skins.", {card.left + 18.0f, top, card.right - 18.0f, top + small + 4.0f}, small, kMuted);
        }
        return;
    }
    // Their pick's picture, then its name and the tile their cursor is on.
    const float size = std::max(24.0f, foot.top - 6.0f - top);
    float left = card.left + 18.0f;
    if (me.portrait >= 0) {
        if (const auto pic = portraits::Get(overlay::FrameDevice(), me.portrait); pic.texture) {
            const Rect box{left, top, left + size, top + size};
            const Rect uv = intermissionlayout::SquarePortraitUV(static_cast<float>(pic.width), static_cast<float>(pic.height));
            c.Fill(box, kCell);
            c.draw->AddImage(static_cast<ImTextureID>(pic.texture), c.At(box.left, box.top), c.At(box.right, box.bottom), {uv.left, uv.top},
                             {uv.right, uv.bottom});
            c.Frame(box, colour, 2.0f);
            left = box.right + 14.0f;
        }
    }
    const float right = card.right - 18.0f - kRowSlant;
    float y = top;
    c.Line(me.name, {left, y, right, y + layout.rowSize + 2.0f}, layout.rowSize, me.character >= 0 ? colour : kMuted);
    y += layout.rowSize + 6.0f;
    const int at = s.tile[pi];
    if (at >= 0 && at < static_cast<int>(pick.help.size())) {
        const std::string& help = pick.help[static_cast<std::size_t>(at)];
        const auto nl = help.find('\n');
        std::string rest = nl == std::string::npos ? std::string() : help.substr(nl + 1);
        std::replace(rest.begin(), rest.end(), '\n', ' ');
        c.Line(help.substr(0, nl), {left, y, right, y + small + 4.0f}, small, kPaper);
        y += small + 5.0f;
        c.Line(rest, {left, y, right, std::min(y + small + 2.0f, foot.top)}, small * 0.92f, kMuted);
    }
}

void DrawSplitPick(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const splitpick::State& s = v.splitState;
    const nativemenu::SplitPick& pick = *v.splitPick;
    const auto l = splitpick::Make(layout, v.textSize, v.totalItems);
    const auto& g = l.grid;
    const float tagSize = std::max(10.0f, g.nameSize * 0.72f);
    int order = 1;
    for (const ViewRow& row : v.rows) {
        const Rect t = g.Tile(row.index, v.firstListed);
        if (t.Width() <= 0.0f) continue;
        const int start = c.draw->VtxBuffer.Size;
        ViewRow plain = row;
        plain.selected = false;  // the players' own cursors below
        DrawPortraitTile(c, g, plain, t);
        // The tile each player picked: a bar in their colour under it (halves when both picked it).
        const bool one = pick.players[0].character == row.index, two = pick.players[1].character == row.index;
        const float mid = (t.left + t.right) * 0.5f;
        if (one) c.Fill({t.left, t.bottom + 1.0f, two ? mid : t.right, t.bottom + 4.0f}, kSeatColour[0]);
        if (two) c.Fill({one ? mid : t.left, t.bottom + 1.0f, t.right, t.bottom + 4.0f}, kSeatColour[1]);
        Rise(c, start, motion, now, std::min(order++, 10), 18.0f);
    }
    // The cursors over the tiles: player 1's around the tile, player 2's around that when both are on it; a tag on top.
    const float cut = std::round(g.tile * 0.14f);
    const bool shared = s.tile[0] == s.tile[1];
    for (int p = 0; p < 2; ++p) {
        if (s.stage[static_cast<std::size_t>(p)] == splitpick::Stage::Skins) continue;  // choosing a skin on their card
        const Rect t = g.Tile(s.tile[static_cast<std::size_t>(p)], v.firstListed);
        if (t.Width() <= 0.0f) continue;
        const bool both = shared && s.stage[0] == s.stage[1];
        SplitCursor(c, t, cut, p == 1 && both ? 7.0f : 3.0f, kSeatColour[p]);
        const float x = both ? (p == 0 ? t.left + t.Width() * 0.3f : t.right - t.Width() * 0.3f) : (t.left + t.right) * 0.5f;
        SplitTag(c, p, x, t.top - (p == 1 && both ? 7.0f : 3.0f), tagSize);
    }
    // More rows than shown: a bar at the right with the rows shown in the accent.
    if (const int total = g.TotalRows(); total > g.rows) {
        const float x = g.area.right + 6.0f, unit = g.area.Height() / static_cast<float>(total);
        c.Fill({x, g.area.top, x + 3.0f, g.area.bottom}, kRule);
        c.Fill({x, g.area.top + static_cast<float>(v.firstListed) * unit, x + 3.0f,
                g.area.top + static_cast<float>(v.firstListed + g.rows) * unit}, kGold);
    }
    const int start = c.draw->VtxBuffer.Size;
    for (int p = 0; p < 2; ++p) DrawSplitCard(c, layout, l, v, p);
    Rise(c, start, motion, now, 2, 18.0f);
    // The footer: how the two choose, and MUSIC.
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    const float size = layout.detailSize * 0.85f;
    const bool keys = v.input != prompts::Input::Pad;
    const std::string how = s.padTwo ? "Each controller moves its own cursor."
                                     : std::string("One controller: ") + (keys ? "R" : "X") + " switches player. A second one chooses at once.";
    c.Line(how, {footer.left + kPanelSlant * 0.6f, footer.top, footer.right - 160.0f, footer.bottom}, size, kMuted);
    prompts::Footer f;
    f.input = v.input;
    if (v.musicButton) f.view = "Music";
    c.Prompts(prompts::Build(f), footer, size, kMuted);
}

// ---- A style stage's boxes (rm/style.h; the user, 2026-12-01: "the better the rank less worst boxes are in the roulette
// and on S+ you get 2 or 3 best loot boxes") ----
constexpr float kSpinSeconds = 3.4f;     // the roulette's spin, easing out onto the box it stops on
constexpr float kDropEvery = 0.28f;      // S+: the boxes come one after another ...
constexpr float kDropSeconds = 0.4f;     // ... each popping in this long

namespace {

// ---- the stage's end (nativemenu::StageClear; the user's Stage Clear Screen page, 2026-12-01: "Build it as shown", and
// "also add the points and rank bar on normal runs") ----------------------------------------------------------------------
// TIME UP (a style stage), WHAT YOU DID a line at a time counting up, the POINTS adding up, the RANK bar filling through the
// marks with a pause at each, then the rank landing: the page's timing. A press ends it (AnimationPlaying, match_ui.cpp).
constexpr float kTimeUpSeconds = 1.4f;
constexpr float kRowEvery = 0.42f, kRowSlide = 0.25f, kCountSeconds = 0.38f;
constexpr float kColumnSeconds = 0.5f, kColumnGap = 0.12f, kColumnEmpty = 0.15f;
constexpr float kBarSeconds = 2.9f, kMarkPause = 0.22f, kLastStretch = 2.0f;
constexpr float kSlamSeconds = 0.55f, kSettleSeconds = 0.6f;
constexpr ImU32 kFaint = IM_COL32(142, 115, 96, 255);
// The style letters' colours (the HUD's gauge, hud_modules.inc kLetterColour): D, C, B, A, S.
constexpr ImU32 kLetterColour[5] = {kMuted, kGreen, kDust, kGold, IM_COL32(226, 65, 44, 255)};
constexpr const char* kMarkName[5] = {"C", "B", "A", "S", "S+"};

struct BarStretch {
    float t0 = 0.0f, t1 = 0.0f;
    double from = 0.0, to = 0.0;
    bool last = false;
    int mark = 0;  // the mark its end reaches (1..5; 0 none)
};

struct ClearPlan {
    float rows = 0.0f, points = 0.0f, pointsEnd = 0.0f, rank = 0.0f, slam = 0.0f, total = 0.0f;
    std::array<float, 5> column{};  // when each letter's column (or each part) starts counting ...
    std::array<float, 5> length{};  // ... and for how long
    double scale = 0.0, top = 0.0;  // the bar's whole length in points, and where the points stop on it
    std::vector<BarStretch> bar;
};

ClearPlan PlanClear(const nativemenu::StageClear& s) {
    ClearPlan p;
    float t = s.timeUp ? kTimeUpSeconds : 0.25f;
    p.rows = t;
    t += kRowEvery * static_cast<float>(s.did.size()) + 0.15f;
    p.points = t;
    const std::size_t columns = s.byLetter ? 5 : std::min<std::size_t>(5, s.parts.size());
    for (std::size_t i = 0; i < columns; ++i) {
        const bool any = s.byLetter ? s.letterKills[i] > 0 : s.parts[i].points > 0;
        p.column[i] = t;
        p.length[i] = any ? kColumnSeconds : 0.0f;
        t += any ? kColumnSeconds + kColumnGap : kColumnEmpty;
    }
    p.pointsEnd = t;
    t += 0.35f;
    p.rank = t;
    if (s.par > 0 && s.marks[4] > 0) {
        p.scale = static_cast<double>(s.marks[4]) * 1.15;
        p.top = std::clamp(static_cast<double>(s.points), 0.0, p.scale);
        const double perSecond = p.scale / static_cast<double>(kBarSeconds);
        double at = 0.0;
        for (std::size_t i = 0; i < s.marks.size(); ++i) {
            const double mark = static_cast<double>(s.marks[i]);
            if (mark > p.top) break;
            const float d = static_cast<float>(std::max(0.0, mark - at) / perSecond);
            p.bar.push_back({t, t + d, at, mark, false, static_cast<int>(i) + 1});
            t += d + kMarkPause;
            at = mark;
        }
        const float d = static_cast<float>(std::max(0.0, p.top - at) / perSecond) * kLastStretch;
        p.bar.push_back({t, t + d, at, p.top, true, 0});
        t += d;
    }
    p.slam = t;
    p.total = t + kSlamSeconds + kSettleSeconds;
    return p;
}

// Where the bar is at `t` (in points), the marks it has passed and when it passed the last of them.
double BarAt(const ClearPlan& p, float t, int& marks, float& markedAt) {
    marks = 0;
    markedAt = -10.0f;
    double value = 0.0;
    for (const BarStretch& b : p.bar) {
        if (t < b.t0) break;
        const float k = b.t1 > b.t0 ? std::clamp((t - b.t0) / (b.t1 - b.t0), 0.0f, 1.0f) : 1.0f;
        const float e = b.last ? 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k) : k;
        value = b.from + (b.to - b.from) * static_cast<double>(e);
        if (k >= 1.0f && b.mark > 0) {
            marks = b.mark;
            markedAt = b.t1;
        }
    }
    return value;
}

float Progress(float t, float start, float length) {
    if (length <= 0.0f) return t >= start ? 1.0f : 0.0f;
    return std::clamp((t - start) / length, 0.0f, 1.0f);
}
float EaseOut3(float k) { return 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k); }

ImU32 Mix(ImU32 a, ImU32 b, float k) {
    const auto channel = [&](unsigned shift) {
        const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(std::clamp(x + (y - x) * k, 0.0f, 255.0f)) << shift;
    };
    return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | channel(IM_COL32_A_SHIFT);
}

// The vertices from `start` scaled by `s` about (cx, cy) (canvas units).
void ScaleVertices(const Canvas& c, int start, float cx, float cy, float s) {
    const ImVec2 o = c.At(cx, cy);
    for (int i = start; i < c.draw->VtxBuffer.Size; ++i) {
        ImDrawVert& vert = c.draw->VtxBuffer[i];
        vert.pos.x = o.x + (vert.pos.x - o.x) * s;
        vert.pos.y = o.y + (vert.pos.y - o.y) * s;
    }
}

std::string Points(std::int64_t v) { return rm::score::FormatPoints(v); }

// A line in the display face in `r` (-1 left, 0 centred, 1 right); its width.
float Big(const Canvas& c, const std::string& text, Rect r, float size, ImU32 color, int align) {
    if (text.empty()) return 0.0f;
    ImFont* font = c.Display(size);
    const float w = font->CalcTextSizeA(size, FLT_MAX, 0, text.c_str()).x;
    const float left = align < 0 ? r.left : align == 0 ? (r.left + r.right - w) * 0.5f : r.right - w;
    c.draw->AddText(font, size * c.scale, c.At(left, (r.top + r.bottom - size) * 0.5f), color, text.c_str());
    return w;
}

// A dotted leader from x0 to x1 along y.
void Leader(const Canvas& c, float x0, float x1, float y, ImU32 color) {
    for (float x = x0; x + 2.0f <= x1; x += 7.0f) c.Fill({x, y, x + 2.0f, y + 2.0f}, color);
}

// A slab on the stage's end: its dark ground and rust frame.
void Plate(const Canvas& c, Rect r) {
    c.Slab(r, Fade(kCell, 0.82f), kTileSlant);
    c.SlabFrame(r, kRowLine, kTileSlant);
}

ImU32 RankColour(int marks) { return FromArgb(stageclear::kRankArgb[static_cast<std::size_t>(std::clamp(marks, 0, 5))], kMuted); }

void DrawStageClear(const Canvas& c, const Layout& layout, const View& v, float t) {
    const nativemenu::StageClear& s = v.stageClear;
    const ClearPlan p = PlanClear(s);
    const bool small = v.compact;
    const int start = c.draw->VtxBuffer.Size;
    const Rect area{layout.header.left, layout.list.top, layout.header.right, layout.footer.top - layout.gap};
    const float gap = small ? 8.0f : 16.0f, pad = small ? 8.0f : 14.0f;
    const float headSize = small ? 13.0f : 16.0f, headH = small ? 16.0f : 24.0f;
    const float rankH = s.par > 0 ? (small ? 84.0f : 136.0f) : (small ? 56.0f : 96.0f);
    const Rect upper{area.left, area.top, area.right, area.bottom - rankH - gap};
    const float split = upper.left + upper.Width() * (s.byLetter ? 0.42f : 0.47f);
    const Rect did{upper.left, upper.top, split - gap * 0.5f, upper.bottom};
    const Rect pts{split + gap * 0.5f, upper.top, upper.right, upper.bottom};
    const Rect rank{area.left, upper.bottom + gap, area.right, area.bottom};
    Plate(c, did);
    Plate(c, pts);
    Plate(c, rank);

    // WHAT YOU DID: a line at a time, its number counting up.
    {
        const float left = did.left + pad + 6.0f, right = did.right - pad - 8.0f;
        const Rect head{left, did.top + pad * 0.6f, right, did.top + pad * 0.6f + headH};
        c.Line("WHAT YOU DID", head, headSize, kDust);
        const float room = did.bottom - pad - head.bottom - 4.0f;
        const float pitch = std::min(small ? 22.0f : 44.0f, room / static_cast<float>(std::max<std::size_t>(1, s.did.size())));
        const float labelSize = small ? 13.0f : 19.0f, subSize = small ? 0.0f : 13.0f, valueSize = small ? 16.0f : 28.0f;
        for (std::size_t i = 0; i < s.did.size(); ++i) {
            const nativemenu::StageClear::Line& line = s.did[i];
            const float t0 = p.rows + kRowEvery * static_cast<float>(i);
            const float shown = Progress(t, t0, kRowSlide);
            if (shown <= 0.0f) continue;
            const int rowStart = c.draw->VtxBuffer.Size;
            const float top = head.bottom + 4.0f + pitch * static_cast<float>(i);
            const bool withSub = !line.sub.empty() && subSize > 0.0f && pitch >= 38.0f;
            const float labelBottom = withSub ? top + pitch * 0.56f : top + pitch;
            c.Line(line.label, {left, top, right, labelBottom}, labelSize, kPaper);
            if (withSub) c.Line(line.sub, {left, labelBottom - 1.0f, right, top + pitch - 3.0f}, subSize, kFaint);
            const Rect valueBox{left, top, right, top + pitch};
            float valueW = 0.0f;
            if (line.letter >= 0) {
                // The style gauge's best letter: its chip pops in.
                const float pop = Progress(t, t0 + 0.2f, 0.3f);
                if (pop > 0.0f) {
                    const int chipStart = c.draw->VtxBuffer.Size;
                    const float h = valueSize * 1.15f, w = valueSize * 1.55f;
                    const Rect chip{right - w, top + (pitch - h) * 0.5f, right, top + (pitch + h) * 0.5f};
                    c.Slab(chip, kLetterColour[std::clamp(line.letter, 0, 4)], kChipSlant);
                    Big(c, std::string(1, "DCBAS"[std::clamp(line.letter, 0, 4)]), chip, valueSize * 0.95f, kInk, 0);
                    ScaleVertices(c, chipStart, (chip.left + chip.right) * 0.5f, (chip.top + chip.bottom) * 0.5f,
                                  1.0f + 0.25f * (1.0f - EaseOut3(pop)));
                    valueW = w;
                }
            } else if (line.number >= 0) {
                const float k = EaseOut3(Progress(t, t0, kCountSeconds));
                const auto n = static_cast<std::int64_t>(std::llround(static_cast<double>(line.number) * static_cast<double>(k)));
                if (line.naira) {
                    const std::string text = "+" + rm::NairaText(n);
                    valueW = c.Width(text, valueSize * 0.82f);
                    c.Line(text, valueBox, valueSize * 0.82f, kPaper, true);
                } else {
                    valueW = Big(c, line.prefix + Points(n), valueBox, valueSize, kPaper, 1);
                }
            } else {
                valueW = Big(c, line.value, valueBox, valueSize, kPaper, 1);
            }
            // A list too full for a line under the label (or a split screen's): the small text beside it, where the whole of it
            // fits next to the number as it ends (a counting number grows).
            float labelEnd = left + c.Width(line.label, labelSize);
            if (!withSub && !line.sub.empty()) {
                const float besideSize = small ? 10.5f : 13.0f;
                const float subW = c.Width(line.sub, besideSize);
                float endW = valueW;
                if (line.letter < 0 && line.number >= 0) {
                    endW = line.naira ? c.Width("+" + rm::NairaText(line.number), valueSize * 0.82f)
                                      : c.Display(valueSize)->CalcTextSizeA(valueSize, FLT_MAX, 0, (line.prefix + Points(line.number)).c_str()).x;
                } else if (line.letter >= 0) {
                    endW = valueSize * 1.55f;
                }
                if (labelEnd + 10.0f + subW + 10.0f <= right - endW) {
                    c.Line(line.sub, {labelEnd + 10.0f, top, right - endW - 10.0f, top + pitch}, besideSize, kFaint);
                    labelEnd += 10.0f + subW;
                }
            }
            const float leadY = (withSub ? (top + labelBottom) * 0.5f : top + pitch * 0.5f) + labelSize * 0.3f;
            Leader(c, labelEnd + 10.0f, right - valueW - 10.0f, leadY, Fade(kMuted, 0.35f));
            MoveVertices(c, rowStart, -(1.0f - EaseOut3(shown)) * 12.0f * c.scale, 0.0f, shown);
        }
    }

    // POINTS: a style stage's kills and points at each letter, or an arena's parts; the total adding up with them.
    double sum = 0.0;
    {
        const float left = pts.left + pad + 6.0f, right = pts.right - pad - 8.0f;
        const Rect head{left, pts.top + pad * 0.6f, right, pts.top + pad * 0.6f + headH};
        c.Line("POINTS", head, headSize, kDust);
        float top = head.bottom + 2.0f;
        if (!small) {
            c.Line(s.byLetter ? "Each kill pays its points times the letter it lands on." : "Each kill pays its points; the clear adds its bonuses.",
                   {left, top, right, top + 18.0f}, 14.0f, kFaint);
            top += 22.0f;
        }
        const float totalSize = small ? 24.0f : 42.0f;
        const Rect total{left, pts.bottom - pad - totalSize - 4.0f, right, pts.bottom - pad};
        const Rect room{left, top, right, total.top - (small ? 4.0f : 10.0f)};
        if (s.byLetter) {
            const float colGap = small ? 4.0f : 6.0f;
            const float cw = (room.Width() - colGap * 4.0f) / 5.0f;
            for (std::size_t i = 0; i < 5; ++i) {
                const Rect col{room.left + static_cast<float>(i) * (cw + colGap), room.top, room.left + static_cast<float>(i) * (cw + colGap) + cw,
                               room.bottom};
                const bool started = t >= p.column[i];
                const bool any = s.letterKills[i] > 0;
                const float k = EaseOut3(Progress(t, p.column[i], p.length[i]));
                const ImU32 lc = kLetterColour[i];
                const int colStart = c.draw->VtxBuffer.Size;
                c.Fill(col, started && any ? Mix(kCell, lc, 0.15f) : kCell);
                c.Fill({col.left, col.top, col.right, col.top + 3.0f}, lc);
                const float h = col.Height();
                const float letterSize = std::min(small ? 22.0f : 34.0f, h * 0.34f);
                float y = col.top + 6.0f;
                Big(c, std::string(1, "DCBAS"[i]), {col.left, y, col.right, y + letterSize}, letterSize, lc, 0);
                y += letterSize + (small ? 1.0f : 3.0f);
                char mult[16];
                std::snprintf(mult, sizeof(mult), "x%g", static_cast<double>(s.letterMult[i]));
                const float lineSize = small ? 11.0f : 15.0f;
                c.Centred(mult, {col.left, y, col.right, y + lineSize}, lineSize, kMuted);
                y += lineSize + 1.0f;
                const int kills = started && any ? static_cast<int>(std::lround(static_cast<float>(s.letterKills[i]) * k)) : 0;
                const std::string killsText = !started ? "0 kills" : !any ? "no kills" : kills == 1 ? "1 kill" : std::to_string(kills) + " kills";
                c.Centred(killsText, {col.left, y, col.right, y + lineSize}, lineSize * 0.9f, kMuted);
                y += lineSize + 1.0f;
                const double counted = static_cast<double>(s.letterPoints[i]) * static_cast<double>(k);
                const float ptsSize = std::min(small ? 15.0f : 22.0f, col.bottom - y - 2.0f);
                Big(c, !started ? std::string("0") : !any ? std::string("-") : Points(std::llround(counted)), {col.left, y, col.right, col.bottom - 2.0f},
                    std::max(10.0f, ptsSize), kPaper, 0);
                MoveVertices(c, colStart, 0.0f, 0.0f, !started ? 0.3f : any ? 1.0f : 0.45f);
                if (started && any) sum += counted;
            }
        } else {
            const std::size_t n = std::min<std::size_t>(5, s.parts.size());
            const float pitch = n > 0 ? std::min(small ? 20.0f : 40.0f, room.Height() / static_cast<float>(n)) : 0.0f;
            const float labelSize = small ? 13.0f : 19.0f, valueSize = small ? 16.0f : 26.0f;
            for (std::size_t i = 0; i < n; ++i) {
                const nativemenu::StageClear::Part& part = s.parts[i];
                const bool started = t >= p.column[i];
                const float k = EaseOut3(Progress(t, p.column[i], p.length[i]));
                const Rect row{room.left, room.top + pitch * static_cast<float>(i), room.right, room.top + pitch * static_cast<float>(i + 1)};
                const int rowStart = c.draw->VtxBuffer.Size;
                c.Line(part.label, row, labelSize, kPaper);
                const double counted = static_cast<double>(part.points) * static_cast<double>(k);
                const std::string value = !started ? std::string("0") : part.points <= 0 ? std::string("-")
                                                                       : (i > 0 ? "+" : "") + Points(std::llround(counted));
                const float w = Big(c, value, row, valueSize, i > 0 ? kGreen : kPaper, 1);
                Leader(c, row.left + c.Width(part.label, labelSize) + 10.0f, row.right - w - 10.0f, (row.top + row.bottom) * 0.5f + labelSize * 0.3f,
                       Fade(kMuted, 0.35f));
                MoveVertices(c, rowStart, 0.0f, 0.0f, !started ? 0.3f : part.points > 0 ? 1.0f : 0.45f);
                if (started) sum += counted;
            }
        }
        c.Fill({total.left, total.top - (small ? 3.0f : 6.0f), total.right, total.top - (small ? 2.0f : 5.0f)}, kRowLine);
        c.Line(s.byLetter ? "STAGE POINTS" : "SCORE", total, small ? 13.0f : 16.0f, kDust);
        const std::int64_t shown = t >= p.pointsEnd ? s.points : std::llround(sum);
        const int totalStart = c.draw->VtxBuffer.Size;
        const float w = Big(c, Points(shown), total, totalSize, kPaper, 1);
        const float pop = Progress(t, p.pointsEnd, 0.32f);
        if (pop > 0.0f && pop < 1.0f) {
            ScaleVertices(c, totalStart, total.right - w * 0.5f, (total.top + total.bottom) * 0.5f, 1.0f + 0.18f * std::sin(pop * 3.14159f));
        }
    }

    // RANK: the bar filling through the marks to the points, the badge changing at each mark and landing on the rank.
    {
        const float left = rank.left + pad + 6.0f, right = rank.right - pad - 8.0f;
        const Rect head{left, rank.top + pad * 0.6f, right, rank.top + pad * 0.6f + headH};
        c.Line("RANK", head, headSize, kDust);
        int marks = 0;
        float markedAt = -10.0f;
        const double value = BarAt(p, t, marks, markedAt);
        const bool landed = t >= p.slam;
        const float bw = small ? 62.0f : 100.0f, bh = small ? 44.0f : 76.0f;
        const float labelSize = small ? 10.0f : 13.0f;
        const Rect badge{right - bw, head.top + (small ? 2.0f : 4.0f), right, head.top + (small ? 2.0f : 4.0f) + bh};
        if (s.par > 0) {
            const double now = p.top > 0.0 ? static_cast<double>(s.points) * value / p.top : 0.0;
            c.Line(Points(t >= p.rank ? std::llround(now) : 0) + "  of par " + Points(s.par), {left, head.top, badge.left - 24.0f, head.bottom},
                   small ? 12.0f : 16.0f, kMuted, true);
            const float trackH = small ? 14.0f : 30.0f;
            const float markSize = small ? 13.0f : 20.0f, valueSize = 13.0f;
            const float trackTop = head.bottom + (small ? 16.0f : 26.0f);
            const Rect track{left, trackTop, badge.left - 24.0f, trackTop + trackH};
            c.Fill(track, kCell);
            c.Frame(track, kRowLine);
            const auto xOf = [&](double points) { return track.left + track.Width() * static_cast<float>(std::clamp(points / p.scale, 0.0, 1.0)); };
            const float x = xOf(value);
            const ImU32 fill = marks > 0 ? RankColour(marks) : kFaint;
            if (x > track.left + 0.5f) {
                c.draw->AddRectFilledMultiColor(c.At(track.left, track.top), c.At(x, track.bottom), Fade(fill, 0.3f), fill, fill, Fade(fill, 0.3f));
            }
            for (std::size_t i = 0; i < 5; ++i) {
                const float mx = xOf(static_cast<double>(s.marks[i]));
                const bool hit = marks > static_cast<int>(i);
                const ImU32 mc = hit ? RankColour(static_cast<int>(i) + 1) : kFaint;
                c.Fill({mx - 1.0f, track.top - 3.0f, mx + 1.0f, track.bottom + 3.0f}, hit ? mc : Fade(kPaper, 0.3f));
                const int markStart = c.draw->VtxBuffer.Size;
                Big(c, kMarkName[i], {mx - 30.0f, track.top - 4.0f - markSize, mx + 30.0f, track.top - 4.0f}, markSize, mc, 0);
                if (hit && static_cast<int>(i) + 1 == marks) {
                    const float pop = Progress(t, markedAt, 0.3f);
                    if (pop < 1.0f) ScaleVertices(c, markStart, mx, track.top - 4.0f - markSize * 0.5f, 1.0f + 0.3f * std::sin(pop * 3.14159f));
                }
                if (!small) c.Centred(Points(s.marks[i]), {mx - 40.0f, track.bottom + 4.0f, mx + 40.0f, track.bottom + 4.0f + valueSize}, valueSize,
                                      hit ? kMuted : kFaint);
            }
            if (t >= p.rank) {
                c.Fill({x - 6.0f, track.top - 3.0f, x + 6.0f, track.bottom + 3.0f}, Fade(fill, 0.35f));
                c.Fill({x - 1.5f, track.top - 5.0f, x + 1.5f, track.bottom + 5.0f}, kPaper);
            }
            if (landed) c.Line(s.note, {left, track.bottom + (small ? 4.0f : 22.0f), track.right, track.bottom + (small ? 18.0f : 42.0f)},
                               small ? 12.0f : 16.0f, kMuted);
        } else if (landed) {
            c.Line(s.note, {left, head.bottom + 8.0f, badge.left - 24.0f, head.bottom + 30.0f}, small ? 12.0f : 16.0f, kMuted);
        }
        // The badge: the marks passed so far, then the rank given.
        const int passedNow = landed ? -1 : marks;
        const std::string letter = landed ? (s.rank.empty() ? std::string("-") : s.rank) : passedNow > 0 ? std::string(kMarkName[passedNow - 1]) : std::string("-");
        const ImU32 colour = landed ? (s.rank.empty() ? kRow : FromArgb(s.rankArgb, kMuted)) : passedNow > 0 ? RankColour(passedNow) : kRow;
        const bool none = colour == kRow;
        const bool plus = landed && s.rank == "S+";
        if (landed && !none) {
            const float glow = plus ? 9.0f : 5.0f;
            c.Slab({badge.left - glow, badge.top - glow, badge.right + glow, badge.bottom + glow}, Fade(colour, plus ? 0.4f : 0.22f), kTileSlant + glow);
        }
        const int badgeStart = c.draw->VtxBuffer.Size;
        c.Slab(badge, plus ? Mix(colour, IM_COL32(255, 248, 224, 255), 0.35f) : colour, kTileSlant);
        Big(c, letter, badge, bh * 0.62f, none ? kFaint : kInk, 0);
        const float bx = (badge.left + badge.right) * 0.5f, by = (badge.top + badge.bottom) * 0.5f;
        if (landed) {
            const float u = Progress(t, p.slam, kSlamSeconds);
            if (u < 1.0f) {
                const float scale = u < 0.55f ? 2.0f - 1.07f * (u / 0.55f) : 0.93f + 0.07f * ((u - 0.55f) / 0.45f);
                ScaleVertices(c, badgeStart, bx, by, scale);
                MoveVertices(c, badgeStart, 0.0f, 0.0f, std::min(1.0f, u / 0.25f));
            }
        } else if (marks > 0) {
            const float pop = Progress(t, markedAt, 0.3f);
            if (pop < 1.0f) ScaleVertices(c, badgeStart, bx, by, 1.0f + 0.2f * std::sin(pop * 3.14159f));
        }
        c.Centred(landed ? (s.rank.empty() ? "NO RANK" : "NEW RANK") : "RANK", {badge.left - 10.0f, badge.bottom + 3.0f, badge.right + 10.0f,
                                                                                    badge.bottom + 3.0f + labelSize + 2.0f},
                  labelSize, none ? kFaint : colour);
    }

    // The rank's landing shakes the screen a moment.
    const float shake = Progress(t, p.slam, 0.34f);
    if (shake > 0.0f && shake < 1.0f) MoveVertices(c, start, std::sin(shake * 3.14159f * 6.0f) * 4.0f * (1.0f - shake) * c.scale, 0.0f, 1.0f);

    // TIME UP: a style stage's end, over the panel first.
    if (s.timeUp && t < kTimeUpSeconds) {
        const float in = EaseOut3(Progress(t, 0.0f, 0.3f));
        const float out = 1.0f - Progress(t, 1.1f, 0.3f);
        c.Fill(layout.panel, Fade(IM_COL32(10, 6, 3, 255), 0.6f * out));
        const float cy = (area.top + area.bottom) * 0.5f, h = (small ? 64.0f : 124.0f) * in;
        const float l = layout.panel.left, r = layout.panel.right;
        c.draw->AddQuadFilled(c.At(l, cy - h * 0.5f + h * 0.12f), c.At(r, cy - h * 0.5f), c.At(r, cy + h * 0.5f - h * 0.12f), c.At(l, cy + h * 0.5f),
                              Fade(kGold, out));
        const float size = (small ? 48.0f : 100.0f) * (1.5f - 0.5f * in);
        if (h > 4.0f) Big(c, "TIME UP", {l, cy - size * 0.5f, r, cy + size * 0.5f}, size, Fade(kInk, out * in), 0);
    }
}

// The time the stage's end plays, for the footer and the press that ends it.
float ClearSeconds(const nativemenu::StageClear& s) { return PlanClear(s).total; }

// ---- B, the reel of loot (the user's pick on the Loot Box Workshop, 2026-12-01) ------------------------------------------
constexpr float kReelSeconds = 4.3f;  // its spin, easing out (quintic) onto the boxes' best reward ...
constexpr float kReelSettle = 0.45f;  // ... and the beat before the loot's list

void DrawReelCard(const Canvas& c, Rect t, const nativemenu::Roulette::Card& card, bool won, float alpha, float nameSize) {
    const ImU32 tier = FromArgb(card.argb, kMuted);
    if (won) c.Fill({t.left - 5.0f, t.top - 5.0f, t.right + 5.0f, t.bottom + 5.0f}, Fade(tier, 0.3f));
    c.draw->AddRectFilledMultiColor(c.At(t.left, t.top), c.At(t.right, t.bottom), Fade(Mix(kCell, tier, 0.08f), alpha), Fade(Mix(kCell, tier, 0.08f), alpha),
                                    Fade(Mix(kCell, tier, 0.32f), alpha), Fade(Mix(kCell, tier, 0.32f), alpha));
    c.Fill({t.left, t.bottom - 4.0f, t.right, t.bottom}, Fade(tier, alpha));
    const float pic = std::max(8.0f, std::min(t.Width() * 0.84f, t.Height() - nameSize * 2.0f - 12.0f));
    const float px = (t.left + t.right - pic) * 0.5f, py = t.top + 4.0f;
    if (card.naira) {
        c.Centred(rm::kNairaSign, {px, py, px + pic, py + pic}, pic * 0.72f, Fade(tier, alpha));
    } else if (!c.ItemPicture(card.gameItem, card.namedGun, px, py, pic, Fade(IM_COL32(255, 255, 255, 255), alpha))) {
        c.Icon(card.icon, px + pic * 0.18f, py + pic * 0.18f, pic * 0.64f, Fade(tier, alpha));
    }
    const float ny = py + pic + 2.0f;
    c.Centred(card.label, {t.left + 3.0f, ny, t.right - 3.0f, ny + nameSize}, nameSize, Fade(kPaper, alpha));
    c.Centred(card.sub, {t.left + 3.0f, ny + nameSize, t.right - 3.0f, ny + nameSize * 1.85f}, nameSize * 0.82f, Fade(won ? tier : kMuted, alpha));
    if (card.named) {
        // A named gun: a small diamond in its corner.
        const float d = 5.0f, cx = t.right - 9.0f, cy = t.top + 9.0f;
        c.draw->AddQuadFilled(c.At(cx, cy - d), c.At(cx + d, cy), c.At(cx, cy + d), c.At(cx - d, cy), Fade(kGold, alpha));
    }
    if (won) c.Frame(t, kGold, 2.5f);
}

// A lane of the reel: `cards` going by onto `stopAt` (a crate's OPEN 5 draws one a crate, `seed` each its own).
void DrawLootReel(const Canvas& c, Rect strip, const std::vector<nativemenu::Roulette::Card>& cards, int stopAt, std::uint32_t seed, float t,
                  float nameSize) {
    const int n = static_cast<int>(cards.size());
    if (n == 0) return;
    const int stop = std::clamp(stopAt, 0, n - 1);
    const float cardW = std::max(40.0f, strip.Height() * 0.86f), gap = 8.0f, pitch = cardW + gap;
    const float mid = (strip.left + strip.right) * 0.5f;
    // Where under the marker it stops: anywhere on the card, the same for this roulette.
    const float jitter = (static_cast<float>((seed >> 4) % 61u) - 30.0f) / 100.0f * cardW;
    const float k = std::clamp(t / kReelSeconds, 0.0f, 1.0f);
    const float eased = 1.0f - std::pow(1.0f - k, 5.0f);
    const float offset = (static_cast<float>(stop) * pitch + jitter) * eased;
    const bool landed = k >= 1.0f;
    for (int i = 0; i < n; ++i) {
        const float x = mid - cardW * 0.5f + static_cast<float>(i) * pitch - offset;
        if (x > strip.right || x + cardW < strip.left) continue;
        const bool won = landed && i == stop;
        DrawReelCard(c, {x, strip.top, x + cardW, strip.bottom}, cards[static_cast<std::size_t>(i)], won, landed && !won ? 0.3f : 1.0f, nameSize);
    }
    c.Fill({mid - 1.0f, strip.top, mid + 1.0f, strip.bottom}, Fade(kGold, 0.55f));
    c.draw->AddTriangleFilled(c.At(mid - 9.0f, strip.top - 2.0f), c.At(mid + 9.0f, strip.top - 2.0f), c.At(mid, strip.top + 10.0f), kGold);
    c.draw->AddTriangleFilled(c.At(mid - 9.0f, strip.bottom + 2.0f), c.At(mid + 9.0f, strip.bottom + 2.0f), c.At(mid, strip.bottom - 10.0f), kGold);
}

// The roulette's slots under the rank (the boxes S+ gave): the one it stopped on framed once the reel has landed.
void DrawSlots(const Canvas& c, Rect r, const nativemenu::Roulette& roulette, bool landed) {
    const std::vector<std::uint32_t>& slots = roulette.slots.empty() ? roulette.won : roulette.slots;
    const int n = static_cast<int>(slots.size());
    if (n == 0) return;
    const float size = std::max(4.0f, std::min(12.0f, (r.Width() - 3.0f * static_cast<float>(n - 1)) / static_cast<float>(n)));
    const int stop = roulette.stops.empty() ? -1 : roulette.stops.back();
    for (int i = 0; i < n; ++i) {
        const float x = r.left + static_cast<float>(i) * (size + 3.0f);
        const Rect q{x, r.bottom - size, x + size, r.bottom};
        const ImU32 col = FromArgb(slots[static_cast<std::size_t>(i)], kMuted);
        c.Fill(q, landed && stop >= 0 && i != stop ? Fade(col, 0.28f) : col);
        if (landed && i == stop) c.Frame({q.left - 2.0f, q.top - 2.0f, q.right + 2.0f, q.bottom + 2.0f}, kPaper, 1.5f);
    }
}

// What plays on each seat's screen (match_ui.cpp asks before a press goes on): its id while it plays, when the panel last
// drew it (a screen not drawn plays nothing), and the id a press asked to end.
std::atomic<std::uint32_t> g_playing[2]{};
std::atomic<long long> g_playingAt[2]{};
std::atomic<std::uint32_t> g_endId[2]{};

long long SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

void MarkPlaying(int seat, std::uint32_t id) {
    const int s = seat == 1 ? 1 : 0;
    g_playing[s].store(id);
    if (id != 0) g_playingAt[s].store(SteadyMs());
}

// A press asked to end `id` on this seat: true once (its clock then moves to the end).
bool EndRequested(int seat, std::uint32_t id) {
    std::uint32_t want = id;
    return id != 0 && g_endId[seat == 1 ? 1 : 0].compare_exchange_strong(want, 0u);
}

struct ClearClock {
    std::uint32_t id = 0;
    double at = 0.0;
};
ClearClock g_clear[2];

// ---- the refined LEADERBOARDS (the user's Leaderboards Refined canvas, 2026-12-02, "start now"; board_menus.h builds the
// data, board_layout.h the boxes) ----------------------------------------------------------------------------------------

// A button's prompt as the player's device shows it: the pad's glyph (R3, START and LT their own since 2026-12-09), the
// keyboard's key.
// `name`: "A", "B", "X", "Y", "LBRB", "R3", "START", "LT" (Z), "DPAD"; nothing for a button the device has no key for.
void AddPrompt(std::vector<Prompt>& out, const View& v, const std::string& name, const std::string& label) {
    const bool pad = v.input == prompts::Input::Pad;
    const bool mouse = v.input == prompts::Input::Mouse;
    if (name == "LBRB") {
        if (pad) out.push_back({Glyph::LB, Glyph::RB, label});
        else out.push_back({Glyph::Key, Glyph::Key, label, prompts::kKeyForLB, prompts::kKeyForRB});
    } else if (name == "DPAD") {
        if (pad) out.push_back({Glyph::DPad, Glyph::None, label});
        else if (!mouse) out.push_back({Glyph::Arrows, Glyph::None, label});
    } else if (name == "R3" || name == "START") {
        if (pad) out.push_back({prompts::ButtonGlyph(name), Glyph::None, label});
    } else if (pad) {
        const Glyph g = prompts::ButtonGlyph(name, v.confirmIsB);
        if (g != Glyph::None) out.push_back({g, Glyph::None, label});
    } else {
        const std::string cap = prompts::KeyCap(name, v.input, v.confirmKey, v.backKey);
        if (!cap.empty()) out.push_back({Glyph::Key, Glyph::None, label, cap});
    }
}

// A small tag: its slab and its word (`fill` behind, `ink` the word). Its width.
float Tag(const Canvas& c, const std::string& text, float left, float top, float h, ImU32 fill, ImU32 ink) {
    const float size = h * 0.62f;
    const float w = c.Width(text, size) + h * 0.9f;
    c.Slab({left, top, left + w, top + h}, fill, h * 0.3f);
    c.Centred(text, {left, top, left + w, top + h}, size, ink);
    return w;
}

// A costume's bust in a square (false: none).
bool Bust(const Canvas& c, int portrait, Rect box) {
    if (portrait < 0) return false;
    const auto p = portraits::Get(overlay::FrameDevice(), portrait);
    if (!p.texture) return false;
    const Rect uv = intermissionlayout::SquarePortraitUV(static_cast<float>(p.width), static_cast<float>(p.height));
    c.draw->AddImage(static_cast<ImTextureID>(p.texture), c.At(box.left, box.top), c.At(box.right, box.bottom), {uv.left, uv.top},
                     {uv.right, uv.bottom});
    return true;
}

// The board: the tabs, the chips, the tab's strip, its table, the cursor's run and the player's own place.
void DrawBoard(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const nativemenu::BoardTable& t = *v.board;
    const auto b = boardlayout::MakeBoard(layout);
    const int cursor = v.cursor;
    const nativemenu::BoardTable::Row* here = cursor >= 0 && cursor < static_cast<int>(t.rows.size()) ? &t.rows[static_cast<std::size_t>(cursor)] : nullptr;
    const int tab = here != nullptr ? here->tab : 0;
    const nativemenu::BoardTable::Tab* tabInfo = tab >= 0 && tab < static_cast<int>(t.tabs.size()) ? &t.tabs[static_cast<std::size_t>(tab)] : nullptr;
    const int bodyStart = c.draw->VtxBuffer.Size;

    // The tabs: LB at the left, RB at the right, the cursor's tab in the accent.
    {
        const float h = b.tabs.Height(), glyph = 22.0f, top = b.tabs.top + (h - glyph) * 0.5f;
        float left = b.tabs.left;
        const float lbW = c.Button(v, "LB", left, top, glyph);
        left += lbW > 0.0f ? lbW + 10.0f : 0.0f;
        float right = b.tabs.right;
        const float rbW = c.Button(v, "RB", right, top, glyph, true);
        right -= rbW > 0.0f ? rbW + 10.0f : 0.0f;
        float size = 16.0f, total = 0.0f;
        for (int pass = 0; pass < 3; ++pass) {
            total = 0.0f;
            for (const auto& tb : t.tabs) total += c.Width(tb.title, size) + 30.0f + 6.0f;
            if (total <= right - left) break;
            size -= 2.0f;
        }
        float x = left;
        for (std::size_t i = 0; i < t.tabs.size(); ++i) {
            const float w = c.Width(t.tabs[i].title, size) + 30.0f;
            const Rect r{x, b.tabs.top, std::min(x + w, right), b.tabs.bottom};
            const bool on = static_cast<int>(i) == tab;
            c.Slab(r, on ? kGold : kCell, kChipSlant);
            if (!on) c.SlabFrame(r, kRowLine, kChipSlant);
            c.Centred(t.tabs[i].title, r, size, on ? kInk : kMuted);
            x += w + 6.0f;
        }
    }
    // The period (Y), Enhanced Movement's side (LT) and the character (X).
    {
        const float h = b.filters.Height(), glyph = 20.0f, top = b.filters.top + (h - glyph) * 0.5f;
        float x = b.filters.left;
        const float yW = c.Button(v, "Y", x, top, glyph);
        x += yW > 0.0f ? yW + 8.0f : 0.0f;
        for (std::size_t i = 0; i < t.periods.size(); ++i) {
            const bool on = static_cast<int>(i) == t.period;
            const float w = c.Width(t.periods[i], 14.0f) + 26.0f;
            const Rect r{x, b.filters.top + 2.0f, x + w, b.filters.bottom - 2.0f};
            c.Slab(r, on ? kDust : kCell, kChipSlant);
            if (!on) c.SlabFrame(r, kRowLine, kChipSlant);
            c.Centred(t.periods[i], r, 14.0f, on ? kInk : kMuted);
            x += w + 6.0f;
        }
        if (!t.emSides.empty()) {
            x += 14.0f;
            const float ltW = c.Button(v, "LT", x, top, glyph);
            x += ltW > 0.0f ? ltW + 8.0f : 0.0f;
            for (std::size_t i = 0; i < t.emSides.size(); ++i) {
                const bool on = static_cast<int>(i) == t.emSide;
                const float w = c.Width(t.emSides[i], 14.0f) + 26.0f;
                const Rect r{x, b.filters.top + 2.0f, x + w, b.filters.bottom - 2.0f};
                c.Slab(r, on ? kDust : kCell, kChipSlant);
                if (!on) c.SlabFrame(r, kRowLine, kChipSlant);
                c.Centred(t.emSides[i], r, 14.0f, on ? kInk : kMuted);
                x += w + 6.0f;
            }
        }
        const float charW = c.Width(t.character, 14.0f) + 26.0f;
        float right = b.filters.right;
        const float xW = c.Button(v, "X", right, top, glyph, true);
        right -= xW > 0.0f ? xW + 8.0f : 0.0f;
        const Rect chip{right - charW, b.filters.top + 2.0f, right, b.filters.bottom - 2.0f};
        c.Slab(chip, kCell, kChipSlant);
        c.SlabFrame(chip, t.character == "ALL CHARACTERS" ? kRowLine : kDust, kChipSlant);
        c.Centred(t.character, chip, 14.0f, t.character == "ALL CHARACTERS" ? kMuted : kDust);
        if (tabInfo != nullptr) c.Line(tabInfo->count, {x + 12.0f, b.filters.top, chip.left - 12.0f, b.filters.bottom}, 15.0f, kPaper);
    }
    // The tab's strip: its pieces with marks between them, its note at the right.
    if (tabInfo != nullptr) {
        float right = b.info.right;
        if (!tabInfo->note.empty()) {
            const float w = c.Width(tabInfo->note, 13.0f) + 2.0f;
            c.Line(tabInfo->note, {right - w, b.info.top, right, b.info.bottom}, 13.0f, kMuted, true);
            right -= w + 16.0f;
        }
        float x = b.info.left;
        // The two-player boards' lengths (RT; the Online leaderboards workshop, 2026-12-24: "a length chip on RT"), before the
        // tab's line.
        if (tabInfo->lengths && !t.lengths.empty()) {
            const float glyph = 18.0f, top = b.info.top + (b.info.Height() - glyph) * 0.5f;
            const float rtW = c.Button(v, "RT", x, top, glyph);
            x += rtW > 0.0f ? rtW + 8.0f : 0.0f;
            for (std::size_t i = 0; i < t.lengths.size(); ++i) {
                const bool on = static_cast<int>(i) == t.length;
                const float w = c.Width(t.lengths[i], 13.0f) + 22.0f;
                const Rect r{x, b.info.top + 1.0f, x + w, b.info.bottom - 1.0f};
                c.Slab(r, on ? kDust : kCell, kChipSlant);
                if (!on) c.SlabFrame(r, kRowLine, kChipSlant);
                c.Centred(t.lengths[i], r, 13.0f, on ? kInk : kMuted);
                x += w + 5.0f;
            }
            x += 14.0f;
        }
        for (std::size_t i = 0; i < tabInfo->info.size(); ++i) {
            if (i > 0) {
                const float mid = (b.info.top + b.info.bottom) * 0.5f;
                c.Fill({x + 6.0f, mid - 2.0f, x + 10.0f, mid + 2.0f}, kGold);
                x += 18.0f;
            }
            const ImU32 colour = i == 0 ? kDust : kPaper;
            const float w = std::min(c.Width(tabInfo->info[i], 14.0f) + 1.0f, std::max(0.0f, right - x));
            c.Line(tabInfo->info[i], {x, b.info.top, x + w, b.info.bottom}, 14.0f, colour);
            x += w;
            if (x >= right) break;
        }
    }
    c.Fill({b.table.left, b.info.bottom + 3.0f, b.preview.right, b.info.bottom + 4.0f}, kRowLine);
    Rise(c, bodyStart, motion, now, 1, 18.0f);

    // The table.
    static constexpr const char* kHeads[boardlayout::kColumns] = {"PLACE", "ASC", "PLAYER", "SCORE", "ARENAS", "TIME", "KILLS", "HITS"};
    static constexpr int kAlign[boardlayout::kColumns] = {-1, 0, -1, 1, 0, 1, 1, 1};  // -1 left, 0 centre, 1 right
    const auto cell = [&](int column, const std::string& text, Rect row, float size, ImU32 colour) {
        const Rect& col = b.columns[static_cast<std::size_t>(column)];
        const Rect r{col.left, row.top, col.right, row.bottom};
        if (kAlign[column] < 0) c.Line(text, r, size, colour);
        else if (kAlign[column] == 0) c.Centred(text, r, size, colour);
        else c.Line(text, r, size, colour, true);
    };
    for (int i = 0; i < boardlayout::kColumns; ++i) cell(i, kHeads[i], b.head, 12.0f, kMuted);
    if (here != nullptr && !here->entry) {
        // An empty board: why, in its middle.
        const Rect mid{b.table.left, b.rowsTop + 40.0f, b.table.right, b.rowsTop + 90.0f};
        c.Centred(here->name, mid, 26.0f, here->name == "NO ANSWER" ? kShort : kMuted);
        c.CentredLines(v.help, {b.table.left + 20.0f, mid.bottom + 4.0f, b.table.right - 20.0f, mid.bottom + 50.0f}, 14.0f, kMuted, 2);
    }
    int order = 2;
    for (const ViewRow& row : v.rows) {
        if (row.index < 0 || row.index >= static_cast<int>(t.rows.size())) continue;
        const auto& r = t.rows[static_cast<std::size_t>(row.index)];
        if (!r.entry) continue;
        const Rect box = b.Row(row.index - v.firstListed);
        const int start = c.draw->VtxBuffer.Size;
        if (r.gapBefore) {
            for (float x = box.left + 10.0f; x < box.right - 10.0f; x += 10.0f) c.Fill({x, box.top - 3.0f, x + 3.0f, box.top - 1.0f}, kRule);
        }
        c.Slab(box, row.selected ? kGold : kRow, kChipSlant);
        if (r.mine) c.SlabFrame(box, row.selected ? kInk : kGold, kChipSlant, 2.0f);
        const ImU32 text = row.selected ? kInk : kPaper;
        const float size = 15.0f;
        cell(boardlayout::kPlace, r.place, box, 16.0f, row.selected ? kInk : r.rank >= 1 && r.rank <= 3 ? kDust : kMuted);
        cell(boardlayout::kAsc, r.asc, box, size, row.selected ? kInk : r.asc == "-" ? kMuted : IM_COL32(222, 92, 62, 255));
        {
            Rect col = b.columns[boardlayout::kPlayer];
            // The player's face (the Ascension Workshop's board mockup): their character's bust before the name.
            const float face = box.Height() - 4.0f;
            if (row.portrait >= 0 && face > 8.0f) {
                const Rect f{col.left, box.top + 2.0f, col.left + face, box.top + 2.0f + face};
                c.Fill(f, kCell);
                if (Bust(c, row.portrait, f)) col.left += face + 8.0f;
            }
            if (face > 8.0f) for (const int portrait : r.teamPortraits) {
                if (portrait < 0) continue;
                const Rect f{col.left-4,box.top+2,col.left-4+face,box.top+2+face};
                c.Fill(f,kCell);
                if (Bust(c,portrait,f)) col.left += face+2;
            }
            // An online pair's guest (2026-12-21, L1 "pair": both busts), beside the host's.
            if (r.partnerPortrait >= 0 && face > 8.0f) {
                const Rect f{col.left - 4.0f, box.top + 2.0f, col.left - 4.0f + face, box.top + 2.0f + face};
                c.Fill(f, kCell);
                if (Bust(c, r.partnerPortrait, f)) col.left += face + 4.0f;
            }
            float tags = 0.0f;
            const float h = 15.0f, top = (box.top + box.bottom - h) * 0.5f;
            if (r.mine) tags += c.Width("YOU", h * 0.62f) + h * 0.9f + 6.0f;
            if (r.verified) tags += c.Width("STEAM", h * 0.62f) + h * 0.9f + 6.0f;
            if (r.em) tags += c.Width("EM", h * 0.62f) + h * 0.9f + 6.0f;
            const float nameW = std::min(c.Width(r.name, size) + 1.0f, std::max(0.0f, col.Width() - tags));
            std::string scrolling;
            if (row.selected && !r.teamPortraits.empty() && nameW > 0 && c.Width(r.name,size) > nameW) {
                const auto loop = r.name + "     ";
                const auto offsetChars = static_cast<std::size_t>(SteadyMs()/280) % loop.size();
                scrolling = loop.substr(offsetChars) + loop.substr(0,offsetChars);
                while (!scrolling.empty() && c.Width(scrolling,size)>nameW) scrolling.pop_back();
            }
            float x = col.left + nameW + 6.0f;
            if (!scrolling.empty()) {
                c.Line(scrolling,{col.left,box.top,col.left+nameW,box.bottom},size,text);
            } else if (r.look && !r.look->Plain()) {
                // A plate or banner runs the whole PLAYER column (the user, 2026-12-14: "too short and doesn't show steam ...
                // should be longer so it fit fine on the leaderboards"): the tags sit on it, every row's the same length.
                const float nameRight = col.right - tags - (tags > 0.0f ? 6.0f : 0.0f);  // a clipped name keeps a gap before them
                x = c.Named(r.name, r.look.get(), {col.left, box.top + 1.0f, nameRight, box.bottom - 1.0f}, size, text, true, false,
                            col.right + 4.0f) + 6.0f;
                x = std::min(x, col.right - tags);  // a name clipped short of the tags: they keep their room
            } else {
                c.Line(r.name, {col.left, box.top, col.left + nameW, box.bottom}, size, text);
            }
            if (r.verified) x += Tag(c, "STEAM", x, top, h, row.selected ? kInk : kGreen, row.selected ? kGold : kInk) + 6.0f;
            if (r.em) x += Tag(c, "EM", x, top, h, row.selected ? kInk : kShort, row.selected ? kGold : kInk) + 6.0f;
            if (r.mine) Tag(c, "YOU", x, top, h, row.selected ? kInk : kGold, row.selected ? kGold : kInk);
        }
        cell(boardlayout::kScore, r.score, box, size, row.selected ? kInk : kDust);
        cell(boardlayout::kArenas, r.arenas, box, size, text);
        cell(boardlayout::kTime, r.time, box, size, text);
        cell(boardlayout::kKills, r.kills, box, size, text);
        cell(boardlayout::kHits, r.hits, box, size, text);
        Rise(c, start, motion, now, order++, 12.0f);
        if (row.selected) Slide(c, start, motion, now);
    }
    // The scroll mark beside a tab longer than the table.
    {
        int from = cursor, to = cursor + 1;
        while (from > 0 && t.rows[static_cast<std::size_t>(from - 1)].tab == tab) --from;
        while (to < static_cast<int>(t.rows.size()) && t.rows[static_cast<std::size_t>(to)].tab == tab) ++to;
        const int count = to - from;
        if (count > boardlayout::kTableRows) {
            const float top = b.rowsTop, height = b.pitch * boardlayout::kTableRows - 4.0f, unit = height / static_cast<float>(count);
            const float x = b.table.right + 4.0f;
            c.Fill({x, top, x + 3.0f, top + height}, kRule);
            c.Fill({x, top + static_cast<float>(v.firstListed - from) * unit, x + 3.0f,
                    top + static_cast<float>(v.firstListed - from + boardlayout::kTableRows) * unit}, kGold);
        }
    }

    // The cursor's run.
    const int previewStart = c.draw->VtxBuffer.Size;
    Plate(c, b.preview);
    if (here != nullptr && here->entry) {
        const Rect in{b.preview.left + 22.0f, b.preview.top + 12.0f, b.preview.right - 18.0f, b.preview.bottom - 12.0f};
        float bust = 0.0f;
        for (const ViewRow& row : v.rows) {
            if (!row.selected || row.portrait < 0) continue;
            const Rect box{in.right - 64.0f, in.top, in.right, in.top + 64.0f};
            c.Fill(box, kCell);
            if (Bust(c, row.portrait, box)) bust = 72.0f;
            c.Frame(box, kRule);
        }
        c.Title(here->title, {in.left, in.top, in.right - bust, in.top + 34.0f}, 28.0f, kGold);
        c.Line(here->sub, {in.left, in.top + 36.0f, in.right - bust, in.top + 56.0f}, 14.0f, kMuted);
        float y = in.top + 70.0f;
        const float colW = (in.Width() - 12.0f) * 0.5f;
        for (std::size_t i = 0; i < here->stats.size(); ++i) {
            const float x = in.left + static_cast<float>(i % 2) * (colW + 12.0f);
            const float top = y + static_cast<float>(i / 2) * 40.0f;
            c.Line(here->stats[i].label, {x, top, x + colW, top + 14.0f}, 11.0f, kMuted);
            c.Line(here->stats[i].value, {x, top + 15.0f, x + colW, top + 34.0f}, 15.0f, i == 0 ? kDust : kPaper);
        }
        y += 40.0f * static_cast<float>((here->stats.size() + 1) / 2) + 6.0f;
        if (!here->bars.empty() && y + 60.0f < in.bottom) {
            c.Line("EACH ARENA", {in.left, y, in.right, y + 16.0f}, 12.0f, kDust);
            y += 20.0f;
            const std::size_t n = here->bars.size();
            const bool labels = n <= 8;
            const Rect area{in.left, y, in.right, in.bottom - (labels ? 16.0f : 0.0f)};
            std::int64_t most = 1;
            for (const auto& bar : here->bars) most = std::max(most, bar.score);
            const float gap = n > 20 ? 1.0f : 4.0f;
            const float w = (area.Width() - gap * static_cast<float>(n - 1)) / static_cast<float>(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& bar = here->bars[i];
                const float x = area.left + static_cast<float>(i) * (w + gap);
                const float h = std::max(3.0f, area.Height() * static_cast<float>(static_cast<double>(bar.score) / static_cast<double>(most)));
                c.Fill({x, area.bottom - h, x + w, area.bottom}, bar.boss ? kTier[0] : kDust);
                if (labels) c.Centred(bar.label, {x - gap * 0.5f, area.bottom + 1.0f, x + w + gap * 0.5f, area.bottom + 15.0f}, 10.0f, kMuted);
            }
        }
    }
    // The player's own place.
    if (tabInfo != nullptr && !tabInfo->youTitle.empty()) {
        Plate(c, b.you);
        const Rect in{b.you.left + 22.0f, b.you.top + 10.0f, b.you.right - 18.0f, b.you.bottom - 8.0f};
        const float titleW = std::min(c.Display(24.0f)->CalcTextSizeA(24.0f, FLT_MAX, 0, tabInfo->youTitle.c_str()).x, in.Width());
        c.Title(tabInfo->youTitle, {in.left, in.top, in.left + titleW + 2.0f, in.top + 30.0f}, 24.0f, kGold);
        c.Line(tabInfo->youSub, {in.left + titleW + 14.0f, in.top + 6.0f, in.right, in.top + 28.0f}, 14.0f, kDust);
        c.Block(tabInfo->youLine, {in.left, in.top + 38.0f, in.right, in.bottom}, 14.0f, kPaper);
    }
    Rise(c, previewStart, motion, now, 2, 18.0f);
}

std::vector<Prompt> BoardPrompts(const View& v) {
    std::vector<Prompt> out;
    AddPrompt(out, v, "LBRB", "Board");
    AddPrompt(out, v, "Y", "Period");
    if (v.board && !v.board->emSides.empty()) AddPrompt(out, v, "LT", "EM");
    const nativemenu::BoardTable::Row* here =
        v.board && v.cursor >= 0 && v.cursor < static_cast<int>(v.board->rows.size()) ? &v.board->rows[static_cast<std::size_t>(v.cursor)] : nullptr;
    // RT's lengths on the two-player boards (2026-12-24).
    if (here != nullptr && here->tab >= 0 && here->tab < static_cast<int>(v.board->tabs.size()) &&
        v.board->tabs[static_cast<std::size_t>(here->tab)].lengths && !v.board->lengths.empty())
        AddPrompt(out, v, "RT", "Length");
    AddPrompt(out, v, "X", "Character");
    AddPrompt(out, v, "A", here != nullptr && here->entry ? "Open run" : "Ask again");
    if (v.board && v.board->canJump) AddPrompt(out, v, "R3", "Jump to you");
    if (v.musicButton) AddPrompt(out, v, "VIEW", "Music");
    AddPrompt(out, v, "B", "Back");
    return out;
}

// ---- the MUSIC screen (nativemenu::MusicShelf; the user's Music Menu answers, 2026-12-08: "A grid of covers ... The right
// panel shows the cursor's album larger, with its songs and where each one plays") ----------------------------------------
// The covers four across (musiclayout): a cover each, framed green while it is on, greyed while off, dark with its price
// while locked; the cursor's in gold. The right: its cover larger, its name and maker, ON / OFF / LOCKED, its songs, each
// with where it plays (MENU, SHOP, BATTLE, BOSS, a character's runs), and what A does.

using MusicState = nativemenu::MusicShelf::State;

ImU32 PlaceColour(const std::string& place) {
    if (place == "MENU") return kDust;
    if (place == "SHOP") return kGreen;
    if (place == "BATTLE") return IM_COL32(226, 65, 44, 255);
    if (place == "BOSS") return kGold;
    return IM_COL32(110, 186, 255, 255);  // a character's runs
}

// ---- ACHIEVEMENTS' tiles and card (the user's answers on the Achievements that fit workshop, 2026-12-13,
// https://claude.ai/artifact/4U4p4AMHJPQt65AgzTQmqG; achievements_layout.h the boxes, achievements_menus.h the words) ------
// The cursor's tab as squares four across ("tiles"): each its medal large in its metal (a bust on CHARACTERS and UNLOCKS), its
// name, the tiers' diamonds, a bar and the count; the cursor's square gold. At the right the cursor's card ("a card with the
// tiers"): its medal and name with its tier and the next, the goal and a bar, then CAREER's tiers as a ladder, a character's
// five or an event's missions as a checklist, or what it gives; the foot line. The card fits its box: its words shrink (to
// 70%) rather than page, and nothing is drawn past it.

using AchCard = nativemenu::AchievementCard;

const AchCard* CardOf(const View& v, int index) {
    if (!v.achievements || index < 0 || index >= static_cast<int>(v.achievements->size())) return nullptr;
    return &(*v.achievements)[static_cast<std::size_t>(index)];
}

// One square. `nameLines`: the name's room (1, or 2 when a name of its tab needs two), alike on the tab's squares so their
// medals line up.
void DrawAchievementTile(const Canvas& c, const Layout& layout, const ViewRow& row, const AchCard* card, Rect box, int nameLines) {
    const bool lit = row.selected;
    const bool cast = row.cast && row.metal > 0;
    const float rank = static_cast<float>(std::clamp(row.metal, 1, 4));
    const ImU32 face = cast ? MetalCol(row.metal, false) : kRowLine;
    if (lit) {
        c.Slab(box, kGold, kTileSlant);
        c.SlabFrame(box, cast ? MetalCol(row.metal, true) : kGold, kTileSlant, 2.0f);
    } else if (cast) {
        c.Slab(box, Mix2(kRow, face, 0.14f + 0.05f * rank), kTileSlant);
        c.SlabFrame(box, face, kTileSlant, rank >= 3.0f ? 2.0f : 1.5f);
    } else {
        c.Slab(box, kCell, kTileSlant);
        c.SlabFrame(box, row.tint == AchCard::kOpen ? Fade(kGreen, 0.7f) : kRowLine, kTileSlant);
    }
    if (cast && row.metal >= 4) Shine(c, box, kTileSlant, row.index, lit);
    const float pad = std::max(5.0f, box.Height() * 0.05f);
    const float nameSize = std::max(13.0f, layout.rowSize * 0.68f);
    const float small = std::max(11.0f, layout.detailSize * 0.62f);
    const float pip = std::max(3.5f, small * 0.3f), barH = std::max(4.0f, small * 0.32f);
    // The foot of every square alike: the diamonds, a bar and the count (or its line), so the medals line up.
    const float bottom = box.bottom - pad;
    const float infoTop = bottom - (pip * 2.0f + 4.0f + barH + 4.0f + small);
    const float nameBottom = infoTop - 3.0f;
    const float nameTop = nameBottom - nameSize * static_cast<float>(nameLines);
    const float picTop = box.top + pad;
    const float pic = std::max(16.0f, std::min(nameTop - 4.0f - picTop, box.Width() * 0.52f));
    const float picLeft = (box.left + box.right - pic) * 0.5f;
    if (row.portrait >= 0) {
        // CHARACTERS and UNLOCKS: the bust, dim while it is locked.
        const Rect r{picLeft, picTop, picLeft + pic, picTop + pic};
        c.Fill(r, kCell);
        const bool dim = card != nullptr && card->tileDim;
        DrawBust(c, row.portrait, {r.left + 2.0f, r.top + 2.0f, r.right - 2.0f, r.bottom - 2.0f},
                 dim ? IM_COL32(150, 150, 150, 170) : IM_COL32(255, 255, 255, 255));
        c.Frame(r, lit ? kInk : cast ? MetalCol(row.metal, true) : row.tint == AchCard::kOpen ? kGreen : kRowLine, cast || lit ? 2.0f : 1.0f);
    } else {
        MedalIn(c, row, picLeft, picTop, pic);
    }
    if (!row.badge.empty()) {
        // NEW, PINNED: its tag in the top left corner, past the slant.
        const float size = std::max(9.0f, layout.detailSize * 0.52f);
        const float w = c.Width(row.badge, size) + 10.0f;
        const Rect chip{box.left + kTileSlant * 0.5f + 3.0f, box.top + 4.0f, box.left + kTileSlant * 0.5f + 3.0f + w, box.top + 6.0f + size};
        c.Fill(chip, row.badge == "NEW" ? (lit ? kInk : kGold) : kDust);
        c.Centred(row.badge, chip, size, row.badge == "NEW" && lit ? kGold : kInk);
    }
    const bool secret = row.label == "???";
    c.CentredLines(row.label, {box.left + pad, nameTop, box.right - pad, nameBottom}, nameSize, lit ? kInk : secret ? kMuted : kPaper, nameLines);
    if (card == nullptr) return;
    const float countTop = bottom - small;
    if (!card->tileLine.empty()) {
        // A secret's hint, a feat's metal, a master's title: over the count, two lines at most.
        const Rect r{box.left + pad, infoTop, box.right - pad, card->tileCount.empty() ? bottom : countTop - 2.0f};
        c.CentredLines(card->tileLine, r, small, lit ? kInk : CardInk(card->tileLineMetal, kMuted), card->tileCount.empty() ? 2 : 1);
    } else {
        if (!row.pips.empty()) {
            const float n = static_cast<float>(row.pips.size());
            const float w = (n - 1.0f) * pip * 2.9f + pip * 2.0f;
            float cx = (box.left + box.right - w) * 0.5f + pip;
            for (const int p : row.pips) {
                Diamond(c, cx, infoTop + pip, pip, p < 0 ? -p : p, p > 0, lit);
                cx += pip * 2.9f;
            }
        }
        if (card->tileBar >= 0.0f) {
            const float bw = (box.Width() - pad * 2.0f) * 0.86f;
            const float y = infoTop + pip * 2.0f + 4.0f;
            const Rect bar{(box.left + box.right - bw) * 0.5f, y, (box.left + box.right + bw) * 0.5f, y + barH};
            c.Fill(bar, lit ? Fade(kInk, 0.3f) : IM_COL32(58, 42, 28, 255));
            c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(card->tileBar, 0.0f, 1.0f), bar.bottom}, lit ? kInk : kGreen);
        }
    }
    c.Centred(card->tileCount, {box.left + pad, countTop, box.right - pad, bottom}, small, lit ? kInk : card->tileDone ? kGreen : kDust);
}

// The cursor's card in `outer` (the layout's help column).
void DrawAchievementCard(const Canvas& c, const Layout& layout, const View& v, const ViewRow& row, const AchCard& card, Rect outer) {
    c.Slab(outer, kBox, kRowSlant);
    c.SlabFrame(outer, kRowLine, kRowSlant);
    const float pad = (v.compact ? 10.0f : 17.0f) + kRowSlant * 0.5f;
    const Rect box{outer.left + pad, outer.top + pad, outer.right - pad, outer.bottom - pad};
    const float footSize = layout.detailSize * 0.7f;
    const float bottom = card.foot.empty() ? box.bottom : box.bottom - footSize - 12.0f;
    const float W = box.Width();
    // Everything above the foot at `k` of its size; its height. Drawn only when `draw`.
    const auto pass = [&](float k, bool draw) -> float {
        float y = box.top;
        // The top: the medal (a bust) and the name with its tier and the next.
        const float pic = std::min(W * 0.24f, (v.compact ? 48.0f : 72.0f) + layout.detailSize * 0.5f) * k;
        const float nameSize = layout.rowSize * 1.12f * k, tierSize = layout.detailSize * 0.78f * k;
        const float textLeft = box.left + pic + 14.0f * k;
        const float textH = nameSize + 6.0f * k + tierSize;
        const float topH = std::max(pic, textH);
        if (draw) {
            const float py = y + (topH - pic) * 0.5f;
            if (row.portrait >= 0) {
                const Rect r{box.left, py, box.left + pic, py + pic};
                c.Fill(r, kCell);
                DrawBust(c, row.portrait, {r.left + 2.0f, r.top + 2.0f, r.right - 2.0f, r.bottom - 2.0f});
                c.Frame(r, row.cast && row.metal > 0 ? MetalCol(row.metal, true) : kRowLine, row.cast ? 2.0f : 1.0f);
            } else {
                MedalIn(c, row, box.left, py, pic);
            }
            const float ty = y + (topH - textH) * 0.5f;
            FitLine(c, card.name, {textLeft, ty, box.right, ty + nameSize}, nameSize, row.label == "???" ? kMuted : kPaper);
            // "TIER II OF V · NEXT: III, SILVER", each in its colour, smaller when it is long.
            const std::string dot = card.tier.empty() || card.next.empty() ? std::string() : std::string(" \xC2\xB7 ");
            float ts = tierSize;
            const auto width = [&](float s) { return c.Width(card.tier, s) + c.Width(dot, s) + c.Width(card.next, s); };
            while (ts > tierSize * 0.75f && width(ts) > box.right - textLeft) ts -= 0.5f;
            const float ly = ty + nameSize + 6.0f * k;
            float x = textLeft;
            const auto piece = [&](const std::string& text, ImU32 color) {
                if (text.empty()) return;
                const float w = c.Width(text, ts) + 1.0f;
                c.Line(text, {x, ly, std::min(box.right, x + w), ly + tierSize}, ts, color);
                x += w;
            };
            piece(card.tier, CardInk(card.tierMetal, kDust));
            piece(dot, kMuted);
            piece(card.next, CardInk(card.nextMetal, kGold));
        }
        y += topH + 12.0f * k;
        // The goal, a note under it, the bar with the count.
        if (!card.goal.empty()) {
            const float gs = layout.helpSize * 0.95f * k;
            const float h = c.WrappedHeight(card.goal, gs, W);
            if (draw) c.Block(card.goal, {box.left, y, box.right, y + h + 2.0f}, gs, kPaper);
            y += h + 4.0f * k;
        }
        if (!card.note.empty()) {
            const float ns = layout.detailSize * 0.72f * k;
            const float h = c.WrappedHeight(card.note, ns, W);
            if (draw) c.Block(card.note, {box.left, y, box.right, y + h + 2.0f}, ns, kMuted);
            y += h + 4.0f * k;
        }
        if (card.bar >= 0.0f || !card.count.empty()) {
            const float cs = layout.detailSize * 0.85f * k;
            y += 4.0f * k;
            if (draw) {
                const float countW = card.count.empty() ? 0.0f : c.Width(card.count, cs) + 2.0f;
                c.Line(card.count, {box.right - countW, y, box.right, y + cs}, cs, kPaper, true);
                if (card.bar >= 0.0f) {
                    const float bh = std::max(5.0f, 8.0f * k);
                    const Rect bar{box.left, y + (cs - bh) * 0.5f, box.right - countW - (countW > 0.0f ? 14.0f * k : 0.0f), y + (cs + bh) * 0.5f};
                    c.Fill(bar, IM_COL32(58, 42, 28, 255));
                    c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(card.bar, 0.0f, 1.0f), bar.bottom}, kGreen);
                }
            }
            y += cs + 4.0f * k;
        }
        // The lines under their heading.
        if (!card.lines.empty()) {
            y += 10.0f * k;
            if (!card.head.empty()) {
                const float hs = layout.detailSize * 0.64f * k;
                if (draw) {
                    const float w = c.Width(card.head, hs) + 2.0f;
                    c.Line(card.head, {box.left, y, box.left + w, y + hs}, hs, kDust);
                    c.Fill({box.left + w + 8.0f, y + hs * 0.5f, box.right, y + hs * 0.5f + 1.0f}, kRule);
                }
                y += hs + 6.0f * k;
            }
            for (const AchCard::Line& line : card.lines) {
                if (card.kind == AchCard::Kind::Tiers) {
                    // A CAREER tier: its diamond, numeral, goal, Credits, what it gives and a tick once earned; the next lit.
                    const float ts = layout.detailSize * 0.8f * k, lineH = layout.detailSize * 1.32f * k;
                    if (draw) {
                        const Rect r{box.left, y, box.right, y + lineH};
                        if (line.next) {
                            c.Fill(r, Fade(kGold, 0.14f));
                            c.Frame(r, Fade(kGold, 0.8f), 1.5f);
                        }
                        const float cy = y + lineH * 0.5f, s = ts * 0.3f;
                        Diamond(c, r.left + 8.0f + s, cy, s, line.metal, line.done, false);
                        const ImU32 ink = line.done || line.next ? kPaper : kMuted;
                        float x = r.left + 12.0f + s * 2.0f + 6.0f * k;
                        const float romanW = ts * 1.5f, goalW = W * 0.2f, creditsW = W * 0.21f, tickW = ts * 1.1f;
                        c.Line(line.mark, {x, y, x + romanW, y + lineH}, ts, ink);
                        x += romanW;
                        FitLine(c, line.name, {x, y, x + goalW - 6.0f, y + lineH}, ts, ink);
                        x += goalW;
                        FitLine(c, line.credits, {x, y, x + creditsW - 6.0f, y + lineH}, ts * 0.86f, line.done ? Fade(kGreen, 0.6f) : kGreen);
                        x += creditsW;
                        FitLine(c, line.gives, {x, y, r.right - tickW - 4.0f, y + lineH}, ts * 0.82f, line.done || line.next ? kDust : kMuted);
                        if (line.done) Tick(c, {r.right - tickW, cy - ts * 0.32f, r.right - 6.0f, cy + ts * 0.32f}, kGreen);
                    }
                    y += lineH;
                } else if (card.kind == AchCard::Kind::Checklist) {
                    // A mastery or a mission: its medal, name and what it gives; under them its goal, a bar and the count.
                    const float ns = layout.rowSize * 0.76f * k, ss = layout.detailSize * 0.64f * k;
                    const float lineH = ns + ss + 12.0f * k;
                    if (draw) {
                        const float side = std::min(lineH - 6.0f * k, ns + ss + 4.0f * k);
                        ViewRow medal;
                        medal.icon = line.icon;
                        medal.metal = line.metal;
                        medal.cast = line.done;
                        medal.tint = line.done ? 0u : AchCard::kDark;
                        MedalIn(c, medal, box.left, y + (lineH - side) * 0.5f - 2.0f * k, side);
                        const float x = box.left + side + 10.0f * k;
                        const float rightW = W * 0.36f;
                        const float ty = y + 2.0f * k;
                        FitLine(c, line.name, {x, ty, box.right - rightW - 6.0f, ty + ns}, ns, line.done ? kPaper : kDust);
                        FitLine(c, line.gives, {box.right - rightW, ty, box.right, ty + ns}, ss, kDust, true);
                        const float sy = ty + ns + 3.0f * k;
                        const float countW = std::min(rightW * 0.5f, c.Width(line.count, ss) + 2.0f);
                        const ImU32 countInk = line.done ? kGreen : kPaper;
                        c.Line(line.count, {box.right - countW, sy, box.right, sy + ss}, ss, countInk, true);
                        if (line.bar >= 0.0f) {
                            const float bh = std::max(4.0f, 5.0f * k);
                            const Rect bar{box.right - rightW, sy + (ss - bh) * 0.5f, box.right - countW - 8.0f * k, sy + (ss + bh) * 0.5f};
                            if (bar.Width() > 8.0f) {
                                c.Fill(bar, IM_COL32(58, 42, 28, 255));
                                c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(line.bar, 0.0f, 1.0f), bar.bottom}, kDust);
                            }
                        }
                        FitLine(c, line.sub, {x, sy, box.right - rightW - 6.0f, sy + ss}, ss, kMuted);
                    }
                    y += lineH;
                } else {
                    // A look it gives: its kind, then its name.
                    const float ms = layout.detailSize * 0.68f * k, ns = layout.detailSize * 0.86f * k, lineH = layout.detailSize * 1.25f * k;
                    if (draw) {
                        const float markW = std::min(W * 0.34f, c.Width("NAME COLOUR", ms) + 12.0f * k);
                        c.Line(line.mark, {box.left, y, box.left + markW, y + lineH}, ms, kDust);
                        FitLine(c, line.name, {box.left + markW, y, box.right, y + lineH}, ns, kPaper);
                    }
                    y += lineH;
                }
            }
        }
        if (!card.after.empty()) {
            const float as = layout.detailSize * 0.72f * k;
            y += 8.0f * k;
            const float h = c.WrappedHeight(card.after, as, W);
            if (draw) c.Block(card.after, {box.left, y, box.right, y + h + 2.0f}, as, card.kind == AchCard::Kind::Checklist ? kGold : kMuted);
            y += h;
        }
        return y - box.top;
    };
    float k = 1.0f;
    while (k > 0.7f && pass(k, false) > bottom - box.top) k -= 0.03f;
    c.draw->PushClipRect(c.At(outer.left, outer.top), c.At(outer.right, bottom + 2.0f), true);
    pass(k, true);
    c.draw->PopClipRect();
    if (!card.foot.empty()) {
        c.Fill({box.left, box.bottom - footSize - 7.0f, box.right, box.bottom - footSize - 6.0f}, kRule);
        FitLine(c, card.foot, {box.left, box.bottom - footSize, box.right, box.bottom}, footSize, kDust);
    }
}

std::vector<Prompt> AchievementPrompts(const View& v, const AchCard* card) {
    std::vector<Prompt> out;
    AddPrompt(out, v, "LBRB", "Tab");
    AddPrompt(out, v, "DPAD", "Move");
    if (card != nullptr && !card->pin.empty()) AddPrompt(out, v, "A", card->pin);
    if (card != nullptr && !card->wear.empty()) AddPrompt(out, v, "Y", card->wear);
    if (v.musicButton) AddPrompt(out, v, "VIEW", "Music");
    AddPrompt(out, v, "B", v.backAction.empty() ? std::string("Back") : v.backAction);
    return out;
}

void DrawAchievements(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const auto s = achlayout::Make(layout, v.compact, achlayout::TabOf(v.rows, v.cursor));
    const ViewRow* selected = nullptr;
    // The name's room on the tab's squares: two lines when one of them needs two.
    const float nameSize = std::max(13.0f, layout.rowSize * 0.68f);
    const float pad = std::max(5.0f, s.tileH * 0.05f);
    int nameLines = 1;
    for (int i = s.tab.from; i < s.tab.to && i < static_cast<int>(v.rows.size()); ++i) {
        if (c.Width(v.rows[static_cast<std::size_t>(i)].label, nameSize) > s.tileW - pad * 2.0f) nameLines = 2;
    }
    int order = 1;
    for (int i = s.tab.from; i < s.tab.to && i < static_cast<int>(v.rows.size()); ++i) {
        const ViewRow& row = v.rows[static_cast<std::size_t>(i)];
        if (row.selected) selected = &row;
        const Rect box = s.Tile(i, v.firstListed);
        if (box.Width() <= 0.0f) continue;
        const int start = c.draw->VtxBuffer.Size;
        DrawAchievementTile(c, layout, row, CardOf(v, i), box, nameLines);
        Rise(c, start, motion, now, std::min(order++, 12), 18.0f);
        if (row.selected) Slide(c, start, motion, now);
    }
    // More rows than shown: a bar at the right with the rows shown in the accent.
    if (const int total = s.TotalRows(); total > s.rows) {
        const float x = s.grid.right + 4.0f, unit = s.grid.Height() / static_cast<float>(total);
        c.Fill({x, s.grid.top, x + 3.0f, s.grid.bottom}, kRule);
        c.Fill({x, s.grid.top + static_cast<float>(v.firstListed) * unit, x + 3.0f, s.grid.top + static_cast<float>(v.firstListed + s.rows) * unit}, kGold);
    }
    const int start = c.draw->VtxBuffer.Size;
    DrawTabs(c, layout, v, selected);
    const AchCard* card = selected ? CardOf(v, selected->index) : nullptr;
    if (selected != nullptr && card != nullptr) DrawAchievementCard(c, layout, v, *selected, *card, s.side);
    Rise(c, start, motion, now, 2, 18.0f);
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    c.Prompts(AchievementPrompts(v, card), footer, layout.detailSize * 0.85f, kMuted);
}

// A tile's cover in `r`: the album's picture, else its colour with its name; the game's two tiles rust with RE5 over theirs.
// Off: greyed; locked: dark.
// The game tiles' pictures (the Reunion Music answers, 2026-12-22: MERCENARIES REUNION's "art", and the user's idea "add icons
// for the other two default albums too"), from the player's own game art as the screen draws them (portraits::ArchivePicture:
// nothing of the game is shipped): a square of the art filling the cover, darker towards the bottom, and over that the game's
// own logo (the Gold edition's: "THE MERCENARIES", "THE MERCENARIES REUNION") or the tile's name (BATTLE THEMES).
struct CoverPart {
    const char* archive = nullptr;  // nativePC_MT\Image\Archive\<archive>
    const char* entry = nullptr;
    int texture[2] = {};            // its size
    int rect[4] = {};               // x0, y0, x1, y1 on it
};
struct GameCoverArt {
    const char* tile;
    CoverPart art;
    CoverPart logo;    // none: the tile's name in its place
    float logoTop;     // share of the cover's height
};
const GameCoverArt kGameCovers[] = {
    // The Mercenaries' menu art (the cast in silhouette), its middle.
    {rm::music::kThemeTile,
     {"MerceResource.arc", "id\\jpn\\merce\\merce_09_360_NOMIP_BM", {1024, 512}, {256, 0, 768, 512}},
     {"Merce2Resource.arc", "id\\jpn\\merce_dc\\mdc_11_NOMIP_BM", {1024, 1024}, {44, 88, 973, 172}}, 0.82f},
    // Chris and Sheva at the end of chapter 1-2.
    {rm::music::kBattleTile, {"ChapterEnd12.arc", "id\\jpn\\chapter\\cap_end03_360_NOMIP_BM", {1024, 576}, {230, 0, 806, 576}}, {}, 0.8f},
    // The Reunion's menu art (Chris and Sheva in its costumes), its left square.
    {rm::music::kReunionTile,
     {"Merce2Resource.arc", "id\\jpn\\merce_dc\\mdc_10_NOMIP_BM", {1280, 720}, {0, 0, 720, 720}},
     {"Merce2Resource.arc", "id\\jpn\\merce_dc\\mdc_11_NOMIP_BM", {1024, 1024}, {44, 90, 973, 228}}, 0.8f},
};

portraits::StagePicture CoverPicture(const CoverPart& p) {
    if (p.archive == nullptr) return {};
    return portraits::ArchivePicture(overlay::FrameDevice(), p.archive, p.entry, p.rect, p.texture[0], p.texture[1]);
}

// False when the tile has no picture or its art cannot be read (the drawn tile then).
bool DrawGameCover(const Canvas& c, const nativemenu::MusicShelf::Tile& t, Rect r, float nameSize) {
    const GameCoverArt* art = nullptr;
    for (const GameCoverArt& a : kGameCovers) {
        if (t.id == a.tile) art = &a;
    }
    if (art == nullptr || overlay::FrameDevice() == nullptr) return false;
    const portraits::StagePicture back = CoverPicture(art->art);
    if (!back.texture) return false;
    const float w = r.Width(), h = r.Height();
    c.draw->AddImage(static_cast<ImTextureID>(back.texture), c.At(r.left, r.top), c.At(r.right, r.bottom), {back.u0, back.v0}, {back.u1, back.v1});
    const ImU32 clear = IM_COL32(0, 0, 0, 0), dark = IM_COL32(0, 0, 0, 230);
    c.draw->AddRectFilledMultiColor(c.At(r.left, r.top + h * 0.5f), c.At(r.right, r.bottom), clear, clear, dark, dark);
    const portraits::StagePicture logo = CoverPicture(art->logo);
    if (logo.texture) {
        const float lw = w * 0.9f;
        const float lh = lw * static_cast<float>(art->logo.rect[3] - art->logo.rect[1]) / static_cast<float>(art->logo.rect[2] - art->logo.rect[0]);
        const float left = r.left + (w - lw) * 0.5f, top = r.top + h * art->logoTop;
        c.draw->AddImage(static_cast<ImTextureID>(logo.texture), c.At(left, top), c.At(left + lw, top + lh), {logo.u0, logo.v0}, {logo.u1, logo.v1});
    } else {
        c.CentredLines(t.title, {r.left + 4.0f, r.top + h * art->logoTop, r.right - 4.0f, r.bottom - 4.0f}, nameSize, kPaper, 2);
    }
    return true;
}

void DrawMusicCover(const Canvas& c, const nativemenu::MusicShelf::Tile& t, Rect r, float nameSize) {
    c.Fill(r, kCell);
    // (an album without a cover has the star for its rows' icon: its colour and name here)
    const bool pictured = t.game ? DrawGameCover(c, t, r, nameSize)
                                 : t.cover.rfind("music/", 0) == 0 && c.Icon(t.cover, r.left, r.top, r.Width(), IM_COL32(255, 255, 255, 255));
    if (!pictured) {
        c.Fill(r, FromArgb(t.argb, kRule));
        c.Stripes({r.left, r.top, r.right, r.top + std::max(4.0f, r.Height() * 0.07f)}, Fade(kInk, 0.45f));
        const float h = r.Height();
        if (t.game) c.Centred("RE5", {r.left, r.top + h * 0.14f, r.right, r.top + h * 0.48f}, h * 0.24f, Fade(kPaper, 0.9f));
        c.CentredLines(t.title, {r.left + 6.0f, r.top + h * (t.game ? 0.5f : 0.3f), r.right - 6.0f, r.bottom - 6.0f}, nameSize, kPaper, 3);
    }
    if (t.state == MusicState::Off) c.Fill(r, IM_COL32(20, 13, 8, 120));
    if (t.state == MusicState::Locked) c.Fill(r, IM_COL32(10, 6, 4, 175));
}

void DrawMusicTile(const Canvas& c, const musiclayout::Shelf& s, const nativemenu::MusicShelf::Tile& t, const ViewRow& row, Rect tile) {
    const bool cursor = row.selected;
    Rect cover = s.Cover(tile);
    if (cursor) {
        cover.top -= 4.0f;
        cover.bottom -= 4.0f;
    }
    DrawMusicCover(c, t, cover, std::max(10.0f, s.cover * 0.1f));
    c.Frame(cover, t.state == MusicState::On ? kGreen : kRowLine, t.state == MusicState::On ? 2.0f : 1.0f);
    if (cursor) c.Frame({cover.left - 4.0f, cover.top - 4.0f, cover.right + 4.0f, cover.bottom + 4.0f}, kGold, 2.0f);
    // Its state, top right; a note while its taste plays, top left.
    const float h = std::max(12.0f, s.nameSize * 0.95f);
    const std::string word = t.state == MusicState::On ? "ON" : t.state == MusicState::Off ? "OFF" : "LOCKED";
    const float w = c.Width(word, h * 0.62f) + h * 0.9f;
    Tag(c, word, cover.right - w - 4.0f, cover.top + 4.0f, h,
        t.state == MusicState::On ? kGreen : t.state == MusicState::Off ? kMuted : kRule, t.state == MusicState::Locked ? kPaper : kInk);
    if (t.tasting) Tag(c, "TASTE", cover.left + 4.0f, cover.top + 4.0f, h, kDust, kInk);
    // Its name under it; a locked one's price under that, else its maker.
    const Rect name = s.Name(tile);
    const float line = s.nameSize + 2.0f;
    c.Centred(t.title, {name.left, name.top, name.right, name.top + line}, s.nameSize, cursor ? kGold : kPaper);
    const std::string under = t.state == MusicState::Locked ? t.price : t.by;
    const ImU32 underColour = t.state == MusicState::Locked ? (t.afford ? kDust : kShort) : kMuted;
    c.Centred(under, {name.left, name.top + line, name.right, name.top + line * 2.0f}, s.nameSize * 0.82f, underColour);
}

// The cursor's tile, large, with its songs.
void DrawMusicSide(const Canvas& c, const musiclayout::Shelf& s, const View& v, const nativemenu::MusicShelf::Tile& t) {
    Plate(c, s.side);
    const float pad = v.compact ? 10.0f : 18.0f;
    const Rect in{s.side.left + pad + kTileSlant * 0.5f, s.side.top + pad, s.side.right - pad, s.side.bottom - pad * 0.7f};
    const float big = std::min(in.Width() * 0.4f, v.compact ? 92.0f : 150.0f);
    const Rect cover{in.left, in.top, in.left + big, in.top + big};
    DrawMusicCover(c, t, cover, v.compact ? 11.0f : 15.0f);
    c.Frame(cover, t.state == MusicState::On ? kGreen : kRowLine, t.state == MusicState::On ? 2.0f : 1.0f);
    const float size = v.compact ? 13.0f : 17.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
    const float x = cover.right + pad * 0.8f;
    float y = in.top;
    c.Title(t.title, {x, y, in.right, y + size * 1.7f}, size * 1.35f, kGold);
    y += size * 1.75f;
    c.Line(t.by, {x, y, in.right, y + size * 1.2f}, size * 0.8f, kMuted);
    y += size * 1.5f;
    const float tagH = size * 1.2f;
    if (t.state == MusicState::On) {
        Tag(c, t.last ? "ON: THE ONLY ONE" : "ON: IT PLAYS", x, y, tagH, kGreen, kInk);
    } else if (t.state == MusicState::Off) {
        Tag(c, "OFF", x, y, tagH, kMuted, kInk);
    } else {
        const float w = Tag(c, "LOCKED", x, y, tagH, kRule, kPaper);
        c.Line(t.price, {x + w + 8.0f, y, in.right, y + tagH}, size * 0.9f, t.afford ? kDust : kShort);
    }
    if (t.tasting) Tag(c, "TASTE PLAYING", x, y + tagH + 6.0f, tagH * 0.85f, kDust, kInk);

    // The songs and where each plays.
    float top = std::max(cover.bottom, y + tagH * 2.0f + 6.0f) + pad * 0.8f;
    const float lineSize = size * 0.85f, rowH = lineSize * 1.75f;
    const float bottom = in.bottom - (t.line.empty() ? 0.0f : lineSize * 1.8f);
    c.Line(t.game ? "WHAT PLAYS" : "SONGS AND WHERE THEY PLAY", {in.left, top, in.right, top + lineSize * 1.3f}, lineSize * 0.85f, kDust);
    top += lineSize * 1.5f;
    c.Fill({in.left, top - 3.0f, in.right, top - 2.0f}, kRule);
    const int fits = std::max(1, static_cast<int>((bottom - top) / rowH));
    const int songs = static_cast<int>(t.songs.size());
    for (int i = 0; i < songs && i < fits; ++i) {
        const nativemenu::MusicShelf::Song& song = t.songs[static_cast<std::size_t>(i)];
        const float ry = top + static_cast<float>(i) * rowH;
        if (i == fits - 1 && songs > fits) {
            c.Line("+" + std::to_string(songs - fits + 1) + " MORE", {in.left, ry, in.right, ry + rowH}, lineSize * 0.85f, kMuted);
            break;
        }
        // The places from the right; the title takes what is left.
        float right = in.right;
        const float chipH = lineSize * 1.15f;
        for (auto p = song.places.rbegin(); p != song.places.rend(); ++p) {
            const float w = c.Width(*p, chipH * 0.62f) + chipH * 0.9f;
            if (right - w < in.left + in.Width() * 0.35f) break;
            Tag(c, *p, right - w, ry + (rowH - chipH) * 0.5f, chipH, PlaceColour(*p), kInk);
            right -= w + 4.0f;
        }
        if (song.places.empty()) {
            const float w = c.Width("NOT PLAYED", lineSize * 0.8f) + 2.0f;
            c.Line("NOT PLAYED", {in.right - w, ry, in.right, ry + rowH}, lineSize * 0.8f, kMuted, true);
            right -= w + 6.0f;
        }
        c.Line((song.playing ? "> " : "") + song.title, {in.left, ry + (rowH - lineSize * 1.2f) * 0.5f, right - 8.0f, ry + rowH},
               lineSize, song.playing ? kGold : kPaper);
    }
    if (!t.line.empty()) c.Line(t.line, {in.left, in.bottom - lineSize * 1.4f, in.right, in.bottom}, lineSize * 0.9f, kDust);
}

std::vector<Prompt> MusicPrompts(const View& v, const nativemenu::MusicShelf::Tile* t) {
    std::vector<Prompt> out;
    AddPrompt(out, v, "DPAD", "Move");
    if (t != nullptr) {
        if (t->state == MusicState::Locked) {
            if (t->afford) AddPrompt(out, v, "A", "Buy");
        } else if (!t->last) {
            AddPrompt(out, v, "A", t->state == MusicState::On ? "Switch off" : "Switch on");
        }
        AddPrompt(out, v, "X", t->tasting ? "Stop" : "Taste");
        if (!t->game && t->state != MusicState::Locked) AddPrompt(out, v, "Y", "Songs");
    }
    AddPrompt(out, v, "B", "Back");
    return out;
}

void DrawMusic(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const nativemenu::MusicShelf& shelf = *v.music;
    const auto s = musiclayout::Make(layout, v.textSize, v.totalItems, v.compact);
    const nativemenu::MusicShelf::Tile* cursor = nullptr;
    int order = 1;
    for (const ViewRow& row : v.rows) {
        if (row.index < 0 || row.index >= static_cast<int>(shelf.tiles.size())) continue;
        const nativemenu::MusicShelf::Tile& t = shelf.tiles[static_cast<std::size_t>(row.index)];
        if (row.selected) cursor = &t;
        const Rect tile = s.Tile(row.index, v.firstListed);
        if (tile.Width() <= 0.0f) continue;
        const int start = c.draw->VtxBuffer.Size;
        DrawMusicTile(c, s, t, row, tile);
        Rise(c, start, motion, now, std::min(order++, 10), 18.0f);
    }
    // More rows than shown: a bar at the right with the rows shown in the accent.
    if (const int total = s.TotalRows(); total > s.rows) {
        const float x = s.grid.right + 4.0f, unit = s.grid.Height() / static_cast<float>(total);
        c.Fill({x, s.grid.top, x + 3.0f, s.grid.bottom}, kRule);
        c.Fill({x, s.grid.top + static_cast<float>(v.firstListed) * unit, x + 3.0f, s.grid.top + static_cast<float>(v.firstListed + s.rows) * unit}, kGold);
    }
    const int start = c.draw->VtxBuffer.Size;
    if (cursor != nullptr) DrawMusicSide(c, s, v, *cursor);
    Rise(c, start, motion, now, 2, 18.0f);
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    c.Prompts(MusicPrompts(v, cursor), footer, layout.detailSize * 0.85f, kMuted);
}

// ---- the main menu SHOP's shelf (the user's Shop Rework answers, 2026-12-12, https://claude.ai/artifact/RPmTYhFtrwWwStV427UU3G;
// shop_layout.h the boxes, shop_shelf.h what is on it) ------------------------------------------------------------------
// The strip of what the player has on, the tabs with their counts, the filters, the squares four across with a line of data
// each, the cursor's item large at the right; Y's closer look over the squares; a buy flips its square and stamps it OWNED
// while the Credits tick down ("A buy you can see").

using ShopSquare = nativemenu::ShopShelf::Square;

// The buy's animation and the money's tick, per seat: the cursor's square last frame (a price then and none now, the same
// item: bought), and the money last shown.
struct ShopClock {
    std::string key, price;
    std::string flipping;
    std::string stamp;
    double flipAt = -10.0;
    std::int64_t money = -1, from = -1;
    double tickAt = -10.0;
    std::string screen;
};
ShopClock g_shopClock[2];
constexpr float kFlipSeconds = 0.4f, kStampSeconds = 0.9f, kMoneyTick = 0.8f;

const ShopSquare* SquareOf(const View& v, const ViewRow& row) {
    if (!v.shop) return nullptr;
    const int i = row.index - static_cast<int>(v.shop->strip.size());
    return i >= 0 && i < static_cast<int>(v.shop->squares.size()) ? &v.shop->squares[static_cast<std::size_t>(i)] : nullptr;
}

// The run's shop's square of a row (its first items are its squares; the bar's buttons have none).
using RunSquare = nativemenu::RunShop::Square;
const RunSquare* RunSquareOf(const View& v, const ViewRow& row) {
    if (!v.runShop || row.index < 0 || row.index >= static_cast<int>(v.runShop->squares.size())) return nullptr;
    return &v.runShop->squares[static_cast<std::size_t>(row.index)];
}

void UpdateShopClock(const View& v, int seat, double now) {
    ShopClock& t = g_shopClock[seat == 1 ? 1 : 0];
    const std::string screen = matchui::MotionKey(v);
    if (t.screen != screen) {
        t = {};
        t.screen = screen;
    }
    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    const ShopSquare* sq = selected ? SquareOf(v, *selected) : nullptr;
    const RunSquare* run = selected ? RunSquareOf(v, *selected) : nullptr;  // the run's shop's (its price gone once bought)
    if (sq != nullptr || run != nullptr) {
        const std::string& price = sq != nullptr ? sq->price : run->price;
        // Warm the other image when the cursor reaches a case, before its reel starts.
        if (sq && selected->key != t.key && selected->icon.ends_with("_case"))
            icons::Texture(overlay::FrameDevice(), selected->icon + "_open");
        if (selected->key == t.key && !t.price.empty() && price.empty()) {
            t.flipping = selected->key;
            t.stamp = run != nullptr ? std::string("BOUGHT") : sq->chip.empty() ? std::string("OWNED") : sq->chip;
            t.flipAt = now;
        }
        t.key = selected->key;
        t.price = price;
    } else {
        t.key.clear();
        t.price.clear();
    }
    // The money: a drop ticks down from what was shown.
    if (t.money >= 0 && v.money >= 0 && v.money < t.money) {
        const float k = std::clamp(static_cast<float>((now - t.tickAt) / kMoneyTick), 0.0f, 1.0f);
        t.from = t.from >= 0 && k < 1.0f ? t.from + static_cast<std::int64_t>(static_cast<double>(t.money - t.from) * k) : t.money;
        t.tickAt = now;
    }
    t.money = v.money;
}

// The money as the header shows it now (ticking down after a buy).
std::int64_t ShopMoneyShown(const View& v, int seat, double now) {
    const ShopClock& t = g_shopClock[seat == 1 ? 1 : 0];
    const float k = static_cast<float>((now - t.tickAt) / kMoneyTick);
    if (t.from < 0 || k >= 1.0f || k < 0.0f || v.money < 0) return v.money;
    const float e = 1.0f - (1.0f - k) * (1.0f - k);
    return t.from - static_cast<std::int64_t>(static_cast<double>(t.from - v.money) * e);
}

// A gun's three bars (damage, rounds, fire rate), stacked, in `r`.
void GunBars(const Canvas& c, const std::array<float, 3>& bars, Rect r, bool lit) {
    const ImU32 fills[3] = {kGold, kDust, kGreen};
    const float h = std::max(2.0f, (r.Height() - 2.0f) / 3.0f);
    for (int i = 0; i < 3; ++i) {
        const float y = r.top + static_cast<float>(i) * (h + 1.0f);
        c.Fill({r.left, y, r.right, y + h}, lit ? Fade(kInk, 0.35f) : IM_COL32(58, 42, 28, 255));
        const float k = bars[static_cast<std::size_t>(i)];
        if (k >= 0.0f) c.Fill({r.left, y, r.left + r.Width() * k, y + h}, lit ? kInk : fills[i]);
    }
}

ImU32 ShopChipColour(const std::string& chip) {
    if (chip == "EQUIPPED" || chip == "WEARING" || chip == "ON") return kGreen;
    if (chip == "NEW") return kGold;
    if (chip == "GOAL") return IM_COL32(255, 199, 77, 255);
    return kMuted;
}

void DrawShopSquare(const Canvas& c, const shoplayout::Shelf& s, const ViewRow& row, const ShopSquare& sq, Rect box) {
    const bool cursor = row.selected;
    if (cursor) {
        box.top -= 3.0f;
        box.bottom -= 3.0f;
    }
    const ImU32 rarity = sq.rarity != 0 ? FromArgb(0xFF000000u | sq.rarity, kRowLine) : kRowLine;
    c.Slab(box, cursor ? Mix2(kCell, kGold, 0.22f) : kCell, kTileSlant);
    const float pad = 5.0f;
    const float nameSize = s.nameSize, small = std::max(9.0f, nameSize * 0.78f);
    const float priceH = nameSize * 0.95f, dataH = nameSize * 0.85f;
    // The goal's bar along its foot.
    if (sq.goal >= 0.0f) {
        const float barH = 4.0f;
        const Rect bar{box.left + kTileSlant + 2.0f, box.bottom - barH - 3.0f, box.right - 6.0f, box.bottom - 3.0f};
        c.Fill(bar, IM_COL32(58, 42, 28, 255));
        c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(sq.goal, 0.0f, 1.0f), bar.bottom}, IM_COL32(166, 212, 111, 255));
        box.bottom = bar.top - 1.0f;
    }
    const float priceTop = box.bottom - pad - priceH;
    const float dataTop = priceTop - dataH - 1.0f;
    const float nameTop = dataTop - nameSize * 2.0f - 1.0f;
    const float picTop = box.top + pad;
    const float pic = std::max(16.0f, nameTop - picTop - 2.0f);
    const float picLeft = (box.left + box.right - pic) * 0.5f;
    const bool faded = sq.dim || !sq.afford;
    const ImU32 tint = faded ? IM_COL32(255, 255, 255, 120) : IM_COL32(255, 255, 255, 255);
    c.ItemOrIcon(row, picLeft, picTop, pic, tint, tint);
    // The perk's character in its top right corner.
    if (sq.face >= 0) {
        const float f = std::min(26.0f, box.Height() * 0.25f);
        const Rect face{box.right - f - 4.0f, box.top + 4.0f, box.right - 4.0f, box.top + 4.0f + f};
        c.Fill(face, kCell);
        if (Bust(c, sq.face, face)) c.Frame(face, kRowLine);
    }
    // Its chip in the top left, past the slant.
    if (!sq.chip.empty()) {
        const float h = std::max(12.0f, small * 1.25f);
        Tag(c, sq.chip, box.left + kTileSlant * 0.5f + 3.0f, box.top + 4.0f, h, ShopChipColour(sq.chip), kInk);
    }
    const ImU32 nameCol = sq.dim ? kMuted : LabelColor(row) == kShort ? kPaper : LabelColor(row);
    c.CentredLines(row.label, {box.left + pad + 2.0f, nameTop, box.right - pad - 2.0f, dataTop}, nameSize, cursor ? kGold : nameCol, 2);
    // Its line of data: a gun's kind and its three bars; anything else its words.
    const Rect data{box.left + kTileSlant * 0.6f + pad, dataTop, box.right - pad - 2.0f, dataTop + dataH};
    const bool bars = sq.bars[0] >= 0.0f || sq.bars[1] >= 0.0f || sq.bars[2] >= 0.0f;
    if (bars) {
        const float w = std::min(data.Width() * 0.42f, 56.0f);
        c.Line(sq.line, {data.left, data.top, data.right - w - 6.0f, data.bottom}, small, kMuted);
        GunBars(c, sq.bars, {data.right - w, data.top + 1.0f, data.right, data.bottom - 1.0f}, false);
    } else {
        c.Centred(sq.line, data, small, kMuted);
    }
    if (!sq.price.empty()) {
        c.Centred(sq.price, {box.left + pad, priceTop, box.right - pad, priceTop + priceH}, nameSize * 0.82f,
                  sq.afford ? kDust : kShort);
    }
    if (faded) c.Slab(box, IM_COL32(12, 7, 4, sq.dim ? 120 : 70), kTileSlant);
    c.SlabFrame(box, cursor ? kGold : rarity, kTileSlant, cursor || sq.rarity != 0 ? 2.0f : 1.0f);
    if (cursor && sq.rarity != 0) c.SlabFrame({box.left + 3.0f, box.top + 3.0f, box.right - 3.0f, box.bottom - 3.0f}, rarity, kTileSlant - 2.0f, 2.0f);
}

// The strip: who the player plays, then their slots (a slot's kind over what is in it).
// The WARDROBE's locker: its slots down the left, each its kind and count over what is in it, the open one lit with a mark at
// its right edge, its NEW looks counted in a chip.
void DrawLockerSlots(const Canvas& c, const shoplayout::Shelf& s, const View& v) {
    const nativemenu::ShopShelf& shelf = *v.shop;
    const float kindSize = std::max(9.0f, s.nameSize * 0.72f), nameSize = s.nameSize * 1.05f;
    for (std::size_t i = 0; i < s.slots.size() && i < shelf.strip.size(); ++i) {
        const nativemenu::ShopShelf::Slot& slot = shelf.strip[i];
        const Rect r = s.slots[i];
        bool cursor = false;
        for (const ViewRow& row : v.rows) {
            if (row.index == static_cast<int>(i) && row.selected) cursor = true;
        }
        const bool open = static_cast<int>(i) == shelf.open;
        c.Slab(r, cursor ? kGold : open ? Mix2(kRow, kGold, 0.16f) : kRow, kChipSlant);
        bool onPicture = false;
        if (!slot.banner.empty()) {
            namelook::Look look;
            look.banner = slot.banner;
            onPicture = namelook::DrawBanner(c.draw, c.At(r.left, r.top), c.At(r.right, r.bottom), look, kChipSlant * c.scale);
        }
        c.SlabFrame(r, cursor || open ? kGold : kRowLine, kChipSlant, cursor || open ? 2.0f : 1.0f);
        const bool dark = cursor && !onPicture;
        float right = r.right - 8.0f;
        // The open slot's mark: a notch pointing at its looks.
        if (open) {
            const float mid = (r.top + r.bottom) * 0.5f, h = std::min(9.0f, r.Height() * 0.2f);
            c.draw->AddTriangleFilled(c.At(r.right - 14.0f, mid - h), c.At(r.right - 5.0f, mid), c.At(r.right - 14.0f, mid + h), dark ? kInk : kGold);
            right -= 14.0f;
        }
        // A name colour's swatch, an icon's picture.
        if (slot.swatch != 0) {
            const float sw = std::min(r.Height() * 0.42f, 22.0f);
            const Rect box{right - sw, (r.top + r.bottom - sw) * 0.5f, right, (r.top + r.bottom + sw) * 0.5f};
            c.Fill(box, FromArgb(0xFF000000u | slot.swatch, kRowLine));
            c.Frame(box, dark ? kInk : kRowLine);
            right = box.left - 6.0f;
        }
        float left = r.left + kChipSlant + 4.0f;
        const float icon = std::min(r.Height() - 14.0f, 30.0f);
        if (!onPicture && !slot.icon.empty() && icon > 8.0f &&
            c.Icon(slot.icon, left, r.top + (r.Height() - icon) * 0.5f, icon, slot.empty ? IM_COL32(255, 255, 255, 90) : IM_COL32(255, 255, 255, 255)))
            left += icon + 6.0f;
        // Its NEW looks: a chip in the top right.
        if (slot.fresh > 0) {
            const std::string chip = std::to_string(slot.fresh) + " NEW";
            const float h = std::max(12.0f, kindSize * 1.25f);
            const float w = c.Width(chip, h * 0.62f) + h * 0.9f;
            Tag(c, chip, right - w, r.top + 4.0f, h, dark ? kInk : kGold, dark ? kGold : kInk);
        }
        const float mid = (r.top + r.bottom) * 0.5f;
        c.Line(slot.kind, {left, mid - kindSize - 3.0f, right - 4.0f, mid - 1.0f}, kindSize, dark ? kInk : onPicture ? kPaper : kDust);
        c.Line(slot.name, {left, mid + 1.0f, right - 2.0f, mid + nameSize + 3.0f}, nameSize, dark ? kInk : slot.empty ? kMuted : kPaper);
    }
}

void DrawShopStrip(const Canvas& c, const shoplayout::Shelf& s, const View& v) {
    const nativemenu::ShopShelf& shelf = *v.shop;
    if (s.slots.empty()) return;
    if (shelf.locker) {
        DrawLockerSlots(c, s, v);
        return;
    }
    c.Fill(s.face, kCell);
    if (!Bust(c, shelf.portrait, s.face)) c.Centred("?", s.face, s.face.Height() * 0.5f, kMuted);
    c.Frame(s.face, kGold);
    const float kindSize = std::max(9.0f, s.nameSize * 0.72f), nameSize = s.nameSize;
    for (std::size_t i = 0; i < s.slots.size() && i < shelf.strip.size(); ++i) {
        const nativemenu::ShopShelf::Slot& slot = shelf.strip[i];
        Rect r = s.slots[i];
        bool cursor = false;
        for (const ViewRow& row : v.rows) {
            if (row.index == static_cast<int>(i) && row.selected) cursor = true;
        }
        c.Slab(r, cursor ? kGold : kRow, kChipSlant);
        // A banner worn: its picture over the slab (the words in paper on it), the cursor's gold as a frame.
        bool onPicture = false;
        if (!slot.banner.empty()) {
            namelook::Look look;
            look.banner = slot.banner;
            onPicture = namelook::DrawBanner(c.draw, c.At(r.left, r.top), c.At(r.right, r.bottom), look, kChipSlant * c.scale);
        }
        if (onPicture) c.SlabFrame(r, cursor ? kGold : kRowLine, kChipSlant, cursor ? 2.0f : 1.0f);
        else if (!cursor) c.SlabFrame(r, kRowLine, kChipSlant);
        const float icon = std::min(r.Height() - 12.0f, 34.0f);
        float left = r.left + kChipSlant + 4.0f;
        if (!onPicture && !slot.icon.empty() && c.Icon(slot.icon, left, r.top + (r.Height() - icon) * 0.5f, icon,
                                                       slot.empty ? IM_COL32(255, 255, 255, 90) : IM_COL32(255, 255, 255, 255)))
            left += icon + 6.0f;
        const bool dark = cursor && !onPicture;
        const float mid = (r.top + r.bottom) * 0.5f;
        c.Line(slot.kind, {left, mid - kindSize - 2.0f, r.right - 6.0f, mid - 1.0f}, kindSize, dark ? kInk : onPicture ? kPaper : kDust);
        c.Line(slot.name, {left, mid + 1.0f, r.right - kChipSlant - 2.0f, mid + nameSize + 3.0f}, nameSize,
               dark ? kInk : slot.empty ? kMuted : kPaper);
    }
}

// The keyboard's keys for LT and RT on the shelf (native_menu.cpp reads Z and C there).
float ShopTrigger(const Canvas& c, const View& v, bool right, float x, float top, float size) {
    if (v.input == prompts::Input::Pad) return c.Button(v, right ? "RT" : "LT", x, top, size, right);
    const std::string cap = right ? "C" : "Z";
    const float w = glyphs::KeyWidth(cap, size * c.scale) / c.scale;
    glyphs::DrawKey(c.draw, c.At(right ? x - w : x, top), size * c.scale, cap);
    return w;
}

void DrawShopTabs(const Canvas& c, const shoplayout::Shelf& s, const View& v) {
    const nativemenu::ShopShelf& shelf = *v.shop;
    const float h = s.tabs.Height(), glyph = h * 0.72f, top = s.tabs.top + (h - glyph) * 0.5f;
    c.Button(v, "LB", s.tabs.left + 2.0f, top, glyph);
    c.Button(v, "RB", s.tabs.right - 2.0f, top, glyph, true);
    const auto boxes = shoplayout::TabBoxes(s, static_cast<int>(shelf.tabs.size()));
    const float size = std::min(h * 0.52f, s.nameSize * 1.15f);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const nativemenu::ShopShelf::Tab& tab = shelf.tabs[i];
        const bool on = static_cast<int>(i) == shelf.tab;
        const Rect r = boxes[i];
        c.Slab(r, on ? kGold : kRow, kChipSlant);
        if (!on) c.SlabFrame(r, kRowLine, kChipSlant);
        const std::string count = tab.total > 0 ? std::to_string(tab.owned) + "/" + std::to_string(tab.total)
                                  : tab.held >= 0 ? std::to_string(tab.held)
                                                  : std::string();
        const float nameW = c.Width(tab.name, size), countW = count.empty() ? 0.0f : c.Width(count, size * 0.8f) + 8.0f;
        float x = (r.left + r.right - nameW - countW) * 0.5f;
        c.Line(tab.name, {x, r.top, x + nameW + 1.0f, r.bottom}, size, on ? kInk : kPaper);
        x += nameW + 8.0f;
        if (!count.empty()) c.Line(count, {x, r.top, x + countW, r.bottom}, size * 0.8f, on ? Fade(kInk, 0.75f) : kMuted);
        if (tab.fresh) c.draw->AddCircleFilled(c.At(r.right - 9.0f, r.top + 7.0f), 4.0f * c.scale, on ? kInk : kGold);
    }
}

void DrawShopFilters(const Canvas& c, const shoplayout::Shelf& s, const View& v) {
    const nativemenu::ShopShelf& shelf = *v.shop;
    if (shelf.filters.empty() || s.filters.Height() <= 0.0f) return;
    const float h = s.filters.Height(), glyph = h * 0.78f, top = s.filters.top + (h - glyph) * 0.5f;
    ShopTrigger(c, v, false, s.filters.left + 2.0f, top, glyph);
    ShopTrigger(c, v, true, s.filters.right - 2.0f, top, glyph);
    const auto boxes = shoplayout::FilterBoxes(s, shelf);
    const float size = std::min(h * 0.55f, s.nameSize);
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        const Rect r = boxes[i];
        if (r.Width() <= 0.0f) continue;
        const nativemenu::ShopShelf::Filter& f = shelf.filters[i];
        const bool on = static_cast<int>(i) == shelf.filter;
        if (f.portrait >= 0) {
            c.Fill(r, kCell);
            Bust(c, f.portrait, r);
            if (!on) c.Fill(r, IM_COL32(12, 7, 4, 110));
            c.Frame(r, on ? kGold : kRowLine, on ? 2.0f : 1.0f);
            continue;
        }
        c.Slab(r, on ? kDust : kCell, kChipSlant * 0.7f);
        if (!on) c.SlabFrame(r, kRowLine, kChipSlant * 0.7f);
        c.Centred(f.name, r, size, on ? kInk : kMuted);
    }
}

// The cursor's item at the right: its picture large, its name, who it is for, its numbers, what it does, its price and what
// would be left (or its goal's bar).
void DrawShopSide(const Canvas& c, const shoplayout::Shelf& s, const View& v, const ViewRow& row, const ShopSquare* sq, int seat, double now) {
    Plate(c, s.side);
    const float pad = v.compact ? 10.0f : 16.0f;
    Rect box{s.side.left + pad + kTileSlant * 0.5f, s.side.top + pad, s.side.right - pad, s.side.bottom - pad * 0.8f};
    const float size = v.compact ? 13.0f : 15.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
    // The price and what is left, at its foot (Credits, or a season item's BOUNTY).
    if (sq != nullptr && !sq->price.empty()) {
        std::int64_t price = row.price, money = v.money;
        std::string unit = " CREDITS";
        if (v.season && row.index >= 0 && static_cast<std::size_t>(row.index) < v.season->prices.size() && v.season->prices[static_cast<std::size_t>(row.index)] >= 0) {
            price = v.season->prices[static_cast<std::size_t>(row.index)];
            money = v.season->bounty;
            unit = " BOUNTY";
        }
        if (price >= 0 && money >= 0) {
            const float lineH = size + 6.0f;
            const Rect keep{box.left, box.bottom - lineH, box.right, box.bottom};
            const Rect line{box.left, keep.top - lineH, box.right, keep.top};
            c.Fill({box.left, line.top - 4.0f, box.right, line.top - 3.0f}, kRule);
            c.Line("Price", line, size, kMuted);
            c.Line(rm::season::Amount(price) + unit, line, size, kGold, true);
            const bool afford = price <= money;
            c.Line(afford ? "You keep" : "Short by", keep, size, kMuted);
            c.Line(rm::season::Amount(afford ? money - price : price - money) + unit, keep, size, afford ? kPaper : kShort, true);
            box.bottom = line.top - 10.0f;
        }
    }
    if (sq != nullptr && sq->goal >= 0.0f) {
        const Rect bar{box.left, box.bottom - 8.0f, box.right, box.bottom - 2.0f};
        c.Fill(bar, IM_COL32(58, 42, 28, 255));
        c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(sq->goal, 0.0f, 1.0f), bar.bottom}, IM_COL32(166, 212, 111, 255));
        c.Line("YOUR GOAL: " + std::to_string(static_cast<int>(std::lround(sq->goal * 100.0f))) + " PERCENT SAVED",
               {box.left, bar.top - size - 4.0f, box.right, bar.top - 2.0f}, size * 0.8f, kGreen);
        box.bottom = bar.top - size - 12.0f;
    }
    // Its picture (smaller with its health under its words, and in the WARDROBE, whose try-on is under it), its name and who it
    // is for, its chip.
    const float big = std::min(box.Width() * (v.healthRows.empty() && !v.shop->locker ? 0.36f : 0.26f), v.compact ? 80.0f : v.shop->locker ? 104.0f : 128.0f);
    const Rect pic{box.left, box.top, box.left + big, box.top + big};
    c.Fill(pic, kCell);
    c.Frame(pic, sq != nullptr && sq->rarity != 0 ? FromArgb(0xFF000000u | sq->rarity, kRowLine) : kRowLine, sq != nullptr && sq->rarity != 0 ? 2.0f : 1.0f);
    if (!c.ItemPicture(row.gameItem, row.namedGun, pic.left + 3.0f, pic.top + 3.0f, big - 6.0f))
        c.Icon(row.icon, pic.left + big * 0.12f, pic.top + big * 0.12f, big * 0.76f, IM_COL32(255, 255, 255, 255));
    if (sq != nullptr && sq->face >= 0) {
        const float f = big * 0.34f;
        const Rect face{pic.right - f - 3.0f, pic.bottom - f - 3.0f, pic.right - 3.0f, pic.bottom - 3.0f};
        if (Bust(c, sq->face, face)) c.Frame(face, kRowLine);
    }
    const float x = pic.right + pad * 0.8f;
    float y = box.top;
    const float nameH = c.WrappedHeight(row.label, size * 1.25f, box.right - x);
    c.Block(row.label, {x, y, box.right, y + std::min(nameH, size * 2.7f)}, size * 1.25f, kGold);
    y += std::min(nameH, size * 2.7f) + 4.0f;
    if (sq != nullptr && !sq->who.empty()) {
        const float whoH = std::min(c.WrappedHeight(sq->who, size * 0.82f, box.right - x), size * 2.0f);
        c.Block(sq->who, {x, y, box.right, y + whoH}, size * 0.82f, kMuted);
        y += whoH + 4.0f;
    }
    if (sq != nullptr && !sq->chip.empty()) {
        Tag(c, sq->chip, x, y, size * 1.15f, ShopChipColour(sq->chip), kInk);
        y += size * 1.15f + 4.0f;
    }
    box.top = std::max(pic.bottom, y) + pad * 0.7f;
    // A season look on the player's name (Y: the try-on); the WARDROBE's in three places.
    if (v.season && row.index >= 0 && v.shop->locker) {
        WardrobeTryOn(c, box, v, static_cast<std::size_t>(row.index), sq != nullptr && sq->chip != "WEARING" && sq->chip != "IN USE" && sq->chip != "ON",
                      v.shop->portrait, pad);
    } else if (v.season && row.index >= 0) {
        SeasonLooks(c, box, v, row, static_cast<std::size_t>(row.index), pad);
    }
    // Its numbers, each with its bar.
    if (sq != nullptr && !sq->facts.empty()) {
        const float lineH = size * 1.35f;
        for (const nativemenu::ShopShelf::Fact& f : sq->facts) {
            if (box.top + lineH > box.bottom) break;
            const Rect r{box.left, box.top, box.right, box.top + lineH};
            const float labelW = box.Width() * 0.34f, valueW = box.Width() * 0.26f;
            c.Line(f.label, {r.left, r.top, r.left + labelW, r.bottom}, size * 0.8f, kDust);
            c.Line(f.value, {r.right - valueW, r.top, r.right, r.bottom}, size * 0.9f, kPaper, true);
            if (f.bar >= 0.0f) {
                const Rect bar{r.left + labelW, r.top + lineH * 0.38f, r.right - valueW - 8.0f, r.top + lineH * 0.62f};
                c.Fill(bar, IM_COL32(58, 42, 28, 255));
                c.Fill({bar.left, bar.top, bar.left + bar.Width() * f.bar, bar.bottom}, kGold);
            }
            box.top += lineH;
        }
        box.top += pad * 0.5f;
    }
    // The taunts' set as the fight's wheel (the WARDROBE's TAUNTS): four slots round a middle, the lit one framed.
    if (sq != nullptr && sq->wheel.size() == 4 && box.Height() > size * 9.0f) {
        const float cellW = std::min(box.Width() * 0.42f, size * 9.0f), cellH = size * 1.9f;
        const float cx = (box.left + box.right) * 0.5f, cy = box.top + cellH * 1.6f;
        const std::array<std::pair<float, float>, 4> at = {{{cx, cy - cellH * 1.1f}, {cx + cellW * 0.62f, cy}, {cx, cy + cellH * 1.1f}, {cx - cellW * 0.62f, cy}}};
        static const char* kSlots[4] = {"UP", "RIGHT", "DOWN", "LEFT"};
        for (int i = 0; i < 4; ++i) {
            const Rect cell{at[i].first - cellW * 0.5f, at[i].second - cellH * 0.5f, at[i].first + cellW * 0.5f, at[i].second + cellH * 0.5f};
            const std::string& name = sq->wheel[static_cast<std::size_t>(i)];
            c.Fill(cell, kCell);
            c.Frame(cell, i == sq->wheelLit ? kGold : kRowLine, i == sq->wheelLit ? 2.0f : 1.0f);
            c.Line(kSlots[i], {cell.left + 6.0f, cell.top + 2.0f, cell.right - 4.0f, cell.top + size * 0.85f}, size * 0.62f, kDust);
            c.Line(name.empty() ? std::string("EMPTY") : name, {cell.left + 6.0f, cell.top + size * 0.8f, cell.right - 4.0f, cell.bottom - 2.0f}, size * 0.78f,
                   name.empty() ? kMuted : kPaper);
        }
        box.top = cy + cellH * 1.7f + pad * 0.5f;
    }
    HealthRows(c, box, v.healthRows, size, v.help.empty() ? 0.0f : c.WrappedHeight(v.help, size * 0.92f, box.Width()));
    // What it does: its help.
    if (!v.help.empty() && box.Height() > size) c.Block(v.help, box, size * 0.92f, kPaper);
    (void)seat;
    (void)now;
}

// Y's closer look over the squares: the item large, its numbers as it comes and at its top level (a gun), its full words, an
// album's songs.
void DrawShopInspect(const Canvas& c, const shoplayout::Shelf& s, const View& v, const ViewRow& row, const ShopSquare& sq) {
    const Rect card{s.grid.left, s.grid.top, s.grid.right, s.grid.bottom};
    c.Slab(card, Fade(kPanel, 0.98f), kTileSlant);
    c.SlabFrame(card, kGold, kTileSlant, 2.0f);
    const float pad = v.compact ? 10.0f : 18.0f;
    Rect box{card.left + pad + kTileSlant * 0.5f, card.top + pad, card.right - pad, card.bottom - pad};
    const float size = v.compact ? 13.0f : 16.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
    const float big = std::min(box.Height() * 0.5f, v.compact ? 100.0f : 180.0f);
    const Rect pic{box.left, box.top, box.left + big, box.top + big};
    c.Fill(pic, kCell);
    c.Frame(pic, kRowLine);
    if (!c.ItemPicture(row.gameItem, row.namedGun, pic.left + 3.0f, pic.top + 3.0f, big - 6.0f))
        c.Icon(row.icon, pic.left + big * 0.1f, pic.top + big * 0.1f, big * 0.8f, IM_COL32(255, 255, 255, 255));
    if (sq.face >= 0) {
        const float f = big * 0.3f;
        const Rect face{pic.right - f - 3.0f, pic.bottom - f - 3.0f, pic.right - 3.0f, pic.bottom - 3.0f};
        if (Bust(c, sq.face, face)) c.Frame(face, kRowLine);
    }
    const float x = pic.right + pad;
    float y = box.top;
    c.Title(row.label, {x, y, box.right, y + size * 2.0f}, size * 1.6f, kGold);
    y += size * 2.1f;
    if (!sq.who.empty()) {
        c.Line(sq.who, {x, y, box.right, y + size * 1.2f}, size * 0.85f, kMuted);
        y += size * 1.4f;
    }
    // A crate: what's inside beside its picture, a rarity a line (its odds' bars are on the side panel).
    if (sq.listBeside && !sq.songs.empty()) {
        c.Line(sq.listTitle.empty() ? std::string("INSIDE") : sq.listTitle, {x, y, box.right, y + size}, size * 0.75f, kDust);
        y += size * 1.3f;
        for (const std::string& line : sq.songs) {
            c.Line(line, {x, y, box.right, y + size * 1.2f}, size * 0.85f, kPaper);
            y += size * 1.3f;
        }
    } else if (!sq.facts.empty()) {
        // A gun: as it comes, and at its top level.
        const float colW = (box.right - x) * 0.5f;
        c.Line("AS IT COMES", {x, y, x + colW, y + size}, size * 0.75f, kDust);
        if (!sq.top.empty()) c.Line("AT ITS TOP LEVEL", {x + colW, y, box.right, y + size}, size * 0.75f, kDust);
        y += size * 1.3f;
        for (const nativemenu::ShopShelf::Fact& f : sq.facts) {
            c.Line(f.label + "  " + f.value, {x, y, x + colW - 8.0f, y + size * 1.2f}, size * 0.85f, kPaper);
            for (const nativemenu::ShopShelf::Fact& t : sq.top) {
                if (t.label == f.label) c.Line(t.label + "  " + t.value, {x + colW, y, box.right, y + size * 1.2f}, size * 0.85f, kGreen);
            }
            y += size * 1.3f;
        }
    }
    box.top = std::max(pic.bottom, y) + pad * 0.6f;
    if (!sq.songs.empty() && !sq.listBeside) {
        c.Line(sq.listTitle.empty() ? std::string("SONGS") : sq.listTitle, {box.left, box.top, box.right, box.top + size}, size * 0.8f, kDust);
        box.top += size * 1.3f;
        const float lineH = size * 1.2f;
        const int fits = std::max(1, static_cast<int>((box.Height() * 0.6f) / lineH));
        for (int i = 0; i < static_cast<int>(sq.songs.size()) && i < fits; ++i) {
            const bool more = i == fits - 1 && static_cast<int>(sq.songs.size()) > fits;
            c.Line(more ? "+" + std::to_string(static_cast<int>(sq.songs.size()) - fits + 1) + " MORE" : sq.songs[static_cast<std::size_t>(i)],
                   {box.left, box.top, box.right, box.top + lineH}, size * 0.85f, more ? kMuted : kPaper);
            box.top += lineH;
        }
        box.top += pad * 0.5f;
    }
    if (!v.help.empty() && box.Height() > size) c.Block(v.help, box, size * 0.95f, kPaper);
}

std::vector<Prompt> ShopPrompts(const View& v, const ViewRow* selected, const ShopSquare* sq) {
    std::vector<Prompt> out;
    const nativemenu::ShopShelf& shelf = *v.shop;
    const bool pad = v.input == prompts::Input::Pad, mouse = v.input == prompts::Input::Mouse;
    // The WARDROBE: A opens a slot, wears a look; X and Y their own words; B from a look goes back to the slots.
    if (shelf.locker) {
        if (!mouse && shelf.tabs.size() > 1) AddPrompt(out, v, "LBRB", "Tab");
        AddPrompt(out, v, "DPAD", "Move");
        if (selected && sq == nullptr && selected->index >= 0 && static_cast<std::size_t>(selected->index) < shelf.strip.size()) {
            AddPrompt(out, v, "A", selected->detail.empty() ? std::string("Open") : selected->detail);
            const std::string& x = shelf.strip[static_cast<std::size_t>(selected->index)].x;
            if (!x.empty()) AddPrompt(out, v, "X", x);
        } else if (sq != nullptr) {
            if (!sq->action.empty()) AddPrompt(out, v, "A", sq->action);
            if (!sq->x.empty()) AddPrompt(out, v, "X", sq->x);
            if (!sq->y.empty()) AddPrompt(out, v, "Y", sq->y);
        }
        if (v.musicButton) AddPrompt(out, v, "VIEW", "Music");
        AddPrompt(out, v, "B", sq != nullptr && !shelf.back.empty() ? shelf.back : v.backAction.empty() ? std::string("Back") : v.backAction);
        return out;
    }
    if (!mouse) {
        AddPrompt(out, v, "LBRB", "Tab");
        if (!shelf.filters.empty()) {
            if (pad) out.push_back({Glyph::LT, Glyph::RT, "Filter"});
            else out.push_back({Glyph::Key, Glyph::Key, "Filter", "Z", "C"});
        }
    }
    AddPrompt(out, v, "DPAD", "Move");
    const bool season = v.season && selected && selected->index >= 0 && (selected->key.rfind("season/", 0) == 0 || selected->key.rfind("wear/", 0) == 0);
    if (selected && sq == nullptr) {
        AddPrompt(out, v, "A", selected->detail.empty() ? std::string("Change") : selected->detail);  // a strip slot
    } else if (sq != nullptr) {
        if (!sq->action.empty()) AddPrompt(out, v, "A", sq->action);
        if (season) {
            const auto i = static_cast<std::size_t>(selected->index);
            const nativemenu::SeasonShop& s = *v.season;
            const bool wear = selected->key.rfind("wear/", 0) == 0;
            const bool finish = selected->namedGun.rfind("finish:", 0) == 0;
            const bool look = (i < s.looks.size() && s.looks[i] != nullptr) || (finish && !wear);
            if (look) AddPrompt(out, v, "Y", s.tryOn ? "Close" : "Try on");
            if (!wear) {
                const bool gift = i < s.gifts.size() && s.gifts[i];
                const bool pin = i < s.pins.size() && s.pins[i];
                const bool pinned = i < s.goals.size() && s.goals[i] >= 0.0f;
                if (s.tryOn && gift) AddPrompt(out, v, "X", s.give);
                else if (!s.tryOn && pin) AddPrompt(out, v, "X", pinned ? "Unpin goal" : "Set as goal");
            }
        } else {
            AddPrompt(out, v, "Y", shelf.inspect ? "Close" : "Closer look");
            if (!sq->x.empty()) AddPrompt(out, v, "X", sq->x);  // a crate's Open 5, a crate finish's Scrap
            else if (sq->pin) AddPrompt(out, v, "X", sq->goal >= 0.0f ? "Unpin goal" : "Set as goal");
        }
    }
    if (v.musicButton) AddPrompt(out, v, "VIEW", "Music");
    AddPrompt(out, v, "B", "Back");
    return out;
}

void DrawShop(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now, int seat) {
    const nativemenu::ShopShelf& shelf = *v.shop;
    const auto s = shoplayout::Make(layout, v.textSize, v.compact, shelf);  // the clock: before the header (DrawIntermissionPanel)
    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    const ShopSquare* cursorSquare = selected ? SquareOf(v, *selected) : nullptr;
    int start = c.draw->VtxBuffer.Size;
    DrawShopStrip(c, s, v);
    DrawShopTabs(c, s, v);
    DrawShopFilters(c, s, v);
    Rise(c, start, motion, now, 1, 18.0f);
    // The squares, line by line from the first shown; a section's header on a line of its own.
    const int first = v.firstListed;
    for (int l = first; l < static_cast<int>(s.lines.size()); ++l) {
        if (!s.LineShown(l, first)) break;
        const shoplayout::Line& line = s.lines[static_cast<std::size_t>(l)];
        if (line.header < 0) continue;
        const ShopSquare& sq = shelf.squares[static_cast<std::size_t>(line.header)];
        const Rect r = s.Header(l, first);
        float x = r.left + 4.0f;
        if (sq.sectionFace >= 0) {
            const float f = r.Height() - 4.0f;
            const Rect face{x, r.top + 1.0f, x + f, r.top + 1.0f + f};
            if (Bust(c, sq.sectionFace, face)) {
                c.Frame(face, kRowLine);
                x += f + 8.0f;
            }
        }
        c.Line(sq.section, {x, r.top, r.right, r.bottom - 3.0f}, s.nameSize * 0.95f, kDust);
        c.Fill({x, r.bottom - 3.0f, r.right, r.bottom - 2.0f}, kRule);
    }
    const ShopClock& clock = g_shopClock[seat == 1 ? 1 : 0];
    int order = 2;
    const int strip = static_cast<int>(shelf.strip.size());
    for (const ViewRow& row : v.rows) {
        const int i = row.index - strip;
        if (i < 0 || i >= static_cast<int>(shelf.squares.size())) continue;
        const Rect box = s.Square(i, first);
        if (box.Width() <= 0.0f) continue;
        start = c.draw->VtxBuffer.Size;
        DrawShopSquare(c, s, row, shelf.squares[static_cast<std::size_t>(i)], box);
        // A buy: the square flips over, then OWNED stamps on it.
        if (!clock.flipping.empty() && clock.flipping == row.key) {
            const float t = static_cast<float>(now - clock.flipAt);
            const ImVec2 mid = c.At((box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f);
            if (t >= 0.0f && t < kFlipSeconds) {
                TransformVertices(c.draw, start, mid, std::max(0.04f, std::fabs(std::cos(t / kFlipSeconds * 3.14159f))), 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            }
            if (t >= kFlipSeconds * 0.6f && t < kStampSeconds + 0.6f) {
                const float k = std::clamp((t - kFlipSeconds * 0.6f) / 0.25f, 0.0f, 1.0f);
                const float fade = std::clamp((kStampSeconds + 0.6f - t) / 0.4f, 0.0f, 1.0f);
                const int stampStart = c.draw->VtxBuffer.Size;
                const float size = box.Height() * 0.26f;
                const float w = c.Display(size)->CalcTextSizeA(size, FLT_MAX, 0, clock.stamp.c_str()).x;
                const Rect r{(box.left + box.right - w) * 0.5f - 6.0f, (box.top + box.bottom - size) * 0.5f - 3.0f,
                             (box.left + box.right + w) * 0.5f + 6.0f, (box.top + box.bottom + size) * 0.5f + 3.0f};
                c.Frame(r, ShopChipColour(clock.stamp), 2.0f);
                c.Title(clock.stamp, {r.left + 6.0f, r.top, r.right, r.bottom}, size, ShopChipColour(clock.stamp));
                TransformVertices(c.draw, stampStart, mid, 1.8f - 0.8f * k, 1.8f - 0.8f * k, -0.22f, 0.0f, 0.0f, std::min(k * 1.5f, fade));
            }
        }
        Rise(c, start, motion, now, std::min(order++, 12), 18.0f);
    }
    if (shelf.squares.empty()) c.CentredLines(shelf.empty, s.grid, s.nameSize * 1.1f, kMuted, 3);
    // More lines than shown: a bar at the grid's right, the part shown in the accent.
    if (!s.lines.empty()) {
        int last = first;
        while (last + 1 < static_cast<int>(s.lines.size()) && s.LineShown(last + 1, first)) ++last;
        const int total = static_cast<int>(s.lines.size());
        if (first > 0 || last + 1 < total) {
            const float x = s.grid.right + 5.0f, unit = s.grid.Height() / static_cast<float>(total);
            c.Fill({x, s.grid.top, x + 3.0f, s.grid.bottom}, kRule);
            c.Fill({x, s.grid.top + static_cast<float>(first) * unit, x + 3.0f, s.grid.top + static_cast<float>(last + 1) * unit}, kGold);
        }
    }
    // The cursor's item at the right (a strip slot: its row's words); Y's closer look over the squares.
    start = c.draw->VtxBuffer.Size;
    if (selected != nullptr) {
        if (cursorSquare != nullptr) {
            DrawShopSide(c, s, v, *selected, cursorSquare, seat, now);
            if (shelf.inspect) DrawShopInspect(c, s, v, *selected, *cursorSquare);
        } else if (shelf.locker) {
            // A WARDROBE slot: its kind, what is in it, the card as worn now, its help.
            Plate(c, s.side);
            const float pad = v.compact ? 10.0f : 16.0f;
            Rect box{s.side.left + pad + kTileSlant * 0.5f, s.side.top + pad, s.side.right - pad, s.side.bottom - pad};
            const float size = v.compact ? 13.0f : 15.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
            const std::size_t i = selected->index >= 0 ? static_cast<std::size_t>(selected->index) : 0;
            if (i < shelf.strip.size()) {
                c.Line(shelf.strip[i].kind, {box.left, box.top, box.right, box.top + size}, size * 0.8f, kDust);
                box.top += size * 1.1f;
            }
            c.Title(selected->label, {box.left, box.top, box.right, box.top + size * 1.8f}, size * 1.3f, kGold);
            box.top += size * 2.0f + pad * 0.4f;
            if (v.season && selected->index >= 0) WardrobeTryOn(c, box, v, i, false, shelf.portrait, pad);
            if (!v.help.empty() && box.Height() > size) c.Block(v.help, box, size * 0.92f, kPaper);
        } else {
            Plate(c, s.side);
            const float pad = v.compact ? 10.0f : 16.0f;
            Rect box{s.side.left + pad + kTileSlant * 0.5f, s.side.top + pad, s.side.right - pad, s.side.bottom - pad};
            const float size = v.compact ? 13.0f : 16.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
            c.Title(selected->label, {box.left, box.top, box.right, box.top + size * 2.0f}, size * 1.4f, kGold);
            HealthRows(c, box, v.healthRows, size, size * 2.4f + c.WrappedHeight(v.help, size * 0.95f, box.Width()));
            c.Block(v.help, {box.left, box.top + size * 2.4f, box.right, box.bottom}, size * 0.95f, kPaper);
        }
    }
    Rise(c, start, motion, now, 2, 18.0f);
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    c.Prompts(ShopPrompts(v, selected, cursorSquare), footer, layout.detailSize * 0.85f, kMuted);
}

// ---- the run's shop between arenas as shelves (the user's Refine shop answers, 2026-12-25,
// https://claude.ai/artifact/MfGeA7arCKLo9W8FPx9JLj; run_shop_layout.h the boxes, run_shop.h what is on them) -------------
// Across the top what the player carries (each gun, the skill, the reroll tokens; what the cursor's offer is for lit with its
// change), three labelled shelves five across, the bar of buttons under them (RESTOCK, ORGANIZE, LEAVE SHOP in green), the
// cursor's offer at the right as the panel always drew it. A buy flips its square and stamps BOUGHT on it while the Naira tick
// down, as the main menu SHOP does; a bought square keeps its place, dimmed, with its stamp.

// Reroll tokens as diamonds, filled for each one held.
void TokenPips(const Canvas& c, float left, float cy, float d, int have, int most) {
    for (int i = 0; i < most; ++i) {
        const float cx = left + static_cast<float>(i) * d * 1.6f + d * 0.5f;
        const ImVec2 n = c.At(cx, cy - d * 0.5f), e = c.At(cx + d * 0.5f, cy), s = c.At(cx, cy + d * 0.5f), w = c.At(cx - d * 0.5f, cy);
        if (i < have) c.draw->AddQuadFilled(n, e, s, w, kGold);
        else c.draw->AddQuad(n, e, s, w, kGold, 1.3f * c.scale);
    }
}

// A strip slot's two lines: `top` its name, `low` under it.
struct StripLines {
    Rect top, low;
};
StripLines StripLinesOf(Rect r, float left, float name, float small) {
    const float mid = (r.top + r.bottom) * 0.5f;
    return {{left, mid - name - 1.0f, r.right - 6.0f, mid - 1.0f}, {left, mid + 1.0f, r.right - kChipSlant - 3.0f, mid + small + 3.0f}};
}

void DrawRunStrip(const Canvas& c, const runshoplayout::Layout& s, const View& v, const RunSquare* cursor) {
    const nativemenu::RunShop& shop = *v.runShop;
    const float small = std::max(9.0f, s.nameSize * (s.compact ? 0.86f : 0.82f));
    const float name = s.nameSize * (s.compact ? 0.95f : 1.0f);
    if (s.carry.Width() > 0.0f) {
        const float mid = (s.carry.top + s.carry.bottom) * 0.5f;
        c.Line("YOU", {s.carry.left, mid - small - 1.0f, s.carry.right, mid - 1.0f}, small, kFaint);
        c.Line("CARRY", {s.carry.left, mid + 1.0f, s.carry.right, mid + small + 1.0f}, small, kFaint);
    }
    const auto slab = [&](Rect r, bool lit, std::uint32_t rarity) {
        c.Slab(r, lit ? Mix2(kCell, kGold, 0.16f) : kCell, kChipSlant);
        if (rarity != 0) c.SlabEdge(r, FromArgb(0xFF000000u | rarity, kRowLine), kChipSlant, 4.0f);
        c.SlabFrame(r, lit ? kGold : kRowLine, kChipSlant, lit ? 2.0f : 1.0f);
    };
    const bool skillOffer = cursor != nullptr && cursor->kind == "SKILL";
    const bool tokenOffer = cursor != nullptr && cursor->kind == "TOKEN";
    std::size_t slot = 0;
    for (const nativemenu::RunShop::Gun& g : shop.guns) {
        if (slot >= s.slots.size()) break;
        const Rect r = s.slots[slot++];
        const bool lit = cursor != nullptr && std::find(cursor->guns.begin(), cursor->guns.end(), g.key) != cursor->guns.end();
        slab(r, lit, g.rarity);
        const float pad = s.compact ? 2.0f : 4.0f, pic = r.Height() - pad * 2.0f;
        float x = r.left + kChipSlant * 0.6f + 5.0f;
        if (c.ItemPicture(g.gameItem, g.namedGun, x, r.top + pad, pic, g.stored ? IM_COL32(255, 255, 255, 110) : IM_COL32(255, 255, 255, 255)))
            x += pic + 4.0f;
        const StripLines lines = StripLinesOf(r, x, name, small);
        FitLine(c, g.name, lines.top, name, g.rarity != 0 ? FromArgb(0xFF000000u | g.rarity, kPaper) : kPaper);
        // Its rounds at the lower line's right; its level at its left, or what the cursor's offer does to it, lit.
        const std::string rounds = g.stored ? std::string("STORED") : g.rounds >= 0 ? std::to_string(g.rounds) + " RDS" : std::string();
        const float roundsW = rounds.empty() ? 0.0f : c.Width(rounds, small) + 2.0f;
        if (!rounds.empty()) c.Line(rounds, lines.low, small, g.stored ? kMuted : g.low ? kShort : kDust, true);
        const Rect left{lines.low.left, lines.low.top, lines.low.right - roundsW - 6.0f, lines.low.bottom};
        if (lit && !cursor->gunChange.empty()) FitLine(c, cursor->gunChange, left, small, kGreen);
        else if (g.level > 0) c.Line("LV " + std::to_string(g.level), left, small, kMuted);
    }
    if (!shop.skill.empty() && slot < s.slots.size()) {
        const Rect r = s.slots[slot++];
        slab(r, skillOffer, 0);
        const float icon = std::min(r.Height() - (s.compact ? 6.0f : 18.0f), 32.0f);
        float x = r.left + kChipSlant * 0.6f + 6.0f;
        if (c.Icon(shop.skillIcon, x, (r.top + r.bottom - icon) * 0.5f, icon, IM_COL32(255, 255, 255, 255))) x += icon + 6.0f;
        const StripLines lines = StripLinesOf(r, x, name, small);
        FitLine(c, shop.skill, lines.top, name, kPaper);
        if (skillOffer && !cursor->change.empty())
            FitLine(c, (shop.skillSeveral && !cursor->name.empty() ? cursor->name + " " : std::string("SKILL ")) + cursor->change, lines.low, small, kGreen);
        else c.Line("SKILL " + shop.skillLevel, lines.low, small, kMuted);
    }
    if (shop.tokens >= 0 && slot < s.slots.size()) {
        const Rect r = s.slots[slot++];
        slab(r, tokenOffer, 0);
        const StripLines lines = StripLinesOf(r, r.left + kChipSlant * 0.6f + 8.0f, small, small);
        c.Line("REROLL TOKENS", lines.top, small, kMuted);
        TokenPips(c, lines.low.left + 2.0f, (lines.low.top + lines.low.bottom) * 0.5f, small * 0.8f, shop.tokens, shop.tokenMax);
    }
}

// BOUGHT across a bought square, tilted: `k` its landing (0 large and clear .. 1 in place).
void RunStamp(const Canvas& c, Rect box, float k) {
    const int start = c.draw->VtxBuffer.Size;
    const float size = std::clamp(box.Height() * 0.2f, 10.0f, 19.0f);
    const float w = c.Display(size)->CalcTextSizeA(size, FLT_MAX, 0, "BOUGHT").x;
    const float cx = (box.left + box.right) * 0.5f, cy = box.top + box.Height() * 0.46f;
    const Rect r{cx - w * 0.5f - 8.0f, cy - size * 0.5f - 4.0f, cx + w * 0.5f + 8.0f, cy + size * 0.5f + 4.0f};
    c.Fill(r, IM_COL32(29, 19, 12, 190));
    c.Frame(r, kGreen, 2.0f);
    c.Title("BOUGHT", {r.left + 8.0f, r.top, r.right, r.bottom}, size, kGreen);
    const float s = 1.8f - 0.8f * k;
    TransformVertices(c.draw, start, c.At(cx, cy), s, s, -0.21f, 0.0f, 0.0f, std::min(k * 1.5f, 1.0f));
}

void DrawRunSquare(const Canvas& c, const runshoplayout::Layout& s, const ViewRow& row, const RunSquare& sq, Rect box, bool stamp) {
    const bool cursor = row.selected;
    if (cursor) {
        box.top -= 3.0f;
        box.bottom -= 3.0f;
    }
    c.Slab(box, cursor ? kGold : kCell, kTileSlant);
    if (sq.rarity != 0) c.SlabEdge(box, FromArgb(0xFF000000u | sq.rarity, kRowLine), kTileSlant, 4.0f);
    // Split screen's squares are wide and low: the picture at the left, the words beside it.
    const bool wide = box.Width() > box.Height() * 1.5f;
    const float nameSize = s.nameSize * (wide ? 0.95f : 1.0f);
    const float small = std::max(8.5f, s.nameSize * (wide ? 0.78f : 0.74f));
    const float footH = std::max(small + 6.0f, nameSize * (wide ? 1.05f : 1.2f));
    Rect pic{}, kind{}, name{}, foot{};
    if (wide) {
        // The picture a third of the width at most, the words beside it on three lines.
        const float side = std::min(box.Height() - 8.0f, box.Width() * 0.3f);
        const float picTop = (box.top + box.bottom - side) * 0.5f;
        pic = {box.left + kTileSlant * 0.5f + 4.0f, picTop, box.left + kTileSlant * 0.5f + 4.0f + side, picTop + side};
        const float x = pic.right + 5.0f;
        kind = {x, box.top + 2.0f, box.right - 5.0f, box.top + 3.0f + small};
        foot = {x, box.bottom - footH - 3.0f, box.right - kTileSlant * 0.5f - 3.0f, box.bottom - 3.0f};
        name = {x, kind.bottom, box.right - 5.0f, foot.top};
    } else {
        kind = {box.left + kTileSlant + 3.0f, box.top + 4.0f, box.right - 6.0f, box.top + 6.0f + small};
        foot = {box.left + 6.0f, box.bottom - footH - 4.0f, box.right - kTileSlant * 0.6f - 4.0f, box.bottom - 4.0f};
        name = {box.left + 6.0f, foot.top - nameSize - 4.0f, box.right - 6.0f, foot.top - 1.0f};
        const float side = std::max(16.0f, std::min(name.top - kind.bottom - 4.0f, box.Width() - 22.0f));
        const float left = (box.left + box.right - side) * 0.5f;
        pic = {left, kind.bottom + 2.0f, left + side, kind.bottom + 2.0f + side};
    }
    // The top line: what it is; at its right LOW, what is short, or the tokens held (split screen's narrow squares: the note
    // at the foot, in the change's place).
    float kindRight = kind.right;
    const bool noteBelow = wide && !sq.low && !sq.note.empty();
    if (sq.low) {
        const float h = small + 4.0f, w = c.Width("LOW", h * 0.62f) + h * 0.9f;
        Tag(c, "LOW", kind.right - w, kind.top - 1.0f, h, IM_COL32(226, 65, 44, 255), IM_COL32(255, 255, 255, 255));
        kindRight -= w + 4.0f;
    } else if (!sq.note.empty() && !noteBelow) {
        const float w = std::min(c.Width(sq.note, small) + 2.0f, kind.Width() * 0.55f);
        FitLine(c, sq.note, {kind.right - w, kind.top, kind.right, kind.bottom}, small, cursor ? kInk : sq.noteShort ? kShort : kDust, true);
        kindRight -= w + 6.0f;
    }
    const ImU32 rarity = sq.rarity != 0 ? FromArgb(0xFF000000u | sq.rarity, kFaint) : kFaint;
    FitLine(c, sq.kind, {kind.left, kind.top, kindRight, kind.bottom}, small, cursor ? kInk : rarity);
    // Its picture: the item's own (a gun's with the upgrade's star), else its icon smaller.
    const ImU32 tint = IM_COL32(255, 255, 255, 255);
    if (c.ItemPicture(row.gameItem, row.namedGun, pic.left, pic.top, pic.Width(), tint)) StarBadge(c, row, pic.right, pic.top, pic.Width());
    else c.Icon(row.icon, pic.left + pic.Width() * 0.18f, pic.top + pic.Height() * 0.18f, pic.Width() * 0.64f, tint);
    // Its name; at its foot its change in green and its price on a chip.
    const std::string& title = sq.name.empty() ? row.label : sq.name;
    if (wide) FitLine(c, title, name, nameSize, cursor ? kInk : kPaper);
    else FitCentred(c, title, name, nameSize, cursor ? kInk : kPaper);
    float changeRight = foot.right;
    if (!sq.price.empty()) {
        const float size = small * 1.1f;
        const float w = std::max(c.Width(sq.price, size) + (wide ? 10.0f : 14.0f), wide ? 30.0f : 54.0f);
        const float left = sq.change.empty() && !wide ? (box.left + box.right - w) * 0.5f : foot.right - w;
        const Rect chip{left, foot.top + 1.0f, left + w, foot.bottom};
        c.Slab(chip, cursor ? kInk : IM_COL32(42, 27, 16, 255), 4.0f);
        if (!cursor) c.SlabFrame(chip, kRule, 4.0f);
        c.Centred(sq.price, chip, size, cursor ? kGold : sq.afford ? kDust : kShort);
        changeRight = chip.left - 5.0f;
    }
    if (noteBelow) FitLine(c, sq.note, {foot.left, foot.top, changeRight, foot.bottom}, small, cursor ? kInk : sq.noteShort ? kShort : kDust);
    else if (!sq.change.empty()) FitLine(c, sq.change, {foot.left, foot.top, changeRight, foot.bottom}, small * 1.05f, cursor ? kInk : kGreen);
    // Bought or too dear: dimmed (not under the cursor); bought: its stamp.
    if (!cursor && (sq.bought || !sq.afford)) c.Slab(box, IM_COL32(12, 7, 4, sq.bought ? 128 : 92), kTileSlant);
    c.SlabFrame(box, cursor ? kGold : kRowLine, kTileSlant, cursor ? 2.0f : 1.0f);
    if (sq.bought && stamp) RunStamp(c, box, 1.0f);
}

// The bar under the shelves: flat buttons with their pad button, no picture or price chip; LEAVE SHOP green at the right.
void DrawRunBar(const Canvas& c, const runshoplayout::Layout& s, const View& v) {
    const nativemenu::RunShop& shop = *v.runShop;
    for (const ViewRow& row : v.rows) {
        const int b = row.index - s.squares;
        if (b < 0 || b >= static_cast<int>(s.buttons.size())) continue;
        const Rect r = s.buttons[static_cast<std::size_t>(b)];
        const bool leave = b == shop.leave, cursor = row.selected;
        constexpr float slant = 7.0f;
        c.Slab(r, cursor ? kGold : leave ? IM_COL32(29, 38, 20, 248) : IM_COL32(36, 23, 16, 248), slant);
        c.SlabFrame(r, cursor ? kGold : leave ? kGreen : IM_COL32(106, 68, 48, 255), slant, leave || cursor ? 1.6f : 1.2f);
        const float glyph = std::min(r.Height() * 0.56f, s.compact ? 15.0f : 21.0f);
        float x = r.left + slant + (s.compact ? 4.0f : 8.0f);
        const std::string button = leave ? std::string("B") : row.button;
        if (!button.empty()) {
            if (const float w = c.Button(v, button, x, (r.top + r.bottom - glyph) * 0.5f, glyph); w > 0.0f) x += w + (s.compact ? 6.0f : 9.0f);
        }
        const float size = s.nameSize * (s.compact ? 1.0f : 1.14f);
        float right = r.right - slant - (s.compact ? 5.0f : 12.0f);
        if (leave) {
            // Its arrow: on to the route.
            const float h = size * 0.42f, mid = (r.top + r.bottom) * 0.5f;
            c.draw->AddTriangleFilled(c.At(right - h * 1.2f, mid - h), c.At(right, mid), c.At(right - h * 1.2f, mid + h), cursor ? kInk : kGreen);
            right -= h * 1.2f + 8.0f;
        }
        if (!row.detail.empty()) {
            const float dsize = size * 0.9f;
            const float w = std::min(c.Width(row.detail, dsize) + 2.0f, (right - x) * 0.5f);
            FitLine(c, row.detail, {right - w, r.top, right, r.bottom}, dsize, cursor ? kInk : row.locked ? kShort : kDust, true);
            right -= w + 8.0f;
        }
        FitLine(c, row.label, {x, r.top, right, r.bottom}, size, cursor ? kInk : row.locked ? kMuted : kPaper);
    }
}

// The footer's buttons on the run's shop.
std::vector<Prompt> RunShopPrompts(const View& v, const ViewRow* selected) {
    std::vector<Prompt> out;
    if (v.input != prompts::Input::Mouse) AddPrompt(out, v, "LBRB", "Shelf");
    AddPrompt(out, v, "DPAD", "Move");
    if (selected != nullptr) {
        if (const RunSquare* sq = RunSquareOf(v, *selected)) {
            if (!sq->bought) AddPrompt(out, v, "A", "Buy");
        } else {
            AddPrompt(out, v, "A", "Choose");
        }
    }
    for (const ViewRow& row : v.rows) {
        if (row.button == "X") AddPrompt(out, v, "X", "Restock");
        if (row.button == "Y") AddPrompt(out, v, "Y", row.key == "shop:give" ? "Give" : "Organize");
    }
    if (v.musicButton) AddPrompt(out, v, "VIEW", "Music");
    AddPrompt(out, v, "B", v.backAction.empty() ? std::string("Leave shop") : v.backAction);
    return out;
}

void DrawRunShop(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now, int seat) {
    const nativemenu::RunShop& shop = *v.runShop;
    const auto s = runshoplayout::Make(layout, v.textSize, v.compact, shop, v.totalItems);
    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    UpdateBuyTick(v, seat, now);  // an upgrade's lines tick over in the panel after its buy
    int start = c.draw->VtxBuffer.Size;
    DrawRunStrip(c, s, v, selected ? RunSquareOf(v, *selected) : nullptr);
    Rise(c, start, motion, now, 1, 18.0f);
    // The shelves' names: a line above each shelf (LB and RB at the first one's right), or a column at their left.
    const int first = v.firstListed;
    for (int l = first; l < static_cast<int>(s.lines.size()); ++l) {
        if (!s.LineShown(l, first)) break;
        const Rect r = s.Head(l, first);
        if (r.Width() <= 0.0f) continue;
        const int shelf = s.lines[static_cast<std::size_t>(l)].shelf;
        const std::string name = shelf >= 0 && shelf < static_cast<int>(shop.shelves.size()) ? shop.shelves[static_cast<std::size_t>(shelf)] : std::string();
        int count = 0;
        for (const RunSquare& sq : shop.squares) count += sq.shelf == shelf ? 1 : 0;
        const std::string n = std::to_string(count);
        if (s.Labels()) {
            const float size = s.nameSize * 0.9f, mid = (r.top + r.bottom) * 0.5f;
            FitLine(c, name, {r.left, mid - size - 1.0f, r.right, mid - 1.0f}, size, kDust);
            c.Line(n, {r.left, mid + 1.0f, r.right, mid + size + 1.0f}, size * 0.9f, kFaint);
            continue;
        }
        const float size = s.nameSize * 0.95f;
        float x = r.left + 2.0f;
        c.Line(name, {x, r.top, r.right, r.bottom - 2.0f}, size, kDust);
        x += c.Width(name, size) + 8.0f;
        c.Line(n, {x, r.top, x + 40.0f, r.bottom - 2.0f}, size * 0.88f, kFaint);
        x += c.Width(n, size * 0.88f) + 10.0f;
        float ruleRight = r.right;
        if (l == first && v.input != prompts::Input::Mouse) {
            const float g = r.Height() * 0.7f, top = r.top + (r.Height() - g) * 0.5f - 1.0f;
            const float rb = c.Button(v, "RB", r.right, top, g, true);
            const float lb = c.Button(v, "LB", r.right - rb - 4.0f, top, g, true);
            ruleRight = r.right - rb - lb - 14.0f;
        }
        const float y = (r.top + r.bottom) * 0.5f - 1.0f;
        if (ruleRight > x) c.Fill({x, y, ruleRight, y + 1.5f}, IM_COL32(61, 42, 29, 255));
    }
    // The squares; a buy flips its square over, then BOUGHT stamps on it.
    const ShopClock& clock = g_shopClock[seat == 1 ? 1 : 0];
    int order = 2;
    for (const ViewRow& row : v.rows) {
        const RunSquare* sq = RunSquareOf(v, row);
        if (sq == nullptr) continue;
        const Rect box = s.Square(row.index, first);
        if (box.Width() <= 0.0f) continue;
        const float t = static_cast<float>(now - clock.flipAt);
        const bool buying = !clock.flipping.empty() && clock.flipping == row.key && t >= 0.0f && t < kStampSeconds + 0.6f;
        start = c.draw->VtxBuffer.Size;
        DrawRunSquare(c, s, row, *sq, box, !buying);
        if (buying) {
            const ImVec2 mid = c.At((box.left + box.right) * 0.5f, (box.top + box.bottom) * 0.5f);
            if (t < kFlipSeconds) TransformVertices(c.draw, start, mid, std::max(0.04f, std::fabs(std::cos(t / kFlipSeconds * 3.14159f))), 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
            if (t >= kFlipSeconds * 0.6f) RunStamp(c, row.selected ? Rect{box.left, box.top - 3.0f, box.right, box.bottom - 3.0f} : box,
                                                   std::clamp((t - kFlipSeconds * 0.6f) / 0.25f, 0.0f, 1.0f));
        }
        Rise(c, start, motion, now, std::min(order++, 12), 18.0f);
    }
    // More lines than shown: a bar at the shelves' right, the part shown in the accent.
    if (!s.lines.empty()) {
        int last = first;
        while (last + 1 < static_cast<int>(s.lines.size()) && s.LineShown(last + 1, first)) ++last;
        const int total = static_cast<int>(s.lines.size());
        if (first > 0 || last + 1 < total) {
            const float x = s.grid.right + 5.0f, unit = s.grid.Height() / static_cast<float>(total);
            c.Fill({x, s.grid.top, x + 3.0f, s.grid.bottom}, kRule);
            c.Fill({x, s.grid.top + static_cast<float>(first) * unit, x + 3.0f, s.grid.top + static_cast<float>(last + 1) * unit}, kGold);
        }
    }
    start = c.draw->VtxBuffer.Size;
    DrawRunBar(c, s, v);
    Rise(c, start, motion, now, std::min(order, 12), 18.0f);
    // The cursor's offer at the right, as the shop's panel always drew it (its picture, name, change, lines, price).
    start = c.draw->VtxBuffer.Size;
    Layout side = layout;
    side.help = s.side;
    DrawDescription(c, side, v, selected, 0, seat);
    Rise(c, start, motion, now, 2, 18.0f);
}

// A run, opened: its player and place, the character and outfit, the perks and totals, every arena beside the player's best.
void DrawBoardRun(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    if (!v.boardRuns || v.cursor < 0 || v.cursor >= static_cast<int>(v.boardRuns->size())) return;
    const nativemenu::BoardRun& r = (*v.boardRuns)[static_cast<std::size_t>(v.cursor)];
    const auto box = boardlayout::MakeCard(layout);
    const int start = c.draw->VtxBuffer.Size;

    // The top: the name and its tags, the board under it; the place at the right.
    {
        const float placeW = c.Display(30.0f)->CalcTextSizeA(30.0f, FLT_MAX, 0, r.place.c_str()).x + 4.0f;
        const float counterW = c.Width(r.counter, 12.0f) + 2.0f;
        const Rect placeBox{box.top.right - placeW, box.top.top, box.top.right, box.top.top + 34.0f};
        c.Title(r.place, placeBox, 30.0f, kPaper);
        c.Line(r.counter, {box.top.right - counterW, box.top.top + 34.0f, box.top.right, box.top.bottom}, 12.0f, kMuted, true);
        const float nameMax = placeBox.left - box.top.left - 140.0f;
        const float nameW = std::min(c.Display(30.0f)->CalcTextSizeA(30.0f, FLT_MAX, 0, r.name.c_str()).x + 4.0f, nameMax);
        float x = box.top.left + nameW + 10.0f;
        if (r.look && !r.look->Plain()) {
            // The plate carries the STEAM and YOU tags too (a banner already runs the line).
            const Rect line{box.top.left, box.top.top, box.top.left + nameMax + 130.0f, box.top.top + 34.0f};
            float tagsW = 0.0f;
            for (const auto& [on, word] : {std::pair<bool, const char*>{r.verified, "STEAM"}, {r.mine, "YOU"}})
                if (on) tagsW += c.Width(word, 17.0f * 0.62f) + 17.0f * 0.9f + 6.0f;
            const float plate = c.PlateWidth(r.name, r.look.get(), line, 26.0f, false, true);
            const float plateTo = plate > 0.0f && tagsW > 0.0f ? std::min(line.left + plate + tagsW + 8.0f, line.right) : 0.0f;
            x = c.Named(r.name, r.look.get(), line, 26.0f, kGold, false, true, plateTo) + 10.0f;
        } else {
            c.Title(r.name, {box.top.left, box.top.top, box.top.left + nameW, box.top.top + 34.0f}, 30.0f, kGold);
        }
        if (r.verified) x += Tag(c, "STEAM", x, box.top.top + 9.0f, 17.0f, kGreen, kInk) + 6.0f;
        if (r.mine) Tag(c, "YOU", x, box.top.top + 9.0f, 17.0f, kGold, kInk);
        c.Line(r.board, {box.top.left, box.top.top + 34.0f, placeBox.left - 10.0f, box.top.bottom}, 14.0f, kDust);
    }
    // The side: the bust, the character and outfit, the perks, the totals.
    {
        Plate(c, box.side);
        const Rect in{box.side.left + 22.0f, box.side.top + 14.0f, box.side.right - 18.0f, box.side.bottom - 12.0f};
        const Rect bust{in.left, in.top, in.left + 96.0f, in.top + 96.0f};
        c.Fill(bust, kCell);
        if (!Bust(c, r.portrait, bust)) c.Centred("?", bust, 40.0f, kRule);
        c.Frame(bust, kRule);
        float y = bust.bottom + 14.0f;
        if (r.partnerCharacter.empty()) {
            c.Title(r.character, {bust.right + 12.0f, in.top + 14.0f, in.right, in.top + 44.0f}, 22.0f, kPaper);
            c.Line(r.outfit, {bust.right + 12.0f, in.top + 48.0f, in.right, in.top + 68.0f}, 14.0f, kMuted);
        } else {
            // An online pair (2026-12-21, L1 "pair"): the guest's bust beside the host's, both characters under them.
            const Rect second{bust.right + 8.0f, in.top, bust.right + 104.0f, in.top + 96.0f};
            c.Fill(second, kCell);
            if (!Bust(c, r.partnerPortrait, second)) c.Centred("?", second, 40.0f, kRule);
            c.Frame(second, kRule);
            c.Line("ONLINE", {second.right + 12.0f, in.top + 14.0f, in.right, in.top + 32.0f}, 12.0f, kDust);
            c.Line(r.character + " &", {in.left, bust.bottom + 6.0f, in.right, bust.bottom + 26.0f}, 16.0f, kPaper);
            c.Line(r.partnerCharacter, {in.left, bust.bottom + 26.0f, in.right, bust.bottom + 46.0f}, 16.0f, kPaper);
            c.Line(r.outfit + ", " + r.partnerOutfit, {in.left, bust.bottom + 48.0f, in.right, bust.bottom + 64.0f}, 12.0f, kMuted);
            y = bust.bottom + 74.0f;
        }
        if (!r.perks.empty()) {
            c.Line("PERKS", {in.left, y, in.right, y + 16.0f}, 12.0f, kDust);
            y += 20.0f;
            for (const auto& perk : r.perks) {
                if (y + 22.0f > in.bottom - 150.0f) break;
                const bool icon = c.Icon(perk.icon, in.left, y, 20.0f, IM_COL32(255, 255, 255, 255));
                const float slotW = c.Width(perk.slot, 11.0f) + 2.0f;
                c.Line(perk.slot, {in.right - slotW, y, in.right, y + 20.0f}, 11.0f, FromArgb(perk.argb, kMuted), true);
                c.Line(perk.name, {in.left + (icon ? 28.0f : 0.0f), y, in.right - slotW - 8.0f, y + 20.0f}, 14.0f, kPaper);
                y += 24.0f;
            }
            y += 6.0f;
        }
        for (std::size_t i = 0; i < r.totals.size(); ++i) {
            if (y + 20.0f > in.bottom) break;
            c.Line(r.totals[i].label, {in.left, y, in.left + 120.0f, y + 20.0f}, 12.0f, kMuted);
            c.Line(r.totals[i].value, {in.left + 110.0f, y, in.right, y + 20.0f}, 15.0f, i == 0 ? kDust : kPaper, true);
            y += 22.0f;
        }
    }
    // Every arena, beside the player's best.
    {
        const Rect& a = box.arenas;
        bool best = false;
        for (const auto& row : r.arenas) best = best || !row.you.empty();
        // Columns: # | ARENA | POINTS | TIME | KILLS | HITS | YOUR BEST.
        const float w = a.Width();
        const float cN = a.left, cMap = a.left + 30.0f, cPts = a.left + w * (best ? 0.34f : 0.44f), cTime = a.left + w * (best ? 0.52f : 0.64f);
        const float cKills = a.left + w * (best ? 0.62f : 0.76f), cHits = a.left + w * (best ? 0.71f : 0.88f), cBest = a.left + w * 0.76f;
        const float headH = 18.0f;
        c.Line("#", {cN, a.top, cMap, a.top + headH}, 12.0f, kMuted);
        c.Line("ARENA", {cMap, a.top, cPts, a.top + headH}, 12.0f, kMuted);
        c.Line("POINTS", {cPts, a.top, cTime - 10.0f, a.top + headH}, 12.0f, kMuted);
        c.Line("TIME", {cTime, a.top, cKills - 10.0f, a.top + headH}, 12.0f, kMuted, true);
        c.Line("KILLS", {cKills, a.top, cHits - 10.0f, a.top + headH}, 12.0f, kMuted, true);
        c.Line("HITS", {cHits, a.top, (best ? cBest : a.right) - 10.0f, a.top + headH}, 12.0f, kMuted, true);
        if (best) c.Line("YOUR BEST", {cBest, a.top, a.right, a.top + headH}, 12.0f, kMuted);
        const std::size_t n = r.arenas.size();
        const float avail = a.Height() - headH - 4.0f;
        const float pitch = n == 0 ? 30.0f : std::clamp(avail / static_cast<float>(n), 13.0f, 34.0f);
        const std::size_t shown = std::min(n, static_cast<std::size_t>(avail / pitch));
        const std::size_t first = n - shown;  // a long endless run: its last arenas
        const float size = std::clamp(pitch * 0.5f, 10.0f, 15.0f);
        float y = a.top + headH + 4.0f;
        for (std::size_t i = first; i < n; ++i) {
            const auto& row = r.arenas[i];
            const Rect line{a.left, y, a.right, y + pitch - 3.0f};
            c.Fill(line, (i - first) % 2 == 0 ? kRow : Fade(kRow, 0.55f));
            if (row.boss) c.Fill({line.left, line.top, line.left + 3.0f, line.bottom}, kTier[0]);
            c.Line(row.n, {cN + 6.0f, line.top, cMap, line.bottom}, size, kMuted);
            float mapRight = cPts - 10.0f;
            if (row.boss && pitch >= 20.0f) {
                const char* tag = row.cleared ? "BOSS, BEATEN" : "BOSS";
                const float tw = c.Width(tag, 10.0f) + 12.0f;
                Tag(c, tag, mapRight - tw, line.top + (line.Height() - 14.0f) * 0.5f, 14.0f, kTier[0], kPaper);
                mapRight -= tw + 6.0f;
            }
            c.Line(row.map, {cMap, line.top, mapRight, line.bottom}, size, row.cleared ? kPaper : kShort);
            {
                const float barW = (cTime - 14.0f - cPts) * std::clamp(row.bar, 0.0f, 1.0f);
                c.Fill({cPts, line.bottom - 4.0f, cPts + barW, line.bottom - 1.0f}, Fade(kDust, 0.7f));
                c.Line(row.points, {cPts, line.top, cTime - 10.0f, line.bottom - 3.0f}, size, kDust);
            }
            c.Line(row.time, {cTime, line.top, cKills - 10.0f, line.bottom}, size, kPaper, true);
            c.Line(row.kills, {cKills, line.top, cHits - 10.0f, line.bottom}, size, kPaper, true);
            c.Line(row.hits, {cHits, line.top, (best ? cBest : a.right) - 10.0f, line.bottom}, size, kPaper, true);
            if (best && !row.you.empty()) {
                const float half = (a.right - cBest) * 0.5f;
                const float barW = (half - 8.0f) * std::clamp(row.youBar, 0.0f, 1.0f);
                c.Fill({cBest, line.bottom - 4.0f, cBest + barW, line.bottom - 1.0f}, Fade(kMuted, 0.7f));
                c.Line(row.you, {cBest, line.top, cBest + half - 4.0f, line.bottom - 3.0f}, size, kMuted);
                c.Line(row.diff, {cBest + half, line.top, a.right - 6.0f, line.bottom}, size, row.ahead ? kShort : kGreen, true);
            }
            y += pitch;
        }
        if (first > 0) c.Line("The last " + std::to_string(shown) + " of " + std::to_string(n) + " arenas.", {a.left, a.bottom - 2.0f, a.right, a.bottom + 14.0f}, 11.0f, kMuted);
    }
    // Against the player's best, and the report's state.
    {
        const Rect& s = box.versus;
        c.Line(r.mine ? "YOUR RUN" : "VS YOUR BEST", {s.left, s.top + 4.0f, s.right, s.top + 20.0f}, 12.0f, kDust);
        c.Line(r.summary, {s.left, s.top + 22.0f, s.right, s.top + 42.0f}, 15.0f, kPaper);
        if (!r.best.empty()) c.Line(r.best, {s.left, s.top + 42.0f, s.right, s.bottom}, 13.0f, kMuted);
        if (!r.report.empty()) {
            const float w = c.Width(r.report, 13.0f) + 2.0f;
            c.Line(r.report, {s.right - w, s.top + 42.0f, s.right, s.bottom}, 13.0f, kShort, true);
        }
    }
    Rise(c, start, motion, now, 1, 18.0f);
}

std::vector<Prompt> BoardRunPrompts(const View& v) {
    std::vector<Prompt> out;
    const nativemenu::BoardRun* r =
        v.boardRuns && v.cursor >= 0 && v.cursor < static_cast<int>(v.boardRuns->size()) ? &(*v.boardRuns)[static_cast<std::size_t>(v.cursor)] : nullptr;
    if (v.boardRuns && v.boardRuns->size() > 1) AddPrompt(out, v, "LBRB", "Previous, next run");
    if (r != nullptr && r->hasBest) {
        bool shown = false;
        for (const auto& a : r->arenas) shown = shown || !a.you.empty();
        AddPrompt(out, v, "X", shown ? "Hide your best" : "Show your best");
    }
    if (r != nullptr && !r->mine) AddPrompt(out, v, "Y", "Report this run");
    AddPrompt(out, v, "B", "Back to the board");
    return out;
}

// The name on the boards: the name as typed, the keys, the actions; how it will show and the controls at the right.
void DrawNameKeys(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const nativemenu::NameKeys& k = *v.nameKeys;
    const auto box = boardlayout::MakeKeys(layout, k.columns, k.keys, v.totalItems - k.keys);
    const int start = c.draw->VtxBuffer.Size;
    // The name.
    {
        Plate(c, box.field);
        const Rect in{box.field.left + 22.0f, box.field.top + 8.0f, box.field.right - 18.0f, box.field.bottom - 8.0f};
        const float countW = c.Width(k.count, 14.0f) + 2.0f;
        c.Line(k.count, {in.right - countW, in.top, in.right, in.bottom}, 14.0f,
               k.name.size() >= rm::leaderboard::kNameMax ? kShort : kMuted, true);
        const std::string shown = k.name.empty() ? std::string() : k.name;
        const float nameW = std::min(c.Width(shown, 30.0f), in.Width() - countW - 30.0f);
        c.Line(shown, {in.left, in.top, in.left + nameW + 1.0f, in.bottom}, 30.0f, kPaper);
        if (std::fmod(now, 1.0) < 0.6) c.Fill({in.left + nameW + 4.0f, in.bottom - 10.0f, in.left + nameW + 22.0f, in.bottom - 7.0f}, kGold);
        c.Fill({box.field.left + 10.0f, box.field.bottom - 3.0f, box.field.right - 10.0f, box.field.bottom}, k.valid ? kGold : kTier[0]);
    }
    c.Line(k.rule, box.rule, 13.0f, k.valid ? kMuted : kShort);
    // The keys and the actions.
    for (const ViewRow& row : v.rows) {
        const bool key = row.index < k.keys;
        const Rect r = key ? box.Key(row.index) : box.Action(row.index - k.keys);
        const int rowStart = c.draw->VtxBuffer.Size;
        c.Slab(r, row.selected ? kGold : kRow, kChipSlant);
        c.SlabFrame(r, row.selected ? kGold : kRowLine, kChipSlant);
        const ImU32 ink = row.selected ? kInk : row.locked ? Fade(kMuted, 0.45f) : kPaper;
        if (key && row.label.size() == 1) {
            const float size = std::min(26.0f, r.Height() * 0.55f);
            Big(c, row.label, r, size, ink, 0);
        } else {
            c.Centred(row.label, r, key ? 12.0f : 16.0f, ink);
        }
        if (row.selected) Slide(c, rowStart, motion, now);
    }
    // ON THE BOARD: the name as the boards will show it.
    {
        c.Line("ON THE BOARD", {box.board.left, box.board.top, box.board.right, box.board.top + 18.0f}, 12.0f, kDust);
        const Rect row{box.board.left, box.board.top + 24.0f, box.board.right, box.board.top + 56.0f};
        c.Slab(row, kRow, kChipSlant);
        c.SlabFrame(row, kGold, kChipSlant, 2.0f);
        c.Line(k.place.empty() ? std::string("-") : k.place, {row.left + 14.0f, row.top, row.left + 50.0f, row.bottom}, 15.0f, kDust);
        const float scoreW = c.Width(k.score, 15.0f) + 2.0f;
        c.Line(k.score, {row.right - 14.0f - scoreW, row.top, row.right - 14.0f, row.bottom}, 15.0f, kDust, true);
        c.Line(k.name, {row.left + 54.0f, row.top, row.right - 24.0f - scoreW, row.bottom}, 15.0f, kPaper);
        if (!k.steam.empty()) {
            c.Line("Your Steam name: " + k.steam, {box.board.left, row.bottom + 8.0f, box.board.right, row.bottom + 26.0f}, 13.0f, kMuted);
        }
    }
    // CONTROLS.
    {
        float y = box.controls.top;
        c.Line("CONTROLS", {box.controls.left, y, box.controls.right, y + 18.0f}, 12.0f, kDust);
        y += 26.0f;
        for (const auto& ctl : k.controls) {
            if (y + 24.0f > box.controls.bottom - 40.0f) break;
            float w = 0.0f;
            if (ctl.key == "A" || ctl.key == "X" || ctl.key == "Y") {
                if (v.input == prompts::Input::Pad) w = c.Button(v, ctl.key, box.controls.left, y, 22.0f);
            }
            if (w <= 0.0f) {
                const std::string cap = ctl.key == "D-PAD" ? (v.input == prompts::Input::Pad ? "D-PAD" : "ARROWS")
                                       : v.input == prompts::Input::Pad ? ctl.key
                                       : ctl.key == "A" ? v.confirmKey
                                       : ctl.key == "X" ? std::string("BACKSPACE")
                                       : ctl.key == "START" ? std::string("ENTER")
                                       : ctl.key;
                // On the keyboard STEAM NAME and the case key are keys on the screen.
                if (v.input != prompts::Input::Pad && (ctl.key == "Y" || ctl.key == "LT")) continue;
                w = Tag(c, cap, box.controls.left, y + 2.0f, 20.0f, kPaper, kInk);
            }
            c.Line(ctl.what, {box.controls.left + w + 12.0f, y, box.controls.right, y + 24.0f}, 14.0f, kPaper);
            y += 30.0f;
        }
        c.Block("A keyboard types straight into the name. On a Steam Deck, STEAM + X brings up Steam's own keyboard.",
                {box.controls.left, box.controls.bottom - 40.0f, box.controls.right, box.controls.bottom}, 12.0f, kMuted);
    }
    Rise(c, start, motion, now, 1, 18.0f);
}

// The first time: what is sent and the name offered; KEEP, CHOOSE, DON'T SEND.
void DrawWelcome(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const nativemenu::BoardsWelcome& w = *v.welcome;
    const auto box = boardlayout::MakeWelcome(layout);
    const int start = c.draw->VtxBuffer.Size;
    Plate(c, box.card);
    c.Centred("ROGUE MERCENARIES", {box.card.left, box.card.top + 10.0f, box.card.right, box.card.top + 26.0f}, 12.0f, kDust);
    {
        const float tw = c.Display(30.0f)->CalcTextSizeA(30.0f, FLT_MAX, 0, "ONLINE LEADERBOARDS").x;
        const float mid = (box.card.left + box.card.right) * 0.5f;
        c.Title("ONLINE LEADERBOARDS", {mid - tw * 0.5f, box.card.top + 26.0f, mid + tw * 0.5f + 2.0f, box.card.top + 60.0f}, 30.0f, kGold);
    }
    if (!w.lines.empty()) c.CentredLines(w.lines[0], {box.card.left + 30.0f, box.name.top - 8.0f, box.card.right - 30.0f, box.name.top + 14.0f}, 14.0f, kPaper, 1);
    c.Centred("You show up as", {box.name.left, box.name.top + 18.0f, box.name.right, box.name.top + 36.0f}, 13.0f, kMuted);
    {
        const float tw = std::min(c.Display(38.0f)->CalcTextSizeA(38.0f, FLT_MAX, 0, w.name.c_str()).x, box.name.Width());
        const float mid = (box.name.left + box.name.right) * 0.5f;
        c.Title(w.name, {mid - tw * 0.5f, box.name.top + 38.0f, mid + tw * 0.5f + 2.0f, box.name.top + 80.0f}, 38.0f, kPaper);
        const float tagW = c.Width(w.from, 11.0f) + 18.0f;
        Tag(c, w.from, mid - tagW * 0.5f, box.name.top + 82.0f, 17.0f, kDust, kInk);
    }
    for (const ViewRow& row : v.rows) {
        const Rect r = box.Choice(row.index);
        const int rowStart = c.draw->VtxBuffer.Size;
        c.Slab(r, row.selected ? kGold : kRow, kRowSlant);
        c.SlabFrame(r, row.selected ? kGold : kRowLine, kRowSlant);
        const float subW = c.Width(row.detail, 12.0f) + 2.0f;
        c.Line(row.detail, {r.right - 24.0f - subW, r.top, r.right - 24.0f, r.bottom}, 12.0f, row.selected ? kInk : kMuted, true);
        c.Title(row.label, {r.left + 24.0f, r.top, r.right - 34.0f - subW, r.bottom}, 20.0f, row.selected ? kInk : kPaper);
        if (row.selected) Slide(c, rowStart, motion, now);
    }
    std::string notes;
    for (std::size_t i = 1; i < w.lines.size(); ++i) notes += (i > 1 ? "\n" : "") + w.lines[i];
    c.Block(notes, box.notes, 12.0f, kMuted);
    Rise(c, start, motion, now, 1, 18.0f);
}

// The run's end's board: where the run landed (the canvas's AfterRun), or that it is on its way. Its height.
float DrawLanding(const Canvas& c, const nativemenu::BoardLanding& l, Rect r, float k) {
    if (k <= 0.0f) return 0.0f;
    const int start = c.draw->VtxBuffer.Size;
    Plate(c, r);
    const Rect in{r.left + 20.0f, r.top + 8.0f, r.right - 16.0f, r.bottom - 6.0f};
    if (!l.pending.empty() && l.title.empty()) {
        c.Line("LEADERBOARD", {in.left, in.top, in.right, in.top + 16.0f}, 12.0f, kDust);
        c.Line(l.pending, {in.left, in.top + 20.0f, in.right, in.top + 40.0f}, 14.0f, kPaper);
        MoveVertices(c, start, -(1.0f - k) * 16.0f * c.scale, 0.0f, k);
        return 52.0f;
    }
    c.Line(l.title, {in.left, in.top, in.right, in.top + 16.0f}, 12.0f, kDust);
    float y = in.top + 18.0f;
    const float placeW = Big(c, l.place, {in.left, y, in.right, y + 36.0f}, 34.0f, kGold, -1);
    c.Line(l.of, {in.left + placeW + 10.0f, y + 12.0f, in.right, y + 32.0f}, 14.0f, kMuted);
    y += 40.0f;
    float x = in.left;
    for (const std::string& chip : l.chips) {
        const float w = c.Width(chip, 10.0f) + 16.0f;
        if (x + w > in.right) break;
        Tag(c, chip, x, y, 16.0f, chip.rfind("UP FROM", 0) == 0 || chip == "NEW BEST" ? kGreen : kDust, kInk);
        x += w + 6.0f;
    }
    if (!l.chips.empty()) y += 22.0f;
    for (const auto& entry : l.nearby) {
        if (y + 18.0f > in.bottom - (l.line.empty() ? 0.0f : 18.0f)) break;
        const Rect row{in.left, y, in.right, y + 17.0f};
        if (entry.mine) c.Fill(row, kGold);
        const ImU32 ink = entry.mine ? kInk : kPaper;
        c.Line(entry.place, {row.left + 4.0f, row.top, row.left + 40.0f, row.bottom}, 13.0f, entry.mine ? kInk : kMuted);
        const float sw = c.Width(entry.score, 13.0f) + 2.0f;
        c.Line(entry.score, {row.right - 4.0f - sw, row.top, row.right - 4.0f, row.bottom}, 13.0f, entry.mine ? kInk : kDust, true);
        c.Line(entry.name, {row.left + 42.0f, row.top, row.right - 12.0f - sw, row.bottom}, 13.0f, ink);
        y += 19.0f;
    }
    if (!l.line.empty()) c.Line(l.line, {in.left, y + 1.0f, in.right, y + 17.0f}, 12.0f, kMuted);
    MoveVertices(c, start, -(1.0f - k) * 16.0f * c.scale, 0.0f, k);
    return r.Height();
}

// ---- the run's end (nativemenu::RunEnd; the user's Run End Refined canvas, 2026-12-02: "add the run complete") -----------
// The canvas's four beats: WHAT YOU DID counting up, EVERY ARENA's letters landing as the points pour into the RANK bar, the
// rank stamping (the screen shakes), then the CREDITS term by term and what the run opened. A press ends it.
struct RunEndPlan {
    float tilesAt = 0.2f, cellsAt = 0.0f, cellStep = 0.0f, slam = 0.0f, badges = 0.0f, credits = 0.0f, total = 0.0f, unlocks = 0.0f,
          end = 0.0f;
};
constexpr float kTileEvery = 0.22f, kTileSlide = 0.25f, kTileCount = 0.5f, kCellPop = 0.25f, kTermEvery = 0.28f;

RunEndPlan PlanRunEnd(const nativemenu::RunEnd& e) {
    RunEndPlan p;
    p.cellsAt = p.tilesAt + kTileEvery * static_cast<float>(e.tiles.size()) + 0.3f;
    const std::size_t n = std::max<std::size_t>(1, e.arenas.size());
    p.cellStep = std::min(0.22f, 1.6f / static_cast<float>(n));
    p.slam = p.cellsAt + p.cellStep * static_cast<float>(n) + kCellPop + 0.3f;
    p.badges = p.slam + 0.45f;
    p.credits = p.badges + 0.15f * static_cast<float>(e.badges.size()) + 0.2f;
    p.total = p.credits + kTermEvery * static_cast<float>(e.credits.size());
    p.unlocks = p.total + 0.45f;
    p.end = p.unlocks + 0.18f * static_cast<float>(e.unlocks.size()) + 0.5f;
    return p;
}

float RunEndSeconds(const nativemenu::RunEnd& e) { return PlanRunEnd(e).end; }

// A chip: its slab and frame, its icon, its title over its line. Its width.
float RunEndChip(const Canvas& c, const nativemenu::RunEnd::Chip& chip, float left, float top, float h, float maxWidth) {
    const ImU32 colour = FromArgb(chip.argb, kRule);
    const float titleSize = h >= 48.0f ? 18.0f : 15.0f, subSize = h >= 48.0f ? 13.0f : 12.0f, icon = h >= 48.0f ? 22.0f : 18.0f;
    const float textW = std::max(c.Width(chip.title, titleSize), chip.sub.empty() ? 0.0f : c.Width(chip.sub, subSize));
    const float w = std::min(maxWidth, 16.0f + icon + 12.0f + textW + 18.0f);
    const Rect r{left, top, left + w, top + h};
    c.Slab(r, Fade(kCell, 0.9f), kChipSlant);
    c.SlabFrame(r, colour, kChipSlant, 1.5f);
    c.Icon(chip.icon, left + 14.0f, top + (h - icon) * 0.5f, icon, colour);
    const float x = left + 14.0f + icon + 10.0f;
    if (chip.sub.empty()) {
        c.Line(chip.title, {x, top, r.right - 12.0f, r.bottom}, titleSize, colour == kRule ? kPaper : colour);
    } else {
        const float mid = top + h * 0.52f;
        c.Line(chip.title, {x, top + 3.0f, r.right - 12.0f, mid}, titleSize, colour == kRule ? kPaper : colour);
        c.Line(chip.sub, {x, mid - 1.0f, r.right - 12.0f, r.bottom - 3.0f}, subSize, kMuted);
    }
    return w;
}

void DrawRunEnd(const Canvas& c, const Layout& layout, const View& v, float t) {
    const nativemenu::RunEnd& e = v.runEnd;
    const RunEndPlan p = PlanRunEnd(e);
    const int start = c.draw->VtxBuffer.Size;
    const Rect area{layout.header.left, layout.list.top, layout.header.right, layout.footer.top - layout.gap};
    const Rect leftCol{area.left, area.top, area.left + 360.0f, area.bottom};
    const Rect rightCol{leftCol.right + 20.0f, area.top, area.right, area.bottom};
    const bool landed = t >= p.slam;

    // EVERY ARENA's running total: the points of the cells landed so far, as a share of the run's points.
    std::int64_t cellTotal = 0;
    for (const auto& a : e.arenas) cellTotal += a.fell || a.later ? 0 : a.score;
    double poured = 0.0;
    for (std::size_t i = 0; i < e.arenas.size(); ++i) {
        const auto& a = e.arenas[i];
        if (a.fell || a.later) continue;
        const float k = Progress(t, p.cellsAt + p.cellStep * static_cast<float>(i), kCellPop);
        poured += static_cast<double>(a.score) * static_cast<double>(k);
    }
    const double shownPoints = t >= p.slam - 0.3f ? static_cast<double>(e.points)
                               : cellTotal > 0   ? static_cast<double>(e.points) * poured / static_cast<double>(cellTotal)
                                                 : static_cast<double>(e.points) * static_cast<double>(Progress(t, p.cellsAt, p.slam - 0.3f - p.cellsAt));

    // RANK: the badge, the points, the bar.
    {
        const Rect plate{leftCol.left, leftCol.top, leftCol.right, leftCol.top + 292.0f};
        Plate(c, plate);
        const float left = plate.left + 20.0f, right = plate.right - 18.0f;
        if (!e.name.empty() && e.look && !e.look->Plain()) {
            // The player's name as the Season Shop dresses it (flex-runend: "screenshot moments"), the rank's head at its right.
            const float headW = c.Width(e.rankHead, 14.0f) + 2.0f;
            c.Line(e.rankHead, {right - headW, plate.top + 8.0f, right, plate.top + 30.0f}, 14.0f, kDust, true);
            c.Named(e.name, e.look.get(), {left - 6.0f, plate.top + 5.0f, right - headW - 10.0f, plate.top + 33.0f}, 17.0f, kPaper, true);
        } else {
            c.Line(e.rankHead, {left, plate.top + 8.0f, right, plate.top + 30.0f}, 16.0f, kDust);
        }
        // The bar first: the marks passed so far colour the badge until the rank lands.
        const double scale = e.marks[4] > 0 ? static_cast<double>(e.marks[4]) * 1.1 : 0.0;
        const int passedNow = scale > 0.0 ? stageclear::Passed(std::llround(shownPoints), e.marks) : 0;
        const std::string letter = landed ? (e.rank.empty() ? std::string("-") : e.rank)
                                          : passedNow > 0 ? std::string(kMarkName[passedNow - 1]) : std::string("-");
        const ImU32 colour = landed ? (e.rank.empty() ? kRow : FromArgb(e.rankArgb, kMuted)) : passedNow > 0 ? RankColour(passedNow) : kRow;
        const bool none = colour == kRow;
        const bool plus = landed && e.rank == "S+";
        const Rect badge{left, plate.top + 40.0f, left + 128.0f, plate.top + 168.0f};
        if (landed && !none) {
            const float glow = plus ? 9.0f : 5.0f;
            c.Slab({badge.left - glow, badge.top - glow, badge.right + glow, badge.bottom + glow}, Fade(colour, plus ? 0.4f : 0.22f),
                   kTileSlant + glow);
        }
        const int badgeStart = c.draw->VtxBuffer.Size;
        c.Slab(badge, plus ? Mix(colour, IM_COL32(255, 248, 224, 255), 0.35f) : colour, kTileSlant);
        Big(c, letter, badge, letter.size() > 1 ? 70.0f : 92.0f, none ? kFaint : kInk, 0);
        if (landed) {
            const float u = Progress(t, p.slam, kSlamSeconds);
            if (u < 1.0f) {
                const float s = u < 0.55f ? 2.0f - 1.07f * (u / 0.55f) : 0.93f + 0.07f * ((u - 0.55f) / 0.45f);
                ScaleVertices(c, badgeStart, (badge.left + badge.right) * 0.5f, (badge.top + badge.bottom) * 0.5f, s);
                MoveVertices(c, badgeStart, 0.0f, 0.0f, std::min(1.0f, u / 0.25f));
            }
        }
        const float px = badge.right + 18.0f;
        Big(c, Points(std::llround(shownPoints)), {px, badge.top + 6.0f, right, badge.top + 48.0f}, 36.0f, kPaper, -1);
        c.Line(e.pointsSub, {px, badge.top + 52.0f, right, badge.top + 72.0f}, 15.0f, kMuted);
        if (!e.parLine.empty()) c.Line(e.parLine, {px, badge.top + 80.0f, right, badge.top + 98.0f}, 14.0f, kMuted);
        // What the run paid in BOUNTY (the Season Shop), once the server took it.
        if (!e.bounty.empty() && landed) c.Line(e.bounty, {px, badge.top + 102.0f, right, badge.top + 122.0f}, 15.0f, kGreen);
        // The SHOP's pinned goal (the Season Shop Rework's "set a goal"): its line and its bar, olive on dark.
        // The SHOP's Credits goal beside it (the Shop Rework), each half the width when both are pinned.
        // Both pinned: a line each under the badge, the plate's width.
        if (landed && (!e.goal.empty() || !e.creditGoal.empty())) {
            const bool both = !e.goal.empty() && !e.creditGoal.empty();
            float y = both ? badge.bottom + 1.0f : badge.top + 126.0f;
            for (const auto& [line, share] : {std::pair<const std::string*, float>{&e.goal, e.goalShare}, {&e.creditGoal, e.creditGoalShare}}) {
                if (line->empty()) continue;
                const float x = both ? left : px, textH = both ? 13.0f : 18.0f, barH = both ? 3.0f : 6.0f;
                c.Line(*line, {x, y, right, y + textH}, both ? 11.0f : 13.0f, kDust);
                const Rect bar{x, y + textH + (both ? 1.0f : 4.0f), right, y + textH + (both ? 1.0f : 4.0f) + barH};
                c.Fill(bar, IM_COL32(58, 42, 28, 255));
                c.Fill({bar.left, bar.top, bar.left + bar.Width() * std::clamp(share, 0.0f, 1.0f), bar.bottom}, IM_COL32(166, 212, 111, 255));
                y = bar.bottom + 2.0f;
            }
        }
        if (scale > 0.0) {
            const Rect track{left, plate.top + 206.0f, right, plate.top + 222.0f};
            c.Fill(track, kCell);
            c.Frame(track, kRowLine);
            const auto xOf = [&](double pts) { return track.left + track.Width() * static_cast<float>(std::clamp(pts / scale, 0.0, 1.0)); };
            const float x = xOf(shownPoints);
            const ImU32 fill = passedNow > 0 ? RankColour(passedNow) : kFaint;
            if (x > track.left + 0.5f) {
                c.draw->AddRectFilledMultiColor(c.At(track.left, track.top), c.At(x, track.bottom), Fade(fill, 0.3f), fill, fill, Fade(fill, 0.3f));
            }
            for (std::size_t i = 0; i < 5; ++i) {
                const float mx = xOf(static_cast<double>(e.marks[i]));
                const bool hit = passedNow > static_cast<int>(i);
                const ImU32 mc = hit ? RankColour(static_cast<int>(i) + 1) : kFaint;
                c.Fill({mx - 1.0f, track.top - 3.0f, mx + 1.0f, track.bottom + 3.0f}, hit ? mc : Fade(kPaper, 0.3f));
                Big(c, kMarkName[i], {mx - 24.0f, track.top - 22.0f, mx + 24.0f, track.top - 4.0f}, 16.0f, mc, 0);
            }
            if (t >= p.cellsAt) c.Fill({x - 1.5f, track.top - 5.0f, x + 1.5f, track.bottom + 5.0f}, kPaper);
        }
        if (landed) {
            c.Line(e.note, {left, plate.top + 230.0f, right, plate.top + 250.0f}, 15.0f, kMuted);
            if (!e.note2.empty()) c.Block(e.note2, {left, plate.top + 252.0f, right, plate.bottom - 4.0f}, 13.0f, kFaint);
        }

        // The chips under it: where the run landed on its board (the Leaderboards Refined canvas's AfterRun), a new best,
        // the daily, the boards.
        float y = plate.bottom + 12.0f;
        if (!e.landing.title.empty() || !e.landing.pending.empty()) {
            const float k = EaseOut3(Progress(t, p.badges, 0.3f));
            const float h = e.landing.title.empty() ? 52.0f : std::min(area.bottom - y, 200.0f);
            DrawLanding(c, e.landing, {leftCol.left, y, leftCol.right, y + h}, k);
            y += h + 8.0f;
        }
        for (std::size_t i = 0; i < e.badges.size() && y + 52.0f <= area.bottom; ++i) {
            const float k = EaseOut3(Progress(t, p.badges + 0.15f * static_cast<float>(i), 0.3f));
            if (k <= 0.0f) break;
            const int chipStart = c.draw->VtxBuffer.Size;
            RunEndChip(c, e.badges[i], leftCol.left, y, 52.0f, leftCol.Width());
            MoveVertices(c, chipStart, -(1.0f - k) * 16.0f * c.scale, 0.0f, k);
            y += 60.0f;
        }
    }

    // WHAT YOU DID: the tiles, a number at a time.
    float y = rightCol.top;
    c.Line("WHAT YOU DID", {rightCol.left, y, rightCol.right, y + 18.0f}, 15.0f, kDust);
    y += 22.0f;
    {
        const float tileGap = 8.0f, h = 58.0f;
        const float w = (rightCol.Width() - tileGap * 2.0f) / 3.0f;
        for (std::size_t i = 0; i < e.tiles.size() && i < 6; ++i) {
            const auto& tile = e.tiles[i];
            const float t0 = p.tilesAt + kTileEvery * static_cast<float>(i);
            const float shown = Progress(t, t0, kTileSlide);
            if (shown <= 0.0f) continue;
            const float left = rightCol.left + static_cast<float>(i % 3) * (w + tileGap);
            const float top = y + static_cast<float>(i / 3) * (h + tileGap);
            const Rect r{left, top, left + w, top + h};
            const int tileStart = c.draw->VtxBuffer.Size;
            c.Slab(r, kRow, kChipSlant);
            c.SlabFrame(r, kRowLine, kChipSlant);
            c.Line(tile.label, {left + 14.0f, top + 4.0f, r.right - 10.0f, top + 20.0f}, 12.0f, kMuted);
            const Rect value{left + 14.0f, top + 22.0f, r.right - 10.0f, r.bottom - 4.0f};
            float vw = 0.0f;
            if (tile.number >= 0) {
                const float k = EaseOut3(Progress(t, t0, kTileCount));
                const auto n = static_cast<std::int64_t>(std::llround(static_cast<double>(tile.number) * static_cast<double>(k)));
                if (tile.naira) {
                    const std::string text = rm::NairaText(n);
                    vw = c.Width(text, 24.0f);
                    c.Line(text, value, 24.0f, kPaper);
                } else {
                    vw = Big(c, Points(n), value, 28.0f, kPaper, -1);
                }
            } else {
                vw = Big(c, tile.value, value, 28.0f, kPaper, -1);
            }
            if (!tile.after.empty()) c.Line(tile.after, {value.left + vw + 10.0f, value.top + 6.0f, value.right, value.bottom}, 13.0f, kMuted);
            MoveVertices(c, tileStart, 0.0f, (1.0f - EaseOut3(shown)) * 10.0f * c.scale, shown);
        }
        y += h * 2.0f + tileGap + 12.0f;
    }

    // EVERY ARENA: each cell lands with its letter (at most 36: the last ones).
    c.Line("EVERY ARENA", {rightCol.left, y, rightCol.right, y + 18.0f}, 15.0f, kDust);
    y += 22.0f;
    {
        const std::size_t total = e.arenas.size();
        const std::size_t first = total > 36 ? total - 36 : 0;
        const std::size_t n = total - first;
        const int rows = n <= 10 ? 1 : n <= 24 ? 2 : 3;
        const int cols = std::max(1, static_cast<int>((n + static_cast<std::size_t>(rows) - 1) / static_cast<std::size_t>(rows)));
        const float cellGap = 5.0f, band = 96.0f;
        const float cw = (rightCol.Width() - cellGap * static_cast<float>(cols - 1)) / static_cast<float>(cols);
        const float ch = (band - cellGap * static_cast<float>(rows - 1)) / static_cast<float>(rows);
        for (std::size_t j = 0; j < n; ++j) {
            const std::size_t i = first + j;
            const auto& a = e.arenas[i];
            const float k = Progress(t, p.cellsAt + p.cellStep * static_cast<float>(i), kCellPop);
            const float left = rightCol.left + static_cast<float>(j % static_cast<std::size_t>(cols)) * (cw + cellGap);
            const float top = y + static_cast<float>(j / static_cast<std::size_t>(cols)) * (ch + cellGap);
            const Rect r{left, top, left + cw, top + ch};
            const int cellStart = c.draw->VtxBuffer.Size;
            c.Fill(r, a.fell ? kRow : a.later ? Fade(kCell, 0.5f) : kCell);
            c.Frame(r, a.later ? Fade(kRowLine, 0.6f) : kRowLine);
            c.Fill({r.left, r.top, r.right, r.top + 3.0f}, a.boss || a.fell ? kGold : kRowLine);
            if (k <= 0.0f) {
                MoveVertices(c, cellStart, 0.0f, 0.0f, 0.35f);
                continue;  // the empty cell waits for its letter
            }
            const ImU32 lc = a.fell ? kGold : a.later ? kFaint : a.letter.empty() ? kFaint : FromArgb(a.argb, kMuted);
            const std::string letter = a.later ? std::string("-") : a.letter.empty() ? std::string("-") : a.letter;
            const int letterStart = c.draw->VtxBuffer.Size;
            if (rows == 1) {
                c.Centred(a.label, {r.left, r.top + 5.0f, r.right, r.top + 21.0f}, 13.0f, kMuted);
                Big(c, letter, {r.left, r.top + 22.0f, r.right, r.top + 60.0f}, letter.size() > 2 ? 22.0f : 36.0f, lc, 0);
                c.Centred(a.points, {r.left, r.top + 60.0f, r.right, r.top + 78.0f}, 15.0f, a.later ? kFaint : kPaper);
                c.Centred(a.name, {r.left + 2.0f, r.top + 78.0f, r.right - 2.0f, r.bottom - 2.0f}, 11.0f, kFaint);
            } else if (rows == 2) {
                c.Centred(a.label, {r.left, r.top + 4.0f, r.right, r.top + 17.0f}, 11.0f, kMuted);
                Big(c, letter, {r.left, r.top + 17.0f, r.right, r.bottom - 2.0f}, letter.size() > 2 ? 15.0f : 22.0f, lc, 0);
            } else {
                Big(c, letter, {r.left, r.top + 3.0f, r.right, r.bottom}, letter.size() > 2 ? 12.0f : 18.0f, lc, 0);
            }
            if (k < 1.0f) {
                ScaleVertices(c, letterStart, (r.left + r.right) * 0.5f, (r.top + r.bottom) * 0.5f, 1.0f + 0.3f * (1.0f - EaseOut3(k)));
                MoveVertices(c, letterStart, 0.0f, 0.0f, k);
            }
        }
        y += band + 12.0f;
    }

    // CREDITS: the sum, term by term, then its total.
    c.Line("CREDITS", {rightCol.left, y, rightCol.right, y + 18.0f}, 15.0f, kDust);
    y += 22.0f;
    {
        float x = rightCol.left;
        const Rect line{rightCol.left, y, rightCol.right, y + 34.0f};
        for (std::size_t i = 0; i < e.credits.size(); ++i) {
            const auto& term = e.credits[i];
            const float k = Progress(t, p.credits + kTermEvery * static_cast<float>(i), 0.25f);
            if (k <= 0.0f) break;
            const int termStart = c.draw->VtxBuffer.Size;
            if (i > 0 && !term.op.empty()) {
                x += Big(c, term.op, {x, line.top, line.right, line.bottom}, 22.0f, kFaint, -1) + 10.0f;
            }
            x += Big(c, term.value, {x, line.top, line.right, line.bottom}, 26.0f, kPaper, -1) + 7.0f;
            const float lw = c.Width(term.label, 12.0f);
            c.Line(term.label, {x, line.top + 9.0f, x + lw + 1.0f, line.bottom}, 12.0f, kMuted);
            x += lw + 14.0f;
            MoveVertices(c, termStart, 0.0f, 0.0f, k);
        }
        const float k = Progress(t, p.total, 0.3f);
        if (k > 0.0f && !e.creditsTotal.empty()) {
            const int totalStart = c.draw->VtxBuffer.Size;
            if (!e.credits.empty()) x += Big(c, "=", {x, line.top, line.right, line.bottom}, 22.0f, kFaint, -1) + 10.0f;
            const float w = Big(c, e.creditsTotal, {x, line.top, line.right, line.bottom}, 28.0f, kGold, -1);
            if (k < 1.0f) ScaleVertices(c, totalStart, x + w * 0.5f, (line.top + line.bottom) * 0.5f, 1.0f + 0.18f * std::sin(k * 3.14159f));
            x += w + 12.0f;
            if (!e.creditsNote.empty()) {
                if (x + c.Width(e.creditsNote, 13.0f) <= line.right) c.Line(e.creditsNote, {x, line.top + 10.0f, line.right, line.bottom}, 13.0f, kMuted);
                else c.Line(e.creditsNote, {rightCol.left, line.bottom, line.right, line.bottom + 16.0f}, 13.0f, kMuted);
            }
        }
        y = line.bottom + 22.0f;
    }

    // What the run opened, then how it ended.
    {
        float x = rightCol.left;
        float top = y;
        for (std::size_t i = 0; i < e.unlocks.size(); ++i) {
            const float k = EaseOut3(Progress(t, p.unlocks + 0.18f * static_cast<float>(i), 0.3f));
            if (k <= 0.0f) break;
            const auto& chip = e.unlocks[i];
            const float want = 16.0f + 18.0f + 12.0f + std::max(c.Width(chip.title, 15.0f), c.Width(chip.sub, 12.0f)) + 18.0f;
            if (x > rightCol.left && x + want > rightCol.right) {
                x = rightCol.left;
                top += 46.0f;
            }
            if (top + 40.0f > area.bottom - 30.0f) break;
            const int chipStart = c.draw->VtxBuffer.Size;
            x += RunEndChip(c, chip, x, top, 40.0f, rightCol.Width()) + 10.0f;
            MoveVertices(c, chipStart, -(1.0f - k) * 14.0f * c.scale, 0.0f, k);
        }
        if (landed && !e.ending.empty()) {
            const float k = Progress(t, p.unlocks, 0.4f);
            const int endStart = c.draw->VtxBuffer.Size;
            const Rect r{rightCol.left, area.bottom - 24.0f, rightCol.right, area.bottom};
            const bool icon = c.Icon(e.endingIcon, r.left, r.top + 2.0f, 20.0f, kMuted);
            c.Line(e.ending, {r.left + (icon ? 28.0f : 0.0f), r.top, r.right, r.bottom}, 15.0f, kMuted);
            MoveVertices(c, endStart, 0.0f, 0.0f, k);
        }
    }

    // The rank's landing shakes the screen a moment.
    const float shake = Progress(t, p.slam, 0.34f);
    if (shake > 0.0f && shake < 1.0f) MoveVertices(c, start, std::sin(shake * 3.14159f * 6.0f) * 4.0f * (1.0f - shake) * c.scale, 0.0f, 1.0f);
}

ClearClock g_runEndClock[2];

}  // namespace

bool AnimationPlaying(int seat, std::uint32_t id) {
    const int s = seat == 1 ? 1 : 0;
    return id != 0 && g_playing[s].load() == id && SteadyMs() - g_playingAt[s].load() < 300;
}

std::uint32_t PlayingNow(int seat) {
    const int s = seat == 1 ? 1 : 0;
    const std::uint32_t id = g_playing[s].load();
    return AnimationPlaying(s, id) ? id : 0u;
}

void EndAnimation(int seat, std::uint32_t id) { g_endId[seat == 1 ? 1 : 0].store(id); }

// When this seat's roulette started (a new id starts it again; a refresh of the screen does not).
struct RouletteClock {
    std::uint32_t id = 0;
    double at = 0.0;
};
RouletteClock g_roulette[2];

// How long the roulette plays before the loot shows (the spin, or S+'s boxes dropping in).
// A crate's OPEN 5: each lane lands this much after the one above it.
constexpr float kLaneStagger = 0.35f;

float RouletteSeconds(const nativemenu::Roulette& r) {
    if (!r.reel.empty()) return kReelSeconds + kReelSettle + kLaneStagger * static_cast<float>(r.Lanes() - 1);  // B: the reel of loot
    return r.stops.empty() ? kDropEvery * static_cast<float>(std::max<std::size_t>(1, r.won.size())) + kDropSeconds : kSpinSeconds;
}

// One box: its tier's slab, a crate with its band, the tier's name under it. `won`: framed in gold and full; `dim`: one it
// did not stop on.
void DrawBoxTile(const Canvas& c, Rect t, std::uint32_t argb, const std::string& name, bool won, bool dim, float nameSize,
                 const nativemenu::Roulette::CrateArt* art = nullptr) {
    const ImU32 tier = FromArgb(argb, kMuted);
    const float a = dim ? 0.32f : 1.0f;
    c.Slab(t, Fade(tier, won ? 0.55f : 0.22f * a), kTileSlant);
    c.SlabFrame(t, won ? kGold : Fade(tier, 0.9f * a), kTileSlant, won ? 3.0f : 1.5f);
    const float w = t.Width(), h = t.Height() - nameSize - 6.0f;
    // The closed case fills 66% of its PNG vertically, the open one 93%. Leave room above the caption.
    const float size = std::min(w, h / (won ? 0.96f : 0.70f));
    if (!art || size <= 0.0f || !c.Icon(art->Icon(won), t.left + (w - size) * 0.5f, t.top + (h - size) * 0.5f, size,
                                       IM_COL32(255, 255, 255, 255))) {
        const float bw = w * 0.5f, bh = h * 0.42f;
        const float bx = (t.left + t.right - bw) * 0.5f, by = t.top + (h - bh) * 0.5f + h * 0.06f;
        const ImU32 crate = Fade(won ? kPaper : tier, a);
        c.Fill({bx, by, bx + bw, by + bh}, Fade(kCell, 0.9f * a));
        c.Frame({bx, by, bx + bw, by + bh}, crate, 2.0f);
        c.Fill({bx - bw * 0.08f, by - bh * 0.2f, bx + bw * 1.08f, by + bh * 0.05f}, crate);  // its lid
        c.Fill({(t.left + t.right) * 0.5f - bw * 0.09f, by - bh * 0.2f, (t.left + t.right) * 0.5f + bw * 0.09f, by + bh}, Fade(kGold, a));
    }
    c.Centred(name, {t.left + 4.0f, t.bottom - nameSize - 6.0f, t.right - 4.0f, t.bottom - 4.0f}, nameSize, won ? kGold : Fade(tier, a));
}

void DrawRoulette(const Canvas& c, Rect band, const View& v, double now, double startedAt) {
    const nativemenu::Roulette& r = v.roulette;
    const float t = static_cast<float>(std::max(0.0, now - startedAt));
    c.Slab(band, kBox, kRowSlant);
    c.SlabFrame(band, kRowLine, kRowSlant);
    // The stage's rank on the left.
    const float rankW = std::min(150.0f, band.Width() * 0.15f);
    const float small = v.compact ? 13.0f : 16.0f;
    const Rect rank{band.left + kRowSlant + 6.0f, band.top + 8.0f, band.left + rankW, band.bottom - 8.0f};
    const float nameSize = v.compact ? 11.0f : 14.0f;
    if (!r.crate.empty()) {
        // A Credits crate (crate_menus.h Wheel): its tile where the rank is, a lane a crate opened, each landing a beat after the one
        // above; the tile lights once the last has landed.
        const int lanes = r.Lanes();
        const float last = kReelSeconds + kLaneStagger * static_cast<float>(lanes - 1);
        const float tileH = std::min(rank.Height(), rank.Width() * 1.15f);
        DrawBoxTile(c, {rank.left, (rank.top + rank.bottom - tileH) * 0.5f, rank.right - 6.0f, (rank.top + rank.bottom + tileH) * 0.5f},
                    r.crateArgb != 0 ? r.crateArgb : 0xFFE8C060u, r.crate, t >= last, false, small * 0.8f, &r.crateArt);
        const Rect all{rank.right + 10.0f, band.top + 8.0f, band.right - kRowSlant - 6.0f, band.bottom - 8.0f};
        const float gapY = v.compact ? 3.0f : 6.0f;
        const float laneH = (all.Height() - gapY * static_cast<float>(lanes - 1)) / static_cast<float>(lanes);
        const float laneName = lanes > 1 ? nameSize * 0.8f : nameSize;
        c.draw->PushClipRect(c.At(all.left, all.top - 2.0f), c.At(all.right, all.bottom + 2.0f), true);
        for (int i = 0; i < lanes; ++i) {
            const float top = all.top + static_cast<float>(i) * (laneH + gapY);
            const auto& cards = i == 0 ? r.reel : r.moreReels[static_cast<std::size_t>(i - 1)];
            const int stop = i == 0 ? r.reelStop : r.moreStops[static_cast<std::size_t>(i - 1)];
            DrawLootReel(c, {all.left, top, all.right, top + laneH}, cards, stop, r.id + static_cast<std::uint32_t>(i) * 0x9E37u,
                         t - kLaneStagger * static_cast<float>(i), laneName);
        }
        c.draw->PopClipRect();
        return;
    }
    c.Line("RANK", {rank.left, rank.top, rank.right, rank.top + small + 2.0f}, small, kMuted);
    const bool reel = !r.reel.empty();
    const float slots = reel ? (v.compact ? 8.0f : 14.0f) : 0.0f;
    c.Title(r.rank.empty() ? "-" : r.rank, {rank.left, rank.top + small + 4.0f, rank.right, rank.bottom - slots}, (rank.Height() - slots) * 0.55f,
            kGold);
    const Rect strip{rank.right + 10.0f, band.top + 8.0f, band.right - kRowSlant - 6.0f, band.bottom - 8.0f};
    const float tileH = strip.Height(), tileW = std::max(40.0f, tileH * 0.9f), gap = v.compact ? 6.0f : 10.0f, pitch = tileW + gap;
    const float mid = (strip.left + strip.right) * 0.5f;
    if (reel) {
        // B, the reel of loot: the roulette's slots under the rank, the loot going by onto the boxes' best reward.
        DrawSlots(c, {rank.left, rank.bottom - slots, rank.right - 6.0f, rank.bottom}, r, t >= kReelSeconds);
        c.draw->PushClipRect(c.At(strip.left, strip.top - 2.0f), c.At(strip.right, strip.bottom + 2.0f), true);
        DrawLootReel(c, strip, r.reel, r.reelStop, r.id, t, nameSize);
        c.draw->PopClipRect();
        return;
    }
    c.draw->PushClipRect(c.At(strip.left, strip.top - 2.0f), c.At(strip.right, strip.bottom + 2.0f), true);
    if (!r.stops.empty() && !r.slots.empty()) {
        // The spin: the wheel's slots go by, slowing onto the one it stops on, which ends under the marker.
        const int n = static_cast<int>(r.slots.size());
        constexpr int kLoops = 5;
        const int stopAt = kLoops * n + std::clamp(r.stops.back(), 0, n - 1);
        const float k = std::clamp(t / kSpinSeconds, 0.0f, 1.0f);
        const float eased = 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k);
        const float offset = static_cast<float>(stopAt) * pitch * eased;
        const int first = std::max(0, static_cast<int>((offset - (mid - strip.left)) / pitch) - 1);
        const int last = std::min(stopAt + n, static_cast<int>((offset + (strip.right - mid)) / pitch) + 2);
        for (int i = first; i <= last; ++i) {
            const int slot = i % n;
            const float x = mid - tileW * 0.5f + static_cast<float>(i) * pitch - offset;
            const bool won = k >= 1.0f && i == stopAt;
            DrawBoxTile(c, {x, strip.top, x + tileW, strip.bottom}, r.slots[static_cast<std::size_t>(slot)],
                        slot < static_cast<int>(r.names.size()) ? r.names[static_cast<std::size_t>(slot)] : std::string(), won,
                        k >= 1.0f && !won, nameSize);
        }
        // The marker over the middle.
        c.draw->AddTriangleFilled(c.At(mid - 9.0f, strip.top - 2.0f), c.At(mid + 9.0f, strip.top - 2.0f), c.At(mid, strip.top + 10.0f), kGold);
        c.draw->AddTriangleFilled(c.At(mid - 9.0f, strip.bottom + 2.0f), c.At(mid + 9.0f, strip.bottom + 2.0f), c.At(mid, strip.bottom - 10.0f), kGold);
    } else {
        // S+: the boxes come without a spin, one after another.
        const int n = static_cast<int>(r.won.size());
        const float total = static_cast<float>(n) * tileW + static_cast<float>(std::max(0, n - 1)) * gap;
        for (int i = 0; i < n; ++i) {
            const float k = std::clamp((t - kDropEvery * static_cast<float>(i)) / kDropSeconds, 0.0f, 1.0f);
            if (k <= 0.0f) continue;
            const float pop = EaseOutBack(k);
            const float cx = mid - total * 0.5f + static_cast<float>(i) * pitch + tileW * 0.5f;
            const float w = tileW * pop, h = strip.Height() * pop;
            const float cy = (strip.top + strip.bottom) * 0.5f;
            DrawBoxTile(c, {cx - w * 0.5f, cy - h * 0.5f, cx + w * 0.5f, cy + h * 0.5f}, r.won[static_cast<std::size_t>(i)],
                        i < static_cast<int>(r.wonNames.size()) ? r.wonNames[static_cast<std::size_t>(i)] : std::string(), k >= 1.0f, false,
                        nameSize * std::max(0.5f, pop));
        }
    }
    c.draw->PopClipRect();
}

// ---- a stop choice's reveal (nativemenu::StopReveal; the user, 2026-12-02: "refine the "?" with some nice animations") ----
// Over the screen that follows the choice: the card rises, a gamble's strip (its chance green, the rest red) has its needle
// swing and settle where the roll fell, LUCKY or NO LUCK lands, then what came of it; a sure choice shows its outcome at
// once. A press ends it.
ClearClock g_revealClock[2];

float RevealSeconds(const nativemenu::StopReveal& r) { return r.chance < 0.999f ? 4.2f : 2.8f; }

void DrawStopReveal(const Canvas& c, const Layout& layout, const nativemenu::StopReveal& r, float t, float total) {
    const bool gamble = r.chance < 0.999f;
    const float in = EaseOut3(Progress(t, 0.0f, 0.3f));
    const float out = std::clamp((total - t) / 0.35f, 0.0f, 1.0f);
    const float a = std::min(in, out);
    c.Fill(layout.panel, IM_COL32(0, 0, 0, static_cast<int>(150 * a)));
    const float w = 560.0f, h = gamble ? 230.0f : 170.0f;
    const float cx = (layout.panel.left + layout.panel.right) * 0.5f, cy = (layout.panel.top + layout.panel.bottom) * 0.5f;
    const Rect card{cx - w * 0.5f, cy - h * 0.5f + (1.0f - in) * 24.0f, cx + w * 0.5f, cy + h * 0.5f + (1.0f - in) * 24.0f};
    const int start = c.draw->VtxBuffer.Size;
    c.Slab(card, kPanel, kRowSlant);
    c.SlabFrame(card, kRule, kRowSlant);
    c.Stripes({card.left + kRowSlant, card.top, card.right, card.top + 7.0f}, Fade(kGold, 0.85f));
    const float pad = 22.0f;
    c.Line(r.label, {card.left + pad, card.top + 16.0f, card.right - pad, card.top + 16.0f + layout.rowSize}, layout.rowSize, kGold);
    float y = card.top + 24.0f + layout.rowSize;
    float stampAt = 0.35f, textAt = 0.5f;
    if (gamble) {
        // The strip and its needle: it swings, slowing, and settles on the roll's side (a spot on it from the reveal's id).
        const Rect strip{card.left + pad, y + 8.0f, card.right - pad, y + 26.0f};
        const float split = strip.left + strip.Width() * r.chance;
        c.Fill({strip.left, strip.top, split, strip.bottom}, Fade(kGreen, 0.85f));
        c.Fill({split, strip.top, strip.right, strip.bottom}, Fade(IM_COL32(226, 65, 44, 255), 0.85f));
        const float spot = 0.25f + 0.5f * static_cast<float>((r.id >> 8) % 1000u) / 1000.0f;
        const float target = r.won ? r.chance * spot : r.chance + (1.0f - r.chance) * spot;
        const float k = Progress(t, 0.35f, 1.6f);
        const float swing = (1.0f - EaseOut3(k)) * std::sin(k * 3.14159f * 3.5f) * 0.5f;
        const float u = std::clamp(target + swing, 0.0f, 1.0f);
        const float nx = strip.left + strip.Width() * u;
        c.Fill({nx - 2.0f, strip.top - 7.0f, nx + 2.0f, strip.bottom + 7.0f}, kPaper);
        c.draw->AddTriangleFilled(c.At(nx - 7.0f, strip.top - 13.0f), c.At(nx + 7.0f, strip.top - 13.0f), c.At(nx, strip.top - 6.0f), kPaper);
        y = strip.bottom + 14.0f;
        stampAt = 2.0f;
        textAt = 2.3f;
    }
    // LUCKY or NO LUCK (a gamble), or DONE: it lands with a little overshoot.
    if (t >= stampAt) {
        const char* stamp = !gamble ? "DONE" : r.won ? "LUCKY" : "NO LUCK";
        const ImU32 colour = !gamble || r.won ? kGreen : IM_COL32(242, 140, 110, 255);
        const float size = layout.titleSize * 1.1f;
        const int stampStart = c.draw->VtxBuffer.Size;
        c.Centred(stamp, {card.left, y, card.right, y + size + 4.0f}, size, colour);
        const float k = Progress(t, stampAt, 0.3f);
        const float pop = 1.0f + 0.6f * (1.0f - EaseOutBack(k));
        TransformVertices(c.draw, stampStart, c.At(cx, y + size * 0.5f), pop, pop, 0.0f, 0.0f, 0.0f, std::clamp(k * 2.0f, 0.0f, 1.0f));
        y += size + 10.0f;
    }
    if (t >= textAt && !r.text.empty()) {
        const float k = Progress(t, textAt, 0.4f);
        const int textStart = c.draw->VtxBuffer.Size;
        c.Block(r.text, {card.left + pad, y, card.right - pad, card.bottom - 10.0f}, layout.helpSize, kPaper);
        MoveVertices(c, textStart, 0.0f, (1.0f - EaseOut3(k)) * 8.0f * c.scale, k);
    }
    MoveVertices(c, start, 0.0f, 0.0f, a);
}

// A stop choice's reveal over `v` when it has one; a press ends it. `hold`: it stays once played (the fight's loading card,
// where no press reaches it and nothing follows it on the card; the card itself goes once the fight's match is in).
void DrawStopRevealOver(const Canvas& c, const Layout& layout, const View& v, int seat, double now, bool hold) {
    if (v.stopReveal.id == 0 || v.compact) return;
    ClearClock& clock = g_revealClock[seat == 1 ? 1 : 0];
    if (clock.id != v.stopReveal.id) clock = {v.stopReveal.id, now};
    const float total = RevealSeconds(v.stopReveal);
    if (!hold && EndRequested(seat, v.stopReveal.id)) clock.at = std::min(clock.at, now - static_cast<double>(total) - 1.0);
    const float t = static_cast<float>(now - clock.at);
    if (hold) {
        DrawStopReveal(c, layout, v.stopReveal, t, std::max(total, t + 1.0f));  // played, it rests at its end
    } else if (t < total) {
        MarkPlaying(seat, v.stopReveal.id);
        DrawStopReveal(c, layout, v.stopReveal, t, total);
    }
}

// ---- RANDOM's reveal (nativemenu::RandomDraw; the Random Character and Skin workshop, 2026-12-22, "reel") ----
// The panel's body: each lane's faces roll by right to left, slowing, and rest on the drawn one under the gold frame; it pops,
// then the name, the outfit with its build and the build's line land under it. kRandomReelSeconds in all; A ends it at once.
ClearClock g_randomClock[2];

void DrawRandomLane(const Canvas& c, const Layout& layout, const nativemenu::RandomDraw::Lane& lane, Rect area, float t, bool two) {
    constexpr float kRoll = 1.6f;  // the reel's roll; the words land after it
    const float tile = std::min(two ? area.Height() * 0.56f : area.Height() * 0.5f, 210.0f);
    const float pitch = tile + 14.0f;
    const float cx = (area.left + area.right) * 0.5f;
    const float top = area.top + (two ? 6.0f : area.Height() * 0.1f);
    const Rect strip{area.left, top - 6.0f, area.right, top + tile + 6.0f};
    const int n = static_cast<int>(lane.faces.size());
    // Where the reel is, in faces: it rolls from the first to the last, slowing as it comes (an ease out of the fourth power).
    const float k = Progress(t, 0.0f, kRoll);
    const float ease = 1.0f - (1.0f - k) * (1.0f - k) * (1.0f - k) * (1.0f - k);
    const float at = n > 1 ? static_cast<float>(n - 1) * ease : 0.0f;
    c.Fill(strip, IM_COL32(0, 0, 0, 90));
    c.draw->PushClipRect(c.At(strip.left, strip.top), c.At(strip.right, strip.bottom), true);
    // The reel goes on past the drawn one (its first faces again), so the strip right of the frame is never empty.
    const int past = n > 1 ? std::min(n - 1, 4) : 0;
    for (int i = 0; i < n + past; ++i) {
        const float x = cx + (static_cast<float>(i) - at) * pitch;
        if (x + tile * 0.5f < strip.left || x - tile * 0.5f > strip.right) continue;
        const bool last = i == n - 1;
        int face = last && lane.portrait >= 0 ? lane.portrait : lane.faces[static_cast<std::size_t>(i < n ? i : i - n)];
        if (i >= n && face == lane.faces.back()) face = lane.faces[static_cast<std::size_t>((i - n + 1) % (n - 1))];  // not the drawn one beside itself
        const float off = std::min(1.0f, std::fabs(x - cx) / (pitch * 2.5f));  // the ones away from the frame dim
        const Rect r{x - tile * 0.5f, top, x + tile * 0.5f, top + tile};
        c.Fill(r, kCell);
        const int v = static_cast<int>(255.0f - 150.0f * off);
        if (!DrawBust(c, face, {r.left + 2.0f, r.top + 2.0f, r.right - 2.0f, r.bottom - 2.0f}, IM_COL32(v, v, v, 255)))
            c.Centred("?", r, tile * 0.4f, kRule);
        c.Frame(r, kRowLine);
    }
    c.draw->PopClipRect();
    // The frame the reel rests in; it pops once the reel has stopped.
    const float rest = Progress(t, kRoll, 0.3f);
    const float grow = rest > 0.0f ? 1.0f + 0.07f * std::sin(rest * 3.14159f) : 1.0f;
    const float half = tile * 0.5f * grow + 4.0f;
    const Rect frame{cx - half, top + tile * 0.5f - half, cx + half, top + tile * 0.5f + half};
    if (rest > 0.0f && n > 0) {
        // Stopped: the drawn one again over the strip, larger for the pop.
        const Rect r{frame.left + 4.0f, frame.top + 4.0f, frame.right - 4.0f, frame.bottom - 4.0f};
        c.Fill(r, kCell);
        DrawBust(c, lane.portrait >= 0 ? lane.portrait : lane.faces.back(), r);
    }
    c.draw->AddRect(c.At(frame.left, frame.top), c.At(frame.right, frame.bottom), kGold, 0.0f, 0, 3.0f * c.scale);
    c.draw->AddTriangleFilled(c.At(cx - 10.0f, frame.top - 12.0f), c.At(cx + 10.0f, frame.top - 12.0f), c.At(cx, frame.top - 2.0f), kGold);
    if (!lane.who.empty()) {
        const float size = layout.detailSize;
        const float w = c.Width(lane.who, size) + 24.0f;
        const Rect chip{area.left + 6.0f, strip.top + 8.0f, area.left + 6.0f + w, strip.top + 8.0f + size + 10.0f};
        c.Slab(chip, kInk, kChipSlant);
        c.SlabFrame(chip, kGold, kChipSlant);
        c.Centred(lane.who, chip, size, kGold);
    }
    // The words: the name, then the outfit and its build, then the line.
    float y = frame.bottom + (two ? 8.0f : 18.0f);
    const float nameSize = two ? layout.titleSize : layout.titleSize * 1.25f;
    if (t >= kRoll + 0.05f && !lane.name.empty()) {
        const float kk = Progress(t, kRoll + 0.05f, 0.3f);
        const int start = c.draw->VtxBuffer.Size;
        ImFont* font = c.Display(nameSize);
        const float w = std::min(font->CalcTextSizeA(nameSize, FLT_MAX, 0, lane.name.c_str()).x, area.Width());
        c.Title(lane.name, {cx - w * 0.5f, y, cx + w * 0.5f + 1.0f, y + nameSize + 4.0f}, nameSize, kPaper);
        const float pop = 1.0f + 0.35f * (1.0f - EaseOutBack(kk));
        TransformVertices(c.draw, start, c.At(cx, y + nameSize * 0.5f), pop, pop, 0.0f, 0.0f, 0.0f, std::clamp(kk * 2.0f, 0.0f, 1.0f));
    }
    y += nameSize + 8.0f;
    const std::string outfit = lane.outfit.empty() ? lane.build : lane.build.empty() ? lane.outfit : lane.outfit + "   " + lane.build;
    if (t >= kRoll + 0.3f && !outfit.empty()) {
        const float kk = Progress(t, kRoll + 0.3f, 0.3f);
        const int start = c.draw->VtxBuffer.Size;
        c.Centred(outfit, {area.left, y, area.right, y + layout.rowSize + 4.0f}, layout.rowSize, kGold);
        MoveVertices(c, start, 0.0f, (1.0f - EaseOut3(kk)) * 8.0f * c.scale, kk);
    }
    y += layout.rowSize + 8.0f;
    if (t >= kRoll + 0.5f && !lane.line.empty() && !two) {
        const float kk = Progress(t, kRoll + 0.5f, 0.4f);
        const int start = c.draw->VtxBuffer.Size;
        c.CentredLines(lane.line, {area.left + 90.0f, y, area.right - 90.0f, y + layout.helpSize * 2.6f}, layout.helpSize, kDust, 2);
        MoveVertices(c, start, 0.0f, (1.0f - EaseOut3(kk)) * 8.0f * c.scale, kk);
    }
}

void DrawRandomDraw(const Canvas& c, const Layout& layout, const nativemenu::RandomDraw& r, float t) {
    const Rect body{layout.header.left, layout.header.bottom + 18.0f, layout.header.right, layout.footer.top - 8.0f};
    const int lanes = static_cast<int>(r.lanes.size());
    if (lanes == 0) return;
    const float h = body.Height() / static_cast<float>(lanes);
    for (int i = 0; i < lanes; ++i) {
        const Rect area{body.left, body.top + h * static_cast<float>(i), body.right, body.top + h * static_cast<float>(i + 1) - (lanes > 1 ? 6.0f : 0.0f)};
        DrawRandomLane(c, layout, r.lanes[static_cast<std::size_t>(i)], area, t, lanes > 1);
    }
}

// ---- a refine's reveal (nativemenu::RefineReveal; the user's Shop Upgrade workshop, 2026-12-07: "refinement, when open should
// have a small animation revealing the affix", their pick "Card") ----
// Over the screen after a refine is bought or picked: the card rises with the gun, REFINED and its name; its rarity chip turns
// over from the old tier to the new one and the gun's frame takes the new colour; its bonuses tick to their new numbers; then
// each gain lands with a pop, its element's evolution after them. About 2.5 s; a press skips to the end, the next closes it
// (or shows the next card).
struct CardClock {
    std::uint32_t id = 0;
    std::size_t card = 0;
    double at = 0.0;
    bool closed = false;
};
CardClock g_cardClock[2];

constexpr float kCardTurnAt = 0.45f, kCardTurn = 0.35f;  // the rarity chip turns over
constexpr float kCardGrowAt = 0.85f, kCardGrow = 0.6f;   // the bonuses tick
constexpr float kCardGainAt = 1.55f, kCardGainEvery = 0.3f, kCardPop = 0.32f;

float CardSeconds(const nativemenu::RefineCard& card) {
    float end = kCardGainAt + kCardGainEvery * static_cast<float>(card.gains.size());
    if (!card.element.empty()) end += 0.35f;
    return std::max(end, kCardGrowAt + kCardGrow) + 0.25f;
}

void DrawRefineCard(const Canvas& c, const Layout& layout, const View& v, const nativemenu::RefineCard& card, float t, float total,
                    std::size_t index, std::size_t count) {
    const float k = v.compact ? 0.62f : 1.0f;
    const float in = EaseOut3(Progress(t, 0.0f, 0.3f));
    c.Fill(layout.panel, IM_COL32(0, 0, 0, static_cast<int>(150 * in)));
    const float pad = 24.0f * k, pic = 118.0f * k, rowH = std::max(layout.helpSize * 1.25f, 30.0f * k);
    const float valueSize = layout.helpSize, labelSize = layout.helpSize * 0.82f;
    const float gainSize = layout.helpSize;
    const float w = std::min(640.0f * k + 40.0f * (1.0f - k), layout.panel.Width() - 40.0f);
    // The gains wrap at the card's width (a legendary effect is a sentence).
    float gainsH = 0.0f;
    for (const auto& g : card.gains) gainsH += std::max(rowH, c.WrappedHeight(g.now, gainSize, w - pad * 2.0f - 70.0f * k) + 8.0f * k);
    const float elementH = card.element.empty() ? 0.0f : c.WrappedHeight(card.element, labelSize, w - pad * 2.0f) + 8.0f * k;
    const float footH = layout.detailSize + 14.0f * k;
    const float h = std::min(pad + pic + 16.0f * k + rowH * static_cast<float>(card.grow.size()) + 6.0f * k + gainsH + elementH + footH + pad * 0.6f,
                             layout.panel.Height() - 16.0f);
    const float cx = (layout.panel.left + layout.panel.right) * 0.5f, cy = (layout.panel.top + layout.panel.bottom) * 0.5f;
    const float lift = (1.0f - in) * 26.0f * k;
    const Rect box{cx - w * 0.5f, cy - h * 0.5f + lift, cx + w * 0.5f, cy + h * 0.5f + lift};
    const int start = c.draw->VtxBuffer.Size;
    c.Slab(box, kPanel, kRowSlant);
    c.SlabFrame(box, kRule, kRowSlant);
    c.Stripes({box.left + kRowSlant, box.top, box.right, box.top + 7.0f * k}, Fade(kGold, 0.85f));
    c.draw->PushClipRect(c.At(box.left, box.top), c.At(box.right, box.bottom), true);

    // The chip turns over: its width shrinks to nothing and opens on the new tier.
    const float turn = Progress(t, kCardTurnAt, kCardTurn);
    const bool turned = turn >= 0.5f;
    const ImU32 fromColour = FromArgb(card.fromArgb, kMuted), toColour = FromArgb(card.toArgb, kGold);
    const ImU32 tier = turned ? toColour : fromColour;
    // The gun's picture, framed in its tier's colour, with the refine's star.
    const Rect frame{box.left + pad, box.top + pad, box.left + pad + pic, box.top + pad + pic};
    c.Fill(frame, kCell);
    c.Frame(frame, turned ? Mix(fromColour, toColour, std::min(1.0f, (turn - 0.5f) * 2.0f)) : fromColour, turned ? 2.0f : 1.0f);
    c.ItemPicture(card.gameItem, card.namedGun, frame.left + 3.0f, frame.top + 3.0f, pic - 6.0f);
    const float star = std::clamp(pic * 0.3f, 14.0f, 34.0f);
    c.Icon("star", frame.right - star * 0.85f, frame.top - star * 0.1f, star, IM_COL32(255, 255, 255, 255));
    // REFINED, the gun's name, the chip.
    const float textLeft = frame.right + 22.0f * k;
    float y = frame.top + 2.0f;
    c.Line(count > 1 ? "REFINED   " + std::to_string(index + 1) + " OF " + std::to_string(count) : std::string("REFINED"),
           {textLeft, y, box.right - pad, y + layout.detailSize * 0.8f}, layout.detailSize * 0.72f, kGold);
    y += layout.detailSize * 0.8f + 4.0f * k;
    const float nameSize = layout.titleSize * (v.compact ? 0.9f : 1.05f);
    c.Title(card.gun, {textLeft, y, box.right - pad, y + nameSize}, nameSize, kPaper);
    y += nameSize + 10.0f * k;
    {
        const std::string& word = turned ? card.to : card.from;
        const float size = layout.detailSize * 0.82f;
        const int chipStart = c.draw->VtxBuffer.Size;
        const float cw = Chip(c, word, textLeft, y, size, tier);
        const float squash = turn > 0.0f && turn < 1.0f ? std::fabs(std::cos(turn * 3.14159f)) : 1.0f;
        TransformVertices(c.draw, chipStart, c.At(textLeft + cw * 0.5f, y + (size + 8.0f) * 0.5f), std::max(squash, 0.04f), 1.0f, 0.0f, 0.0f, 0.0f, 1.0f);
        // Where it came from, small, once it has turned.
        if (turned && !card.from.empty()) {
            const float a = std::min(1.0f, (turn - 0.5f) * 2.0f);
            c.Line("FROM " + card.from, {textLeft + cw + 12.0f, y, box.right - pad, y + size + 8.0f}, size * 0.8f, Fade(kMuted, a));
        }
    }

    // Its bonuses, ticking to their new numbers.
    y = frame.bottom + 16.0f * k;
    const float grow = EaseOut3(Progress(t, kCardGrowAt, kCardGrow));
    for (const nativemenu::StatRow& r : card.grow) {
        const Rect row{box.left + pad, y, box.right - pad, y + rowH};
        const std::string shown = LerpStat(r.now, r.after, grow);
        const ImU32 colour = grow <= 0.0f ? kPaper : grow < 1.0f ? Mix(kGreen, kPaper, 0.5f * std::sin(grow * 3.14159f)) : kGreen;
        const float vw = std::max(c.Width(shown, valueSize), c.Width(r.after, valueSize)) + 1.0f;
        c.Line(shown, {row.right - vw, row.top, row.right, row.bottom}, valueSize, colour, true);
        c.Line(r.label, {row.left, row.top, row.right - vw - 10.0f, row.bottom}, labelSize, kMuted);
        c.Fill({row.left, row.bottom - 1.0f, row.right, row.bottom}, Fade(kRowLine, 0.6f));
        y = row.bottom;
    }
    y += 6.0f * k;
    // What it gained: each lands with a pop.
    for (std::size_t i = 0; i < card.gains.size(); ++i) {
        const nativemenu::StatRow& g = card.gains[i];
        const float at = kCardGainAt + kCardGainEvery * static_cast<float>(i);
        const float textW = w - pad * 2.0f - 70.0f * k;
        const float gh = std::max(rowH, c.WrappedHeight(g.now, gainSize, textW) + 8.0f * k);
        if (t >= at) {
            const float pop = Progress(t, at, kCardPop);
            const int gainStart = c.draw->VtxBuffer.Size;
            const float tagH = std::min(rowH - 6.0f * k, layout.detailSize * 0.9f);
            const float tw = Tag(c, g.label == "NEW EFFECT" ? "EFFECT" : "NEW", box.left + pad, y + (rowH - tagH) * 0.5f, tagH, toColour, kInk);
            c.Block(g.now, {box.left + pad + std::max(tw, 58.0f * k) + 12.0f * k, y + 4.0f * k, box.right - pad, y + gh}, gainSize, toColour);
            const float s = 1.0f + 0.45f * (1.0f - EaseOutBack(pop));
            TransformVertices(c.draw, gainStart, c.At(box.left + pad + 30.0f * k, y + gh * 0.5f), s, s, 0.0f, 0.0f, 0.0f, std::clamp(pop * 2.5f, 0.0f, 1.0f));
        }
        y += gh;
    }
    // Its element's evolution (Legendary), after the gains.
    if (!card.element.empty()) {
        const float at = kCardGainAt + kCardGainEvery * static_cast<float>(card.gains.size());
        if (t >= at) {
            const float a = EaseOut3(Progress(t, at, 0.35f));
            const int elementStart = c.draw->VtxBuffer.Size;
            c.Block(card.element, {box.left + pad, y + 4.0f * k, box.right - pad, y + elementH}, labelSize, kPaper);
            MoveVertices(c, elementStart, 0.0f, (1.0f - a) * 8.0f * c.scale, a);
        }
        y += elementH;
    }
    c.draw->PopClipRect();
    // The press: skip while it plays, then the next step.
    std::vector<Prompt> row;
    AddPrompt(row, v, "A", t < total ? std::string("Skip") : card.next.empty() ? std::string("Continue") : card.next);
    c.Prompts(row, {box.left + pad, box.bottom - footH - pad * 0.3f, box.right - pad - kRowSlant, box.bottom - pad * 0.3f},
              layout.detailSize * 0.8f, kMuted);
    MoveVertices(c, start, 0.0f, 0.0f, in);
}

// The card's clock on this seat: a new reveal starts at its first card; a press skips to the card's end, the next one goes to
// the next card or closes it.
void DrawRefineReveal(const Canvas& c, const Layout& layout, const View& v, int seat, double now) {
    const nativemenu::RefineReveal& r = v.refineReveal;
    if (r.id == 0 || r.cards.empty()) return;
    CardClock& clock = g_cardClock[seat == 1 ? 1 : 0];
    if (clock.id != r.id) clock = {r.id, 0, now, false};
    if (clock.closed) return;
    clock.card = std::min(clock.card, r.cards.size() - 1);
    float total = CardSeconds(r.cards[clock.card]);
    if (EndRequested(seat, r.id)) {
        if (now - clock.at < static_cast<double>(total)) {
            clock.at = now - static_cast<double>(total);
        } else if (clock.card + 1 < r.cards.size()) {
            ++clock.card;
            clock.at = now;
            total = CardSeconds(r.cards[clock.card]);
        } else {
            clock.closed = true;
            return;
        }
    }
    MarkPlaying(seat, r.id);
    DrawRefineCard(c, layout, v, r.cards[clock.card], static_cast<float>(now - clock.at), total, clock.card, r.cards.size());
}

void DrawCornerTag(const CornerTag& tag) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f) return;
    // The whole screen's width in canvas units (wider than 1280 on a wide screen): the tag hugs the real corner.
    const float ox = (display.x - 1280.0f * k) * 0.5f, oy = (display.y - 720.0f * k) * 0.5f;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, ox, oy};
    const float right = 1280.0f + ox / k - 14.0f, top = -oy / k + 12.0f;
    const int step = std::clamp(MenuTextSize(), 0, 2);
    const float titleSize = 20.0f + step * 3.0f, lineSize = 14.0f + step * 2.0f;
    float y = top;
    if (!tag.title.empty()) {
        const float w = std::max(c.Width(tag.title, titleSize) * 1.05f, tag.line.empty() ? 0.0f : c.Width(tag.line, lineSize)) + 40.0f;
        const float h = titleSize + 14.0f + (tag.line.empty() ? 0.0f : lineSize + 2.0f);
        const Rect box{right - w, y, right, y + h};
        c.Slab(box, kPanel, kChipSlant);
        c.SlabFrame(box, kRule, kChipSlant);
        c.Fill({box.left + kChipSlant, box.top, box.right, box.top + 3.0f}, kGold);
        c.Title(tag.title, {box.left + kChipSlant + 10.0f, box.top + 6.0f, box.right - 10.0f, box.top + 6.0f + titleSize}, titleSize, kGold);
        if (!tag.line.empty()) {
            c.Line(tag.line, {box.left + kChipSlant + 10.0f, box.top + 8.0f + titleSize, box.right - 10.0f, box.bottom - 4.0f}, lineSize, kMuted);
        }
        y = box.bottom + 6.0f;
    }
    // The messages under it, the newest last, each a dark strip with the accent's bar (the menus' message strip).
    for (const std::string& message : tag.messages) {
        std::string text = message;
        for (char& ch : text) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
        const float size = lineSize + 1.0f, w = std::min(c.Width(text, size) + 30.0f, 620.0f), h = size + 10.0f;
        const Rect strip{right - w, y, right, y + h};
        c.Fill(strip, Fade(kCell, 0.92f));
        c.Frame(strip, kRowLine);
        c.Fill({strip.left, strip.top, strip.left + 4.0f, strip.bottom}, kGold);
        c.Line(text, {strip.left + 12.0f, strip.top, strip.right - 8.0f, strip.bottom}, size, kDust);
        y = strip.bottom + 4.0f;
    }
    if (tag.cardTitle.empty()) return;
    // The online state: a card at the top centre.
    const ImU32 accent = tag.cardArgb ? IM_COL32((tag.cardArgb >> 16) & 0xFF, (tag.cardArgb >> 8) & 0xFF, tag.cardArgb & 0xFF, 255) : kGold;
    const float cardTitle = 24.0f + step * 3.0f, cardLine = 16.0f + step * 2.0f;
    float w = c.Width(tag.cardTitle, cardTitle) * 1.05f;
    for (const std::string& l : tag.cardLines) w = std::max(w, std::min(c.Width(l, cardLine), 700.0f));
    w += 60.0f;
    const float h = cardTitle + 18.0f + static_cast<float>(tag.cardLines.size()) * (cardLine + 4.0f) + 6.0f;
    const Rect card{640.0f - w * 0.5f, -oy / k + 14.0f, 640.0f + w * 0.5f, -oy / k + 14.0f + h};
    c.Slab(card, kPanel, kRowSlant);
    c.SlabFrame(card, accent, kRowSlant, 2.0f);
    c.Stripes({card.left + kRowSlant, card.top, card.right, card.top + 6.0f}, Fade(accent, 0.85f));
    c.Title(tag.cardTitle, {card.left + kRowSlant + 10.0f, card.top + 10.0f, card.right - kRowSlant - 10.0f, card.top + 10.0f + cardTitle},
            cardTitle, accent);
    float ly = card.top + 14.0f + cardTitle;
    for (const std::string& l : tag.cardLines) {
        c.Line(l, {card.left + kRowSlant + 10.0f, ly, card.right - kRowSlant - 10.0f, ly + cardLine + 2.0f}, cardLine, kPaper);
        ly += cardLine + 4.0f;
    }
}

void DrawStuckCard(const StuckCard& card) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f || card.title.empty()) return;
    const float oy = (display.y - 720.0f * k) * 0.5f;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, (display.x - 1280.0f * k) * 0.5f, oy};
    const int step = std::clamp(MenuTextSize(), 0, 2);
    const float titleSize = 26.0f + step * 3.0f, lineSize = 15.0f + step * 2.0f, choiceSize = 18.0f + step * 2.0f;
    const float rise = std::clamp(card.age / 0.25f, 0.0f, 1.0f);
    // Its choices side by side: the button, the label, the hold's bar under them.
    float choicesWidth = 0.0f;
    for (const StuckCard::Choice& ch : card.choices) choicesWidth += choiceSize * 1.4f + c.Width(ch.label, choiceSize) + 40.0f;
    const float w = std::max({c.Width(card.title, titleSize) * 1.1f, c.Width(card.line, lineSize), choicesWidth}) + 70.0f;
    const float h = titleSize + lineSize + choiceSize + 52.0f;
    const float bottom = 720.0f + oy / k - 70.0f + (1.0f - rise) * 40.0f;
    const Rect box{640.0f - w * 0.5f, bottom - h, 640.0f + w * 0.5f, bottom};
    const auto a = [&](ImU32 col) { return Fade(col, rise); };
    c.Slab(box, a(kPanel), kRowSlant);
    c.SlabFrame(box, a(kShort), kRowSlant, 2.0f);
    c.Stripes({box.left + kRowSlant, box.top, box.right, box.top + 6.0f}, Fade(kShort, 0.85f * rise));
    const float inner = box.left + kRowSlant + 14.0f;
    c.Title(card.title, {inner, box.top + 10.0f, box.right - kRowSlant - 10.0f, box.top + 10.0f + titleSize}, titleSize, a(kGold));
    c.Line(card.line, {inner, box.top + 14.0f + titleSize, box.right - kRowSlant - 10.0f, box.top + 16.0f + titleSize + lineSize}, lineSize,
           a(kPaper));
    float x = inner;
    const float top = box.top + 26.0f + titleSize + lineSize;
    for (const StuckCard::Choice& ch : card.choices) {
        float bw = 0.0f;
        if (card.pad) {
            const prompts::Glyph g = ch.button == 'X' ? prompts::Glyph::X : ch.button == 'A' ? prompts::Glyph::A
                                   : ch.button == 'B' ? prompts::Glyph::B : prompts::Glyph::Y;
            bw = glyphs::Width(g, choiceSize);
            c.Glyph(g, x, top, choiceSize);
        } else {
            const prompts::Prompt p{prompts::Glyph::Key, prompts::Glyph::None, "", ch.key, ""};
            bw = choiceSize * 1.4f;
            c.Prompts({p}, {x, top, x + bw, top + choiceSize}, choiceSize, a(kPaper), true);
        }
        const std::string label = ch.hold ? "HOLD   " + ch.label : ch.label;
        const float lw = c.Width(label, choiceSize);
        c.Line(label, {x + bw + 8.0f, top, x + bw + 8.0f + lw + 4.0f, top + choiceSize}, choiceSize, a(kDust));
        // The hold's bar under the button and its label (a press has none).
        const Rect bar{x, top + choiceSize + 4.0f, x + bw + 8.0f + lw, top + choiceSize + 8.0f};
        if (ch.hold) c.Fill(bar, a(kRowLine));
        if (ch.hold && ch.held > 0.0f)
            c.Fill({bar.left, bar.top, bar.left + (bar.right - bar.left) * std::clamp(ch.held, 0.0f, 1.0f), bar.bottom}, a(kGold));
        x += bw + lw + 48.0f;
    }
    // Its time left, along its foot.
    const Rect foot{box.left + kRowSlant, box.bottom - 4.0f, box.right - kRowSlant, box.bottom - 1.0f};
    c.Fill({foot.left, foot.top, foot.left + (foot.right - foot.left) * std::clamp(card.left, 0.0f, 1.0f), foot.bottom}, Fade(kShort, 0.9f * rise));
}

constexpr ImU32 kRust = IM_COL32(226, 65, 44, 255);

void DrawCheckCard(const CheckCard& card) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f || card.title.empty() || card.rows.empty()) return;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, 0.0f, (display.y - 720.0f * k) * 0.5f};
    const int step = std::clamp(MenuTextSize(), 0, 2);
    const float titleSize = 22.0f + step * 3.0f, rowSize = 16.0f + step * 2.0f, footSize = 12.0f + step * 1.5f;
    const float in = std::clamp(card.age / 0.25f, 0.0f, 1.0f);
    const auto a = [&](ImU32 col) { return Fade(col, in); };
    float w = std::max(c.Width(card.title, titleSize) * 1.1f, c.Width(card.foot, footSize));
    for (const CheckCard::Row& r : card.rows) w = std::max(w, c.Width(r.bad, rowSize) + (r.bad.empty() ? 0.0f : 12.0f) + c.Width(r.should, rowSize));
    const float left = 24.0f - (1.0f - in) * 60.0f, top = 250.0f;
    const Rect box{left, top, left + w + 2.0f * kRowSlant + 34.0f, top + titleSize + static_cast<float>(card.rows.size()) * (rowSize + 7.0f) + footSize + 36.0f};
    c.Slab(box, a(kPanel), kRowSlant);
    c.SlabFrame(box, a(kShort), kRowSlant, 2.0f);
    c.Stripes({box.left + kRowSlant, box.top, box.right, box.top + 6.0f}, Fade(kShort, 0.85f * in));
    const float inner = box.left + kRowSlant + 12.0f, right = box.right - kRowSlant - 8.0f;
    c.Title(card.title, {inner, box.top + 10.0f, right, box.top + 10.0f + titleSize}, titleSize, a(kGold));
    float y = box.top + 18.0f + titleSize;
    for (const CheckCard::Row& r : card.rows) {
        float x = inner;
        if (!r.bad.empty()) {
            c.Line(r.bad, {x, y, right, y + rowSize + 2.0f}, rowSize, a(kRust));
            x += c.Width(r.bad, rowSize) + 12.0f;
        }
        c.Line(r.should, {x, y, right, y + rowSize + 2.0f}, rowSize, a(kPaper));
        y += rowSize + 7.0f;
    }
    c.Line(card.foot, {inner, y + 2.0f, right, y + 4.0f + footSize}, footSize, a(kDust));
    const Rect foot{box.left + kRowSlant, box.bottom - 4.0f, box.right - kRowSlant, box.bottom - 1.0f};
    c.Fill({foot.left, foot.top, foot.left + (foot.right - foot.left) * std::clamp(card.left, 0.0f, 1.0f), foot.bottom}, Fade(kShort, 0.9f * in));
}

// ---- Browse Hosts as the workshop drew it (the user's answers, 2026-12-10) ------------------------------------------------
// The hosts' rows with the cursor's host previewed (B1 "list"); the search's and the empty list's status (q-empty); the
// joining card (q-joining, q-quick). browselayout's boxes draw it and take the mouse (intermission_view.h MenuRowAt).

// A turning ring centred at (cx, cy).
void DrawRing(const Canvas& c, float cx, float cy, float radius) {
    const float turn = static_cast<float>(ImGui::GetTime() * 3.2);
    const ImVec2 centre = c.At(cx, cy);
    c.draw->AddCircle(centre, radius * c.scale, kRowLine, 48, 4.0f * c.scale);
    c.draw->PathArcTo(centre, radius * c.scale, turn, turn + 2.2f, 32);
    c.draw->PathStroke(kGold, 0, 5.0f * c.scale);
}

// A host's facts as chips: its run (`withRun`), saved run, Ascension, MODEL MISSING.
using HostChipList = std::vector<std::pair<std::string, ImU32>>;
HostChipList HostChips(const nativemenu::BrowseHost& h, bool withRun) {
    HostChipList chips;
    if (!h.seats.empty()) chips.push_back({h.seats, kGold});
    if (withRun && !h.run.empty()) chips.push_back({"RUN   " + h.run, kDust});
    if (h.savedArena > 0) chips.push_back({"SAVED RUN   ARENA " + std::to_string(h.savedArena), kGreen});
    if (h.ascension > 0) chips.push_back({"ASCENSION " + std::to_string(h.ascension), kGold});
    if (h.unranked) chips.push_back({"UNRANKED", kDust});  // the host's runs stay off the boards, each player's mods free
    if (!h.bingo.empty()) chips.push_back({h.bingo, kGold});  // Project Bingo online: its enemies need it on the joiner's PC too
    if (!h.missing.empty()) chips.push_back({"MODEL MISSING", kRust});
    return chips;
}
float ChipsWidth(const Canvas& c, const HostChipList& chips, float size) {
    float w = 0.0f;
    for (const auto& chip : chips) w += c.Width(chip.first, size) + 18.0f + 6.0f;
    return w;
}
// The chips from `left` along `top` while they fit before `right`; where they end.
float DrawChips(const Canvas& c, const HostChipList& chips, float left, float top, float right, float size) {
    float x = left;
    for (const auto& [text, color] : chips) {
        if (x + c.Width(text, size) + 18.0f > right) break;
        x += Chip(c, text, x, top, size, color) + 6.0f;
    }
    return x;
}
float BrowseChips(const Canvas& c, const nativemenu::BrowseHost& h, float left, float top, float right, float size, bool withRun) {
    return DrawChips(c, HostChips(h, withRun), left, top, right, size);
}

void DrawBrowseRow(const Canvas& c, const Layout& panel, const ViewRow& row, const nativemenu::BrowseHost& h, Rect box) {
    const bool on = row.selected, off = !h.blocked.empty();
    c.Slab(box, on ? IM_COL32(61, 38, 19, 248) : kRow, kRowSlant);
    c.SlabFrame(box, on ? kGold : kRowLine, kRowSlant, on ? 2.0f : 1.0f);
    const auto parts = browselayout::MakeRow(box, panel.detailSize, kRowSlant);
    const ImU32 tint = off ? IM_COL32(110, 104, 98, 255) : IM_COL32(255, 255, 255, 235);
    if (parts.strip.Width() > 0.0f) {
        c.Fill(parts.strip, kCell);
        c.Picture(h.stage, parts.strip, tint);
    }
    c.Fill(parts.bust, kCell);
    if (!DrawBust(c, h.portrait, parts.bust, tint)) c.Centred("?", parts.bust, parts.bust.Height() * 0.4f, kRule);
    c.Frame(parts.bust, on ? kGold : kRule);
    const float small = browselayout::Small(panel);
    Rect t = parts.text;
    // The ping at the right end, or why the host cannot be joined (B5 "grey"); the words keep left of it.
    if (off) {
        const float w = std::min(c.Width(h.blocked, small) + 18.0f, t.Width() * 0.6f + parts.ping.Width());
        const Rect chip{parts.ping.right - w, (box.top + box.bottom - small) * 0.5f - 4.0f, parts.ping.right,
                        (box.top + box.bottom + small) * 0.5f + 4.0f};
        c.Slab(chip, IM_COL32(20, 13, 8, 230), kChipSlant);
        c.SlabFrame(chip, kRust, kChipSlant);
        c.Centred(h.blocked, chip, small, kRust);
        t.right = std::min(t.right, chip.left - 8.0f);
    } else {
        DrawPing(c, h.ping, {parts.ping.left - 40.0f, box.top, parts.ping.right, box.bottom}, panel.detailSize * 0.8f);
    }
    float y = t.top;
    if (!off && h.look && !h.look->Plain()) c.Named(h.name, h.look.get(), {t.left, y, t.right, y + panel.rowSize + 2.0f}, panel.rowSize, kPaper);
    else c.Line(h.name, {t.left, y, t.right, y + panel.rowSize + 2.0f}, panel.rowSize, off ? kMuted : kPaper);
    y += panel.rowSize + 3.0f;
    std::string who = h.character;
    if (!h.skin.empty()) who += (who.empty() ? "" : "   ") + h.skin;
    c.Line(who.empty() ? std::string("Character not said") : who, {t.left, y, t.right, y + small + 2.0f}, small, off ? kRule : kMuted);
    y += small + 5.0f;
    // The run and the arena, then the chips (f-run, f-saved, f-asc, f-missing: each row); the run's words give way to the
    // chips down to 40 percent of the line.
    std::string run = h.run;
    if (!h.arena.empty()) run += (run.empty() ? "" : "   ") + UpperText(h.arena);
    const HostChipList chips = off ? HostChipList{} : HostChips(h, false);
    const float chipSize = small * 0.9f;
    const float runRoom = chips.empty() ? t.Width() : std::max(t.Width() * 0.4f, t.Width() - ChipsWidth(c, chips, chipSize) - 10.0f);
    const float runW = std::min(c.Width(run, small) + 2.0f, runRoom);
    c.Line(run, {t.left, y, t.left + runW, y + small + 4.0f}, small, off ? kRule : kDust);
    if (!chips.empty()) DrawChips(c, chips, t.left + runW + 10.0f, y - 3.0f, t.right, chipSize);
}

// The cursor's host, beside the rows: its arena, its bust and name, the facts, the host's perks, A JOIN.
void DrawBrowsePreview(const Canvas& c, const Layout& panel, const View& v, const nativemenu::BrowseHost& h) {
    const auto l = browselayout::Make(panel);
    const auto pv = browselayout::MakePreview(l, panel);
    c.Fill(l.preview, IM_COL32(15, 9, 5, 220));
    c.Frame(l.preview, kRule);
    const bool off = !h.blocked.empty();
    c.Fill(pv.picture, kCell);
    c.Picture(h.stage, pv.picture, off ? IM_COL32(120, 114, 108, 255) : IM_COL32(255, 255, 255, 235));
    const float small = browselayout::Small(panel);
    if (!h.arena.empty()) {
        const float w = std::min(c.Width(UpperText(h.arena), panel.detailSize) + 24.0f, pv.picture.Width());
        const Rect tag{pv.picture.left, pv.picture.bottom - panel.detailSize - 10.0f, pv.picture.left + w, pv.picture.bottom};
        c.Fill(tag, IM_COL32(20, 13, 8, 225));
        c.Title(UpperText(h.arena), {tag.left + 12.0f, tag.top, tag.right - 4.0f, tag.bottom}, panel.detailSize, kPaper);
    }
    c.Frame(pv.picture, kRule);
    c.Fill(pv.bust, kCell);
    if (!DrawBust(c, h.portrait, pv.bust, off ? IM_COL32(120, 114, 108, 255) : IM_COL32(255, 255, 255, 255)))
        c.Centred("?", pv.bust, pv.bust.Height() * 0.4f, kRule);
    c.Frame(pv.bust, off ? kRule : kGold);
    float y = pv.head.top + 2.0f;
    const float big = panel.titleSize * 0.8f;
    if (!off && h.look && !h.look->Plain()) {
        // The host's look, its title under the name (the Season Shop's flex in Browse Hosts).
        const bool titled = !h.look->title.empty();
        c.Named(h.name, h.look.get(), {pv.head.left, y, pv.head.right, y + big * (titled ? 1.75f : 1.0f) + 4.0f}, big * 0.85f, kPaper, true, true);
        if (titled) y += big * 0.75f;
    } else {
        c.Title(h.name, {pv.head.left, y, pv.head.right, y + big + 4.0f}, big, off ? kMuted : kPaper);
    }
    y += big + 8.0f;
    if (!h.character.empty()) {
        c.Line(h.character, {pv.head.left, y, pv.head.right, y + panel.rowSize + 2.0f}, panel.rowSize, kPaper);
        y += panel.rowSize + 3.0f;
    }
    if (!h.skin.empty()) c.Line(h.skin, {pv.head.left, y, pv.head.right, y + small + 2.0f}, small, kMuted);
    y = pv.body.top;
    if (BrowseChips(c, h, pv.body.left, y, pv.body.right, small, true) > pv.body.left) y += small + 16.0f;
    // MODEL MISSING (f-missing): what this PC shows in its place.
    if (!h.missing.empty()) {
        const std::string line = (h.seenAs.empty() ? std::string() : h.seenAs + ": ") + h.missing + ".";
        const float hgt = c.WrappedHeight(line, small, pv.body.Width());
        c.Block(line, {pv.body.left, y, pv.body.right, y + hgt + 2.0f}, small, kShort);
        y += hgt + 10.0f;
    }
    if (off) {
        const std::string why = "Both players need the same Rogue version and gameplay files: this host has another.";
        const float hgt = c.WrappedHeight(why, small, pv.body.Width());
        c.Block(why, {pv.body.left, y, pv.body.right, y + hgt + 2.0f}, small, kMuted);
        y += hgt + 10.0f;
    }
    // The host's perks (f-perks: the highlighted host's).
    c.Line(h.perks.empty() ? "NO PERKS CHOSEN" : "THE HOST'S PERKS", {pv.body.left, y, pv.body.right, y + small + 4.0f}, small, kMuted);
    y += small + 8.0f;
    const float perkSize = panel.detailSize * 0.8f, icon = perkSize + 4.0f;
    for (const nativemenu::LobbyPerk& perk : h.perks) {
        if (y + icon > pv.body.bottom) break;
        c.Icon(perk.icon, pv.body.left, y, icon, IM_COL32(255, 255, 255, 255));
        const float rarityW = c.Width(perk.rarity, small) + 2.0f;
        c.Line(perk.rarity, {pv.body.right - rarityW, y, pv.body.right, y + icon}, small, FromArgb(perk.color, kMuted), true);
        c.Line(perk.name, {pv.body.left + icon + 8.0f, y, pv.body.right - rarityW - 8.0f, y + icon}, perkSize, kPaper);
        y += icon + 6.0f;
    }
    // A JOIN <name>, or why not.
    const Rect join = pv.join;
    if (off) {
        c.Slab(join, kRow, kChipSlant);
        c.SlabFrame(join, kRust, kChipSlant);
        c.Centred(h.blocked, join, panel.detailSize * 0.85f, kRust);
        return;
    }
    c.Slab(join, kGold, kChipSlant);
    const float size = join.Height() * 0.55f;
    float left = join.left + 12.0f + kChipSlant * 0.5f;
    if (const float w = c.Button(v, "A", left, (join.top + join.bottom - size) * 0.5f, size); w > 0.0f) left += w + 10.0f;
    c.Line("JOIN " + h.name, {left, join.top, join.right - 10.0f, join.bottom}, panel.detailSize * 0.9f, kInk);
}

// The joining card: the host big under its arena, and the steps (or Quick Join's count before it joins).
void DrawJoiningCard(const Canvas& c, const Layout& panel, const nativemenu::Browse& b) {
    const auto l = browselayout::Make(panel);
    const auto card = browselayout::MakeCard(l, panel);
    const nativemenu::BrowseHost& h = b.hosts.front();
    c.Fill(card.banner, kCell);
    if (c.Picture(h.stage, card.banner, IM_COL32(255, 255, 255, 200))) {
        c.draw->AddRectFilledMultiColor(c.At(card.banner.left, card.banner.top), c.At(card.banner.right, card.banner.bottom),
                                        IM_COL32(14, 9, 5, 235), IM_COL32(14, 9, 5, 40), IM_COL32(14, 9, 5, 40), IM_COL32(14, 9, 5, 235));
    }
    c.Frame(card.banner, kRule);
    const float titleSize = panel.titleSize * 0.78f;
    if (!h.arena.empty())
        c.Title("FIRST ARENA   " + UpperText(h.arena), {card.banner.left + 20.0f, card.banner.top + 14.0f, card.banner.right - 20.0f,
                                                        card.banner.top + 18.0f + titleSize}, titleSize, kPaper);
    c.Fill(card.bust, kCell);
    if (!DrawBust(c, h.portrait, card.bust)) c.Centred("?", card.bust, card.bust.Height() * 0.4f, kRule);
    c.Frame(card.bust, kGold, 2.0f);
    const float small = browselayout::Small(panel);
    float y = card.text.top;
    c.Line(b.countdown.empty() ? "JOINING" : "QUICK JOIN PICKED THE BEST CONNECTION", {card.text.left, y, card.text.right, y + small + 4.0f},
           small, kMuted);
    y += small + 8.0f;
    const float big = panel.titleSize * 1.15f;
    c.Title(h.name, {card.text.left, y, card.text.right, y + big + 4.0f}, big, kGold);
    y += big + 10.0f;
    std::string who = h.character;
    if (!h.skin.empty()) who += (who.empty() ? "" : "   ") + h.skin;
    if (!who.empty()) {
        c.Line(who, {card.text.left, y, card.text.right, y + panel.rowSize + 2.0f}, panel.rowSize, kPaper);
        y += panel.rowSize + 10.0f;
    }
    if (BrowseChips(c, h, card.text.left, y, card.text.right, small, true) > card.text.left) y += small + 16.0f;
    if (h.ping >= 0) {
        c.Line("PING", {card.text.left, y, card.text.right, y + panel.detailSize + 4.0f}, small, kMuted);
        DrawPing(c, h.ping, {card.text.left, y, card.text.left + 200.0f, y + panel.detailSize + 4.0f}, panel.detailSize * 0.85f);
        y += panel.detailSize + 12.0f;
    }
    if (!h.missing.empty()) {
        const std::string line = (h.seenAs.empty() ? std::string() : h.seenAs + ": ") + h.missing + ".";
        c.Block(line, {card.text.left, y, card.text.right, y + c.WrappedHeight(line, small, card.text.Width()) + 2.0f}, small, kShort);
    }
    if (!b.countdown.empty()) {
        // q-quick: the pick shows a moment, B cancels.
        c.Slab(card.steps, kGold, kChipSlant);
        c.Centred(b.countdown, card.steps, panel.rowSize, kInk);
        return;
    }
    // q-joining: CONNECTING, CHECKING ROGUE, LOBBY; the step under way turns.
    static const char* const kSteps[3] = {"CONNECTING", "CHECKING ROGUE", "LOBBY"};
    for (int i = 0; i < 3; ++i) {
        const Rect r = card.Step(i, 3);
        const bool done = i < b.step, now = i == b.step;
        c.Slab(r, now ? IM_COL32(61, 38, 19, 250) : kRow, kChipSlant);
        c.SlabFrame(r, done ? kGreen : now ? kGold : kRowLine, kChipSlant, now ? 2.0f : 1.0f);
        float left = r.left + 18.0f;
        if (now) {
            DrawRing(c, left + 9.0f, (r.top + r.bottom) * 0.5f, 9.0f);
            left += 28.0f;
        } else if (done) {
            const float cy = (r.top + r.bottom) * 0.5f;
            c.draw->AddLine(c.At(left, cy), c.At(left + 6.0f, cy + 6.0f), kGreen, 3.0f * c.scale);
            c.draw->AddLine(c.At(left + 6.0f, cy + 6.0f), c.At(left + 18.0f, cy - 7.0f), kGreen, 3.0f * c.scale);
            left += 28.0f;
        }
        c.Line(kSteps[i], {left, r.top, r.right - 10.0f, r.bottom}, panel.detailSize * 0.9f, done ? kGreen : now ? kPaper : kMuted);
    }
}

// Browse Hosts' screen; its footer.
void DrawBrowse(const Canvas& c, const Layout& panel, const View& v, const ViewRow* selected) {
    const nativemenu::Browse& b = *v.browse;
    std::vector<Prompt> keys;
    if (!b.hosts.empty() && (b.step >= 0 || !b.countdown.empty())) {
        DrawJoiningCard(c, panel, b);
        AddPrompt(keys, v, "B", "Cancel");
    } else if (!b.hosts.empty()) {
        const auto l = browselayout::Make(panel);
        int ordinal = 0;
        for (const ViewRow& row : v.rows) {
            if (row.index < v.firstListed || row.index >= v.firstListed + l.rows) continue;
            if (row.index < 0 || row.index >= static_cast<int>(b.hosts.size())) continue;
            DrawBrowseRow(c, panel, row, b.hosts[static_cast<std::size_t>(row.index)], l.Row(ordinal++));
        }
        // More rows than fit: the scroll bar.
        if (v.totalItems > l.rows) {
            const float shown = l.Row(l.rows - 1).bottom - l.list.top, unit = shown / static_cast<float>(v.totalItems);
            const float x = l.list.right + 4.0f, y = l.list.top + static_cast<float>(v.firstListed) * unit;
            c.Fill({x, l.list.top, x + 3.0f, l.list.top + shown}, kRule);
            c.Fill({x, y, x + 3.0f, y + static_cast<float>(l.rows) * unit}, kGold);
        }
        if (selected && selected->index >= 0 && selected->index < static_cast<int>(b.hosts.size()))
            DrawBrowsePreview(c, panel, v, b.hosts[static_cast<std::size_t>(selected->index)]);
        keys = FooterPrompts(v, selected);
    } else {
        // The search, or nobody to join yet (q-empty).
        const auto actions = LobbyActions(v);
        const auto l = browselayout::Make(panel);
        const auto st = browselayout::MakeStatus(l, panel, static_cast<int>(actions.size()));
        if (b.searching) DrawRing(c, (st.title.left + st.title.right) * 0.5f, st.title.top - 46.0f, 30.0f);
        c.Centred(b.status, st.title, panel.titleSize * 1.2f, b.searching ? kPaper : kGold);
        c.Centred(b.statusLine, st.line, panel.detailSize, kMuted);
        for (std::size_t i = 0; i < actions.size() && i < st.actions.size(); ++i) {
            const ViewRow& row = *actions[i];
            const Rect r = st.actions[i];
            c.Slab(r, row.selected ? kGold : kRow, kChipSlant);
            c.SlabFrame(r, row.selected ? kGold : kRowLine, kChipSlant, row.selected ? 2.0f : 1.0f);
            const float size = r.Height() * 0.55f;
            float left = r.left + 14.0f + kChipSlant * 0.5f;
            if (const float w = c.Button(v, row.button, left, (r.top + r.bottom - size) * 0.5f, size); w > 0.0f) left += w + 10.0f;
            c.Line(row.label, {left, r.top, r.right - 10.0f, r.bottom}, panel.detailSize * 0.9f, row.selected ? kInk : kPaper);
        }
        for (const ViewRow* row : actions) {
            std::string word = row->label;
            for (std::size_t i = 1; i < word.size(); ++i) word[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(word[i])));
            AddPrompt(keys, v, row->button, word);
        }
        AddPrompt(keys, v, "B", "Back");
    }
    Rect footer = panel.footer;
    footer.right -= kPanelSlant * 1.25f;
    DrawMessageStrip(c, panel);
    c.Prompts(keys, footer, panel.detailSize * 0.85f, kMuted);
}

// MOD SETTINGS' STEAM LINK (the Season Shop, identity "steam"): the link's QR code at the left (a phone's camera opens it: the
// Deck has no easy browser), what to do and the address at the right, the state over them.
void DrawSteamLink(const Canvas& c, const Layout& layout, const View& v) {
    const nativemenu::SteamLinkCard& s = *v.steamLink;
    const Rect area{layout.header.left + kPanelSlant, layout.list.top + 8.0f, layout.header.right - kPanelSlant, layout.footer.top - layout.gap};
    const float side = std::min(area.Height() - 10.0f, 300.0f);
    const Rect qr{area.left, area.top, area.left + side, area.top + side};
    c.Fill(qr, s.qrSize > 0 ? IM_COL32(255, 255, 255, 255) : kCell);
    c.Frame(qr, kRule);
    if (s.qrSize > 0 && s.qr.size() == static_cast<std::size_t>(s.qrSize) * static_cast<std::size_t>(s.qrSize)) {
        // Four modules of white around it (the code's quiet zone).
        const float m = side / static_cast<float>(s.qrSize + 8);
        for (int y = 0; y < s.qrSize; ++y) {
            for (int x = 0; x < s.qrSize; ++x) {
                if (!s.qr[static_cast<std::size_t>(y) * static_cast<std::size_t>(s.qrSize) + static_cast<std::size_t>(x)]) continue;
                const float l = qr.left + m * static_cast<float>(x + 4), t = qr.top + m * static_cast<float>(y + 4);
                c.Fill({l, t, l + m + 0.05f, t + m + 0.05f}, IM_COL32(0, 0, 0, 255));
            }
        }
    } else {
        c.CentredLines(s.linked ? "LINKED" : "ASKING THE SERVER...", qr, 18.0f, kMuted, 2);
    }
    const Rect text{qr.right + 28.0f, area.top, area.right, area.bottom};
    float y = text.top;
    c.Title(s.linked ? "STEAM LINKED" : "LINK YOUR STEAM ACCOUNT", {text.left, y, text.right, y + 34.0f}, 30.0f, kGold);
    y += 42.0f;
    if (!s.state.empty()) {
        const float w = c.Width(s.state, 15.0f) + 22.0f;
        c.Slab({text.left, y, text.left + w, y + 24.0f}, s.linked ? kGreen : kCell, kChipSlant);
        c.SlabFrame({text.left, y, text.left + w, y + 24.0f}, s.linked ? kGreen : kGold, kChipSlant);
        c.Centred(s.state, {text.left, y, text.left + w, y + 24.0f}, 15.0f, s.linked ? kInk : kGold);
        y += 36.0f;
    }
    const float help = c.WrappedHeight(s.line, layout.helpSize, text.Width());
    c.Block(s.line, {text.left, y, text.right, y + help + 4.0f}, layout.helpSize, kPaper);
    y += help + 16.0f;
    if (!s.url.empty() && !s.linked) {
        c.Line("THE ADDRESS", {text.left, y, text.right, y + 16.0f}, 12.0f, kDust);
        y += 18.0f;
        c.Block(s.url, {text.left, y, text.right, y + 44.0f}, 14.0f, kMuted);
        y += 48.0f;
        if (!s.code.empty()) {
            c.Line("CODE  " + s.code, {text.left, y, text.right, y + 22.0f}, 18.0f, kPaper);
        }
    }
}

// ---- PERKS (the user's answers on the Easier perk picking workshop, 2026-12-13, https://claude.ai/artifact/RJw6yKg6kReHuAURcRSrYR;
// perk_picker.h, perk_layout.h): the character played at the top left, the cards under them (the three slots and the skin's
// build, or a slot's perks), the cursor's card large at the right. Kijuju Heat as the SHOP has it: the badges, the rarity on
// the card's edge, olive for the one worn, rust for an empty slot. ----

// At most `lines` lines of `raw` from the left of `r`, the last one shortened with "...".
void LeftLines(const Canvas& c, const std::string& raw, Rect r, float size, ImU32 color, int lines) {
    if (raw.empty() || lines <= 0 || r.Width() < 1.0f) return;
    ImFont* font = c.Font(size);
    const std::string text = intermissionlayout::Reflow(raw);
    const char* p = text.c_str();
    const char* end = p + text.size();
    float top = r.top;
    for (int n = 0; p < end && n < lines; ++n) {
        const char* wrap = n == lines - 1 ? end : font->CalcWordWrapPositionA(size / font->FontSize, p, end, r.Width());
        if (wrap == p) wrap = p + 1;
        std::string line(p, wrap);
        if (const auto nl = line.find('\n'); nl != std::string::npos) {
            line.resize(nl);
            wrap = p + nl + 1;
        }
        while (!line.empty() && line.back() == ' ') line.pop_back();
        c.Line(line, {r.left, top, r.right, top + size * 1.15f}, size, color);
        top += size * 1.15f;
        p = wrap;
        while (p < end && *p == ' ') ++p;
    }
}

// A tag at the right end `right` of a line `top`..`top + h`: a chip (its fill) or a word (fill 0); its width.
float PerkTag(const Canvas& c, const std::string& text, float right, float top, float h, ImU32 fill, ImU32 ink) {
    if (text.empty()) return 0.0f;
    if (fill == 0) {
        const float w = c.Width(text, h * 0.82f) + 2.0f;
        c.Line(text, {right - w, top, right, top + h}, h * 0.82f, ink, true);
        return w;
    }
    const float w = c.Width(text, h * 0.62f) + h * 0.9f;
    Tag(c, text, right - w, top, h, fill, ink);
    return w;
}

void DrawPerkCard(const Canvas& c, const perklayout::Picker& p, const ViewRow& row, const nativemenu::PerkPicker::Card& card, Rect box) {
    const bool cursor = row.selected;
    ImU32 fill = card.worn ? Mix2(kCell, kGreen, 0.16f) : kCell;
    if (cursor) fill = Mix2(fill, kGold, 0.2f);
    c.Slab(box, fill, kRowSlant);
    if (row.argb != 0) c.SlabEdge(box, FromArgb(row.argb, kRowLine), kRowSlant, 5.0f);  // its rarity along its left end
    float left = box.left + kRowSlant * 0.5f + p.pad + 6.0f;
    const float right = box.right - kRowSlant * 0.5f - p.pad;
    // Its badge in a square (an empty slot's frame in rust, nothing in it).
    const float b = p.badge;
    const Rect badge{left, (box.top + box.bottom - b) * 0.5f, left + b, (box.top + box.bottom + b) * 0.5f};
    c.Fill(badge, kBox);
    c.Frame(badge, card.empty ? kRust : kRowLine);
    if (!card.empty) c.Icon(row.icon, badge.left + b * 0.1f, badge.top + b * 0.1f, b * 0.8f, card.dim ? IM_COL32(255, 255, 255, 150) : IM_COL32(255, 255, 255, 255));
    left = badge.right + p.pad + 6.0f;
    float y = box.top + p.pad;
    // The name's line: the slot's word in a chip before it (the slots' screen, the chips as wide as SUPPORT's so the names
    // line up); WEARING (olive), a price (red when it can't be paid), "4 TO CHOOSE" at its end, NEW before that.
    float nameRight = right;
    const float tagH = p.nameSize * 0.92f, tagTop = y + (p.nameSize - tagH) * 0.5f;
    if (p.kinds) {
        const float w = c.Width("SUPPORT", tagH * 0.62f) + tagH * 0.9f;
        const Rect chip{left, tagTop, left + w, tagTop + tagH};
        c.Slab(chip, cursor ? kGold : kRow, tagH * 0.3f);
        if (!cursor) c.SlabFrame(chip, kRowLine, tagH * 0.3f);
        c.Centred(card.kind, chip, tagH * 0.62f, cursor ? kInk : kDust);
        left = chip.right + 8.0f;
    }
    if (card.worn) nameRight -= PerkTag(c, card.tag, nameRight, tagTop, tagH, kGreen, kInk) + 8.0f;
    else if (card.price >= 0) nameRight -= PerkTag(c, card.tag, nameRight, tagTop, tagH, 0, card.afford ? kDust : kShort) + 8.0f;
    else nameRight -= PerkTag(c, card.tag, nameRight, tagTop, tagH, 0, kMuted) + 8.0f;
    if (!card.fresh.empty()) nameRight -= PerkTag(c, card.fresh, nameRight, tagTop, tagH, kGold, kInk) + 8.0f;
    const ImU32 name = card.empty ? kRust : cursor ? kGold : card.dim ? kMuted : kPaper;
    c.Line(row.label, {left, y, std::max(left + 10.0f, nameRight), y + p.nameSize}, p.nameSize, name);
    y += p.nameSize + 2.0f;
    LeftLines(c, card.line, {left, y, right, box.bottom - p.pad * 0.5f}, p.lineSize, cursor ? kPaper : kMuted, p.Lines());
    if (card.dim && !cursor) c.Slab(box, IM_COL32(12, 7, 4, 70), kRowSlant);
    c.SlabFrame(box, cursor ? kGold : card.worn ? kGreen : card.empty ? Fade(kRust, 0.7f) : kRowLine, kRowSlant, cursor ? 2.0f : 1.0f);
}

// The cursor's card at the right: its badge large, its name, whose it is, WEARING / NEW / EMPTY, what it would replace, its
// full text; at the foot, its price and what would be left (or how much is short).
void DrawPerkSide(const Canvas& c, const perklayout::Picker& p, const View& v, const ViewRow& row, const nativemenu::PerkPicker::Card& card) {
    Plate(c, p.side);
    const float pad = v.compact ? 10.0f : 16.0f;
    Rect box{p.side.left + pad + kTileSlant * 0.5f, p.side.top + pad, p.side.right - pad, p.side.bottom - pad * 0.8f};
    const float size = v.compact ? 13.0f : 15.0f + static_cast<float>(std::clamp(v.textSize, 0, 2)) * 1.5f;
    if (card.price >= 0 && v.money >= 0) {
        const float lineH = size + 6.0f;
        const Rect keep{box.left, box.bottom - lineH, box.right, box.bottom};
        const Rect line{box.left, keep.top - lineH, box.right, keep.top};
        c.Fill({box.left, line.top - 4.0f, box.right, line.top - 3.0f}, kRule);
        c.Line("Price", line, size, kMuted);
        c.Line(MoneyText(v, card.price, true), line, size, kGold, true);
        const bool afford = card.price <= v.money;
        c.Line(afford ? "You keep" : "Short by", keep, size, kMuted);
        c.Line(MoneyText(v, afford ? v.money - card.price : card.price - v.money, true), keep, size, afford ? kPaper : kShort, true);
        box.bottom = line.top - 10.0f;
    }
    const float big = std::min(box.Width() * 0.3f, v.compact ? 64.0f : 96.0f);
    const Rect pic{box.left, box.top, box.left + big, box.top + big};
    c.Fill(pic, kCell);
    c.Frame(pic, card.empty ? kRust : row.argb != 0 ? FromArgb(row.argb, kRowLine) : kRowLine, row.argb != 0 || card.empty ? 2.0f : 1.0f);
    if (!card.empty) c.Icon(row.icon, pic.left + big * 0.12f, pic.top + big * 0.12f, big * 0.76f, IM_COL32(255, 255, 255, 255));
    const float x = pic.right + pad * 0.8f;
    float y = box.top;
    const float nameH = std::min(c.WrappedHeight(row.label, size * 1.25f, box.right - x), size * 2.7f);
    c.Block(row.label, {x, y, box.right, y + nameH}, size * 1.25f, card.empty ? kRust : kGold);
    y += nameH + 4.0f;
    if (!card.who.empty()) {
        const float whoH = std::min(c.WrappedHeight(card.who, size * 0.82f, box.right - x), size * 2.0f);
        c.Block(card.who, {x, y, box.right, y + whoH}, size * 0.82f, kMuted);
        y += whoH + 4.0f;
    }
    float chip = x;
    if (card.worn) chip += Tag(c, "WEARING", chip, y, size * 1.15f, kGreen, kInk) + 6.0f;
    if (card.empty) chip += Tag(c, "EMPTY", chip, y, size * 1.15f, kRust, kPaper) + 6.0f;
    if (!card.fresh.empty()) chip += Tag(c, card.fresh, chip, y, size * 1.15f, kGold, kInk) + 6.0f;
    if (chip > x) y += size * 1.15f + 4.0f;
    box.top = std::max(pic.bottom, y) + pad * 0.7f;
    if (!card.instead.empty() && box.Height() > size * 2.0f) {
        c.Line(card.instead, {box.left, box.top, box.right, box.top + size * 1.2f}, size, kDust);
        box.top += size * 1.2f + pad * 0.5f;
    }
    HealthRows(c, box, v.healthRows, size, v.help.empty() ? 0.0f : c.WrappedHeight(v.help, size * 0.92f, box.Width()));
    if (!v.help.empty() && box.Height() > size) c.Block(v.help, box, size * 0.92f, kPaper);
}

void DrawPerks(const Canvas& c, const Layout& layout, const View& v, const Motion& motion, double now) {
    const nativemenu::PerkPicker& picker = *v.perks;
    const perklayout::Picker p = PerkBoxes(layout, v);
    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    // Who: their face, their name, a line.
    int start = c.draw->VtxBuffer.Size;
    c.Fill(p.face, kCell);
    if (!Bust(c, picker.portrait, p.face)) c.Centred("?", p.face, p.face.Height() * 0.5f, kMuted);
    c.Frame(p.face, kGold);
    const float x = p.face.right + (v.compact ? 8.0f : 12.0f), h = p.head.Height();
    c.Title(picker.who, {x, p.head.top, p.head.right, p.head.top + h * 0.6f}, h * 0.5f, kGold);
    c.Line(picker.line, {x, p.head.top + h * 0.6f, p.head.right, p.head.bottom}, h * 0.3f, kDust);
    Rise(c, start, motion, now, 1, 18.0f);
    // The cards from the first shown.
    int order = 2;
    for (const ViewRow& row : v.rows) {
        const int ordinal = row.index - v.firstListed;
        if (ordinal < 0 || ordinal >= p.rows || row.index >= static_cast<int>(picker.cards.size())) continue;
        start = c.draw->VtxBuffer.Size;
        DrawPerkCard(c, p, row, picker.cards[static_cast<std::size_t>(row.index)], p.Card(ordinal));
        Rise(c, start, motion, now, std::min(order++, 12), 18.0f);
        if (row.selected) Slide(c, start, motion, now);
    }
    if (picker.cards.empty()) c.CentredLines(v.help, p.cards, p.nameSize, kMuted, 3);
    // More cards than shown: a bar at their right, the part shown in the accent.
    if (p.count > p.rows) {
        const float bx = p.cards.right + 3.0f, unit = p.cards.Height() / static_cast<float>(p.count);
        c.Fill({bx, p.cards.top, bx + 3.0f, p.cards.bottom}, kRule);
        c.Fill({bx, p.cards.top + static_cast<float>(v.firstListed) * unit, bx + 3.0f,
                p.cards.top + static_cast<float>(std::min(p.count, v.firstListed + p.rows)) * unit}, kGold);
    }
    start = c.draw->VtxBuffer.Size;
    const nativemenu::PerkPicker::Card* card =
        selected != nullptr && selected->index < static_cast<int>(picker.cards.size()) ? &picker.cards[static_cast<std::size_t>(selected->index)] : nullptr;
    if (card != nullptr) DrawPerkSide(c, p, v, *selected, *card);
    Rise(c, start, motion, now, 2, 18.0f);
    std::vector<Prompt> row;
    if (v.totalItems > 1) AddPrompt(row, v, "DPAD", "Move");
    if (card != nullptr && !card->action.empty()) AddPrompt(row, v, "A", card->action);
    if (v.musicButton) AddPrompt(row, v, "VIEW", "Music");
    AddPrompt(row, v, "B", "Back");
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    c.Prompts(row, footer, layout.detailSize * 0.85f, kMuted);
}

void DrawIntermissionPanel(const View& v, int seat) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f) return;
    const float seatTop = v.compact ? seat * 360.0f : 0.0f;
    const float height = v.compact ? 360.0f : 720.0f;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, (display.x - 1280.0f * k) * 0.5f,
                   (display.y - 720.0f * k) * 0.5f + seatTop * k};
    const Layout layout = intermissionlayout::Make(v.compact, v.textSize, v.grid > 0, v.gridColumns, !v.categories.empty());
    c.draw->PushClipRect(c.At(0, 0), c.At(1280.0f, height), true);
    c.Fill({0, 0, 1280, height}, IM_COL32(0, 0, 0, 100));
    // The screen's motion: a new screen's panel and rows rise in (staggered); the cursor's slab slides in from the left.
    Motion& motion = g_motion[seat == 1 ? 1 : 0];
    const double now = ImGui::GetTime();
    if (v.stageClear.id == 0 && v.roulette.id == 0 && (v.runEnd.id == 0 || v.compact)) MarkPlaying(seat, 0u);
    const std::string screenKey = matchui::MotionKey(v);
    if (motion.screen != screenKey) {
        motion.screen = screenKey;
        motion.shownAt = now;
        motion.selected = -1;
    }
    for (const ViewRow& row : v.rows) {
        if (row.selected && row.index != motion.selected) {
            if (motion.selected >= 0) motion.cursorAt = now;
            motion.selected = row.index;
        }
    }
    const int panelStart = c.draw->VtxBuffer.Size;
    c.Slab(layout.panel, kPanel, kPanelSlant);
    c.SlabFrame(layout.panel, kRule, kPanelSlant);
    c.Stripes({layout.panel.left + kPanelSlant, layout.panel.top, layout.panel.right, layout.panel.top + 9.0f}, Fade(kGold, 0.85f));

    Rect title = layout.header;
    if (!v.owner.empty()) {
        // A third of the header; with no money beside it, what the title leaves (ACHIEVEMENTS' line with the unlocked
        // package's note, the Achievements that fit workshop).
        float ownerRoom = title.Width() * 0.35f;
        if (v.money < 0) {
            const float titleSize = layout.titleSize * 1.12f;
            const float header = c.Display(titleSize)->CalcTextSizeA(titleSize, FLT_MAX, 0, v.header.c_str()).x;
            ownerRoom = std::max(ownerRoom, title.Width() - header - kPanelSlant * 0.6f - 40.0f);
        }
        const float ownerWidth = std::min(c.Width(v.owner, layout.detailSize) + 2.0f, ownerRoom);
        c.Line(v.owner, {title.right - ownerWidth, title.top, title.right, title.bottom}, layout.detailSize, kMuted, true);
        title.right -= ownerWidth + 16.0f;
    }
    if (v.money >= 0) {
        // The player's Naira beside the title, its sign before the amount (the menu's SHOP: their Credits; its SEASON and
        // WARDROBE tabs: their BOUNTY).
        // The SHOP shelf's Credits tick down after a buy ("A buy you can see").
        if (v.shop || v.runShop) UpdateShopClock(v, seat, now);  // a buy this frame: the money ticks down from what was shown
        std::string money = MoneyText(v, v.shop || v.runShop ? ShopMoneyShown(v, seat, now) : v.money, true);
        for (const ViewRow& row : v.rows) {
            if (v.season && row.selected && (row.category == "SEASON" || row.category == "FINISHES" || row.category == "WARDROBE"))
                money = v.season->bounty >= 0 ? rm::season::Amount(v.season->bounty) + " BOUNTY" : std::string("BOUNTY");
        }
        const float moneyWidth = c.Width(money, layout.titleSize * 0.85f) + 2.0f;
        c.Line(money, {title.right - moneyWidth, title.top, title.right, title.bottom}, layout.titleSize * 0.85f, kGold, true);
        title.right -= moneyWidth + 16.0f;
    }
    if (v.health >= 0.0f) {
        // The player's health beside the Naira (the QoL Ideas workshop, 2026-12-14: the run's shop on every tab, a "?" stop whose
        // choices heal or hurt): HEALTH, its bar, its points and what the most is worth ("744 / 1,200" x1.2; the Custom UI
        // workshop), a split panel's points alone.
        const float size = layout.titleSize * 0.62f, label = size * 0.72f, barW = v.compact ? 64.0f : 92.0f, barH = std::max(6.0f, size * 0.42f);
        title.right -= HealthTag(c, v.healthMax, title.right, title, size);
        const std::string pct = v.compact ? healthbar::Amount(v.health, v.healthMax) : healthbar::Whole(v.health, v.healthMax);
        const char* healthLabel = v.healthOnRevive ? "ON REVIVE" : "HEALTH";
        const float pctW = c.Width(pct, size) + 2.0f, labelW = c.Width(healthLabel, label) + 2.0f, mid = (title.top + title.bottom) * 0.5f;
        c.Line(pct, {title.right - pctW, title.top, title.right, title.bottom}, size, HealthColour(v.health), true);
        const Rect bar{title.right - pctW - 8.0f - barW, mid - barH * 0.5f, title.right - pctW - 8.0f, mid + barH * 0.5f};
        HealthBar(c, bar, healthbar::OfHeal(v.health, 0.0f));
        c.Line(healthLabel, {bar.left - 8.0f - labelW, title.top, bar.left - 8.0f, title.bottom}, label, kMuted, true);
        title.right = bar.left - 8.0f - labelW - 16.0f;
    }
    title.left += kPanelSlant * 0.6f;  // clear of the slanted corner
    if (v.aimPreview) {
        const auto& o = *v.aimPreview;
        const float mid = (title.top + title.bottom) * .5f;
        const float reach = o.shape == aim::Shape::Dot ? static_cast<float>(o.dot) :
                            static_cast<float>(o.size + (o.shape == aim::Shape::Cross ? o.gap : 0));
        const float scale = c.scale * std::min(1.0f, .43f * title.Height() / (reach + o.thickness + 2.0f));
        const ImVec2 spot = c.At(title.right - 42.0f, mid);
        aim::PreviewBeam(c.draw, c.At(title.right - 180.0f, mid + 7.0f), spot, scale, o);
        aim::Mark(c.draw, spot, scale, o);
        title.right -= 198.0f;
        // A swatch above the line marks the sight colour, one below marks the laser.
        if (title.Width() > 425.0f) {
            for (int i = 0; i <= aim::kCustom; ++i) {
                const auto p = c.At(title.right - (aim::kCustom - i) * 20.0f - 10.0f, mid);
                const auto colour = i == aim::kCustom ? IM_COL32(72, 72, 72, 255) : aim::Ink(aim::kSwatches[i]);
                c.draw->AddCircleFilled(p, c.scale * 6.5f, colour, 16);
                if (i == aim::kCustom) {
                    const auto w = c.scale * 3.5f;
                    c.draw->AddLine({p.x - w, p.y}, {p.x + w, p.y}, IM_COL32_WHITE, c.scale);
                    c.draw->AddLine({p.x, p.y - w}, {p.x, p.y + w}, IM_COL32_WHITE, c.scale);
                }
                if (o.colour.index == i) c.draw->AddCircleFilled({p.x, p.y - 11.0f * c.scale}, 2.5f * c.scale, aim::Ink(o.colour.Value()));
                if (o.laser.index == i) c.draw->AddCircleFilled({p.x, p.y + 11.0f * c.scale}, 2.5f * c.scale, aim::Ink(o.laser.Value()));
            }
            title.right -= 194.0f;
        }
    }
    // The shop song (the user's Shop Songs answers, 2026-12-07: "a line in the SHOP's header", small, beside the Naira, for
    // as long as the song plays): a note, the song's title, its composer and album; the album first to go when it is tight.
    if (const musicplayer::ShopLine song = musicplayer::CurrentShopLine(); !song.title.empty() && !v.loading && v.lobby.cards.empty()) {
        const float size = layout.detailSize, small = layout.detailSize * 0.82f, note = layout.detailSize * 0.9f;
        const float room = title.Width() - c.Width(v.header, layout.titleSize * 1.12f) - 32.0f;
        const float titleWidth = c.Width(song.title, size) + 2.0f;
        float byWidth = song.by.empty() ? 0.0f : c.Width(song.by, small) + 2.0f;
        float width = note + 6.0f + titleWidth + (byWidth > 0.0f ? 10.0f + byWidth : 0.0f);
        if (width > room && byWidth > 0.0f) {
            width -= 10.0f + byWidth;
            byWidth = 0.0f;
        }
        width = std::min(width, room);
        if (width > note + 6.0f + 60.0f) {
            const float left = title.right - width, mid = (title.top + title.bottom) * 0.5f;
            const float stem = left + note * 0.62f, thick = std::max(1.0f, 2.0f * c.scale);
            c.draw->AddCircleFilled(c.At(left + note * 0.36f, mid + note * 0.3f), note * 0.27f * c.scale, kDust);
            c.draw->AddLine(c.At(stem, mid + note * 0.3f), c.At(stem, mid - note * 0.48f), kDust, thick);
            c.draw->AddLine(c.At(stem, mid - note * 0.48f), c.At(stem + note * 0.34f, mid - note * 0.26f), kDust, thick);
            const float x = left + note + 6.0f;
            const float titleRight = byWidth > 0.0f ? x + titleWidth : title.right;
            c.Line(song.title, {x, title.top, titleRight, title.bottom}, size, kDust);
            if (byWidth > 0.0f) c.Line(song.by, {titleRight + 10.0f, title.top, title.right, title.bottom}, small, kMuted);
            title.right = left - 16.0f;
        }
    }
    c.Title(v.header, title, layout.titleSize * 1.12f, kGold);
    c.Fill({layout.header.left + kPanelSlant * 0.6f, title.bottom, layout.header.right, title.bottom + 3.0f}, kRule);
    Rise(c, panelStart, motion, now, 0, 30.0f);

    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    if (v.loading && v.totalItems == 0) {
        DrawLoading(c, layout, v);
        DrawStopRevealOver(c, layout, v, seat, now, true);  // a stop's fight: its reveal on the fight's loading card
        c.draw->PopClipRect();
        return;
    }
    if (v.browse) {
        DrawBrowse(c, layout, v, selected);  // Browse Hosts: its own footer
        c.draw->PopClipRect();
        return;
    }
    if (v.panel == nativemenu::Panel::Waiting && v.totalItems == 0) {
        // A waiting screen (the user's quick pick in the Smaller Improvements workshop, 2026-12-09: "do"): a turning ring, what
        // it waits for and the seconds waited; B cancels where it can (the footer).
        WaitClock& clock = g_wait[seat == 1 ? 1 : 0];
        if (const std::string key = matchui::MotionKey(v); clock.key != key) clock = {key, now};
        DrawWaiting(c, layout, v, static_cast<float>(now - clock.at));
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(FooterPrompts(v, nullptr), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    if (!v.lobby.cards.empty()) {
        DrawLobby(c, layout, v);  // its action bar stands for the footer's prompts
        c.draw->PopClipRect();
        return;
    }
    // ONLINE CO-OP's doors (the Online view, 2026-12-24): its own boxes; the footer's usual prompts.
    if (v.doors) {
        const int start = c.draw->VtxBuffer.Size;
        DrawDoors(c, layout, v);
        Rise(c, start, motion, now, 1, 18.0f);
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(FooterPrompts(v, selected), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    // MOD SETTINGS' STEAM LINK (the Season Shop): its own card and buttons.
    if (v.steamLink) {
        const int start = c.draw->VtxBuffer.Size;
        DrawSteamLink(c, layout, v);
        Rise(c, start, motion, now, 1, 18.0f);
        std::vector<Prompt> row;
        if (!v.steamLink->linked && !v.steamLink->url.empty()) AddPrompt(row, v, "A", "Open in this PC's browser");
        if (!v.steamLink->linked) AddPrompt(row, v, "Y", "New code");
        AddPrompt(row, v, "B", "Back");
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(row, footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    // The refined LEADERBOARDS' screens (board_menus.h), each with its own buttons in the footer.
    if (v.board || v.boardRuns || v.nameKeys || v.welcome) {
        std::vector<Prompt> row;
        if (v.board) {
            DrawBoard(c, layout, v, motion, now);
            row = BoardPrompts(v);
        } else if (v.boardRuns) {
            DrawBoardRun(c, layout, v, motion, now);
            row = BoardRunPrompts(v);
        } else if (v.nameKeys) {
            DrawNameKeys(c, layout, v, motion, now);
            AddPrompt(row, v, "A", "Type");
            AddPrompt(row, v, "START", "Done");
            AddPrompt(row, v, "B", "Back");
        } else {
            DrawWelcome(c, layout, v, motion, now);
            AddPrompt(row, v, "A", "Choose");
        }
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(row, footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    if (v.confirm) {
        const int start = c.draw->VtxBuffer.Size;
        DrawConfirmCard(c, layout, v);
        Rise(c, start, motion, now, 1, 18.0f);
        const auto word = [](std::string s) {
            for (std::size_t i = 1; i < s.size(); ++i) s[i] = static_cast<char>(std::tolower(static_cast<unsigned char>(s[i])));
            return s;
        };
        prompts::Footer f;
        f.confirmIsB = v.confirmIsB;
        f.input = v.input;
        f.confirmKey = v.confirmKey;
        f.backKey = v.backKey;
        if (selected) f.choose = word(selected->label);
        if (v.rows.size() > 1) f.back = word(v.rows[1].label);
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(prompts::Build(f), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    if (v.stats && v.totalItems > 0) {
        const int start = c.draw->VtxBuffer.Size;
        DrawStats(c, layout, v);
        Rise(c, start, motion, now, 1, 18.0f);
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(FooterPrompts(v, selected), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    if (v.splitPick) {
        DrawSplitPick(c, layout, v, motion, now);  // both players' CHARACTERS: its own footer
        c.draw->PopClipRect();
        return;
    }
    if (v.shop) {
        DrawShop(c, layout, v, motion, now, seat);  // the main menu SHOP's shelf: its own footer
        DrawMessageStrip(c, layout);
        c.draw->PopClipRect();
        return;
    }
    if (v.runShop) {
        // The run's shop's shelves; a refine's reveal over them after its buy, its footer over both.
        DrawRunShop(c, layout, v, motion, now, seat);
        DrawStopRevealOver(c, layout, v, seat, now, false);
        DrawRefineReveal(c, layout, v, seat, now);
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        DrawMessageStrip(c, layout);
        c.Prompts(RunShopPrompts(v, selected), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    if (v.perks) {
        DrawPerks(c, layout, v, motion, now);  // PERKS' cards: its own footer
        DrawMessageStrip(c, layout);
        c.draw->PopClipRect();
        return;
    }
    if (v.music) {
        DrawMusic(c, layout, v, motion, now);  // its own footer
        DrawMessageStrip(c, layout);
        c.draw->PopClipRect();
        return;
    }
    if (v.achievements && v.totalItems > 0) {
        DrawAchievements(c, layout, v, motion, now);  // its own footer
        DrawMessageStrip(c, layout);
        c.draw->PopClipRect();
        return;
    }
    // RANDOM's reveal (nativemenu::RandomDraw): the reel over the panel's body; a press ends it, the next one (or the screen by
    // itself, Screen::goAt) starts the run.
    if (v.randomDraw.id != 0) {
        ClearClock& clock = g_randomClock[seat == 1 ? 1 : 0];
        if (clock.id != v.randomDraw.id) clock = {v.randomDraw.id, now};
        const float total = nativemenu::kRandomReelSeconds;
        if (EndRequested(seat, v.randomDraw.id)) clock.at = std::min(clock.at, now - static_cast<double>(total) - 1.0);
        const float t = static_cast<float>(now - clock.at);
        const bool busy = t < total;
        MarkPlaying(seat, busy ? v.randomDraw.id : 0u);
        DrawRandomDraw(c, layout, v.randomDraw, t);
        prompts::Footer f;
        f.confirmIsB = v.confirmIsB;
        f.input = v.input;
        f.confirmKey = v.confirmKey;
        f.backKey = v.backKey;
        f.choose = busy ? "Skip" : "Go";
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        c.Prompts(prompts::Build(f), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    // The stage's end (nativemenu::StageClear): played over the panel; a press ends it, the next one goes on.
    if (v.stageClear.id != 0) {
        ClearClock& clock = g_clear[seat == 1 ? 1 : 0];
        if (clock.id != v.stageClear.id) clock = {v.stageClear.id, now};
        const float total = ClearSeconds(v.stageClear);
        if (EndRequested(seat, v.stageClear.id)) clock.at = std::min(clock.at, now - static_cast<double>(total) - 1.0);
        const float t = static_cast<float>(now - clock.at);
        const bool busy = t < total;
        MarkPlaying(seat, busy ? v.stageClear.id : 0u);
        DrawStageClear(c, layout, v, t);
        prompts::Footer f;
        f.confirmIsB = v.confirmIsB;
        f.input = v.input;
        f.confirmKey = v.confirmKey;
        f.backKey = v.backKey;
        f.choose = busy ? "Skip" : "Continue";
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        c.Prompts(prompts::Build(f), footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    // The run's end (nativemenu::RunEnd): played over the panel the same way; Y opens EVERY ARENA's rows, X the boards.
    if (v.runEnd.id != 0 && !v.compact) {
        ClearClock& clock = g_runEndClock[seat == 1 ? 1 : 0];
        if (clock.id != v.runEnd.id) clock = {v.runEnd.id, now};
        const float total = RunEndSeconds(v.runEnd);
        if (EndRequested(seat, v.runEnd.id)) clock.at = std::min(clock.at, now - static_cast<double>(total) - 1.0);
        const float t = static_cast<float>(now - clock.at);
        const bool busy = t < total;
        MarkPlaying(seat, busy ? v.runEnd.id : 0u);
        DrawRunEnd(c, layout, v, t);
        prompts::Footer f;
        f.confirmIsB = v.confirmIsB;
        f.input = v.input;
        f.confirmKey = v.confirmKey;
        f.backKey = v.backKey;
        f.choose = busy ? "Skip" : "Continue";
        for (const ViewRow& row : v.rows) {
            if (row.button == "X") f.x = row.label;
            if (row.button == "Y") f.y = row.label;
        }
        std::vector<Prompt> list = prompts::Build(f);
        // RB's WEAR IT: what the run's achievements gave (the Wardrobe out of the shop workshop's q-runend).
        for (const ViewRow& row : v.rows) {
            if (row.button == "RB") AddPrompt(list, v, "RB", row.label);
        }
        Rect footer = layout.footer;
        footer.right -= kPanelSlant * 1.25f;
        c.Prompts(list, footer, layout.detailSize * 0.85f, kMuted);
        c.draw->PopClipRect();
        return;
    }
    // A style stage's boxes: the roulette's band over the list, the loot under it once the roulette has played.
    Layout body = layout;
    bool rouletteBusy = false;
    if (v.roulette.id != 0) {
        RouletteClock& clock = g_roulette[seat == 1 ? 1 : 0];
        if (clock.id != v.roulette.id) clock = {v.roulette.id, now};
        if (EndRequested(seat, v.roulette.id)) clock.at = std::min(clock.at, now - static_cast<double>(RouletteSeconds(v.roulette)) - 1.0);
        const float band = intermissionlayout::RouletteBand(v.compact, v.roulette.Lanes());
        const int start = c.draw->VtxBuffer.Size;
        DrawRoulette(c, intermissionlayout::RouletteRect(layout, band), v, now, clock.at);
        Rise(c, start, motion, now, 1, 18.0f);
        body = intermissionlayout::BelowRoulette(layout, band);
        rouletteBusy = now - clock.at < static_cast<double>(RouletteSeconds(v.roulette)) + 0.15;
        MarkPlaying(seat, rouletteBusy ? v.roulette.id : 0u);
    }
    if (v.portraits) {
        DrawPortraits(c, layout, v, motion, now);
    } else if (v.panel == nativemenu::Panel::Route && !v.map.layers.empty()) {
        DrawRunMap(c, layout, v, selected);
    } else if (!rouletteBusy) {
        int listed = 0, cells = 0, order = 1;
        UpdateBuyTick(v, seat, now);
        for (const ViewRow& row : v.rows) {
            const int start = c.draw->VtxBuffer.Size;
            // An upgrade just bought keeps its price on its tile while its lines tick over.
            if (const std::string price = row.cell ? BuyTickPrice(seat, row, now) : std::string(); !price.empty()) {
                ViewRow shown = row;
                shown.detail = price;
                DrawRow(c, body, v, shown, body.Row(row.cell ? cells++ : listed++, row.cell));
            } else {
                DrawRow(c, body, v, row, body.Row(row.cell ? cells++ : listed++, row.cell));
            }
            Rise(c, start, motion, now, order++, 18.0f);
            if (row.selected) Slide(c, start, motion, now);
        }
        const int first = v.oneTab ? v.listFrom : v.grid, count = (v.oneTab ? v.listTo : v.totalItems) - first;
        if (listed > 0 && count > listed) {
            const float heightShown = body.Row(listed - 1, false).bottom - body.list.top;
            const float unit = heightShown / count;
            const float y = body.list.top + (v.firstListed - first) * unit;
            const float x = body.list.right + 3.0f;
            c.Fill({x, body.list.top, x + 3.0f, body.list.top + heightShown}, kRule);
            c.Fill({x, y, x + 3.0f, y + listed * unit}, kGold);
        }
        const int restStart = c.draw->VtxBuffer.Size;
        DrawTabs(c, body, v, selected);
        DrawDescription(c, body, v, selected, listed, seat);
        Rise(c, restStart, motion, now, 2, 18.0f);
    }
    // A stop choice's reveal over the screen after it; a press ends it.
    DrawStopRevealOver(c, layout, v, seat, now, false);
    // A refine's reveal over the screen after it; a press skips, the next closes it.
    DrawRefineReveal(c, layout, v, seat, now);
    // The footer's buttons keep clear of the panel's slanted bottom right corner.
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    DrawMessageStrip(c, layout);
    c.Prompts(FooterPrompts(v, selected, rouletteBusy), footer, layout.detailSize * 0.85f, kMuted);
    c.draw->PopClipRect();
}

}  // namespace rmre5::matchui
