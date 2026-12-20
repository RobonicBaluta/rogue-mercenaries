#include "rm/upgrade_stats.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "rm/content.h"
#include "rm/economy.h"

namespace rm {
namespace {

std::string Num(double v, int decimals) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

// A signed amount with its unit after it: "+8%", "-5%", "+1.25 m".
std::string Signed(double v, int decimals, const std::string& unit) {
    const std::string n = Num(v, decimals);
    return (n[0] == '-' ? n : "+" + n) + unit;
}

// Two signed amounts as a line shows them, to `decimals` places (trailing zeros dropped): the game's tables' measured
// numbers whole, the content's exact ones as they are; more places when the two would read the same.
void AddSigned(std::vector<StatChange>& out, const char* label, double now, double after, const std::string& unit = "%", int decimals = 0) {
    if (std::fabs(now - after) < 1e-9) return;
    for (int d = decimals; d <= 3; ++d) {
        StatChange c{label, Signed(now, d, unit), Signed(after, d, unit)};
        if (c.now == c.after) continue;
        out.push_back(std::move(c));
        return;
    }
}

void AddPlain(std::vector<StatChange>& out, const char* label, const std::string& now, const std::string& after) {
    if (now != after) out.push_back({label, now, after});
}

std::string Lower(std::string s) {
    for (char& c : s) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    return s;
}

std::string Capitalised(std::string s) {
    if (!s.empty() && s[0] >= 'a' && s[0] <= 'z') s[0] = static_cast<char>(s[0] - 'a' + 'A');
    return s;
}

// A regular bonus as a line: its label and its value ("DAMAGE", "+12%").
StatChange AffixLine(const Affix& a) {
    switch (a.kind) {
        case AffixKind::DamagePct: return {"DAMAGE", Signed(a.value, 1, "%"), ""};
        case AffixKind::CritChance: return {"CRIT CHANCE", Signed(a.value * 100.0, 1, "%"), ""};
        case AffixKind::CritMultPct: return {"CRIT DAMAGE", Signed(a.value, 1, "%"), ""};
        case AffixKind::LowHpTargetDamagePct: return {"DAMAGE BELOW " + Num(a.threshold * 100.0, 1) + "% HEALTH", Signed(a.value, 1, "%"), ""};
        case AffixKind::SuppliesOnKill: return {"NAIRA A KILL", std::string("+") + kNairaSign + Num(a.value, 2), ""};
        default: return {std::string(AffixKindName(a.kind)), Num(a.value, 2), ""};
    }
}

// "Incendiary or Toxic" (an element offer's names).
std::string OfferNames(const std::vector<Element>& offer, const Content& content) {
    std::string out;
    for (std::size_t i = 0; i < offer.size(); ++i) {
        const ElementDef* d = content.FindElement(offer[i]);
        out += (i == 0 ? "" : i + 1 == offer.size() ? " or " : ", ") + (d != nullptr ? d->name : std::string(ElementName(offer[i])));
    }
    return out;
}

}  // namespace

std::vector<StatChange> UpgradeStats(const Content& content, const WeaponInstance& gun, int level) {
    std::vector<StatChange> out;
    AddSigned(out, "DAMAGE", LevelDamageBonus(content.economy(), level) * 100.0, LevelDamageBonus(content.economy(), level + 1) * 100.0);
    if (const WeaponBaseDef* base = content.FindWeapon(gun.base_id); base != nullptr && base->per_level.Any()) {
        for (StatChange& c : LevelPerkChanges(base->per_level, std::max(0, level - 1), std::max(0, level))) out.push_back(std::move(c));
    }
    return out;
}

std::vector<StatChange> LevelPerkChanges(const WeaponLevelPerks& pl, int now, int after) {
    std::vector<StatChange> out;
    const auto by = [](double perLevel, int steps) { return perLevel * steps; };
    if (pl.fuel_pct > 0.0) AddSigned(out, "FUEL", by(pl.fuel_pct, now), by(pl.fuel_pct, after), "%", 2);
    if (pl.refill_pct > 0.0) AddSigned(out, "REFILL", by(pl.refill_pct, now), by(pl.refill_pct, after), "%", 2);
    if (pl.reach_m > 0.0) AddSigned(out, "REACH", by(pl.reach_m, now), by(pl.reach_m, after), " m", 2);
    if (pl.extra_every_levels > 0) {
        AddPlain(out, "USES AN ARENA", std::to_string(1 + now / pl.extra_every_levels), std::to_string(1 + after / pl.extra_every_levels));
    }
    if (pl.blast_m > 0.0) AddSigned(out, "BLAST", by(pl.blast_m, now), by(pl.blast_m, after), " m", 2);
    if (pl.free_round_pct > 0.0) AddSigned(out, "ROUND KEPT", by(pl.free_round_pct, now), by(pl.free_round_pct, after), "%", 2);
    if (pl.status_pct > 0.0) AddSigned(out, "BURNS OR POISONS", by(pl.status_pct, now), by(pl.status_pct, after), "%", 2);
    if (pl.magazine > 0) AddSigned(out, "EXTRA ROUNDS", by(pl.magazine, now), by(pl.magazine, after), "");
    if (pl.ramp_pct > 0.0) AddSigned(out, "DAMAGE WHILE FIRING", by(pl.ramp_pct, now), by(pl.ramp_pct, after), "%", 2);
    if (pl.stagger_pct > 0.0) AddSigned(out, "STAGGER", by(pl.stagger_pct, now), by(pl.stagger_pct, after), "%", 2);
    if (pl.crit_pct > 0.0) AddSigned(out, "CRIT CHANCE", by(pl.crit_pct, now), by(pl.crit_pct, after), "%", 2);
    if (pl.pierce_pct > 0.0) AddSigned(out, "TO THE ONE BEHIND", by(pl.pierce_pct, now), by(pl.pierce_pct, after), "%", 2);
    if (pl.explode_every > 0) {
        // One in explode_every from level 2, one fewer a level, at least one in 2 (DescribeLevelPerks).
        const auto every = [&](int steps) {
            return steps <= 0 ? std::string("NONE") : "1 IN " + std::to_string(std::max(2, pl.explode_every - (steps - 1)));
        };
        AddPlain(out, "HIT EXPLODES", every(now), every(after));
    }
    if (pl.chain_targets > 0) AddSigned(out, "STUN JUMPS TO", by(pl.chain_targets, now), by(pl.chain_targets, after), "");
    if (pl.stun_s > 0.0) AddSigned(out, "STUN", by(pl.stun_s, now), by(pl.stun_s, after), " s", 2);
    if (pl.stunned_damage_pct > 0.0) AddSigned(out, "STUNNED TAKE", by(pl.stunned_damage_pct, now), by(pl.stunned_damage_pct, after), "%", 2);
    if (pl.supplies_per_kill > 0.0) {
        AddPlain(out, "NAIRA A KILL", std::string("+") + kNairaSign + Num(by(pl.supplies_per_kill, now), 2),
                 std::string("+") + kNairaSign + Num(by(pl.supplies_per_kill, after), 2));
    }
    if (pl.headshot_refund_pct > 0.0) {
        AddSigned(out, "HEADSHOT ROUND BACK", by(pl.headshot_refund_pct, now), by(pl.headshot_refund_pct, after), "%", 2);
    }
    return out;
}

std::vector<StatChange> GunTableChanges(const GunLevelTables& t, const GunStatLevels& now, const GunStatLevels& after) {
    std::vector<StatChange> out;
    const auto in = [](int level) { return level >= 0 && level < kGunStatLevels; };
    const auto at = [](int level) { return static_cast<std::size_t>(level); };
    if (in(now.capacity) && in(after.capacity) && t.capacity[at(now.capacity)] > 0 && t.capacity[at(after.capacity)] > 0) {
        AddPlain(out, "ROUNDS", std::to_string(t.capacity[at(now.capacity)]), std::to_string(t.capacity[at(after.capacity)]));
    }
    // The reload time's multiplier and the time between shots, each from its level 0 (the gun's start).
    if (in(now.reload) && in(after.reload) && t.reload[0] > 0.0f && t.reload[at(now.reload)] > 0.0f && t.reload[at(after.reload)] > 0.0f) {
        AddSigned(out, "RELOAD TIME", (t.reload[at(now.reload)] / t.reload[0] - 1.0) * 100.0, (t.reload[at(after.reload)] / t.reload[0] - 1.0) * 100.0);
    }
    if (in(now.fire) && in(after.fire) && t.fire[0] > 0.0f && t.fire[at(now.fire)] > 0.0f && t.fire[at(after.fire)] > 0.0f) {
        AddSigned(out, "FIRE RATE", (t.fire[0] / t.fire[at(now.fire)] - 1.0) * 100.0, (t.fire[0] / t.fire[at(after.fire)] - 1.0) * 100.0);
    }
    if (in(now.pierce) && in(after.pierce) && t.pierce[at(now.pierce)] >= 1.0f && t.pierce[at(after.pierce)] >= 1.0f) {
        AddPlain(out, "PIERCING", std::to_string(std::lround(t.pierce[at(now.pierce)])), std::to_string(std::lround(t.pierce[at(after.pierce)])));
    }
    if (in(now.critical) && in(after.critical) && t.critical[0] > 0.0f && t.critical[at(now.critical)] > 0.0f) {
        AddSigned(out, "CRITICAL", (t.critical[at(now.critical)] / t.critical[0] - 1.0) * 100.0,
                  (t.critical[at(after.critical)] / t.critical[0] - 1.0) * 100.0);
    }
    return out;
}

// A gun's lines: its element first (evolved on a Legendary gun, or the choice it waits for), then its legendary effects, then
// its bonuses.
std::vector<std::string> WeaponLines(const WeaponInstance& w, const Content& content) {
    std::vector<std::string> out;
    for (Element e : w.elements) out.push_back(DescribeElement(e, &content, w.element_evolved));
    if (w.elements.empty() && !w.element_offer.empty()) {
        out.push_back("Element to choose: " + OfferNames(w.element_offer, content) + ", or a random one");
    }
    for (const Affix& a : w.affixes) {
        if (IsUniqueAffix(a.kind)) out.push_back(DescribeAffix(a, &content));
    }
    for (const Affix& a : w.affixes) {
        if (!IsUniqueAffix(a.kind)) out.push_back(DescribeAffix(a, &content));
    }
    return out;
}

RefineSummary DescribeRefine(const WeaponInstance* now, const WeaponInstance& refined, const Content& content) {
    RefineSummary r;
    r.to = refined.rarity;
    r.from = now != nullptr ? now->rarity : RarityIndex(refined.rarity) > 0 ? kAllRarities[RarityIndex(refined.rarity) - 1] : refined.rarity;
    for (const Element e : refined.elements) {
        if (now == nullptr || std::find(now->elements.begin(), now->elements.end(), e) == now->elements.end()) {
            r.gains.push_back({false, DescribeElement(e, &content, refined.element_evolved)});  // drawn: by chance
        } else if (refined.element_evolved && !now->element_evolved) {
            const ElementDef* d = content.FindElement(e);
            r.element = (d != nullptr ? d->name : std::string(ElementName(e))) + " evolves into " + DescribeElement(e, &content, true);
        }
    }
    if (refined.elements.empty() && !refined.element_offer.empty()) {
        r.element_choice = true;
        if (now == nullptr || now->element_offer.empty()) {
            r.element = "Choose its element: " + OfferNames(refined.element_offer, content) + ", or a random one";
        }
    }
    for (const Affix& a : refined.affixes) {
        const Affix* had = nullptr;
        if (now != nullptr) {
            for (const Affix& x : now->affixes) {
                if (x.kind == a.kind && x.unique_id == a.unique_id) had = &x;
            }
        }
        if (had == nullptr) {
            r.gains.push_back({IsUniqueAffix(a.kind), DescribeAffix(a, &content)});
        } else if (!IsUniqueAffix(a.kind)) {
            StatChange line = AffixLine(*had);
            line.after = AffixLine(a).now;
            if (line.after != line.now) r.grow.push_back(std::move(line));
        }
    }
    return r;
}

std::string RefineText(const RefineSummary& r, const Content&, bool reveal, const std::string& secret) {
    std::string out = "Becomes " + Capitalised(std::string(RarityName(r.to))) + ".";
    if (!r.grow.empty()) {
        out += " Its bonuses grow:";
        for (std::size_t i = 0; i < r.grow.size(); ++i) {
            out += (i == 0 ? " " : ", ") + Lower(r.grow[i].label) + " " + r.grow[i].now + " to " + r.grow[i].after;
        }
        out += ".";
    }
    if (reveal) {
        for (const RefineSummary::Gain& g : r.gains) out += " " + g.text + ".";
    } else if (!r.gains.empty()) {
        int bonuses = 0, effects = 0;
        for (const RefineSummary::Gain& g : r.gains) (g.effect ? effects : bonuses) += 1;
        const auto count = [](int n, const char* one, const char* many) {
            return n == 1 ? std::string(one) : std::to_string(n) + " " + many;
        };
        std::string what;
        if (bonuses > 0) what = count(bonuses, "a new bonus", "new bonuses");
        if (effects > 0) what += (what.empty() ? "" : " and ") + count(effects, "a legendary effect", "legendary effects");
        out += " " + Capitalised(what) + ", " + secret + ".";
    }
    if (!r.element.empty()) out += " " + r.element + ".";
    return out;
}

}  // namespace rm
