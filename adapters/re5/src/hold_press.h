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

/// How full the row's bar is (0..1) for row `index`.
inline float Progress(const State& s, int index, float seconds, double now) {
    if (s.index < 0 || s.index != index || seconds <= 0.0f) return 0.0f;
    return std::clamp(static_cast<float>((now - s.at) / static_cast<double>(seconds)), 0.0f, 1.0f);
}

}  // namespace rmre5::holdpress
