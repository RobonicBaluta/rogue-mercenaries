#pragma once

// Drawing the Xbox button glyphs and prompt rows (ui_prompts.h) with the overlay's ImGui draw lists.

#include <string>
#include <vector>

#include "imgui.h"
#include "ui_prompts.h"

namespace rmre5::glyphs {

// The glyph's width at `size` (its height): a face button is round, a bumper wider, the D-pad square.
float Width(prompts::Glyph glyph, float size);
// Draws `glyph` with its top-left at `at`, `size` high.
void Draw(ImDrawList* list, ImVec2 at, float size, prompts::Glyph glyph);
// A keyboard key's cap with its name ("Enter", "Q"), `size` high: at least square, wider for a longer name.
float KeyWidth(const std::string& text, float size);
void DrawKey(ImDrawList* list, ImVec2 at, float size, const std::string& text);
// A row of prompts, right-aligned at `right` (or left-aligned at `left` when `fromLeft`), `size` its text and glyph height.
// Returns the drawn width.
float DrawRow(ImDrawList* list, ImFont* font, float size, float left, float right, float centreY,
              const std::vector<prompts::Prompt>& row, ImU32 textColour, bool fromLeft = false);

}  // namespace rmre5::glyphs
