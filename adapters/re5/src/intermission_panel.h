#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace rmre5::matchui {

/// The top right corner outside the menus (the user's pick in the Smaller Improvements workshop, 2026-12-09, U2 "A tag in
/// the menus' look"): the mod's tag (empty title: none), the messages under it, and the online state as a card at the top
/// of the screen (empty title: none). Drawn on the background with the menus' palette and fonts, sized by MENU TEXT.
struct CornerTag {
    std::string title;  // "ROGUE MERCENARIES"
    std::string line;   // "PLAY MENU OR F7"
    std::vector<std::string> messages;
    std::string cardTitle;              // "ONLINE ARENA STOPPED"
    std::vector<std::string> cardLines; // its words, then a countdown
    std::uint32_t cardArgb = 0;         // its accent (0: the menus')
};
void DrawCornerTag(const CornerTag& tag);

/// S2's STUCK? card (the user's pick in the Smaller Improvements workshop, 2026-12-09, "It offers the way out"): at the
/// bottom centre, its title and line, two held choices (the pad's button or the keyboard's key, how full the hold is) and its
/// time left as a bar along its foot. It never acts by itself.
struct StuckCard {
    std::string title;  // "STUCK?"
    std::string line;   // "Nothing has happened for 90 s."
    struct Choice {
        char button = 'Y';  // the pad's: 'X' or 'Y' (online's agree card, 2026-12-09: 'A' or 'B' too)
        std::string key;    // the keyboard's ("F")
        std::string label;  // "MOVE ME"
        float held = 0.0f;  // 0..1
        bool hold = true;   // "HOLD   <label>" with its bar; false: a press, the label alone (B NO)
    };
    std::vector<Choice> choices;
    bool pad = true;     // glyphs (else keycaps)
    float left = 1.0f;   // 1..0
    float age = 1.0f;    // seconds shown (its rise)
};
void DrawStuckCard(const StuckCard& card);

/// Test builds' ONLINE CHECK card (the Online: what broke workshop's S1, 2026-12-20): at the left, what this player's health,
/// guns or perks are beside what they should be, a line each; nothing to press.
struct CheckCard {
    std::string title;
    struct Row {
        std::string bad, should;  // "Health 1,000", "should be 1,500"
    };
    std::vector<Row> rows;
    std::string foot;
    float left = 1.0f;  // 1..0
    float age = 1.0f;   // seconds shown (it slides in)
};
void DrawCheckCard(const CheckCard& card);

struct View;
/// Split screen's vote on one map: the map across the screen, each player's half under it (either view may be null: that
/// player has voted and waits, or is not on the vote).
void DrawSplitRoute(const View* first, const View* second);
void DrawIntermissionPanel(const View& view, int seat);
/// The stage's end or a box reel (2026-12-01) is playing on `seat`'s screen now (`id`: nativemenu::StageClear's or
/// Roulette's). A press then ends it (EndAnimation) rather than going on; the next press goes on.
bool AnimationPlaying(int seat, std::uint32_t id);
/// The animation playing on `seat`'s screen now (the last the panel drew), else 0: intermissionnav::PressTarget's `drawn`.
std::uint32_t PlayingNow(int seat);
void EndAnimation(int seat, std::uint32_t id);

}  // namespace rmre5::matchui
