#include "rm/ascension.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace rm {

namespace {

struct Known {
    std::string_view id;
    std::vector<std::string_view> keys;
};

// Each debuff the code knows and the numbers it reads (the workshop's cards, 2026-12-07).
const std::vector<Known>& KnownDebuffs() {
    static const std::vector<Known> known{
        {"wallet", {"supplies_mult"}},
        {"heal", {"heal_fraction"}},
        {"elites", {"from_arena", "chance_mult", "max_alive"}},
        {"prices", {"price_mult"}},
        {"hits", {"incoming_mult"}},
        {"crowd", {"budget_mult", "alive_add"}},
        {"choices", {"choices"}},
        {"threat", {"threat_add"}},
        {"hides", {"hp_mult"}},
        {"bosses", {"hp_mult", "adds"}},  // + add_at, a list
        {"cursed", {}},
        {"breakins", {"from_arena", "chance", "from_level"}},
        {"swift", {"speed"}},
        {"keys", {"drop_mult"}},
        {"broke", {}},
        {"rerolls", {"max"}},  // the bench's: the user's note on "One perk short", "change for only one reroll per shop"
    };
    return known;
}

double Num(const EconomyConfig::Ascension::Debuff& d, std::string_view key, double fallback) {
    const auto it = d.numbers.find(std::string(key));
    return it != d.numbers.end() ? it->second : fallback;
}

int Whole(double v) { return static_cast<int>(std::lround(v)); }

}  // namespace

const std::vector<std::string_view>& AscensionDebuffIds() {
    static const std::vector<std::string_view> ids = [] {
        std::vector<std::string_view> out;
        for (const Known& k : KnownDebuffs()) out.push_back(k.id);
        return out;
    }();
    return ids;
}

std::vector<std::string_view> AscensionDebuffKeys(std::string_view id) {
    for (const Known& k : KnownDebuffs()) {
        if (k.id == id) return k.keys;
    }
    return {};
}

AscensionMods ResolveAscension(const EconomyConfig::Ascension& config, int level) {
    AscensionMods m;
    m.level = std::clamp(level, 0, config.Levels());
    for (int i = 0; i < m.level; ++i) {
        const auto& d = config.debuffs[static_cast<std::size_t>(i)];
        if (d.id == "wallet") {
            m.supplies_mult *= Num(d, "supplies_mult", 0.75);
        } else if (d.id == "heal") {
            m.heal_fraction = Num(d, "heal_fraction", 0.30);
        } else if (d.id == "elites") {
            m.elites_from_start = Whole(Num(d, "from_arena", 1.0)) <= 1;
            m.elite_chance_mult *= Num(d, "chance_mult", 2.0);
            m.elite_max_alive = std::max(m.elite_max_alive, Whole(Num(d, "max_alive", 2.0)));
        } else if (d.id == "prices") {
            m.price_mult *= Num(d, "price_mult", 1.25);
        } else if (d.id == "hits") {
            m.incoming_mult *= Num(d, "incoming_mult", 1.20);
        } else if (d.id == "crowd") {
            m.budget_mult *= Num(d, "budget_mult", 1.25);
            m.alive_add += Whole(Num(d, "alive_add", 2.0));
        } else if (d.id == "choices") {
            m.reward_choices = Whole(Num(d, "choices", 2.0));
        } else if (d.id == "threat") {
            m.threat_add += Whole(Num(d, "threat_add", 1.0));
        } else if (d.id == "hides") {
            m.enemy_hp_mult *= Num(d, "hp_mult", 1.25);
        } else if (d.id == "bosses") {
            m.boss_hp_mult *= Num(d, "hp_mult", 1.30);
            m.boss_adds = Whole(Num(d, "adds", 4.0));
            m.boss_add_at = d.add_at.empty() ? std::vector<double>{0.66, 0.33} : d.add_at;
        } else if (d.id == "cursed") {
            m.cursed_start = true;
        } else if (d.id == "breakins") {
            m.break_in_from_arena = Whole(Num(d, "from_arena", 2.0));
            m.break_in_chance = Num(d, "chance", 0.60);
            m.break_in_from_level = Whole(Num(d, "from_level", 1.0));
        } else if (d.id == "swift") {
            m.enemy_speed *= Num(d, "speed", 1.15);
        } else if (d.id == "keys") {
            m.key_drop_mult *= Num(d, "drop_mult", 0.5);
        } else if (d.id == "broke") {
            m.empty_start = true;
        } else if (d.id == "rerolls") {
            m.shop_rerolls = Whole(Num(d, "max", 1.0));
        }
    }
    for (const EconomyConfig::Ascension::Band& b : config.bands) {
        if (b.from_level <= 0 || m.level < b.from_level) continue;
        ++m.band;
        m.bow_elites.insert(b.bow_elites.begin(), b.bow_elites.end());
        for (const auto& [cls, n] : b.packs) m.packs[cls] = std::max(m.packs[cls], n);
        if (b.common_plaga > 0) m.common_plaga = b.common_plaga;
        m.champion_affixes = std::max(m.champion_affixes, b.champion_affixes);
        m.mod_heavyweights = m.mod_heavyweights || b.mod_heavyweights;
        for (const std::string& c : b.heavy_specials) {
            if (std::find(m.heavy_specials.begin(), m.heavy_specials.end(), c) == m.heavy_specials.end()) m.heavy_specials.push_back(c);
        }
        if (!b.text.empty()) m.band_texts.push_back(b.text);
    }
    return m;
}

}  // namespace rm
