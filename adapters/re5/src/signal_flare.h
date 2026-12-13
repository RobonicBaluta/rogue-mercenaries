#pragma once

// The Signal Flare, a "?" stop (configs/stops.json "flare"; rm/stops.h StopArenaMods hold_seconds, crate, blind_seconds), the
// Next Improvements workshop, 2026-12-10, kept as drawn with a 45 s hold: "Light it: hold the flare's ring for 45 s (the clock
// waits while nobody is in the ring); pick 1 of 3 from the crate"; "Throw it and run: the crate lands in your next arena with an
// elite on it"; "Keep it: your next arena starts with every Majini blinded for 5 s". The workshop drew it: "The flare burns in
// the arena's centre, inside a gold ring on the ground. The 45-second clock runs only while you're in the ring (in co-op, either
// of you)." Here: the ring and who stands in it, the arena's card for the hold and for the crate, the top line, the blinding's
// schedule and the stage's end line. The run keeps the clock and the crate (RunController::NoteHold, TakeStopCrate); solo and
// split screen only, as the stop is left out of online runs (rm::StopOnlineGap). No engine or drawing here: mod.cpp reads the
// players and draws, hud_modules.inc draws the card.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "contract_card.h"
#include "native_menu.h"

namespace rmre5::flare {

// The ring's radius when the stop names none (engine units: centimetres), and how far above or below its middle a player
// still counts as in it (a tall map's other floor is out).
constexpr float kRingRadius = 450.0f;
constexpr float kRingHeight = 200.0f;

struct Ring {
    std::array<float, 3> at{};
    float radius = kRingRadius;
};

// Whether a player at `p` stands in the ring: within its radius on the ground, on its floor.
inline bool InRing(const Ring& r, const float p[3]) {
    const float dx = p[0] - r.at[0], dz = p[2] - r.at[2];
    return dx * dx + dz * dz <= r.radius * r.radius && std::fabs(p[1] - r.at[1]) <= kRingHeight;
}

// `n` points round its edge, `lift` above the ground (the drawn ring).
inline std::vector<std::array<float, 3>> RingPoints(const Ring& r, int n, float lift) {
    std::vector<std::array<float, 3>> out;
    n = std::max(3, n);
    out.reserve(static_cast<std::size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double a = 6.283185307179586 * static_cast<double>(i) / static_cast<double>(n);
        out.push_back({r.at[0] + r.radius * static_cast<float>(std::sin(a)), r.at[1] + lift, r.at[2] + r.radius * static_cast<float>(std::cos(a))});
    }
    return out;
}

// One frame's hold: `dt` seconds of play (0 while paused), counted only while a standing player is in the ring, a frame at
// most `kMostStep` (a hitch or a load never fills the clock at once).
constexpr double kMostStep = 0.25;
inline double HoldStep(double dt, bool someoneIn) { return someoneIn ? std::clamp(dt, 0.0, kMostStep) : 0.0; }

// "0:31" (whole seconds, rounded up).
inline std::string Clock(double seconds) {
    const int s = std::max(0, static_cast<int>(std::ceil(seconds - 1e-9)));
    char text[16];
    std::snprintf(text, sizeof(text), "%d:%02d", s / 60, s % 60);
    return text;
}

// The menu fonts have no apostrophe or colon (mod.cpp's Plain): "The Signal Flare" stays, "Flare's" shows as FLARES.
inline std::string Shown(std::string s) {
    s.erase(std::remove(s.begin(), s.end(), '\''), s.end());
    for (char& ch : s) {
        if (ch == ':' || ch == ';') ch = ',';
    }
    return s;
}

inline std::string Head(const std::string& title) { return contract::Upper(Shown(title.empty() ? std::string("The Signal Flare") : title)); }

// The hold's card: the stop's name, HOLD THE RING, its prize, where the clock stands, its bar. Met once the clock is full.
inline contract::Card HoldCard(const std::string& title, double held, double seconds, bool someoneIn) {
    contract::Card c;
    c.head = Head(title);
    c.goal = "HOLD THE FLARES RING";
    c.pay = "CRATE PICK";
    const double left = std::max(0.0, seconds - held);
    if (left <= 0.0) {
        c.state = contract::State::Met;
        c.status = "THE CHOPPER IS HERE";
        return c;
    }
    c.status = someoneIn ? "IN THE RING   " + Clock(left) + " LEFT" : "OUT   THE CLOCK WAITS   " + Clock(left);
    c.target = std::max(1, static_cast<int>(std::lround(seconds * 10.0)));
    c.progress = std::clamp(static_cast<int>(std::lround(held * 10.0)), 0, c.target);
    return c;
}

// The game's top line in a hold: the clock and whether it runs.
inline std::string HoldTopLine(double held, double seconds, bool someoneIn) {
    const std::string left = Clock(std::max(0.0, seconds - held));
    return someoneIn ? "HOLD THE RING   " + left : "GET TO THE RING   " + left;
}

// The crate in the next arena (Throw it and run): coming down (not placed yet), standing with its guard, or taken.
enum class Crate { Coming, Standing, Taken };

inline contract::Card CrateCard(const std::string& title, Crate state, float meters, bool guarded) {
    contract::Card c;
    c.head = Head(title);
    c.goal = "TAKE THE CRATE";
    c.pay = "CRATE PICK";
    switch (state) {
        case Crate::Coming: c.status = "THE CRATE IS COMING DOWN"; break;
        case Crate::Standing: {
            char text[48];
            std::snprintf(text, sizeof(text), "%s   %.0f M AWAY", guarded ? "AN ELITE GUARDS IT" : "BREAK IT OPEN", std::max(0.0f, meters));
            c.status = text;
            break;
        }
        case Crate::Taken:
            c.state = contract::State::Met;
            c.status = "TAKEN   ITS PICK AFTER THE REWARD";
            break;
    }
    return c;
}

// The stage's end of Light it: the ring held to the end (the chopper's crate, its pick in place of the reward) or the
// arena ended first.
inline nativemenu::StageClear::Line HoldLine(const std::string& title, double held, double seconds) {
    using Line = nativemenu::StageClear::Line;
    return seconds > 0.0 && held >= seconds
               ? Line{Head(title) + "   RING HELD", "The chopper dropped its crate. Pick one.", "DONE", "", -1, -1, false}
               : Line{Head(title) + "   RING LOST", "It ended before the chopper came. No crate.", "MISSED", "", -1, -1, false};
}

// The stage's end: the crate taken (its pick follows the reward), left behind, or never down (the game would not stand it).
inline nativemenu::StageClear::Line CrateLine(const std::string& title, bool taken, bool stood = true) {
    using Line = nativemenu::StageClear::Line;
    if (taken) return Line{Head(title) + "   CRATE TAKEN", "Its pick comes after your reward.", "DONE", "", -1, -1, false};
    if (!stood) return Line{Head(title) + "   CRATE LOST", "It never came down on this map. No pick from it.", "MISSED", "", -1, -1, false};
    return Line{Head(title) + "   CRATE LEFT", "Nobody broke it open. No pick from it.", "MISSED", "", -1, -1, false};
}

// Keep it: the next arena starts with every Majini blinded. The Majini seen within `seconds` of the arena's first enemy are
// blinded (their first stun when they can take one: not while they climb in), each for `seconds` from its first stun, its
// stun played again as it ends.
inline bool Blinds(double firstEnemyAt, double seenAt, double seconds) {
    return seconds > 0.0 && firstEnemyAt >= 0.0 && seenAt >= firstEnemyAt && seenAt - firstEnemyAt <= seconds;
}
inline bool KeepBlind(double stunnedAt, double now, double seconds) { return stunnedAt >= 0.0 && now - stunnedAt < seconds; }

}  // namespace rmre5::flare
