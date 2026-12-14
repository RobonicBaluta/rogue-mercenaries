#pragma once

// Drawing a name as the Season Shop dresses it (name_look.h): the plate, the coloured name with its glow, the badge, the
// supporter's metal and the title. In screen pixels on an ImGui draw list, so the menus' overlay (intermission_panel.cpp)
// and the arena's HUD (hud_modules.inc) share it.

#include <string>

#include "imgui.h"
#include "name_look.h"

namespace rmre5::namelook {

/// 0xRRGGBB as an ImGui colour.
ImU32 Rgb(std::uint32_t rgb, float alpha = 1.0f);

/// A banner's picture (look.banner) across the pixel box a..b, darker to the left; false when it can't be had.
bool DrawBanner(ImDrawList* d, ImVec2 a, ImVec2 b, const Look& look, float slant, float alpha = 1.0f);

/// The plate in the pixel box a..b, leaning right by `slant` pixels like the menus' slabs; `t` the clock (its shine).
void DrawPlate(ImDrawList* d, ImVec2 a, ImVec2 b, const Look& look, float slant, double t, float alpha = 1.0f);

/// The name at `pos` (its top left), `px` high: the worn colour with its glow, a plate's ink, else `plain`. Its width.
float DrawName(ImDrawList* d, ImFont* font, float px, ImVec2 pos, const std::string& name, const Look& look, ImU32 plain, double t,
               float alpha = 1.0f);

/// The badge's icon, `px` square, at `pos`; false when none is worn or its picture is missing.
bool DrawBadge(ImDrawList* d, ImVec2 pos, float px, const Look& look, double t, float alpha = 1.0f);

/// The supporter's metal: a small slanted tag naming it ("GOLD"), `px` high, at `pos`. Its width (0 none).
float DrawMetal(ImDrawList* d, ImFont* font, ImVec2 pos, float px, const Look& look, float alpha = 1.0f);

/// How wide a plate DrawLine puts behind what it carries (the badge, the name, the metal, the title) in a box `h` high.
float PlateWidth(ImFont* font, float px, float h, const std::string& name, const Look& look, bool title);

/// A whole name in a..b, `px` the name's height: the plate behind (when worn), the badge, the name, the metal; the title under
/// the name when `title` and the box is at least 1.6 names high, else after the metal. The right edge used. `plateTo` (a
/// pixel x, 0 none): the plate or banner reaches at least that far, past the box, so what is drawn after the name (the
/// boards' STEAM and YOU tags) sits on it.
float DrawLine(ImDrawList* d, ImFont* font, ImVec2 a, ImVec2 b, float px, const std::string& name, const Look& look, ImU32 plain,
               double t, bool title, float alpha = 1.0f, float plateTo = 0.0f);

}  // namespace rmre5::namelook
