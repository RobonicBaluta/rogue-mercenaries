#pragma once

// The mod's button combos on a pad (hooks_input.cpp, OwnedInput): which of a combo's held buttons the game must not see
// now. A combo of several buttons holds its first ones back for a moment (its window): completed in time it is the mod's
// until every button is up, else they reach the game late and stay the game's until every button is up. A combo completed
// after its window (LB held past it, the knife out, then RB: 2026-11-30, Wesker's "hold LB, then ...") is the mod's from
// then on too: the move goes off, and the game no longer sees either button.
//
// The game's own move on two buttons held together, the taunt (both stick clicks, a pad's R3 + L3), shares a button with
// the mod's LB+R3 and LB+L3 (a skin's own special once its character skill took LB+RB: Piers's dash, Josh's covering
// fire; Midnight Wesker's burst and his Uroboros). Held back, R3 reached the game a tenth of a second after L3 and the game
// never saw a taunt (the user, 2026-12-13: "can't taunt with certain characters like piers or wesker"). So a combo still
// waiting that shares a button with the game's move gives up at once when every button of that move is down: they reach
// the game in the same frame.
//
// A combo led by a button (its `lead`, LB: every combo of the mod's is "hold LB, then ..."): its other buttons pressed while
// the lead is up are the game's at once. Held back for the window, a quick tap of one never reached the game (the user,
// 2026-12-14, with Battle Suit Jill's stream on LB+A and her quarter-second window: "the A (controller) actions like
// reloading and turning 180 are blocked"). The lead itself still waits for the rest (LB's knife).
#include <cstdint>

namespace rmre5::combo {

constexpr std::uint64_t kWindowMs = 100;

// The game's taunt on an XInput pad: the left and right stick clicks (XINPUT_GAMEPAD_LEFT_THUMB, _RIGHT_THUMB).
constexpr unsigned short kXInputTaunt = 0x0040 | 0x0080;

struct Hold {
    std::uint64_t pressedAt = 0;
    bool owned = false;   // completed: the mod's until every button is up
    bool passed = false;  // not completed in time, or the game's own move: the game's until every button is up
};

inline int Bits(unsigned v) {
    int n = 0;
    for (; v; v &= v - 1) ++n;
    return n;
}

// `all`: the combo's buttons; `down`: every button down on that device now; `game`: the buttons of the game's own move
// (0: none). `now` in milliseconds (never 0). `forGame` is set when this call gave the wait up for the game's move. `lead`:
// the button the combo starts with (0: none, any of them waits).
inline unsigned Hide(unsigned all, unsigned down, unsigned game, Hold& h, std::uint64_t now, std::uint64_t window = kWindowMs,
                     bool* forGame = nullptr, unsigned lead = 0) {
    const unsigned held = down & all;
    if (held == 0) {
        h = {};
        return 0;
    }
    if (held == all || h.owned || Bits(all) == 1) {
        h.owned = h.owned || held == all;
        return held;
    }
    if (h.passed) return 0;
    if (lead != 0 && (all & lead) == lead && (down & lead) == 0) {  // not led by it: the game's
        h.passed = true;
        return 0;
    }
    if (game != 0 && (all & game) != 0 && (down & game) == game) {
        h.passed = true;
        if (forGame) *forGame = true;
        return 0;
    }
    if (h.pressedAt == 0) h.pressedAt = now;
    if (now - h.pressedAt < window) return held;  // waiting for the rest of the combo
    h.passed = true;
    return 0;
}

// A binding the mod takes while some of its buttons are already down (a skill's buttons back from the game as a hit
// reaction or the dying state ends, skill_keys.h): those stay the game's until every button is up, unless the rest of the
// combo comes first (then it is the mod's, as a combo completed late). A fresh hold would hold them back for the window:
// LB held through a hit, the knife out, dropped for a quarter second.
inline Hold TakenHold(unsigned all, unsigned down) {
    Hold h;
    h.passed = (all & down) != 0;
    return h;
}

}  // namespace rmre5::combo
