// Score climb (2026-11-29, the user: "I like score climb"; ROADMAP "Arena rating: Score climb"): an arena starts at 0
// points and no letter. Each kill adds its enemy's points (by its health: the bigger the threat, the more it pays) times
// the chain and the killer's clean streak; the clear adds Untouched, Quick and Finisher; the letters are marks on the
// arena's par (its enemies' own points times par_mult), S+ the last one.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>

#include "rm/economy.h"

namespace rm::score {

using Rules = EconomyConfig::RatingRules::Score;

// A kill's own points (x1.0).
inline int KillPoints(const Rules& r, double hp_max, bool boss, bool elite) {
    if (boss) return r.boss_points;
    double p = hp_max > 0.0 && r.hp_per_point > 0.0 ? hp_max / r.hp_per_point : r.default_points;
    p = std::clamp(p, static_cast<double>(r.min_points), static_cast<double>(r.max_points));
    if (elite) p *= r.elite_mult;
    return static_cast<int>(std::lround(p));
}

// The chain's multiplier: x1.0 for a first kill, rising evenly to chain_max at chain_full kills in a row.
inline double ChainMult(const Rules& r, int chain) {
    if (chain <= 1) return 1.0;
    const int full = std::max(2, r.chain_full);
    return std::min(r.chain_max, 1.0 + (r.chain_max - 1.0) * static_cast<double>(chain - 1) / static_cast<double>(full - 1));
}

// The clean streak's bonus after `seconds` without a hit: clean_step for each whole clean_step_seconds, up to clean_max.
inline double CleanBonus(const Rules& r, double seconds) {
    if (!(seconds > 0.0) || r.clean_step_seconds <= 0.0) return 0.0;
    return std::min(r.clean_max, std::floor(seconds / r.clean_step_seconds) * r.clean_step);
}

// What one kill adds: its points times the chain and the clean streak.
inline std::int64_t KillScore(const Rules& r, int points, int chain, double clean_seconds) {
    return static_cast<std::int64_t>(std::lround(static_cast<double>(points) * ChainMult(r, chain) * (1.0 + CleanBonus(r, clean_seconds))));
}

struct Clear {
    std::int64_t untouched = 0, quick = 0, finisher = 0;
    [[nodiscard]] std::int64_t Total() const { return untouched + quick + finisher; }
};

// The clear's bonuses on the score so far: Untouched (no hit all arena), Quick (each second under par, up to quick_max),
// Finisher (the last kill in melee).
inline Clear ClearBonuses(const Rules& r, std::int64_t score, bool untouched, double seconds, double par, bool finisherMelee) {
    Clear c;
    const double s = static_cast<double>(std::max<std::int64_t>(0, score));
    if (untouched) c.untouched = static_cast<std::int64_t>(std::lround(s * r.untouched_bonus));
    if (par > 0.0 && seconds >= 0.0 && seconds < par) {
        c.quick = static_cast<std::int64_t>(std::lround(s * std::min(r.quick_max, (par - seconds) * r.quick_per_second)));
    }
    if (finisherMelee) c.finisher = r.finisher_points;
    return c;
}

struct Grade {
    std::optional<Rating> letter;     // none below the first mark
    bool plus = false;                // S+
    int passed = 0;                   // marks passed, 0..5 (C, B, A, S, S+)
    std::int64_t par = 0;             // the arena's par score
    std::optional<std::int64_t> next; // the score the next letter needs (none past S+)
};

inline constexpr std::array<const char*, 5> kMarkNames{"C", "B", "A", "S", "S+"};

// The letter `score` reaches on an arena worth `worth` (its enemies' own points).
inline Grade GradeOf(const Rules& r, std::int64_t score, std::int64_t worth) {
    Grade g;
    g.par = static_cast<std::int64_t>(std::lround(static_cast<double>(std::max<std::int64_t>(0, worth)) * r.par_mult));
    if (g.par <= 0) return g;
    const auto mark = [&](std::size_t i) { return static_cast<std::int64_t>(std::lround(static_cast<double>(g.par) * r.marks[i])); };
    for (std::size_t i = 0; i < r.marks.size(); ++i) {
        if (score >= mark(i)) g.passed = static_cast<int>(i) + 1;
    }
    static constexpr std::array<Rating, 5> kLetters{Rating::C, Rating::B, Rating::A, Rating::S, Rating::S};
    if (g.passed > 0) {
        g.letter = kLetters[static_cast<std::size_t>(g.passed - 1)];
        g.plus = g.passed == 5;
    }
    if (g.passed < 5) g.next = mark(static_cast<std::size_t>(g.passed));
    return g;
}

// The arena's worth while it runs: what was killed, and the enemies left at the kills' average (default_points before any).
inline std::int64_t WorthEstimate(const Rules& r, std::int64_t worth, int scored, int remaining) {
    const double average = scored > 0 ? static_cast<double>(worth) / static_cast<double>(scored) : r.default_points;
    return worth + static_cast<std::int64_t>(std::lround(static_cast<double>(std::max(0, remaining)) * average));
}

// Points as the HUD writes them: 24,350.
inline std::string FormatPoints(std::int64_t points) {
    const bool negative = points < 0;
    std::string digits = std::to_string(negative ? -points : points);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) digits.insert(static_cast<std::size_t>(i), ",");
    return negative ? "-" + digits : digits;
}

// The letter a grade's marks name: "S+" at the fifth, else the rating's.
inline std::string MarkLetter(int passed) { return passed >= 1 && passed <= 5 ? kMarkNames[static_cast<std::size_t>(passed - 1)] : ""; }

}  // namespace rm::score
