#include "intermission_panel.h"

#include "icons.h"
#include "imgui.h"
#include "intermission_layout.h"
#include "match_ui.h"
#include "overlay.h"
#include "portraits.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>

namespace rmre5::matchui {
namespace {
using intermissionlayout::Layout;
using intermissionlayout::Rect;

constexpr ImU32 kPaper = IM_COL32(244, 238, 219, 255);
constexpr ImU32 kGold = IM_COL32(239, 198, 126, 255);
constexpr ImU32 kMuted = IM_COL32(192, 190, 174, 255);
constexpr ImU32 kRule = IM_COL32(107, 103, 79, 220);

struct Canvas {
    ImDrawList* draw;
    float scale, x, y;
    ImVec2 At(float u, float v) const { return {x + scale * u, y + scale * v}; }
    ImFont* Font(float size) const {
        ImFont* font = overlay::MenuFont(size * scale);
        return font ? font : ImGui::GetFont();
    }
    void Fill(Rect r, ImU32 color) const { draw->AddRectFilled(At(r.left, r.top), At(r.right, r.bottom), color); }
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
};

ImU32 LabelColor(const ViewRow& row) {
    if (row.locked) return row.cell ? kMuted : IM_COL32(242, 163, 144, 255);
    const unsigned rgb = row.argb & 0xffffff;
    if (rgb == 0 || rgb == 0xffffff) return kPaper;
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
}

void DrawRow(const Canvas& c, const Layout& layout, const ViewRow& row, Rect box) {
    c.Fill(box, row.selected ? IM_COL32(67, 56, 35, 248) : IM_COL32(43, 45, 39, 232));
    c.draw->AddRect(c.At(box.left, box.top), c.At(box.right, box.bottom), row.selected ? kGold : IM_COL32(79, 82, 68, 200),
                    0, 0, c.scale);
    if (row.selected) c.Fill({box.left, box.top, box.left + 4.0f, box.bottom}, kGold);
    const ImU32 color = LabelColor(row);
    const float inset = row.cell ? 10.0f : 13.0f;
    box.left += inset;
    box.right -= inset;
    if (row.cell) {
        // The icon and text have their own space. Long item names can wrap
        // without squeezing the icon or moving it away from the cell center.
        constexpr float iconSize = 32.0f;
        if (c.Icon(row.icon, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize, color))
            box.left += iconSize + 9.0f;
        const float detailHeight = row.detail.empty() ? 0.0f : layout.detailSize + 3.0f;
        const float lines = box.Height() - detailHeight >= layout.rowSize * 2.0f + 4.0f ? 2.0f : 1.0f;
        const float nameHeight = std::min(layout.rowSize * lines, c.WrappedHeight(row.label, layout.rowSize, box.Width()));
        const float y = box.top + (box.Height() - nameHeight - detailHeight) * 0.5f;
        c.Block(row.label, {box.left, y, box.right, y + nameHeight}, layout.rowSize, color);
        if (!row.detail.empty()) {
            c.Line(row.detail, {box.left, y + nameHeight + 2.0f, box.right, y + nameHeight + detailHeight}, layout.detailSize, kGold);
        }
        return;
    }
    const float iconSize = std::min(box.Height() - 8.0f, layout.rowSize + 1.0f);
    // A map's row: its panorama as a strip (2026-11-29, the user: "add icon for each map instead of the text only").
    if (row.stage >= 0) {
        if (const auto stage = portraits::Stage(overlay::FrameDevice(), row.stage); stage.texture) {
            const float height = box.Height() - 6.0f, width = height * portraits::kStageAspect;
            const float top = (box.top + box.bottom - height) * 0.5f;
            c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(box.left, top), c.At(box.left + width, top + height),
                             {0.0f, portraits::kStageBandTop}, {1.0f, portraits::kStageBandBottom},
                             row.locked ? IM_COL32(150, 150, 150, 255) : IM_COL32(255, 255, 255, 255));
            box.left += width + 11.0f;
        }
    } else if (c.Icon(row.icon, box.left, (box.top + box.bottom - iconSize) * 0.5f, iconSize, color)) {
        box.left += iconSize + 9.0f;
    }
    if (!row.detail.empty()) {
        const float detailWidth = std::min(c.Width(row.detail, layout.detailSize) + 1.0f, box.Width() * 0.48f);
        c.Line(row.detail, {box.right - detailWidth, box.top, box.right, box.bottom}, layout.detailSize, color, true);
        box.right -= detailWidth + 12.0f;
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
    c.Fill(box, IM_COL32(30, 33, 29, 236));
    c.Fill({box.left, box.top, box.right, box.top + 1.0f}, kRule);
    const float pad = v.compact ? 10.0f : 17.0f;
    box = {box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    // The cursor row's map, wide across the top of the description.
    if (v.stage >= 0) {
        if (const auto stage = portraits::Stage(overlay::FrameDevice(), v.stage); stage.texture) {
            const float height = std::min(box.Width() / portraits::kStageAspect, box.Height() * 0.45f);
            c.draw->AddImage(static_cast<ImTextureID>(stage.texture), c.At(box.left, box.top), c.At(box.right, box.top + height),
                             {0.0f, portraits::kStageBandTop}, {1.0f, portraits::kStageBandBottom});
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
    if (v.totalItems == 0 && !v.help.empty()) {
        const float inset = box.Width() * 0.08f;
        box.left += inset;
        box.right -= inset;
        const float height = c.WrappedHeight(v.help, layout.helpSize, box.Width());
        box.top += std::max(0.0f, (box.Height() - height) * 0.36f);
    }
    const float nameHeight = selected ? c.WrappedHeight(selected->label, layout.rowSize, box.Width()) : 0.0f;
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
        const unsigned buttons = DetailButtons(v.pad, v.keyboard);
        if (state.owner != v.owner || state.header != v.header || state.text != text) {
            state = {v.owner, v.header, text, buttons, 0};
        }
        const unsigned press = buttons & ~state.buttons;
        state.buttons = buttons;
        state.page = std::clamp(state.page + (press == 2) - (press == 1), 0, count - 1);
        c.Block(text, {box.left, box.top, box.right, box.top + pageHeight}, size, kPaper, state.page * pageHeight);
        std::string hint = std::to_string(state.page + 1) + " / " + std::to_string(count);
        if (v.pad != -1) hint += "   LB / RB";
        if (v.keyboard) hint += "   PgUp / PgDn";
        c.Line(hint, {box.left, box.bottom - footerHeight, box.right, box.bottom}, layout.detailSize, kGold, true);
        return;
    }
    state.text.clear();
    if (selected) {
        c.Block(selected->label, {box.left, box.top, box.right, box.top + nameHeight}, layout.rowSize, LabelColor(*selected));
        box.top += nameHeight + gap;
    }
    c.Block(v.help, box, layout.helpSize, kPaper);
}

}  // namespace

void DrawIntermissionPanel(const View& v, int seat) {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    const float k = std::min(display.x / 1280.0f, display.y / 720.0f);
    if (k <= 0.0f) return;
    const float seatTop = v.compact ? seat * 360.0f : 0.0f;
    const float height = v.compact ? 360.0f : 720.0f;
    const Canvas c{ImGui::GetBackgroundDrawList(), k, (display.x - 1280.0f * k) * 0.5f,
                   (display.y - 720.0f * k) * 0.5f + seatTop * k};
    const Layout layout = intermissionlayout::Make(v.compact, v.textSize, v.grid > 0);
    c.draw->PushClipRect(c.At(0, 0), c.At(1280.0f, height), true);
    c.Fill({0, 0, 1280, height}, IM_COL32(0, 0, 0, 100));
    c.Fill(layout.panel, IM_COL32(17, 20, 17, 248));
    c.draw->AddRect(c.At(layout.panel.left, layout.panel.top), c.At(layout.panel.right, layout.panel.bottom), kRule, 0, 0, k);

    Rect title = layout.header;
    if (!v.owner.empty()) {
        const float ownerWidth = std::min(c.Width(v.owner, layout.detailSize) + 2.0f, title.Width() * 0.35f);
        c.Line(v.owner, {title.right - ownerWidth, title.top, title.right, title.bottom}, layout.detailSize, kMuted, true);
        title.right -= ownerWidth + 16.0f;
    }
    c.Line(v.header, title, layout.titleSize, kGold);
    c.Fill({layout.header.left, title.bottom, layout.header.right, title.bottom + 1.0f}, kRule);

    const ViewRow* selected = nullptr;
    int listed = 0, cells = 0;
    for (const ViewRow& row : v.rows) {
        if (row.selected) selected = &row;
        DrawRow(c, layout, row, layout.Row(row.cell ? cells++ : listed++, row.cell));
    }
    const int count = v.totalItems - v.grid;
    if (listed > 0 && count > listed) {
        const float heightShown = layout.Row(listed - 1, false).bottom - layout.list.top;
        const float unit = heightShown / count;
        const float y = layout.list.top + (v.firstListed - v.grid) * unit;
        const float x = layout.list.right + 3.0f;
        c.Fill({x, layout.list.top, x + 3.0f, layout.list.top + heightShown}, kRule);
        c.Fill({x, y, x + 3.0f, y + listed * unit}, kGold);
    }
    DrawDescription(c, layout, v, selected, listed, seat);
    c.Line(MenuControlHint(v.pad, selected && !selected->locked, v.backAction), layout.footer, layout.detailSize, kMuted, true);
    c.draw->PopClipRect();
}

}  // namespace rmre5::matchui
