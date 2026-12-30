// A character's skill buttons beside the game's own, and the skill rings beside the game's prompts (Discord #bug-reports
// "Jill Battlesuit's Stream Ability" 1583200344048148520, MrPatriot, 2026-12-17: "in keyboard, Jill's ability is with V. And
// the 'try not to die' button is, coincidentally, V. So... yeah, I can't get back from the dying state XD Also I'd stack the
// abilities differently, you cannot see what you're picking up cause the icons get in the way").
//
// The buttons: during an arena every skill's key and pad combo was the mod's, hidden from the game the whole time (OwnedFor,
// hooks_input.cpp), even while the player could not use a skill at all. Battle Suit Jill's stream sits on V, one of the game's
// own keys (its partner key: held, the partner's orders, a Steam thread on RE5's keyboard says; and the dying state's button,
// MrPatriot says), so a dying Jill pressed V and the game never saw it. A skill's buttons now go back to the game whenever the
// player's own state rules the skill out (dying, down, held, hit, an item or a story action), and stay the mod's on the screens
// and while a move of the mod's plays (its press kept for the move's end, PressSpecial). The keyboard's keys follow the
// keyboard's own player (split screen: player 2 when they took it); a pad button already down as a binding comes back stays
// the game's until let go (combo::TakenHold); a press in the first second after the dying state gave the buttons back is not
// used (still the game's button there, kBackFromDyingGrace).
//
// The rings: one row of rings, 104 apart, grew to four for her (412 wide at scale 1, a third of the screen from the bottom
// left corner). Three or four rings now sit two by two (reading order: the first two on top), as wide as two rings; the
// module above them in the layout (the virus meter) moves up by the second row.
#pragma once

#include <algorithm>
#include <string_view>

#include "hud_layout.h"

namespace rmre5::skillkeys {

// Why a skill cannot start that is not the player's state (mod.cpp SpecialBlocked): with these the buttons stay the mod's.
inline constexpr std::string_view kNoPlayer = "no player";
inline constexpr std::string_view kModScreen = "a mod screen";
inline constexpr std::string_view kPaused = "paused";
inline constexpr std::string_view kItemScreen = "the item screen";
// The player's state reasons SpecialBlocked gives by name; any other reason is the player's action class.
inline constexpr std::string_view kDown = "down";
inline constexpr std::string_view kDying = "dying";

// Whether the skills' buttons are the game's now. `blocked` is SpecialBlocked's reason ("" when a skill could start),
// `movePlaying` a move of the mod's under way (its own hold or hit classes, `holdClass` and `hitBlipClass`, are the move's).
inline bool GameHasButtons(std::string_view blocked, bool movePlaying, std::string_view holdClass, std::string_view hitBlipClass) {
    if (blocked.empty() || movePlaying) return false;
    if (blocked == kNoPlayer || blocked == kModScreen || blocked == kPaused || blocked == kItemScreen) return false;
    if (blocked == holdClass || blocked == hitBlipClass) return false;
    return true;  // dying, down, or an action of the player's the skills do not start from
}

// ---- The rings' grid ----
inline constexpr float kRingPitch = 104.0f;  // a column: a ring of 76 in a 100-wide cell, 4 apart
inline constexpr float kRowGap = 14.0f;      // between two rows: a lower ring's charge pips (8 over it) clear the upper's lines

inline int Columns(int count) { return count >= 3 ? 2 : std::max(1, count); }
inline int Rows(int count) { return count >= 3 ? (count + 1) / 2 : 1; }

struct Cell {
    int column = 0;
    int row = 0;  // 0 the top
};
inline Cell CellOf(int slot, int count) {
    const int columns = Columns(count);
    return Cell{slot % columns, slot / columns};
}

// The block's size at scale 1: `cellHeight` one ring's cell (its ring, name, binding and skill line).
inline float BlockWidth(int count) { return 100.0f * static_cast<float>(Columns(count)) + 4.0f * static_cast<float>(Columns(count) - 1); }
inline float BlockHeight(int count, float cellHeight) {
    const int rows = Rows(count);
    return cellHeight * static_cast<float>(rows) + kRowGap * static_cast<float>(rows - 1);
}

// The rings' block as last drawn, in layout units at its scale: its width, one row's height, the whole height.
struct Block {
    float width = 0.0f, oneRow = 0.0f, height = 0.0f;
};

// How far `above` (`aboveWidth` wide) moves away from the rings' edge for their rows past the first: when it sits beyond
// them in the layout (the same anchor, further from that edge than the rings, across from them) and their second row now
// reaches it. Layout y counts from the anchor's edge, so the move is the same on the top and the bottom. Else 0.
inline float LiftOver(const hudlayout::Module& above, float aboveWidth, const hudlayout::Module& rings, const Block& block) {
    if (!above.on || !rings.on || above.anchor != rings.anchor) return 0.0f;
    if (above.y < rings.y || above.y >= rings.y + block.height) return 0.0f;  // nearer the edge, or past the rings' new reach
    const bool centre = rings.anchor == hudlayout::Anchor::TopCenter || rings.anchor == hudlayout::Anchor::BottomCenter;
    const float a0 = centre ? above.x - aboveWidth * 0.5f : above.x, a1 = a0 + aboveWidth;
    const float r0 = centre ? rings.x - block.width * 0.5f : rings.x, r1 = r0 + block.width;
    // At LARGE or EXTRA LARGE even one row can reach the meter. Leave room for the charge pips when
    // the whole corner moves over a pickup, and when it returns.
    const float lift = std::max(block.height - block.oneRow, rings.y + block.height + 16.0f - above.y);
    return a0 < r1 && r0 < a1 ? lift : 0.0f;
}

// A skill pressed this soon after the dying state (or down) gave its buttons back is not used: a player still pressing the
// game's button there (the report's V) would fire the skill as they stand up.
inline constexpr double kBackFromDyingGrace = 1.0;
inline bool DyingReason(std::string_view blocked) { return blocked == kDying || blocked == kDown; }

}  // namespace rmre5::skillkeys
