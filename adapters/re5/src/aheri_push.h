// Uroboros Aheri's push (desk bug 1586846622820868357, Mew on 0.4.0c, 2026-12-27: "nightmare Uroboros Aheri Doesn't take
// damage ... for two whole minutes while I was attacking him, he just wouldn't advance to the next phase"). Her health is out
// of reach until her main core is out, and only her own order (0x009A2510) brings it out (cEm42ActCoreEnter): in her first
// round once her two front cores (0 and 1) count broken, in her second (her +0x18DC bit 2) once all four do. A core counts
// broken from the end of its break (cEm42CActBreak's end, 0x008C3550: the core's +0x18DC bit 0x10). It breaks when its health
// (7000; re5_layout.h kAheriCoreHealth) reaches 0 through her hit check (0x008C0CD0), which takes that health only while the
// core is open (its +0x18DC lacks bit 2, or has 0x40 from a flinch); shut, a hit only adds to its flinch (past 800 x a factor,
// 1500 open). Her map's core_wait (20 s) was meant to bring her main core out after that long of her waiting: the mod started
// cEm42ActCoreEnter by hand, which never took (her action stayed cEm42ActWait in every log that tried, 2026-12-10 to 12-24),
// and it tried only when all four cores sat in their wait, which a front core's blow or flinch kept from being true at every
// 20 s mark of Mew's fight (2:33 of her waiting, her health untouched, END THIS ARENA). The push now breaks the cores her own
// order needs through her own hit check: each needed whole core one hit of its health (at least a shut core's flinch) every
// kPushEvery seconds until it breaks; her order then brings her main core out as it does for gunfire. Her wait counts in play
// time (WaitClock: a pause stops it); online only the host pushes, never at her last point (MayPush).
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

namespace rmre5::aheri {

// Her +0x18DC.
constexpr std::uint8_t kHerMainCoreOut = 0x01;  // cEm42ActCoreEnter's start (0x008C1590) sets it; her order hides the core
constexpr std::uint8_t kHerSecondRound = 0x02;  // her order needs all four cores broken
constexpr std::uint8_t kHerMainCoreHit = 0x04;  // her hit check sends core hits to her main core (+0x2154)
constexpr std::uint8_t kHerRound2Next = 0x08;   // CoreEnter's start in her first round: her order's next is cEm42ActRound2Enter
// A core's +0x18DC.
constexpr std::uint8_t kCoreShut = 0x02;    // hits only add to its flinch, unless kCoreOpened
constexpr std::uint8_t kCoreBroken = 0x10;  // its break ended: her order counts it
constexpr std::uint8_t kCoreOpened = 0x40;  // opened by a flinch (cEm42CActDamage)

constexpr int kCoreRegion = 0x3C;     // her hit check's region of core n: (n + 1) * kCoreRegion
constexpr int kPushHit = 3000;        // the least a push hit carries: past a shut core's flinch (800) and an open one's (1500) twice over
constexpr double kPushEvery = 0.5;    // seconds between two push hits on one core (a flinch between them opens it)

/// One core as the push reads it.
struct Core {
    bool present = false;
    std::string_view action;  // its action's class name
    std::uint8_t flags = 0;   // its +0x18DC
    int health = 0;           // her kAheriCoreHealth table's
    bool marked = false;      // her hit check's broken mark is on it (kAheriHitMarks bit n): its break is hers to begin
};

/// The cores her own order needs broken before her main core comes out: 0 and 1 in her first round, all four in her second.
inline int CoresNeeded(std::uint8_t herFlags) { return (herFlags & kHerSecondRound) != 0 ? 4 : 2; }

/// Her wait the push may cut: cEm42ActWait with her main core in (neither out nor taking the core hits) and no second round's
/// entry pending (her order's own next step).
inline bool PushableWait(std::string_view action, std::uint8_t herFlags) {
    return action == "cEm42ActWait" && (herFlags & (kHerMainCoreOut | kHerMainCoreHit | kHerRound2Next)) == 0;
}

/// A core a push hit may go to: whole (neither marked broken nor its break counted), in its own round of waiting, striking
/// (its blow, and the back cores' second and third, open for about 5 s) or flinching (not breaking, growing back or in her
/// death beat).
inline bool Breakable(const Core& c) {
    return c.present && !c.marked && (c.flags & kCoreBroken) == 0 &&
           (c.action == "cEm42CActWait" || c.action == "cEm42CActBlow" || c.action == "cEm42CAct2ndBlow" ||
            c.action == "cEm42CAct3rdBlow" || c.action == "cEm42CActDamage");
}

/// Her waiting in play time (her map's core_wait counts it): a pause stops it, as it stops the fight's clocks; a hitch counts
/// half a second at most. Reset at each new action of hers.
struct WaitClock {
    double tickAt = -1.0;
    double waited = 0.0;
    void Reset() { *this = {}; }
    double Tick(double now, bool paused) {
        if (tickAt >= 0.0 && !paused) waited += std::clamp(now - tickAt, 0.0, 0.5);
        tickAt = now;
        return waited;
    }
};

/// Whether the push may hit now: never while the game is paused (the world stands still); online (the host's fight) only while
/// its arena fights and she is above her last health point, which online is her death (online_bosses.h CountsAtLastPoint:
/// her adds still falling with her, the results, the shop).
inline bool MayPush(bool paused, bool online, bool fighting, int health) { return !paused && (!online || (fighting && health > 1)); }

/// Whether a hit takes the core's health (open) or only adds to its flinch (shut).
inline bool Open(std::uint8_t coreFlags) { return (coreFlags & kCoreShut) == 0 || (coreFlags & kCoreOpened) != 0; }

/// The cores to hit now, of the ones her order needs.
inline std::vector<int> CoresToBreak(std::uint8_t herFlags, const std::array<Core, 4>& cores) {
    std::vector<int> out;
    for (int i = 0; i < CoresNeeded(herFlags); ++i) {
        if (Breakable(cores[static_cast<std::size_t>(i)])) out.push_back(i);
    }
    return out;
}

/// Whether her order's count is met (her main core is hers to bring out at its next look).
inline bool CountMet(std::uint8_t herFlags, const std::array<Core, 4>& cores) {
    for (int i = 0; i < CoresNeeded(herFlags); ++i) {
        const Core& c = cores[static_cast<std::size_t>(i)];
        if (!c.present || (c.flags & kCoreBroken) == 0) return false;
    }
    return true;
}

/// One push hit's amount: the core's health, at least kPushHit (a shut core flinches open, an open one breaks), at most a short's.
inline int PushAmount(int health) { return std::clamp(health, kPushHit, 32767); }

}  // namespace rmre5::aheri
