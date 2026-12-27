// The daily run's plan (rm/daily.h): the day, its seed, and what the seed draws.
#include "rm/daily.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <vector>

#include "rm/content.h"
#include "rm/rng.h"

namespace rm {
namespace {

// Days since 1970-01-01 to the civil year, month and day (Howard Hinnant's civil_from_days).
void CivilFromDays(std::int64_t z, std::int64_t& y, unsigned& m, unsigned& d) {
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    d = doy - (153 * mp + 2) / 5 + 1;
    m = mp < 10 ? mp + 3 : mp - 9;
    if (m <= 2) ++y;
}

bool Leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int DaysIn(int y, int m) {
    static constexpr std::array<int, 12> kDays{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    return m == 2 && Leap(y) ? 29 : kDays[static_cast<std::size_t>(m - 1)];
}

int Digits(std::string_view text) {
    int v = 0;
    for (const char c : text) {
        if (c < '0' || c > '9') return -1;
        v = v * 10 + (c - '0');
    }
    return v;
}

// The day's perks for `character` (fixed_perks; the user's pick on the leaderboards plan, 2026-12-02: "The day draws the
// perks too": everyone plays the same build, unlocked or not): one a slot, Style, Supply, Support, among the enabled perks
// for that character or for everyone; never its own trait (a run has it anyway) nor one exclusive with a perk drawn before.
// On the dice of `stream`, so the character, outfit and length stay what each day drew before.
std::vector<std::string> DrawPerks(const Content& content, const CharacterDef& character, std::uint64_t seed, std::string_view stream) {
    std::vector<std::string> out;
    Rng perks = Rng::Derive(seed, stream);
    for (const PerkCategory slot : {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support}) {
        std::vector<const PerkDef*> choices;
        for (const PerkDef& p : content.perks()) {
            if (!p.enabled || p.run_only || p.category != slot || p.id == character.starting_passive) continue;
            if (!p.characters.empty() && std::find(p.characters.begin(), p.characters.end(), character.id) == p.characters.end()) continue;
            const bool clash = std::any_of(out.begin(), out.end(), [&](const std::string& taken) {
                return std::find(p.exclusive_with.begin(), p.exclusive_with.end(), taken) != p.exclusive_with.end();
            });
            if (!clash) choices.push_back(&p);
        }
        if (!choices.empty()) out.push_back(choices[perks.Index(choices.size())]->id);
    }
    return out;
}

}  // namespace

std::string DailyDate(std::int64_t unix_seconds) {
    std::int64_t days = unix_seconds / 86400;
    if (unix_seconds % 86400 < 0) --days;  // the day a time before 1970 falls in
    std::int64_t y = 0;
    unsigned m = 0, d = 0;
    CivilFromDays(days, y, m, d);
    char buf[24];
    std::snprintf(buf, sizeof(buf), "%04lld-%02u-%02u", static_cast<long long>(y), m, d);
    return buf;
}

bool ValidDailyDate(std::string_view date) {
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') return false;
    const int y = Digits(date.substr(0, 4)), m = Digits(date.substr(5, 2)), d = Digits(date.substr(8, 2));
    if (y < 1970 || m < 1 || m > 12 || d < 1) return false;
    return d <= DaysIn(y, m);
}

std::uint64_t DailySeed(std::string_view date) {
    std::uint64_t state = Fnv1a64(std::string("rogue-daily:") + std::string(date));
    return SplitMix64(state);
}

bool DailyDrawsMods(const Content& content, std::string_view date) {
    const std::string& from = content.economy().daily.mods_from;
    return !from.empty() && ValidDailyDate(date) && date >= from;  // "YYYY-MM-DD" sorts as the days do
}

DailyPlan PlanDaily(const Content& content, std::string_view date) {
    const EconomyConfig& eco = content.economy();
    const EconomyConfig::Daily& daily = eco.daily;
    if (!daily.enabled || !ValidDailyDate(date)) return {};
    DailyPlan plan;
    plan.date = std::string(date);
    plan.seed = DailySeed(date);
    // Who: every playable character outside `exclude` with an outfit outside it: the game's own, and from mods_from on the
    // mods' too (a modded character's are all mods'); the character first, so each has the same chance whatever its number
    // of outfits (the workshop's "odds=even").
    const bool mods = DailyDrawsMods(content, date);
    struct Who {
        const CharacterDef* character;
        std::vector<const SkinDef*> skins;
    };
    std::vector<Who> pool;
    for (const CharacterDef& c : content.characters()) {
        if (!c.enabled || c.tester_only || daily.exclude.count(c.id) != 0) continue;
        Who who{&c, {}};
        for (const SkinDef& s : c.skins) {
            if ((mods || !s.mod) && daily.exclude.count(s.id) == 0) who.skins.push_back(&s);
        }
        if (!who.skins.empty()) pool.push_back(std::move(who));
    }
    std::vector<double> weights;
    for (const auto& [id, weight] : daily.lengths) {
        const auto* length = eco.ladder.enabled ? eco.ladder.Find(id) : nullptr;
        weights.push_back(length != nullptr ? weight : 0.0);
    }
    if (pool.empty()) return {};
    // Its own stream, drawn in this order: who, the outfit, the length.
    Rng rng = Rng::Derive(plan.seed, streams::kDaily);
    const Who& who = pool[rng.Index(pool.size())];
    const SkinDef* skin = who.skins[rng.Index(who.skins.size())];
    const std::size_t length = rng.WeightedIndex(weights);
    if (length >= weights.size()) return {};
    plan.character_id = who.character->id;
    plan.skin_id = skin->id;
    plan.length_id = daily.lengths[length].first;
    if (daily.fixed_perks) plan.perks = DrawPerks(content, *who.character, plan.seed, streams::kDailyPerks);
    // DAILY FOR TWO: the partner seat, from the same pool less the day's character, on its own dice (the solo draws above
    // are untouched: the day's solo plan is the same as before for everyone). Never an outfit in the day's outfit's costume
    // slot: a mod's outfit takes its slot's file, so the two would wear one model (the workshop's "online=same"; the game's
    // own outfits never share a slot, so the days without mods draw as before).
    const auto slot = [](const CharacterDef& c, const SkinDef& s) { return s.costume_index >= 0 ? s.costume_index : c.costume_index; };
    const std::int64_t daySlot = slot(*who.character, *skin);
    std::vector<Who> partners;
    for (const Who& other : pool) {
        if (other.character == who.character) continue;
        Who apart{other.character, {}};
        for (const SkinDef* s : other.skins) {
            if (daySlot < 0 || slot(*other.character, *s) != daySlot) apart.skins.push_back(s);
        }
        if (!apart.skins.empty()) partners.push_back(std::move(apart));
    }
    if (!partners.empty()) {
        Rng pick = Rng::Derive(plan.seed, streams::kDailyPartner);
        const Who& partner = partners[pick.Index(partners.size())];
        plan.partner_character_id = partner.character->id;
        plan.partner_skin_id = partner.skins[pick.Index(partner.skins.size())]->id;
        if (daily.fixed_perks) plan.partner_perks = DrawPerks(content, *partner.character, plan.seed, streams::kDailyPartnerPerks);
    }
    return plan;
}

int DailyFirstStage(const DailyPlan& plan, const std::vector<int>& pool) {
    if (!plan.valid() || pool.empty()) return -1;
    Rng rng = Rng::Derive(plan.seed, streams::kDailyMap);
    return pool[rng.Index(pool.size())];
}

std::string DailyLabel(std::string_view date) {
    if (!ValidDailyDate(date)) return std::string(date);
    static constexpr std::array<const char*, 12> kMonths{"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
                                                         "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};
    const int m = Digits(date.substr(5, 2));
    const int d = Digits(date.substr(8, 2));
    return std::to_string(d) + " " + kMonths[static_cast<std::size_t>(m - 1)] + " " + std::string(date.substr(0, 4));
}

}  // namespace rm
