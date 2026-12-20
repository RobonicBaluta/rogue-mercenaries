// The daily run (2026-11-30, the user's pick on the Content Roadmap's "A new way to play": "Daily run: one seed a day for
// everyone, its character and route fixed, your best score kept"). A day (UTC, "2026-11-30") is a seed; the seed draws the
// character, its outfit and the run's length (EconomyConfig::Daily), so everyone who plays that day gets the same
// character, outfit and run map. Only the game's own outfits are drawn: a mod's needs its files, which not every player
// has. The profile keeps each day's result (DailyRecord) and the best one.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace rm {

class Content;

struct DailyPlan {
    std::string date;  // "2026-11-30", UTC
    std::uint64_t seed = 0;
    std::string character_id;
    std::string skin_id;
    std::string length_id;
    /// With EconomyConfig::Daily::fixed_perks: the day's perks for its character, Style, Supply and Support in that order
    /// (a slot with nothing to draw is left out); empty otherwise.
    std::vector<std::string> perks;
    /// DAILY FOR TWO (2026-12-20, the Online: Next Moves workshop's D1 "pair": "The day also draws a second character and
    /// outfit for the partner seat (never the same one). Each of you wears yours and plays the day's perks for them."):
    /// the partner seat's character, outfit and perks (drawn as the day's own are, on dice of their own); empty when the
    /// pool has no second character.
    std::string partner_character_id;
    std::string partner_skin_id;
    std::vector<std::string> partner_perks;
    [[nodiscard]] bool has_partner() const { return valid() && !partner_character_id.empty() && !partner_skin_id.empty(); }
    [[nodiscard]] bool valid() const { return !date.empty() && !character_id.empty() && !skin_id.empty() && !length_id.empty(); }
};

/// The UTC day of `unix_seconds` as "YYYY-MM-DD" (the civil calendar, days before 1970 too).
std::string DailyDate(std::int64_t unix_seconds);
/// A well-formed "YYYY-MM-DD" naming a real day (years 1970 to 9999).
bool ValidDailyDate(std::string_view date);
/// The day's seed, the same on every machine: the date's FNV-1a through splitmix64.
std::uint64_t DailySeed(std::string_view date);
/// The day's character, outfit and length (EconomyConfig::Daily), whatever a profile has opened; invalid without a daily,
/// for a bad date, or when no character or length can be drawn. The same content gives every machine the same plan.
DailyPlan PlanDaily(const Content& content, std::string_view date);
/// The day as menus write it: "30 NOV 2026" (the date itself when it is not one).
std::string DailyLabel(std::string_view date);
/// DAILY FOR TWO: the online run's first map, one of `pool` (the online arena maps) drawn from the day's seed, the same on
/// both PCs; -1 for an empty pool or an invalid plan.
int DailyFirstStage(const DailyPlan& plan, const std::vector<int>& pool);

}  // namespace rm
