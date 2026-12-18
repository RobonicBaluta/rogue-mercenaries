#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <string>
#include <vector>

// The Bonus Time hourglasses' signs (the user's Hourglass pointer answers, 2026-12-18,
// https://claude.ai/artifact/2dj9tPQaDJmSW9zWuC3LK4; the testers: "very distracting and annoying"). Within missions.json's
// sign_meters a hourglass gets a small gold hourglass mark and its metres once the fighting stops (an enemy, a boss too,
// within sign_fight_meters, or a hit either way in the last sign_hit_seconds: you hit one or one hits you); while it is behind
// you, an arrow at the edge of the screen until it has been on your screen with its mark once (sign_seen_seconds); none while
// a Bonus Time card runs (in solo, taking another ends the card under way with nothing paid). The sign fades in over half a
// second and out over a quarter. MOD SETTINGS > HOURGLASS SIGNS picks it: AFTER FIGHTS (all that), ALWAYS (the sign as it was
// before: HOURGLASS and its distance and its arrow, in fights too; still none while a card runs) or OFF.
// Pure: the adapter reads the hits, the enemies and the screen (mod.cpp DrawHourglassSigns); each player's view has its own.
namespace rmre5::hgsigns {

// MOD SETTINGS > HOURGLASS SIGNS, kept in <data>\menu_settings.json ("hourglass_signs").
enum Mode : int { kAfterFights = 0, kAlways = 1, kOff = 2 };
constexpr int kDefault = kAfterFights;

/// A mode from anything read from a file: out of range is the default.
inline int Clamp(int mode) { return mode >= kAfterFights && mode <= kOff ? mode : kDefault; }

/// The row's value as MOD SETTINGS shows it.
inline const char* Value(int mode) {
    switch (Clamp(mode)) {
        case kAlways: return "ALWAYS";
        case kOff: return "OFF";
        default: return "AFTER FIGHTS";
    }
}

/// menu_settings.json's word for it.
inline const char* Key(int mode) {
    switch (Clamp(mode)) {
        case kAlways: return "always";
        case kOff: return "off";
        default: return "after_fights";
    }
}

/// menu_settings.json's word back; anything else (none: a file from 0.3.9f or before) is `fallback`.
inline int FromKey(const std::string& key, int fallback) {
    if (key == "after_fights") return kAfterFights;
    if (key == "always") return kAlways;
    if (key == "off") return kOff;
    return Clamp(fallback);
}

/// The row's help (two lines, as MOD SETTINGS' others).
inline const char* Help(int mode) {
    switch (Clamp(mode)) {
        case kAlways: return "HOURGLASS and how far over Bonus Time hourglasses\nnear you, in fights too, and an arrow to them.";
        case kOff: return "No signs over the Bonus Time hourglasses.";
        default: return "A small mark over Bonus Time hourglasses near you\nonce the fighting stops; an arrow till you've seen one.";
    }
}

/// The numbers (missions.json bonus_time's sign_...).
struct Rules {
    double fight_meters = 8.0;   // an enemy this near: fighting
    double hit_seconds = 4.0;    // a hit either way: fighting this long after
    double near_seconds = 1.0;   // an enemy gone from near: fighting this long after (no flicker at the edge)
    double seen_seconds = 0.5;   // on the screen with its mark this long: seen, its arrow stops
    double fade_in = 0.5;        // AFTER FIGHTS's fade (ALWAYS cuts in and out, as the sign always did)
    double fade_out = 0.25;
};

/// One player's view of the signs (each split screen view its own; online each PC its own player).
struct Viewer {
    double lastHit = -1.0e9;   // they hit an enemy or one hit them
    double lastNear = -1.0e9;  // an enemy within fight_meters
    double alpha = 0.0;        // the signs' fade, 0 to 1
    double drawnAt = -1.0;     // the frame before's time
    struct Glass {
        std::array<float, 3> at{};
        double onScreen = 0.0;  // how long it stood on the screen with its mark shown
        bool seen = false;
    };
    std::vector<Glass> glasses;
};

/// Whether they are fighting now (near_seconds 0: only while an enemy is near; hit_seconds 0: hits never count).
inline bool Fighting(const Viewer& v, const Rules& r, double now) {
    return now - v.lastHit < r.hit_seconds || now - v.lastNear <= r.near_seconds;
}

/// Whether the signs are wanted now (they fade toward it).
inline bool Wanted(int mode, bool fighting, bool cardOpen) {
    switch (Clamp(mode)) {
        case kOff: return false;
        case kAlways: return !cardOpen;
        default: return !fighting && !cardOpen;
    }
}

/// The time since the frame before (none on the first or while the game is paused, at most a quarter of a second after a
/// menu or a load), kept for the next. Time the game stood still is no fight's: the fight's clocks wait with it.
inline double Step(Viewer& v, double now, bool paused = false) {
    double dt = 0.0;
    if (v.drawnAt >= 0.0) {
        const double gap = std::max(0.0, now - v.drawnAt);
        dt = paused ? 0.0 : std::min(gap, 0.25);
        v.lastHit += gap - dt;
        v.lastNear += gap - dt;
    }
    v.drawnAt = now;
    return dt;
}

/// The fade `dt` on: up to 1 over fade_in while wanted, down to 0 over fade_out while not.
inline double Fade(Viewer& v, bool wanted, const Rules& r, double dt) {
    if (wanted) {
        v.alpha = r.fade_in <= 0.0 ? 1.0 : std::min(1.0, v.alpha + dt / r.fade_in);
    } else {
        v.alpha = r.fade_out <= 0.0 ? 0.0 : std::max(0.0, v.alpha - dt / r.fade_out);
    }
    return v.alpha;
}

/// The signs' alpha this frame: ALWAYS's in and out at once (the sign as it was), AFTER FIGHTS's fade.
inline double Alpha(int mode, Viewer& v, bool wanted, const Rules& r, double dt) {
    if (Clamp(mode) == kAlways) return v.alpha = wanted ? 1.0 : 0.0;
    return Fade(v, wanted, r, dt);
}

/// The hourglass at `at` as this view knows it (a new one on first sight); two stand more than half a metre apart.
inline Viewer::Glass& GlassAt(Viewer& v, const std::array<float, 3>& at) {
    for (Viewer::Glass& g : v.glasses) {
        const float dx = g.at[0] - at[0], dy = g.at[1] - at[1], dz = g.at[2] - at[2];
        if (dx * dx + dy * dy + dz * dz <= 50.0f * 50.0f) return g;
    }
    v.glasses.push_back({at, 0.0, false});
    return v.glasses.back();
}

/// It stood on the screen this frame (`dt`) with its mark at `alpha`: seen once that adds up to seen_seconds with the mark
/// at least half faded in.
inline bool NoteOnScreen(Viewer::Glass& g, double alpha, double dt, const Rules& r) {
    if (alpha >= 0.5) g.onScreen += dt;
    if (g.onScreen >= r.seen_seconds) g.seen = true;
    return g.seen;
}

/// Whether a hourglass behind them gets its arrow: ALWAYS's every time, AFTER FIGHTS's until it was seen.
inline bool Arrow(int mode, const Viewer::Glass& g) { return Clamp(mode) == kAlways || !g.seen; }

}  // namespace rmre5::hgsigns
