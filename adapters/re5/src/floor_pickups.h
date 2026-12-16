#pragma once

// What a map may leave lying on its floor and in its crates in a run (desk things-i-ve-noticed, 2026-12-16). The user: "there
// should be no weapons on maps", so no gun and no launcher on any map, the game's own Ship Deck among them (three rocket
// launchers and a grenade launcher). And of a fan-made map's own pickups (Raccoon City Cemetery: 58 grenades, 44 herbs, 8
// sprays, 13 guns) the Things I've Noticed page's "cap": at most so many grenades and so many herbs, spread over the map, and
// its hourglasses; no ammo and no sprays, which a run's own drops and shop give.
//
// Only what the map's maker put there: what an enemy or a crate drops by the game's own roll, what a player puts down and what
// the mod places are not asked (world.cpp tells them apart by who makes the item). Pure: ids and places in, the records left
// out; no engine here.

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace rmre5::floorpickups {

enum class Kind {
    Gun,      // a gun, a launcher, a blade or a rod: every item of category 1 that is no throwable
    Grenade,  // hand grenade, incendiary, flash, proximity bomb
    Herb,     // herbs and their mixes, eggs (the throwable ones too)
    Spray,    // the first aid spray
    Ammo,
    Other,  // hourglasses, treasures, keys
};

inline Kind KindOf(std::uint32_t id) {
    switch (id) {
        case 0x0106: case 0x0107: case 0x0108: case 0x010A: return Kind::Grenade;
        case 0x0136: case 0x013C: case 0x013D: case 0x013E: return Kind::Herb;  // the eggs, as thrown
        case 0x0304: return Kind::Spray;
        default: break;
    }
    switch (id >> 8) {
        case 1: return Kind::Gun;
        case 2: return Kind::Ammo;
        case 3: return Kind::Herb;
        default: return Kind::Other;
    }
}

struct Rule {
    bool guns = false;  // no guns on the floor; false: no run, the game's own Mercenaries is as it was
    // A fan-made map's: the most grenades and herbs it keeps, no ammo, no sprays. -1: the map keeps all of its own.
    int grenades = -1;
    int herbs = -1;
    [[nodiscard]] bool Any() const { return guns || Capped(); }
    [[nodiscard]] bool Capped() const { return grenades >= 0 || herbs >= 0; }
    bool operator==(const Rule&) const = default;
};

// One pickup the map's maker set: its item and its place (a crate's: the place written in its record, often 0, 0, 0).
struct Pickup {
    std::uint32_t id = 0;
    std::array<float, 3> pos{};
};

// Which `most` of `at` to keep so that they cover the map: the two farthest reaches first, then always the one farthest from
// those kept. The same picks for the same list, whoever asks and however often.
inline std::vector<std::size_t> Spread(const std::vector<Pickup>& all, const std::vector<std::size_t>& at, int most) {
    if (most <= 0 || at.empty()) return {};
    if (at.size() <= static_cast<std::size_t>(most)) return at;
    const auto apart = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        double d = 0.0;
        for (std::size_t i = 0; i < 3; ++i) d += (static_cast<double>(a[i]) - b[i]) * (static_cast<double>(a[i]) - b[i]);
        return d;
    };
    std::array<float, 3> middle{};
    for (const std::size_t i : at) {
        for (std::size_t k = 0; k < 3; ++k) middle[k] += all[i].pos[k] / static_cast<float>(at.size());
    }
    std::vector<double> nearest(at.size(), std::numeric_limits<double>::max());
    std::vector<bool> taken(at.size(), false);
    std::size_t next = 0;
    for (std::size_t i = 1; i < at.size(); ++i) {
        if (apart(all[at[i]].pos, middle) > apart(all[at[next]].pos, middle)) next = i;
    }
    std::vector<std::size_t> kept;
    while (kept.size() < static_cast<std::size_t>(most)) {
        taken[next] = true;
        kept.push_back(at[next]);
        std::size_t best = at.size();
        for (std::size_t i = 0; i < at.size(); ++i) {
            nearest[i] = std::min(nearest[i], apart(all[at[i]].pos, all[at[next]].pos));
            if (!taken[i] && (best == at.size() || nearest[i] > nearest[best])) best = i;
        }
        next = best;
    }
    std::sort(kept.begin(), kept.end());
    return kept;
}

struct Plan {
    std::vector<bool> out;  // by record: not to be made
    int guns = 0, ammo = 0, sprays = 0;
    int grenades = 0, grenadesKept = 0;
    int herbs = 0, herbsKept = 0;
    [[nodiscard]] bool Out(int record) const { return record >= 0 && record < static_cast<int>(out.size()) && out[static_cast<std::size_t>(record)]; }
    bool operator==(const Plan&) const = default;
};

inline Plan PlanOf(const std::vector<Pickup>& all, const Rule& rule) {
    Plan plan;
    plan.out.assign(all.size(), false);
    std::vector<std::size_t> grenades, herbs;
    for (std::size_t i = 0; i < all.size(); ++i) {
        switch (KindOf(all[i].id)) {
            case Kind::Gun:
                ++plan.guns;
                plan.out[i] = rule.guns;
                break;
            case Kind::Ammo:
                ++plan.ammo;
                plan.out[i] = rule.Capped();
                break;
            case Kind::Spray:
                ++plan.sprays;
                plan.out[i] = rule.Capped();
                break;
            case Kind::Grenade: grenades.push_back(i); break;
            case Kind::Herb: herbs.push_back(i); break;
            case Kind::Other: break;
        }
    }
    const auto cap = [&](const std::vector<std::size_t>& at, int most, int& had, int& kept) {
        had = kept = static_cast<int>(at.size());
        if (most < 0) return;
        for (const std::size_t i : at) plan.out[i] = true;
        const std::vector<std::size_t> stay = Spread(all, at, most);
        for (const std::size_t i : stay) plan.out[i] = false;
        kept = static_cast<int>(stay.size());
    };
    cap(grenades, rule.grenades, plan.grenades, plan.grenadesKept);
    cap(herbs, rule.herbs, plan.herbs, plan.herbsKept);
    return plan;
}

}  // namespace rmre5::floorpickups
