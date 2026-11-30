#pragma once

// The route vote's draw on the loading card (2026-11-30, the user's pick on the canvas "Split Vote Animation":
// "I like C: Slant Split"): the two voted maps split by the theme's slant, P1's on the left and P2's on the right; the
// divider swings, each swing shorter, then sweeps over the loser's side and the winner fills the card. Pure timing, no
// drawing: intermission_panel.cpp draws it, tests check it.
#include <algorithm>
#include <cmath>

namespace rmre5::votedraw {

// Where the divider goes and how long each move takes: a share of the picture's width, seconds.
struct Swing {
    float x;
    float seconds;
};
constexpr float kHold = 0.35f;  // the divider stands in the middle first
constexpr Swing kSwings[] = {{0.324f, 0.36f}, {0.683f, 0.33f}, {0.394f, 0.30f}, {0.604f, 0.27f},
                             {0.455f, 0.24f}, {0.543f, 0.22f}, {0.490f, 0.20f}};
constexpr float kPause = 0.10f;  // a beat before the sweep
constexpr float kSweep = 0.50f;  // over the loser's side, past the edge
constexpr float kPastEdge = 0.06f;
constexpr float kStampPop = 0.42f;  // the stamp's pop once the winner fills the card
constexpr float kAgreedStampAt = 0.60f;  // both voted the same: the stamp comes after this long

// The whole draw, hold to the sweep's end.
constexpr float Length() {
    float total = kHold + kPause + kSweep;
    for (const auto& s : kSwings) total += s.seconds;
    return total;
}

inline float EaseInOut(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

// The divider `elapsed` seconds in, as a share of the width (P2's map shows right of it). `rightWins`: P2's map won, so
// the sweep goes left past the edge (P2's covers the card); else right past it. `done`: the sweep is over.
inline float Divider(float elapsed, bool rightWins, bool& done) {
    done = false;
    if (!(elapsed >= 0.0f)) return 0.5f;
    float at = kHold, from = 0.5f;
    if (elapsed < at) return from;
    for (const auto& s : kSwings) {
        if (elapsed < at + s.seconds) return from + (s.x - from) * EaseInOut((elapsed - at) / s.seconds);
        at += s.seconds;
        from = s.x;
    }
    at += kPause;
    if (elapsed < at) return from;
    const float end = rightWins ? -kPastEdge : 1.0f + kPastEdge;
    if (elapsed < at + kSweep) return from + (end - from) * EaseInOut((elapsed - at) / kSweep);
    done = true;
    return end;
}

// The stamp's size once it shows, `since` seconds after it came: from 1.4 down to 1 with a little overshoot.
inline float StampScale(float since) {
    const float t = std::clamp(since / kStampPop, 0.0f, 1.0f);
    const float back = 1.0f + 2.2f * std::pow(t - 1.0f, 3.0f) + 1.2f * std::pow(t - 1.0f, 2.0f);  // ease out, back
    return 1.4f - 0.4f * back;
}

}  // namespace rmre5::votedraw
