// The style mode (EconomyConfig::Style; the user's design on the Content Roadmap's round 2, 2026-12-01: "you have a couple
// of minutes with no extension, to get over waves like in mercenaries, to accumulate rank for that stage, your style
// determines what upgrades you get in lootbox style packages, the better the rank the more loadouts of better rarity
// appears ... the better the rank less worst boxes are in the roulette and on S+ you get 2 or 3 best loot boxes"): the
// style gauge, a stage's par and rank, the roulette of boxes. The run controller keeps the state; these are its rules.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"
#include "rm/rng.h"

namespace rm::style {

using Rules = EconomyConfig::Style;

/// The gauge's letters, lowest first.
inline constexpr std::array<const char*, 5> kLetters{"D", "C", "B", "A", "S"};
inline constexpr int kTiers = 5;

/// The gauge's most: the top letter full.
double GaugeMax(const Rules& r);
/// The letter (0 D .. 4 S) a gauge is at.
int LetterOf(const Rules& r, double gauge);
/// How far into its letter (0..1; the top letter full is 1).
double FillOf(const Rules& r, double gauge);
/// The gauge after `seconds` of draining, each letter at its own rate (down through the letters).
double Drained(const Rules& r, double gauge, double seconds);
/// What a kill adds: kill_gain, times melee_gain in melee, big_gain for a big one, repeat_gain when `kind` is among `recent`
/// (the last kills' kinds).
double KillGain(const Rules& r, std::string_view kind, bool melee, bool big, const std::vector<std::string>& recent);
/// `recent` with `kind` added last (the last r.variety kept).
void Remember(const Rules& r, std::vector<std::string>& recent, std::string kind);
/// A hit: hit_letters letters lower (never below 0).
double Hit(const Rules& r, double gauge);
/// A stage's par: par_per_second a second, times 1 + par_per_level for each threat level above the first.
std::int64_t Par(const Rules& r, double seconds, int threat_level);

struct Grade {
    int passed = 0;                    // marks passed, 0..5 (C, B, A, S, S+)
    std::int64_t par = 0;
    std::optional<std::int64_t> next;  // the next mark's points (none past S+)
};
/// The rank `points` reach on `par`.
Grade GradeOf(const Rules& r, std::int64_t points, std::int64_t par);
/// The rating a rank's marks name (C at 1 .. S at 4 and 5); none at 0.
std::optional<Rating> RatingOf(int passed);

/// The roulette and its outcome for a rank (marks passed 0..5): below S+ the rank's wheel (each slot a tier, 0 the worst,
/// shuffled) and the slot it stops on, one box of that slot's tier; S+ no wheel, splus_min..splus_max boxes of the best
/// tier.
struct Draw {
    std::vector<int> wheel;
    std::vector<int> stops;
    std::vector<int> tiers;  // the boxes won, each its tier
};
Draw DrawBoxes(const Rules& r, int passed, Rng& rng);

}  // namespace rm::style
