// Nightmare bosses (EconomyConfig::Nightmare; the Boss Alternative workshop, desk boss-alternative, answered 2026-12-17): the
// harder of a boss arena's two options. Online too since 2026-12-23 where its real bosses are on (RunController::
// NightmareRuns; the adapter's online arena carries its second boss, crew and mutators to the partner's PC).
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "rm/economy.h"
#include "rm/rng.h"
#include "rm/routes.h"

namespace rm {

class Content;

namespace nightmare {

/// RunMapNode::nightmare: the boss's own difficulty (EconomyConfig::Nightmare::Own); else a mutator's id.
inline constexpr std::string_view kOwn = "own";
inline constexpr std::string_view kSwift = "swift";            // moves and strikes faster
inline constexpr std::string_view kBurning = "burning";        // its hits burn
inline constexpr std::string_view kVampiric = "vampiric";      // its hits heal it
inline constexpr std::string_view kEscort = "escort";          // calls enemies as its health falls
inline constexpr std::string_view kLastStand = "last_stand";   // faster at the end
inline constexpr std::string_view kHunter = "hunter";          // a big one walks in with it
inline constexpr std::string_view kMutators[] = {kSwift, kBurning, kVampiric, kEscort, kLastStand, kHunter};

/// A boss arena's options, its nodes in this order: the boss as it is (`simple`), the Nightmare (`hard`); -1: not there.
struct Offer {
    int simple = -1;
    int hard = -1;
};
/// Draws an arena's options from `pool` (the length's bosses): two different ones, every boss as likely. `can_be_hard`: the
/// bosses that can be the Nightmare; with no other one it is the simple one's own (Uroboros Wesker, alone at his arena).
/// `hard_open`: the Nightmare is there; `simple_gone`: only it.
Offer DrawOffer(Rng& rng, std::vector<int> pool, const std::vector<int>& can_be_hard, bool hard_open, bool simple_gone);

/// What makes a boss of `unit_class` a Nightmare: its own difficulty, or a mutator drawn for it; `mixed`: a mutator more.
/// Never two of them that speed it up, nor one it can't have (Mutator::never).
std::vector<std::string> DrawTraits(const EconomyConfig::Nightmare& cfg, Rng& rng, std::string_view unit_class, bool mixed);

[[nodiscard]] bool Has(const std::vector<std::string>& traits, std::string_view id);
/// Its name ("Nightmare Jill"), its mutators' names, and what it does in sentences: its own difficulty's, then each mutator's.
[[nodiscard]] std::string Name(const EconomyConfig::Nightmare& cfg, std::string_view boss_name);
[[nodiscard]] std::vector<std::string> MutatorNames(const EconomyConfig::Nightmare& cfg, const std::vector<std::string>& traits);
[[nodiscard]] std::string Text(const EconomyConfig::Nightmare& cfg, std::string_view unit_class, const std::vector<std::string>& traits);
/// The enemy classes it brings, besides the boss: its second boss, its crew, its escort, its hunter. The adapter loads them
/// with the stage (FindBossAdd).
[[nodiscard]] std::vector<std::string> Classes(const EconomyConfig::Nightmare& cfg, std::string_view unit_class,
                                               const std::vector<std::string>& traits);
/// The key a first win over it is kept under in ProfileStats::bosses_beaten ("nightmare:uEm84"): the achievements'.
[[nodiscard]] std::string BeatenKey(std::string_view unit_class);

}  // namespace nightmare
}  // namespace rm
