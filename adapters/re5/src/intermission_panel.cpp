#include "intermission_panel.h"

#include "gun_looks.h"
#include "icons.h"
#include "imgui.h"
#include "intermission_layout.h"
#include "intermission_view.h"
#include "lobby_layout.h"
#include "match_ui.h"
#include "overlay.h"
#include "portraits.h"
#include "rm/economy.h"
#include "run_map_layout.h"
#include "ui_glyphs.h"
#include "ui_prompts.h"
#include "vote_draw.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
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
constexpr ImU32 kSeatColour[2] = {IM_COL32(240, 138, 36, 255), IM_COL32(110, 186, 255, 255)};
// A map's tier colours (1..3; 0 a boss's).
constexpr ImU32 kTier[4] = {IM_COL32(226, 65, 44, 255), IM_COL32(201, 167, 138, 255), IM_COL32(233, 193, 112, 255),
                            IM_COL32(226, 65, 44, 255)};

ImU32 Fade(ImU32 c, float alpha) {
    const float a = static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) * alpha;
    return (c & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(a, 0.0f, 255.0f)) << IM_COL32_A_SHIFT);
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
    void CentredLines(const std::string& text, Rect r, float size, ImU32 color, int lines) const {
        ImFont* font = Font(size);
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
        return Font(size)->CalcTextSizeA(size, FLT_MAX, width, text.c_str()).y;
    }
    void Block(const std::string& text, Rect r, float size, ImU32 color, float scroll = 0.0f) const {
        if (text.empty() || r.Height() <= 0 || r.Width() <= 0) return;
        const ImVec2 a = At(r.left, r.top), b = At(r.right, r.bottom);
        const ImVec4 clip(a.x, a.y, b.x, b.y);
        draw->AddText(Font(size), size * scale, At(r.left, r.top - scroll), color, text.c_str(), nullptr, r.Width() * scale, &clip);
    }
    bool Icon(const std::string& name, float left, float top, float size, ImU32 tint) const {
        if (name.empty()) return false;
        auto* device = overlay::FrameDevice();
        const auto tex = device ? icons::Texture(device, name) : 0;
        if (!tex) return false;
        draw->AddImage(static_cast<ImTextureID>(tex), At(left, top), At(left + size, top + size), {0, 0}, {1, 1}, tint);
        return true;
    }
    // An item's own picture (the game's, from its item sheet) in a square; false when it has none (its icon then). The
    // pictures are drawn as the game draws them: a little larger than their square's middle, no tint but the fade.
    bool ItemPicture(std::uint32_t item, float left, float top, float size, ImU32 tint = IM_COL32(255, 255, 255, 255)) const {
        if (item == 0) return false;
        gunlooks::MenuPicture p;
        if (!gunlooks::MenuPictureOf(overlay::FrameDevice(), item, p)) return false;
        draw->AddImage(static_cast<ImTextureID>(p.texture), At(left, top), At(left + size, top + size), {p.u0, p.v0}, {p.u1, p.v1}, tint);
        return true;
    }
    // The row's picture if it is an item, else its icon.
    bool ItemOrIcon(const ViewRow& row, float left, float top, float size, ImU32 iconTint, ImU32 pictureTint = IM_COL32(255, 255, 255, 255)) const {
        if (ItemPicture(row.gameItem, left, top, size, pictureTint)) return true;
        return Icon(row.icon, left, top, size, iconTint);
    }
    void Glyph(prompts::Glyph g, float left, float top, float size) const { glyphs::Draw(draw, At(left, top), size * scale, g); }
    // A screen's button ("X", "RB", "A") as its player sees it now: the pad's glyph or the keyboard's key (the mouse's
    // Click for A). Its width; 0 for none. `right`: `left` is the button's right edge.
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
    // A row of button prompts in `r`, right-aligned (or from its left).
    void Prompts(const std::vector<Prompt>& row, Rect r, float size, ImU32 color, bool fromLeft = false) const {
        glyphs::DrawRow(draw, Font(size), size * scale, At(r.left, 0).x, At(r.right, 0).x, At(0, (r.top + r.bottom) * 0.5f).y, row,
                        color, fromLeft);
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
        return true;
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

ImU32 LabelColor(const ViewRow& row) {
    if (row.locked) return row.cell ? kMuted : kShort;
    const unsigned rgb = row.argb & 0xffffff;
    if (rgb == 0 || rgb == 0xffffff) return kPaper;
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

// The shop's tile (Shop B): its icon over its name, an upgrade's levels, its price; a shortcut's button in its corner.
void DrawTile(const Canvas& c, const Layout& layout, const View& v, const ViewRow& row, Rect box) {
    c.Slab(box, row.selected ? kGold : kCell, kTileSlant);
    c.SlabFrame(box, row.selected ? kGold : kRowLine, kTileSlant, row.selected ? 2.0f : 1.0f);
    const bool bought = row.detail == "BOUGHT";
    const ImU32 name = row.selected ? kInk : bought ? kMuted : row.locked ? kShort : LabelColor(row);
    const float h = box.Height(), pad = std::max(4.0f, h * 0.06f);
    const float icon = row.gameItem ? std::min(h * 0.42f, 62.0f) : std::min(h * 0.3f, 44.0f);
    c.ItemOrIcon(row, (box.left + box.right - icon) * 0.5f, box.top + pad * (row.gameItem ? 0.8f : 1.4f), icon,
                 bought ? IM_COL32(255, 255, 255, 110) : IM_COL32(255, 255, 255, 255),
                 bought ? IM_COL32(255, 255, 255, 110) : IM_COL32(255, 255, 255, 255));
    const float nameSize = std::max(12.0f, layout.rowSize * 0.68f), small = std::max(11.0f, layout.detailSize * 0.68f);
    const float nameTop = box.top + pad * 1.6f + icon;
    const float priceSize = layout.detailSize * 0.8f;
    const float priceTop = box.bottom - pad - priceSize;
    const float levelTop = row.level.empty() ? priceTop : priceTop - small - 1.0f;
    c.CentredLines(row.label, {box.left + pad, nameTop, box.right - pad, levelTop}, nameSize, name, 2);
    if (!row.level.empty()) c.Centred(row.level, {box.left + pad, levelTop, box.right - pad, levelTop + small}, small, row.selected ? kInk : kGreen);
    const ImU32 price = row.selected ? kInk : bought ? kMuted : row.locked ? kShort : kDust;
    c.Centred(row.detail, {box.left + pad, priceTop, box.right - pad, box.bottom - pad}, priceSize, price);
    if (!row.button.empty()) {
        const float size = std::min(22.0f, h * 0.17f);
        c.Button(v, row.button, box.right - 4.0f, box.top + 4.0f, size, true);
    }
}

void DrawRow(const Canvas& c, const Layout& layout, const View& v, const ViewRow& row, Rect box) {
    if (row.cell && v.panel == nativemenu::Panel::Shop) {
        DrawTile(c, layout, v, row, box);
        return;
    }
    const float slant = row.cell ? kTileSlant : kRowSlant;
    c.Slab(box, row.selected ? kGold : row.cell ? kCell : kRow, slant);
    c.SlabFrame(box, row.selected ? kGold : kRowLine, slant);
    // The cursor's row is the accent's slab, its words dark on it.
    const ImU32 color = row.selected ? kInk : LabelColor(row);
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
        if (!c.ItemPicture(row.gameItem, box.left + 1.0f, top + 1.0f, tile - 2.0f))
            c.Icon(row.icon, box.left + tile * 0.15f, top + tile * 0.15f, tile * 0.7f, IM_COL32(255, 255, 255, 255));
        box.left += tile + 12.0f;
    } else if (c.ItemOrIcon(row, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize, color)) {
        box.left += iconSize + 9.0f;
    }
    // A shortcut's button at the row's end.
    if (!row.button.empty()) {
        const float size = std::min(26.0f, box.Height() * 0.55f);
        const float w = c.Button(v, row.button, box.right, (box.top + box.bottom - size) * 0.5f, size, true);
        if (w > 0.0f) box.right -= w + 10.0f;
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
            const float detailWidth = std::min(c.Width(row.detail, layout.detailSize) + 1.0f, box.Width() * 0.48f);
            c.Line(row.detail, {box.right - detailWidth, box.top, box.right, box.bottom}, layout.detailSize, color, true);
            box.right -= detailWidth + 12.0f;
        }
    }
    if (!row.level.empty() && box.Height() >= layout.rowSize + layout.detailSize * 0.7f) {
        // A second small line under the name (a reward's kind).
        const float small = layout.detailSize * 0.66f, top = (box.top + box.bottom - layout.rowSize - small - 2.0f) * 0.5f;
        c.Line(row.label, {box.left, top, box.right, top + layout.rowSize}, layout.rowSize, color);
        c.Line(row.level, {box.left, top + layout.rowSize + 2.0f, box.right, top + layout.rowSize + 2.0f + small}, small, kMuted);
        return;
    }
    c.Line(row.label, box, layout.rowSize, color);
}

// Paging retains the user's chosen type size even on one couch viewport.
// Each controller owns its page; changing items starts the new description at the top.
struct DetailPage {
    std::string owner, header, text;
    unsigned buttons = 0;
    int page = 0;
};
DetailPage g_detailPages[2];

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
    if (v.stage >= 0) {
        if (const auto stage = portraits::Stage(overlay::FrameDevice(), v.stage); stage.texture) {
            const float height = std::min(box.Width() / portraits::kStageAspect, box.Height() * 0.45f);
            c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(box.left, box.top), c.At(box.right, box.top + height),
                             {stage.u0, stage.v0}, {stage.u1, stage.v1});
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
        c.Line(rm::NairaText(selected->price), price, size, kGold, true);
        const bool afford = selected->price <= v.money;
        c.Line(afford ? "You keep" : "Short by", keep, size, kMuted);
        c.Line(rm::NairaText(afford ? v.money - selected->price : selected->price - v.money), keep, size, afford ? kPaper : kShort, true);
        box.bottom = price.top - 10.0f;
    }
    // A reward's or a shop item's icon, large, beside its name.
    float iconSide = 0.0f;
    if ((v.panel == nativemenu::Panel::Reward || v.panel == nativemenu::Panel::Shop || v.panel == nativemenu::Panel::Inventory) && selected &&
        (!selected->icon.empty() || selected->gameItem) && v.stage < 0) {
        iconSide = selected->gameItem ? (v.compact ? 56.0f : 96.0f) : (v.compact ? 40.0f : 64.0f);
        c.Fill({box.left, box.top, box.left + iconSide, box.top + iconSide}, kCell);
        c.Frame({box.left, box.top, box.left + iconSide, box.top + iconSide}, LabelColor(*selected));
        if (!c.ItemPicture(selected->gameItem, box.left + 2.0f, box.top + 2.0f, iconSide - 4.0f))
            c.Icon(selected->icon, box.left + iconSide * 0.14f, box.top + iconSide * 0.14f, iconSide * 0.72f, IM_COL32(255, 255, 255, 255));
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
    const float gap = selected && !v.help.empty() ? (v.compact ? 7.0f : 13.0f) : 0.0f;
    const float helpHeight = v.help.empty() ? 0.0f : c.WrappedHeight(v.help, layout.helpSize, box.Width());
    auto& state = g_detailPages[seat];
    if (nameHeight + gap + helpHeight > box.Height()) {
        const std::string text = selected ? selected->label + "\n" + v.help : v.help;
        const float size = layout.helpSize;
        const float footerHeight = layout.detailSize + 5.0f;
        const int lines = std::max(1, static_cast<int>((box.Height() - footerHeight) / size));
        const float pageHeight = lines * size;
        const int count = std::max(1, static_cast<int>(std::ceil(c.WrappedHeight(text, size, box.Width()) / pageHeight)));
        // The shop's bumpers change its category: its long texts page with the keyboard's keys only.
        const bool bumpers = v.categories.empty();
        const unsigned buttons = bumpers ? DetailButtons(v.pad, v.keyboard) : 0u;
        if (state.owner != v.owner || state.header != v.header || state.text != text) {
            state = {v.owner, v.header, text, buttons, 0};
        }
        const unsigned press = buttons & ~state.buttons;
        state.buttons = buttons;
        state.page = std::clamp(state.page + (press == 2) - (press == 1), 0, count - 1);
        c.Block(text, {box.left, box.top, box.right, box.top + pageHeight}, size, kPaper, state.page * pageHeight);
        const Rect foot{box.left, box.bottom - footerHeight, box.right, box.bottom};
        const std::string pageText = std::to_string(state.page + 1) + " / " + std::to_string(count);
        std::vector<Prompt> paging;
        if (v.input == prompts::Input::Pad && v.pad != -1 && bumpers) paging.push_back({Glyph::LB, Glyph::RB, pageText});
        else if (v.keyboard && v.input != prompts::Input::Pad) paging.push_back({Glyph::Key, Glyph::Key, pageText, "PgUp", "PgDn"});
        else paging.push_back({Glyph::None, Glyph::None, pageText});
        c.Prompts(paging, foot, layout.detailSize * 0.85f, kGold);
        return;
    }
    state.text.clear();
    if (selected) {
        c.Block(selected->label, {nameBox.left, nameBox.top, nameBox.right, nameBox.top + labelHeight}, layout.rowSize, LabelColor(*selected));
        if (iconSide > 0.0f && !selected->level.empty()) {
            const float top = nameBox.top + labelHeight + 2.0f;
            c.Line(selected->level, {nameBox.left, top, nameBox.right, top + layout.detailSize}, layout.detailSize * 0.8f,
                   v.panel == nativemenu::Panel::Shop ? kGreen : kMuted);
        }
        box.top += nameHeight + gap;
    }
    c.Block(v.help, box, layout.helpSize, kPaper);
}

// The shop's tab row (Shop B): LB, the categories (the cursor's lit), RB.
void DrawTabs(const Canvas& c, const Layout& layout, const View& v, const ViewRow* selected) {
    const Rect r = layout.tabs;
    if (r.Height() <= 0.0f || v.categories.empty()) return;
    const float glyph = r.Height() * 0.78f, size = std::min(layout.detailSize * 0.78f, r.Height() * 0.55f);
    float x = r.left;
    x += c.Button(v, "LB", x, (r.top + r.bottom - glyph) * 0.5f, glyph) + 8.0f;
    const std::string current = selected ? selected->category : std::string();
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
void DrawRunMap(const Canvas& c, const Layout& panel, const View& v, const ViewRow* selected, const ViewRow* second = nullptr,
                bool details = true) {
    using nativemenu::MapNode;
    const bool split = second != nullptr || !details;
    const auto l = runmaplayout::Make(panel, v.map, split ? false : v.compact);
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
        if (!v.map.note.empty()) c.Line(v.map.note, l.legend, small, kMuted, true);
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
        if (node.boss) {
            c.Fill(picture, Fade(IM_COL32(70, 22, 12, 255), alpha));
            const float s = std::min(picture.Height() * 0.62f, 26.0f);
            c.Icon("crown", (r.left + r.right - s) * 0.5f, (picture.top + picture.bottom - s) * 0.5f, s, Fade(IM_COL32(255, 210, 190, 255), alpha));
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
        if ((split || v.map.votes[0] >= 0 || v.map.votes[1] >= 0) && node.state == MapNode::State::Choice) {
            // Each player's vote under the arena it is for (online: the partner's, 2026-11-30, the user: "map vote online is
            // not a vote, host always has last word").
            float chipX = r.left;
            for (int s = 0; s < 2; ++s) {
                if (v.map.votes[s] != node.item || node.item < 0) continue;
                const std::string tag = "P" + std::to_string(s + 1) + " VOTED";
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
        if (node.state == MapNode::State::Here) {
            const char* you = "YOU ARE HERE";
            const float w = c.Width(you, small * 0.9f) + 10.0f, top = r.top - small - 6.0f;
            const Rect chip{(r.left + r.right - w) * 0.5f, top, (r.left + r.right + w) * 0.5f, top + small + 3.0f};
            c.Fill(chip, kGold);
            c.Centred(you, chip, small * 0.9f, kInk);
        }
    }
    if (!details) return;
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

// A player's card (Lobby B refined): the bust, who and their state, the character and skin, the perks with their
// rarity, a line at the foot.
void DrawLobbyCard(const Canvas& c, const Layout& panel, const nativemenu::LobbyCard& card, Rect box, bool compact) {
    c.Slab(box, kRow, kRowSlant);
    c.SlabFrame(box, card.mine ? kGold : kRowLine, kRowSlant, 2.0f);
    const float pad = compact ? 8.0f : 14.0f;
    const Rect in{box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    const float side = std::min(in.Height(), in.Width() * 0.38f);
    const Rect bust{in.left, in.top, in.left + side, in.top + side};
    c.Fill(bust, kCell);
    bool drawn = false;
    if (card.portrait >= 0) {
        if (const auto portrait = portraits::Get(overlay::FrameDevice(), card.portrait); portrait.texture) {
            const Rect uv = intermissionlayout::SquarePortraitUV(static_cast<float>(portrait.width), static_cast<float>(portrait.height));
            c.draw->AddImage(static_cast<ImTextureID>(portrait.texture), c.At(bust.left, bust.top), c.At(bust.right, bust.bottom),
                             {uv.left, uv.top}, {uv.right, uv.bottom});
            drawn = true;
        }
    }
    if (!drawn) c.Centred("?", bust, side * 0.4f, kRule);
    c.Frame(bust, kRule);
    const Rect text{bust.right + pad, in.top, in.right, in.bottom};
    const float small = panel.detailSize * 0.72f;
    const ImU32 stateColor = card.ready ? kGreen : IM_COL32(255, 199, 77, 255);
    float chipLeft = text.right;
    if (!card.state.empty()) {
        const float w = c.Width(card.state, small) + 18.0f;
        chipLeft = text.right - w;
        Chip(c, card.state, chipLeft, text.top, small, stateColor);
    }
    c.Line(card.who, {text.left, text.top, chipLeft - 6.0f, text.top + small + 8.0f}, small, kMuted);
    float y = text.top + small + (compact ? 12.0f : 20.0f);
    if (!card.character.empty()) {
        const float big = panel.rowSize * 1.05f;
        c.Line(card.character, {text.left, y, text.right, y + big + 2.0f}, big, kPaper);
        y += big + 4.0f;
        if (!card.skin.empty()) {
            c.Line(card.skin, {text.left, y, text.right, y + small + 2.0f}, small, kMuted);
            y += small + 4.0f;
        }
        y += compact ? 4.0f : 12.0f;
    }
    const float footH = card.footnote.empty() ? 0.0f : c.WrappedHeight(card.footnote, small, text.Width());
    const float footTop = in.bottom - footH;
    const float perkSize = panel.detailSize * 0.8f, icon = perkSize + 4.0f, lineH = icon + (compact ? 3.0f : 8.0f);
    for (const nativemenu::LobbyPerk& perk : card.perks) {
        if (y + icon > footTop - 4.0f) break;
        c.Icon(perk.icon, text.left, y, icon, IM_COL32(255, 255, 255, 255));
        const float rarityW = c.Width(perk.rarity, small) + 2.0f;
        c.Line(perk.rarity, {text.right - rarityW, y, text.right, y + icon}, small, FromArgb(perk.color, kMuted), true);
        c.Line(perk.name, {text.left + icon + 8.0f, y, text.right - rarityW - 8.0f, y + icon}, perkSize, kPaper);
        y += lineH;
    }
    if (footH > 0.0f) c.Block(card.footnote, {text.left, footTop, text.right, in.bottom + 2.0f}, small, kMuted);
}

// The Rogue lobby (Lobby B refined): the first arena's picture with its name and chips, the two cards, the action bar.
void DrawLobby(const Canvas& c, const Layout& panel, const View& v) {
    const auto actions = LobbyActions(v);
    const auto l = lobbylayout::Make(panel, static_cast<int>(actions.size()), v.compact);
    c.Fill(l.banner, kCell);
    if (c.Picture(v.lobby.stage, l.banner, IM_COL32(255, 255, 255, 190))) {
        // Dark on the left for the words, the picture clear on the right.
        c.draw->AddRectFilledMultiColor(c.At(l.banner.left, l.banner.top), c.At(l.banner.right, l.banner.bottom), IM_COL32(14, 9, 5, 235),
                                        IM_COL32(14, 9, 5, 30), IM_COL32(14, 9, 5, 30), IM_COL32(14, 9, 5, 235));
    }
    c.Frame(l.banner, kRule);
    const float pad = v.compact ? 8.0f : 18.0f;
    const float titleSize = panel.titleSize * (v.compact ? 0.62f : 0.78f), small = panel.detailSize * 0.72f;
    c.Line(v.lobby.title, {l.banner.left + pad, l.banner.top + pad * 0.7f, l.banner.right - pad, l.banner.top + pad * 0.7f + titleSize + 4.0f},
           titleSize, kPaper);
    float x = l.banner.left + pad;
    const float chipTop = l.banner.bottom - pad * 0.7f - small - 8.0f;
    for (const std::string& chip : v.lobby.chips) {
        if (x + c.Width(chip, small) + 18.0f > l.banner.right - pad) break;
        x += Chip(c, chip, x, chipTop, small, kGold) + 8.0f;
    }
    for (std::size_t i = 0; i < 2 && i < v.lobby.cards.size(); ++i) DrawLobbyCard(c, panel, v.lobby.cards[i], l.cards[i], v.compact);
    // The bar: each action's button and word; one that is done or closed now is dimmed.
    const float word = panel.detailSize * 0.82f;
    for (std::size_t i = 0; i < actions.size(); ++i) {
        const ViewRow& row = *actions[i];
        const Rect r = l.actions[i];
        c.Slab(r, row.selected ? kGold : kRow, kChipSlant);
        c.SlabFrame(r, row.selected ? kGold : kRowLine, kChipSlant, row.selected ? 2.0f : 1.0f);
        const float size = r.Height() * 0.6f;
        float left = r.left + 9.0f + kChipSlant * 0.5f;
        if (const float w = c.Button(v, row.button, left, (r.top + r.bottom - size) * 0.5f, size); w > 0.0f) left += w + 10.0f;
        c.Line(row.label, {left, r.top, r.right - 8.0f, r.bottom}, word, row.locked ? kMuted : row.selected ? kInk : kPaper);
        if (row.locked) c.Slab(r, IM_COL32(20, 13, 8, 130), kChipSlant);
    }
    c.Line(v.lobby.note, {l.note.left + 8.0f, l.note.top, l.note.right, l.note.bottom}, small, kMuted, true);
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
    const float y = picture.bottom + 18.0f;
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
std::vector<Prompt> FooterPrompts(const View& v, const ViewRow* selected) {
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
        case Panel::Reward: f.choose = open ? "Take" : ""; break;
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
    return prompts::Build(f);
}

}  // namespace

// Split screen's vote on one map (2026-11-29): the map across the whole screen, both players' cursors on it, each
// player's half under it with the arena they look at (or have voted for) and their own buttons.
void DrawSplitRoute(const View* first, const View* second) {
    const View* seats[2] = {first, second};
    const View* any = first && !first->map.layers.empty() ? first : second && !second->map.layers.empty() ? second : nullptr;
    if (!any) return;
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f) return;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, (display.x - 1280.0f * k) * 0.5f, (display.y - 720.0f * k) * 0.5f};
    const Layout panel = runmaplayout::SplitRoutePanel(any->textSize);
    c.draw->PushClipRect(c.At(0, 0), c.At(1280.0f, 720.0f), true);
    c.Fill({0, 0, 1280, 720}, IM_COL32(0, 0, 0, 130));
    c.Fill(panel.panel, kPanel);
    c.Frame(panel.panel, kRule);
    c.Line("NEXT ROUTE   VOTE", panel.header, panel.titleSize, kGold);
    c.Fill({panel.header.left, panel.header.bottom, panel.header.right, panel.header.bottom + 1.0f}, kRule);
    const auto selectedOf = [](const View* v) -> const ViewRow* {
        if (!v || v->panel != nativemenu::Panel::Route || v->map.layers.empty()) return nullptr;
        for (const ViewRow& row : v->rows) {
            if (row.selected) return &row;
        }
        return nullptr;
    };
    const ViewRow* cursors[2] = {selectedOf(first), selectedOf(second)};
    View map = *any;
    map.compact = false;
    // A player who voted has no cursor: their vote's chip shows on the map.
    DrawRunMap(c, panel, map, cursors[0], cursors[1], false);
    const auto halves = runmaplayout::SplitRouteHalves(panel, runmaplayout::Make(panel, map.map, false));
    const float small = std::max(11.0f, panel.detailSize * 0.7f);
    for (int s = 0; s < 2; ++s) {
        const Rect h = halves.seat[s];
        const View* v = seats[s];
        const ViewRow* row = cursors[s];
        c.Fill(h, kBox);
        c.Frame(h, Fade(kSeatColour[s], 0.8f), 2.0f);
        const Rect band{h.left, h.top, h.right, h.top + panel.detailSize + 10.0f};
        c.Fill(band, Fade(kSeatColour[s], 0.22f));
        const int vote = map.map.votes[s];
        const bool voted = vote >= 0;
        c.Line("PLAYER " + std::to_string(s + 1), {band.left + 10.0f, band.top, band.right, band.bottom}, panel.detailSize, kSeatColour[s]);
        c.Line(voted ? "VOTED" : "CHOOSING", {band.left, band.top, band.right - 10.0f, band.bottom}, small, voted ? kGreen : kMuted, true);
        const float pad = 12.0f;
        Rect body{h.left + pad, band.bottom + pad * 0.6f, h.right - pad, h.bottom - pad};
        // The arena: the player's cursor, or the one they voted for.
        std::string name, detail, help;
        int stage = -1;
        if (row) {
            name = row->label;
            detail = row->detail;
            help = v->help;
            stage = v->stage;
        } else if (voted) {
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
        const float picH = std::min(body.Height() - 40.0f, 96.0f), picW = picH * portraits::kStageAspect;
        float textLeft = body.left;
        if (stage >= 0 && picW < body.Width() * 0.5f) {
            const Rect pic{body.left, body.top, body.left + picW, body.top + picH};
            if (c.Picture(stage, pic, IM_COL32(255, 255, 255, 255))) {
                c.Frame(pic, kSeatColour[s], 2.0f);
                textLeft = pic.right + 14.0f;
            }
        }
        float top = body.top;
        if (!name.empty()) {
            c.Line(name, {textLeft, top, body.right, top + panel.rowSize + 2.0f}, panel.rowSize, kSeatColour[s]);
            top += panel.rowSize + 4.0f;
        }
        if (!detail.empty()) {
            c.Line(detail, {textLeft, top, body.right, top + small + 2.0f}, small, kMuted);
            top += small + 6.0f;
        }
        const float footH = panel.detailSize + 6.0f;
        c.Block(help, {textLeft, top, body.right, body.bottom - footH}, panel.helpSize * 0.75f, kPaper);
        if (v && row) c.Prompts(FooterPrompts(*v, row), {body.left, body.bottom - footH, body.right, body.bottom}, panel.detailSize * 0.8f, kMuted);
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
                             {uv.right, uv.bottom}, row.locked ? IM_COL32(130, 122, 114, 255) : IM_COL32(255, 255, 255, 255));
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
    c.Title(title, {left, s.top + 10.0f, right, s.top + 10.0f + titleSize}, titleSize, kPaper);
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
    const float rowH = std::max(size * 1.75f, 28.0f);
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
        c.Icon(m.icon, left, y + (rowH - iconSize) * 0.5f, iconSize, kPaper);
        c.Line(m.name, {nameLeft, y, chipsLeft - 8.0f, y + rowH}, size, kPaper);
        // Its buttons: the pad's combo ("LB" "+" "RB"; a stick's click as a cap), or its key.
        float x = chipsLeft;
        const float chipTop = y + (rowH - chip) * 0.5f;
        if (v.input == prompts::Input::Pad) {
            for (std::size_t b = 0; b < m.pad.size(); ++b) {
                if (b > 0) {
                    c.Line("+", {x, y, x + size, y + rowH}, size * 0.9f, kMuted);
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
        c.Line(m.text, {textLeft, y, right, y + rowH}, size * 0.95f, kMuted);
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

// ---- A style stage's boxes (rm/style.h; the user, 2026-12-01: "the better the rank less worst boxes are in the roulette
// and on S+ you get 2 or 3 best loot boxes") ----
constexpr float kSpinSeconds = 3.4f;     // the roulette's spin, easing out onto the box it stops on
constexpr float kDropEvery = 0.28f;      // S+: the boxes come one after another ...
constexpr float kDropSeconds = 0.4f;     // ... each popping in this long

// When this seat's roulette started (a new id starts it again; a refresh of the screen does not).
struct RouletteClock {
    std::uint32_t id = 0;
    double at = 0.0;
};
RouletteClock g_roulette[2];

// How long the roulette plays before the loot shows (the spin, or S+'s boxes dropping in).
float RouletteSeconds(const nativemenu::Roulette& r) {
    return r.stops.empty() ? kDropEvery * static_cast<float>(std::max<std::size_t>(1, r.won.size())) + kDropSeconds : kSpinSeconds;
}

// One box: its tier's slab, a crate with its band, the tier's name under it. `won`: framed in gold and full; `dim`: one it
// did not stop on.
void DrawBoxTile(const Canvas& c, Rect t, std::uint32_t argb, const std::string& name, bool won, bool dim, float nameSize) {
    const ImU32 tier = FromArgb(argb, kMuted);
    const float a = dim ? 0.32f : 1.0f;
    c.Slab(t, Fade(tier, won ? 0.55f : 0.22f * a), kTileSlant);
    c.SlabFrame(t, won ? kGold : Fade(tier, 0.9f * a), kTileSlant, won ? 3.0f : 1.5f);
    const float w = t.Width(), h = t.Height() - nameSize - 6.0f;
    const float bw = w * 0.5f, bh = h * 0.42f;
    const float bx = (t.left + t.right - bw) * 0.5f, by = t.top + (h - bh) * 0.5f + h * 0.06f;
    const ImU32 crate = Fade(won ? kPaper : tier, a);
    c.Fill({bx, by, bx + bw, by + bh}, Fade(kCell, 0.9f * a));
    c.Frame({bx, by, bx + bw, by + bh}, crate, 2.0f);
    c.Fill({bx - bw * 0.08f, by - bh * 0.2f, bx + bw * 1.08f, by + bh * 0.05f}, crate);  // its lid
    c.Fill({(t.left + t.right) * 0.5f - bw * 0.09f, by - bh * 0.2f, (t.left + t.right) * 0.5f + bw * 0.09f, by + bh}, Fade(kGold, a));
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
    c.Line("RANK", {rank.left, rank.top, rank.right, rank.top + small + 2.0f}, small, kMuted);
    c.Title(r.rank.empty() ? "-" : r.rank, {rank.left, rank.top + small + 4.0f, rank.right, rank.bottom}, rank.Height() * 0.55f, kGold);
    const Rect strip{rank.right + 10.0f, band.top + 8.0f, band.right - kRowSlant - 6.0f, band.bottom - 8.0f};
    const float tileH = strip.Height(), tileW = std::max(40.0f, tileH * 0.9f), gap = v.compact ? 6.0f : 10.0f, pitch = tileW + gap;
    const float mid = (strip.left + strip.right) * 0.5f;
    const float nameSize = v.compact ? 11.0f : 14.0f;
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
        const float ownerWidth = std::min(c.Width(v.owner, layout.detailSize) + 2.0f, title.Width() * 0.35f);
        c.Line(v.owner, {title.right - ownerWidth, title.top, title.right, title.bottom}, layout.detailSize, kMuted, true);
        title.right -= ownerWidth + 16.0f;
    }
    if (v.money >= 0) {
        // The player's Naira beside the title, its sign before the amount.
        const std::string money = rm::NairaText(v.money);
        const float moneyWidth = c.Width(money, layout.titleSize * 0.85f) + 2.0f;
        c.Line(money, {title.right - moneyWidth, title.top, title.right, title.bottom}, layout.titleSize * 0.85f, kGold, true);
        title.right -= moneyWidth + 16.0f;
    }
    title.left += kPanelSlant * 0.6f;  // clear of the slanted corner
    c.Title(v.header, title, layout.titleSize * 1.12f, kGold);
    c.Fill({layout.header.left + kPanelSlant * 0.6f, title.bottom, layout.header.right, title.bottom + 3.0f}, kRule);
    Rise(c, panelStart, motion, now, 0, 30.0f);

    const ViewRow* selected = nullptr;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
    }
    if (v.loading && v.totalItems == 0) {
        DrawLoading(c, layout, v);
        c.draw->PopClipRect();
        return;
    }
    if (!v.lobby.cards.empty()) {
        DrawLobby(c, layout, v);  // its action bar stands for the footer's prompts
        c.draw->PopClipRect();
        return;
    }
    // A style stage's boxes: the roulette's band over the list, the loot under it once the roulette has played.
    Layout body = layout;
    bool rouletteBusy = false;
    if (v.roulette.id != 0) {
        RouletteClock& clock = g_roulette[seat == 1 ? 1 : 0];
        if (clock.id != v.roulette.id) clock = {v.roulette.id, now};
        const float band = intermissionlayout::RouletteBand(v.compact);
        const int start = c.draw->VtxBuffer.Size;
        DrawRoulette(c, intermissionlayout::RouletteRect(layout, band), v, now, clock.at);
        Rise(c, start, motion, now, 1, 18.0f);
        body = intermissionlayout::BelowRoulette(layout, band);
        rouletteBusy = now - clock.at < static_cast<double>(RouletteSeconds(v.roulette)) + 0.15;
    }
    if (v.portraits) {
        DrawPortraits(c, layout, v, motion, now);
    } else if (v.panel == nativemenu::Panel::Route && !v.map.layers.empty()) {
        DrawRunMap(c, layout, v, selected);
    } else if (!rouletteBusy) {
        int listed = 0, cells = 0, order = 1;
        for (const ViewRow& row : v.rows) {
            const int start = c.draw->VtxBuffer.Size;
            DrawRow(c, body, v, row, body.Row(row.cell ? cells++ : listed++, row.cell));
            Rise(c, start, motion, now, order++, 18.0f);
            if (row.selected) Slide(c, start, motion, now);
        }
        const int count = v.totalItems - v.grid;
        if (listed > 0 && count > listed) {
            const float heightShown = body.Row(listed - 1, false).bottom - body.list.top;
            const float unit = heightShown / count;
            const float y = body.list.top + (v.firstListed - v.grid) * unit;
            const float x = body.list.right + 3.0f;
            c.Fill({x, body.list.top, x + 3.0f, body.list.top + heightShown}, kRule);
            c.Fill({x, y, x + 3.0f, y + listed * unit}, kGold);
        }
        const int restStart = c.draw->VtxBuffer.Size;
        DrawTabs(c, body, v, selected);
        DrawDescription(c, body, v, selected, listed, seat);
        Rise(c, restStart, motion, now, 2, 18.0f);
    }
    // The footer's buttons keep clear of the panel's slanted bottom right corner.
    Rect footer = layout.footer;
    footer.right -= kPanelSlant * 1.25f;
    c.Prompts(FooterPrompts(v, selected), footer, layout.detailSize * 0.85f, kMuted);
    c.draw->PopClipRect();
}

}  // namespace rmre5::matchui
