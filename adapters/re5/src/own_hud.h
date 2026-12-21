#pragma once

// The mod's own fight HUD (the Custom UI workshop, 2026-12-20, https://claude.ai/artifact/2J4DeWw6kPhs3RLnXXD1K6; the ask:
// "The UI Right now can be a bit confusing with MAX HP, the general vibe of the mod and a couple of other things"). The
// answers: everything read in a fight is the mod's (your health and ammo, your partner's, the enemy counter), the grid and
// the prompts stay the game's; a ring that is always the same length with the number and a small tag for what it is worth
// ("1,200 / 1,500 x1.5", the usual being 1,000); quiet until something happens; skins, perks, the shop and the stops show
// health the same way. Pure: cockpit_hud.h reads the game's rings, hud_modules.inc draws.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace rmre5::ownhud {

// ---- MOD SETTINGS > HUD and HUD SIZE, kept in <data>\menu_settings.json ("hud", "hud_size") ----
enum Look : int { kRogue = 0, kGame = 1 };
inline int ClampLook(int look) { return look == kGame ? kGame : kRogue; }
inline const char* LookValue(int look) { return ClampLook(look) == kGame ? "RE5" : "ROGUE"; }
inline const char* LookKey(int look) { return ClampLook(look) == kGame ? "re5" : "rogue"; }
/// menu_settings.json's word back; anything else (none: a file from before) is `fallback`.
inline int LookFromKey(const std::string& key, int fallback) { return key == "re5" ? kGame : key == "rogue" ? kRogue : ClampLook(fallback); }
inline const char* LookHelp(int look) {
    return ClampLook(look) == kGame ? "Resident Evil 5's own health ring and enemy counter."
                                    : "The mod's own health ring, ammo and enemy counter:\nyour health as a number, and what it is worth.";
}

constexpr int kSizes = 3;  // STANDARD, LARGE, EXTRA LARGE
inline int ClampSize(int size) { return std::clamp(size, 0, kSizes - 1); }
/// How much larger the fight's parts are drawn (MENU TEXT's own steps).
inline float SizeScale(int size) { return 1.0f + 0.12f * static_cast<float>(ClampSize(size)); }

// ---- health ----
constexpr int kUsualMax = 1000;  // the game's own in the Mercenaries

/// 1500 -> "1,500".
inline std::string Points(int value) {
    const bool minus = value < 0;
    std::string digits = std::to_string(std::abs(static_cast<long long>(value)));
    for (int at = static_cast<int>(digits.size()) - 3; at > 0; at -= 3) digits.insert(static_cast<std::size_t>(at), ",");
    return minus ? "-" + digits : digits;
}
/// What a maximum is worth against the usual, at most two decimals: 1500 -> "x1.5", 595 -> "x0.6", 1250 -> "x1.25"; "" at
/// the usual (and where two decimals can't tell it apart).
inline std::string MaxTag(int max, int usual = kUsualMax) {
    if (max <= 0 || usual <= 0) return std::string();
    const long hundredths = std::lround(100.0 * max / usual);
    if (hundredths == 100) return std::string();
    char text[24];
    std::snprintf(text, sizeof text, "x%ld.%02ld", hundredths / 100, hundredths % 100);
    std::string out = text;
    while (out.back() == '0') out.pop_back();
    if (out.back() == '.') out.pop_back();
    return out;
}
/// A boss's health as the top counter says it (two digits: the game's own show no more): percent, 1 while it has any left, 99
/// at the most, `before` with no reading (99 before it stands there, 0 once it fell).
inline int BossPercent(long long hp, long long max, int before = 99) {
    if (max <= 0) return std::clamp(before, 0, 99);
    return static_cast<int>(std::clamp((std::max(0LL, hp) * 100 + max - 1) / max, 0LL, 99LL));
}
inline float Share(int hp, int max) { return max > 0 ? std::clamp(static_cast<float>(hp) / static_cast<float>(max), 0.0f, 1.0f) : 0.0f; }
/// A quarter or less, as the game's own warning (0x007EA780).
inline bool Low(int hp, int max) { return max > 0 && hp * 4 <= max; }
/// Bleeding out: the game holds such a player at 1, or 2 for a moment (re5::off::kPlayerDownAtHp).
inline bool Down(int hp) { return hp > 0 && hp <= 2; }

/// The ring: one lap of 270 degrees from 3 o'clock, clockwise, is the whole of the health.
constexpr float kLap = 270.0f;
inline float Degrees(float share) { return kLap * std::clamp(share, 0.0f, 1.0f); }

/// What the ring shows: how far it is full, how far the last hits' red still reaches, its colour.
struct Gauge {
    float fill = 0.0f, chip = 0.0f;  // 0..1; the red lies between them (chip >= fill)
    bool low = false, down = false;
};
/// `lagging`: the health the game's own gauge still shows after a hit (it holds half a second, then drains). Down, the ring
/// is the time left of `downTotal`.
inline Gauge GaugeOf(int hp, int max, int lagging, double downLeft, double downTotal) {
    Gauge g;
    if (Down(hp)) {
        g.down = g.low = true;
        g.fill = g.chip = downTotal > 0.0 ? static_cast<float>(std::clamp(downLeft / downTotal, 0.0, 1.0)) : 0.0f;
        return g;
    }
    g.fill = Share(hp, max);
    g.chip = std::max(g.fill, Share(lagging, max));
    g.low = Low(hp, max);
    return g;
}

/// "+100 MAX" beside the number when your maximum changes (the quick pick "show it when max health changes"). Only a fight
/// counts (`live`): before it, and after it, the game and the mod set the players' health up. A fight's first moments do too,
/// so a unit's maximum counts from kSettle seconds after the fight first shows it; what it was in the arena before is kept (a
/// perk bought between two arenas shows as the next one opens), and forgotten with the run (`run`: anything that names it).
struct MaxWatch {
    static constexpr double kSettle = 2.0, kShown = 3.0;
    std::string run;
    std::uintptr_t unit = 0;
    double seenAt = 0.0;
    int known = 0;   // 0: none yet this run
    int change = 0;
    double at = -100.0;

    void See(const std::string& ofRun, std::uintptr_t ofUnit, int max, bool live, double now) {
        if (!live) {
            unit = 0;  // the next fight settles first, the same unit or another
            return;
        }
        if (ofRun != run) *this = {ofRun};
        if (ofUnit != unit) {
            unit = ofUnit;
            seenAt = now;
        }
        if (max <= 0 || now - seenAt < kSettle) return;
        if (known > 0 && max != known) {
            change = now - at < kShown ? change + max - known : max - known;
            at = now;
        }
        known = max;
    }
    [[nodiscard]] bool Shown(double now) const { return change != 0 && now >= at && now - at < kShown; }
    [[nodiscard]] std::string Text() const { return (change > 0 ? "+" : "") + Points(change) + " MAX"; }
};

// ---- ammo ----
/// The two numbers in the ring: "8" and "/ 15"; one that never runs out has none (a sign of its own), nothing with a count
/// neither.
struct Ammo {
    std::string loaded, reserve;
    bool endless = false;
    bool out = false;   // nothing loaded: red
};
inline Ammo AmmoOf(int kind, bool gun, bool infinite, int loaded, int reserve) {
    Ammo a;
    if (kind == 0) return a;
    if (infinite) {
        a.endless = true;
        return a;
    }
    a.loaded = std::to_string(std::max(0, loaded));
    a.out = loaded <= 0;
    if (kind == 2 && gun) a.reserve = "/ " + std::to_string(std::max(0, reserve));
    return a;
}

// ---- where the parts are, in their own units (hud_modules.inc draws them, hud_layout.h places them) ----
constexpr float kRingBox = 200.0f;     // the ring's square: its arc's outer edge is 85 from the middle
constexpr float kRingOuter = 85.0f;
constexpr float kTagX = 156.0f, kTagTop = 144.0f, kTagHeight = 52.0f;  // your name and number, over the ring's lower right
constexpr float kScreenEdge = 8.0f;    // the tag never comes nearer the screen's right edge (1280x720)
constexpr float kPanelWidth = 190.0f, kPanelHeight = 66.0f;            // the partner's
constexpr float kPerkCell = 34.0f, kPerkGap = 6.0f, kPerkRow = 48.0f;  // an icon and its word under it, two by two
constexpr float kCountHeight = 66.0f;  // the counter: its number, then its words
/// Split screen: each half is half as tall, so your ring is this much of its size there, the partner's panel and the perks too.
constexpr float kSplitScale = 0.76f;

// ---- quiet until something happens (u-quiet "calm") ----
/// How visible a thing that comes for `seconds` at `since` is: a quick fade in, whole, then a 0.6 s fade out.
inline float Pop(double since, double now, double seconds) {
    const double age = now - since;
    if (age < 0.0 || age >= seconds + 0.6) return 0.0f;
    if (age < 0.15) return static_cast<float>(age / 0.15);
    return age <= seconds ? 1.0f : static_cast<float>(1.0 - (age - seconds) / 0.6);
}
/// The clock: from four fifths of the par until ten seconds past it ("the clock when you're about to miss par").
constexpr double kClockFrom = 0.8, kClockPast = 10.0;
inline bool ClockShows(double elapsed, double par) { return par > 0.0 && elapsed >= par * kClockFrom && elapsed <= par + kClockPast; }

/// A skill's name as it gets ready, for a moment.
struct ReadyWatch {
    static constexpr double kShown = 3.0;
    std::string skill;
    bool ready = false;
    double at = -100.0;
    void See(const std::string& name, bool isReady, double now) {
        if (name != skill) {
            skill = name;
            ready = isReady;  // the arena opens with it ready: nothing happened
            at = isReady ? now : -100.0;  // its name once, so it is known what it is
            return;
        }
        if (isReady && !ready) at = now;
        ready = isReady;
    }
    [[nodiscard]] float Alpha(double now) const { return Pop(at, now, kShown); }
};

// ---- perks at work, beside your health ----
constexpr int kPerkIcons = 4;

}  // namespace rmre5::ownhud
