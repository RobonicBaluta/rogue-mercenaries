#pragma once

// A gun's numbers for the SHOP (the user's Shop Rework answers, 2026-12-12: "Guns: their kind and three short bars (damage,
// rounds, fire rate)"; the side panel "its numbers"; Y's closer look "a gun large with its stock and top-level numbers"):
// from the game's own level tables (research/re5-engine-map.md "Gun stat tables": power, rounds and the time between shots,
// 14 levels a gun), so a mod gun on a game gun's item gets that gun's numbers. Level 0 is the gun as it comes; the top is the
// most its levels reach. The bars compare guns at a glance (a square root of the share of the most any gun has, so a
// handgun's damage still shows beside a magnum's); the panel has the figures.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "native_menu.h"

namespace rmre5::gunstock {

inline constexpr int kLevels = 14;
// The most any of the game's guns has: the S&W M500's power, the flamethrower's rounds, an automatic's 6 frames a shot.
inline constexpr float kMostPower = 2100.0f;
inline constexpr float kMostRounds = 100.0f;
inline constexpr float kFastestFire = 6.0f;

// The game's tables for one gun, as read.
struct Raw {
    std::array<float, kLevels> power{};  // its power by level (a level it lacks reads 1.0 or 0)
    std::array<int, kLevels> rounds{};   // its magazine by level (0: no such level)
    float fire = 0.0f;                   // frames between shots at level 0 (0: unknown)
};

struct Numbers {
    int power = 0, powerTop = 0;    // 0: unknown (a launcher's, the stun rod's: they don't use the table)
    int rounds = 0, roundsTop = 0;  // 0: unknown
    float fire = 0.0f;              // frames between shots (0: unknown: a bolt or a bow)
};

// `mult`: the mod's own damage multiplier for the gun (weapons.json base_damage_mult).
inline Numbers FromRaw(const Raw& raw, double mult = 1.0) {
    Numbers n;
    const auto scaled = [&](float p) { return static_cast<int>(std::lround(static_cast<double>(p) * mult)); };
    if (raw.power[0] > 1.5f) {
        n.power = n.powerTop = scaled(raw.power[0]);
        float last = raw.power[0];
        for (int i = 1; i < kLevels && raw.power[static_cast<std::size_t>(i)] > last; ++i) last = raw.power[static_cast<std::size_t>(i)];
        n.powerTop = scaled(last);
    }
    if (raw.rounds[0] > 1) {
        n.rounds = n.roundsTop = raw.rounds[0];
        for (int i = 1; i < kLevels && raw.rounds[static_cast<std::size_t>(i)] > n.roundsTop; ++i) n.roundsTop = raw.rounds[static_cast<std::size_t>(i)];
    }
    if (raw.fire > 1.0f && raw.fire <= 200.0f) n.fire = raw.fire;  // the rifles' and the bow's read 900 and 999: not a rate
    return n;
}

// A bar: the square root of the share of the most (0..1), -1 for unknown.
inline float Bar(float value, float most) {
    if (value <= 0.0f || most <= 0.0f) return -1.0f;
    return std::clamp(std::sqrt(value / most), 0.05f, 1.0f);
}

inline std::array<float, 3> Bars(const Numbers& n) {
    return {Bar(static_cast<float>(n.power), kMostPower), Bar(static_cast<float>(n.rounds), kMostRounds),
            n.fire > 0.0f ? Bar(kFastestFire, n.fire) : -1.0f};
}

// The fire rate in words (frames between shots).
inline std::string FireWord(float fire) {
    if (fire <= 0.0f) return "-";
    if (fire <= 8.0f) return "AUTOMATIC";
    if (fire <= 30.0f) return "QUICK";
    if (fire <= 60.0f) return "STEADY";
    return "SLOW";
}

inline std::string Count(int n) {
    std::string s = std::to_string(n);
    for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3) s.insert(static_cast<std::size_t>(i), ",");
    return s;
}

// The panel's numbers: DAMAGE, ROUNDS and FIRE RATE as it comes, each with its bar.
inline std::vector<nativemenu::ShopShelf::Fact> Facts(const Numbers& n) {
    const auto bars = Bars(n);
    return {{"DAMAGE", n.power > 0 ? Count(n.power) : "-", bars[0]},
            {"ROUNDS", n.rounds > 0 ? Count(n.rounds) : "-", bars[1]},
            {"FIRE RATE", FireWord(n.fire), bars[2]}};
}

// Y's closer look: the same at the most its levels reach (only what grows).
inline std::vector<nativemenu::ShopShelf::Fact> TopFacts(const Numbers& n) {
    std::vector<nativemenu::ShopShelf::Fact> out;
    if (n.powerTop > n.power) out.push_back({"DAMAGE", Count(n.powerTop), Bar(static_cast<float>(n.powerTop), kMostPower)});
    if (n.roundsTop > n.rounds) out.push_back({"ROUNDS", Count(n.roundsTop), Bar(static_cast<float>(n.roundsTop), kMostRounds)});
    return out;
}

}  // namespace rmre5::gunstock
