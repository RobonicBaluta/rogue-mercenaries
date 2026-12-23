#pragma once

#include <algorithm>
#include <string>

// A row chosen by holding A (nativemenu::Item::hold): SELL in ORGANIZE and online's SELL rows (the user's pick in the
// Smaller Improvements workshop, 2026-12-09, U5, with their note: "sell make the hold button very fast so it doesn't annoy
// anyone but fastpress doesn't sell in case they wanted something else"). A press starts it, the row's bar fills while A
// stays down, and it is chosen once the bar is full; letting go first, or the cursor moving, drops it: a tap never sells.
namespace rmre5::holdpress {

/// SELL's hold: quick, but longer than a tap.
inline constexpr float kSellSeconds = 0.3f;

struct State {
    int index = -1;    // the row being held (-1 none)
    std::string key;   // its identity, so a row replaced under the cursor drops it
    double at = 0.0;   // when the press came
};

enum class Step { None, Started, Holding, Done, Dropped };

/// One frame. `pressed`: A pressed this frame on `cursor` (a row whose hold is `seconds`, 0 for an ordinary row); `held`:
/// A still down.
inline Step Update(State& s, int cursor, const std::string& key, float seconds, bool pressed, bool held, double now) {
    if (s.index >= 0) {
        if (cursor != s.index || key != s.key || !held) {
            s = State{};
            return Step::Dropped;
        }
        if (now - s.at >= static_cast<double>(seconds)) {
            s = State{};
            return Step::Done;
        }
        return Step::Holding;
    }
    if (pressed && seconds > 0.0f) {
        s = State{cursor, key, now};
        return Step::Started;
    }
    return Step::None;
}

/// What a press does on a row whose hold is `seconds` (0 for an ordinary row). `clickChooses`: the row's
/// nativemenu::Item::clickChooses; `byClick`: the press is the mouse's click on that row. SELL clicked with the mouse is chosen
/// at once (the user, 2026-12-23: "When selling on mouse and keyboard you can't sell using mouse anymore"): a click lands on
/// the row the pointer aims at, while A, Enter and Space can be pressed fast through the menus, which the hold guards
/// against. A row without clickChooses (ABANDON RUN) is held with the mouse too.
enum class Press { Ordinary, StartHold, ChooseNow };
inline Press OnPress(float seconds, bool clickChooses, bool byClick) {
    if (seconds <= 0.0f) return Press::Ordinary;
    return byClick && clickChooses ? Press::ChooseNow : Press::StartHold;
}

/// The row the mouse aims at, by its key: the row the pointer was moved onto, kept while that row stays under it; "" once
/// another row comes under a pointer that did not move, or the pointer is off every row. A click sells at once only on the
/// aimed row: picking a stored item in ORGANIZE adds TAKE and SELL above the storage list, which slides down under the
/// pointer, so a second click in the same place ("Press again to leave it there", a double-click) lands on SELL unaimed.
inline std::string Aim(const std::string& aimed, const std::string& under, bool moved) {
    if (moved) return under;
    return under == aimed ? aimed : std::string();
}

/// A held row's help as the mouse's player reads it, on a row a click chooses: "Hold to sell ..." -> "Click to sell ...".
inline std::string ClickHelp(const std::string& help) {
    return help.rfind("Hold to ", 0) == 0 ? "Click to " + help.substr(8) : help;
}

/// How full the row's bar is (0..1) for row `index`.
inline float Progress(const State& s, int index, float seconds, double now) {
    if (s.index < 0 || s.index != index || seconds <= 0.0f) return 0.0f;
    return std::clamp(static_cast<float>((now - s.at) / static_cast<double>(seconds)), 0.0f, 1.0f);
}

}  // namespace rmre5::holdpress
