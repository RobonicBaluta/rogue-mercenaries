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
#include <iterator>
#include <string>
#include <vector>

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
// Index from the anchored edge, independent of life state, native slot order and packet arrival.
constexpr int PartnerRow(int players, int local, int seat) {
    return players < 3 || players > 4 || local < 0 || local >= players || seat < 0 || seat >= players || seat == local
        ? -1 : seat - (seat > local ? 1 : 0);
}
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
constexpr float kPanelWidth = 254.0f, kPanelHeight = 66.0f;            // the partner's: their face and a plate of 190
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

// ---- the finish (the Refine the HUD workshop, 2026-12-25, https://claude.ai/artifact/VXAZbNqor3oPwoa4rbvLyf; the ask: "refine
// the HUD with better style and visuals"). The answers: Kijuju Heat, finished, on everything on the fight screen; a notch every
// tenth of the ring; health in Resident Evil's Fine, Caution and Danger; the partner's face; Subtle motion (numbers roll, a blink
// on a hit or a heal, parts slide in); nothing beyond the ring when low; a heartbeat line on the tag; the counter knocking down on
// each kill. hud_finish.h draws the material, own_hud_draw.inc the parts. ----

/// Health's condition (r-colour "re"): Fine above two thirds; Caution, yellow, then orange from two fifths; Danger from a quarter
/// (the game's own warning, Low) and at nothing.
enum Shade : int { kFine = 0, kCaution = 1, kLateCaution = 2, kDanger = 3 };
inline Shade ShadeOf(int hp, int max) {
    if (max <= 0) return kFine;  // nothing read yet
    if (hp <= 0 || Low(hp, max)) return kDanger;
    if (hp * 5 <= max * 2) return kLateCaution;
    if (hp * 3 <= max * 2) return kCaution;
    return kFine;
}
/// The word on the tag, beside the name.
inline const char* ConditionWord(Shade s) { return s == kFine ? "FINE" : s == kDanger ? "DANGER" : "CAUTION"; }

/// The ring's notches (r-ring "ticks"): one every tenth of the lap, the fifth (half) bolder.
constexpr int kNotches = 10;
inline float NotchDegrees(int k) { return kLap * static_cast<float>(k) / static_cast<float>(kNotches); }
inline bool BoldNotch(int k) { return k * 2 == kNotches; }

/// How far something that happened at `at` still shows, 1 at once, 0 after `seconds` (and before it happened).
inline float Blink(double at, double now, double seconds) {
    const double age = now - at;
    return age < 0.0 || age >= seconds ? 0.0f : static_cast<float>(1.0 - age / seconds);
}

/// A number that rolls to its new value (r-motion "subtle", "each change takes a third of a second to settle"): fast, then
/// settling. Its first sight, a new unit (another match's player) and a long pause start where it is.
struct Roller {
    static constexpr double kSeconds = 0.33;
    bool seen = false;
    std::uintptr_t unit = 0;
    double from = 0.0, to = 0.0, at = -100.0, last = -100.0;
    void See(std::uintptr_t ofUnit, double value, double now) {
        const bool snap = !seen || ofUnit != unit || now < last || now - last > 1.0;
        seen = true;
        unit = ofUnit;
        last = now;
        if (snap) {
            from = to = value;
            at = -100.0;
            return;
        }
        if (value == to) return;
        from = Value(now);
        to = value;
        at = now;
    }
    [[nodiscard]] double Value(double now) const {
        const double t = (now - at) / kSeconds;
        if (t < 0.0 || t >= 1.0) return to;
        const double rest = 1.0 - t;
        return from + (to - from) * (1.0 - rest * rest * rest);
    }
    [[nodiscard]] int Shown(double now) const { return static_cast<int>(std::lround(Value(now))); }
};

/// The ring blinks white as a hit lands and green as health comes back (r-motion "subtle"). In a fight only (`live`: the game and
/// the mod set health up before and after one), and from kSettle seconds into it, as MaxWatch: a fight's first moments set the
/// health of a build whose maximum is not the usual (ApplyBuildHealth), online the partner's copy's too. Not as a player goes down:
/// the game moves a downed player's health between 1 and 2. Back up from down is health coming back.
struct ChangeWatch {
    static constexpr double kHit = 0.22, kHeal = 0.35, kSettle = 2.0;
    std::uintptr_t unit = 0;
    int last = -1;
    double liveSince = -1.0;  // under 0: not in a fight
    double hitAt = -100.0, healAt = -100.0;
    void See(std::uintptr_t ofUnit, int hp, bool live, double now) {
        if (!live || ofUnit != unit || now < liveSince) liveSince = live ? now : -1.0;
        else if (liveSince < 0.0) liveSince = now;
        if (live && ofUnit == unit && last >= 0 && !Down(hp) && now - liveSince >= kSettle) {
            if (hp < last) hitAt = now;
            else if (hp > last) healAt = now;
        }
        unit = ofUnit;
        last = hp;
    }
    [[nodiscard]] float Hit(double now) const { return Blink(hitAt, now, kHit); }
    [[nodiscard]] float Heal(double now) const { return Blink(healAt, now, kHeal); }
};

/// A part slides in as it comes (r-motion "subtle", "parts slide in instead of popping on"): how far something that came at
/// `since` still has to come, 1 all the way, 0 in its place after kSlide seconds; fast, then settling.
constexpr double kSlide = 0.28;
inline float SlideOut(double since, double now) {
    const double t = std::clamp((now - since) / kSlide, 0.0, 1.0), rest = 1.0 - t;
    return static_cast<float>(rest * rest * rest);
}
/// Each overlay frame (`frame`: ImGui's count) a part is drawn says so; one that missed a frame (the pause, a cutscene, between two
/// arenas) comes from the side again. A slow frame is not a gap: the HUD stays where it is through a hitch.
struct AppearWatch {
    int frame = -100;
    double since = -100.0;
    float See(double now, int ofFrame) {
        if (ofFrame != frame && ofFrame != frame + 1) since = now;
        frame = ofFrame;
        return SlideOut(since, now);
    }
};

/// The heartbeat line on the tag (q-ecg): slow when Fine, faster in Caution, racing in Danger (and down).
inline double BeatsPerSecond(Shade s) { return s == kFine ? 1.0 : s == kDanger ? 2.5 : 1.6; }
/// One beat's corners (its fraction, the height -1..1): flat, a small rise, the spike (down a little, up to 1, under the line), a
/// slower rise, flat again.
struct BeatKey {
    double t;
    float y;
};
inline constexpr BeatKey kBeat[] = {{0.00, 0.0f}, {0.10, 0.0f}, {0.14, 0.14f}, {0.18, 0.0f}, {0.25, 0.0f}, {0.28, -0.18f}, {0.32, 1.0f},
                                    {0.36, -0.4f}, {0.40, 0.0f}, {0.50, 0.0f}, {0.58, 0.28f}, {0.66, 0.0f}, {1.00, 0.0f}};
/// The line's height at `phase` beats (only the fraction counts).
inline float Heartbeat(double phase) {
    const double t = phase - std::floor(phase);
    for (std::size_t i = 1; i < std::size(kBeat); ++i) {
        if (t <= kBeat[i].t) {
            const BeatKey& a = kBeat[i - 1];
            const BeatKey& b = kBeat[i];
            const double f = b.t > a.t ? (t - a.t) / (b.t - a.t) : 0.0;
            return static_cast<float>(a.y + (b.y - a.y) * f);
        }
    }
    return 0.0f;
}
/// The line shows this many beats, the newest at its right; it runs as fast as the heart.
constexpr double kBeatsShown = 1.25;
struct LinePoint {
    float x, y;  // 0 left .. 1 right; -1..1
};
/// The line at `now`, left to right: its two ends and every corner of the beats in view between them, so the spike is never
/// sampled away as it runs.
inline std::vector<LinePoint> HeartbeatLine(double now, Shade s) {
    const double end = now * BeatsPerSecond(s), start = end - kBeatsShown;
    std::vector<LinePoint> line;
    line.push_back({0.0f, Heartbeat(start)});
    for (double beat = std::floor(start); beat < end; beat += 1.0) {
        for (std::size_t i = 0; i + 1 < std::size(kBeat); ++i) {  // the last key is the next beat's first
            const double at = beat + kBeat[i].t;
            if (at > start && at < end) line.push_back({static_cast<float>((at - start) / kBeatsShown), kBeat[i].y});
        }
    }
    line.push_back({1.0f, Heartbeat(end)});
    return line;
}

/// The enemy counter knocks down on each kill (q-kill: "each kill gives the enemies-left number a short jolt as it drops; at 3 or
/// fewer left it turns gold"). Only a count of enemies: a boss's percent and a clock's seconds drop without one.
struct CountWatch {
    static constexpr double kJolt = 0.3;
    bool enemies = false;
    int last = -1;
    double at = -100.0;
    void See(const std::string& number, bool ofEnemies, double now) {
        const int n = number.empty() || number[0] < '0' || number[0] > '9' ? -1 : std::atoi(number.c_str());
        if (ofEnemies && enemies && n >= 0 && last >= 0 && n < last) at = now;
        enemies = ofEnemies;
        last = n;
    }
    [[nodiscard]] float Jolt(double now) const { return Blink(at, now, kJolt); }
};
constexpr int kCountGold = 3;
inline bool CountGold(const std::string& number, bool enemies) {
    if (!enemies || number.empty() || number[0] < '0' || number[0] > '9') return false;
    return std::atoi(number.c_str()) <= kCountGold;
}

/// The partner's panel (r-partner "face"): their face, then the plate with their name, number and bar. kPanelWidth is the whole.
constexpr float kPanelFace = 58.0f, kPanelFaceGap = 6.0f;
constexpr float kPanelPlate = kPanelWidth - kPanelFace - kPanelFaceGap;
/// The face out of a costume's bust (`width` by `height`, the head at its top middle): the bust's top square, its middle three
/// quarters across and its upper three quarters down.
struct FaceCrop {
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
};
inline FaceCrop FaceOf(float width, float height) {
    if (width <= 0.0f || height <= 0.0f) return {};
    FaceCrop square{0.0f, 0.0f, 1.0f, 1.0f};
    if (width <= height) square.v1 = width / height;
    else square.u0 = (1.0f - height / width) * 0.5f, square.u1 = 1.0f - square.u0;
    const float w = square.u1 - square.u0, h = square.v1 - square.v0;
    return {square.u0 + w * 0.12f, square.v0, square.u1 - w * 0.12f, square.v0 + h * 0.76f};
}

}  // namespace rmre5::ownhud
