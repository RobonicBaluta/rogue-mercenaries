#include "rm/weapons.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "rm/content.h"

namespace rm {
namespace {

double RoundTo(double v, double scale) { return std::round(v * scale) / scale; }

/// Compact number: up to `decimals` places, trailing zeros removed.
std::string Num(double v, int decimals = 1) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.*f", decimals, v);
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    return s;
}

}  // namespace

std::string_view WeaponCategoryName(WeaponCategory c) {
    switch (c) {
        case WeaponCategory::Handgun: return "handgun";
        case WeaponCategory::Shotgun: return "shotgun";
        case WeaponCategory::Smg: return "smg";
        case WeaponCategory::Rifle: return "rifle";
        case WeaponCategory::MachineGun: return "machine_gun";
        case WeaponCategory::Magnum: return "magnum";
        case WeaponCategory::Bow: return "bow";
        case WeaponCategory::Launcher: return "launcher";
        case WeaponCategory::Melee: return "melee";
        case WeaponCategory::Flamethrower: return "flamethrower";
    }
    return "handgun";
}

std::optional<WeaponCategory> ParseWeaponCategory(std::string_view name) {
    for (WeaponCategory c : {WeaponCategory::Handgun, WeaponCategory::Shotgun, WeaponCategory::Smg,
                             WeaponCategory::Rifle, WeaponCategory::MachineGun,
                             WeaponCategory::Magnum, WeaponCategory::Bow, WeaponCategory::Launcher,
                             WeaponCategory::Melee, WeaponCategory::Flamethrower}) {
        if (WeaponCategoryName(c) == name) return c;
    }
    return std::nullopt;
}

std::string_view AffixKindName(AffixKind k) {
    switch (k) {
        case AffixKind::DamagePct: return "damage_pct";
        case AffixKind::CritChance: return "crit_chance";
        case AffixKind::CritMultPct: return "crit_mult_pct";
        case AffixKind::LowHpTargetDamagePct: return "low_hp_target_damage_pct";
        case AffixKind::SuppliesOnKill: return "supplies_on_kill";
        case AffixKind::UniqueLowHpTargetBonus: return "low_hp_target_bonus";
        case AffixKind::UniqueKillStreakExtend: return "kill_streak_extend";
        case AffixKind::UniqueExecute: return "execute";
        case AffixKind::UniqueDragonsBreath: return "dragons_breath";
        case AffixKind::UniqueChainLightning: return "chain_lightning";
        case AffixKind::UniqueBottomless: return "bottomless";
        case AffixKind::UniqueOverkill: return "overkill";
        case AffixKind::UniqueLastWord: return "last_word";
        case AffixKind::UniqueBloodthirst: return "bloodthirst";
    }
    return "damage_pct";
}

std::string_view ElementName(Element e) {
    switch (e) {
        case Element::Incendiary: return "incendiary";
        case Element::Shock: return "shock";
        case Element::Cryo: return "cryo";
        case Element::Explosive: return "explosive";
        case Element::Toxic: return "toxic";
    }
    return "incendiary";
}

std::optional<Element> ParseElement(std::string_view name) {
    for (Element e : kAllElements) {
        if (ElementName(e) == name) return e;
    }
    return std::nullopt;
}

std::vector<Element> BuildElementsFor(const std::vector<std::string>& names, const std::vector<std::string>& categories,
                                      const WeaponBaseDef* base) {
    if (!categories.empty()) {
        if (base == nullptr) return {};
        const std::string own(WeaponCategoryName(base->category));
        if (std::find(categories.begin(), categories.end(), own) == categories.end()) return {};
    }
    return ParseElements(names);
}

std::vector<Element> ParseElements(const std::vector<std::string>& names) {
    std::vector<Element> out;
    for (const std::string& n : names) {
        if (const auto e = ParseElement(n)) out.push_back(*e);
    }
    return out;
}

std::optional<AffixKind> ParseAffixKind(std::string_view name) {
    for (AffixKind k : {AffixKind::DamagePct, AffixKind::CritChance, AffixKind::CritMultPct,
                        AffixKind::LowHpTargetDamagePct, AffixKind::SuppliesOnKill}) {
        if (AffixKindName(k) == name) return k;
    }
    return std::nullopt;
}

std::optional<AffixKind> ParseUniqueEffect(std::string_view name) {
    for (AffixKind k : {AffixKind::UniqueLowHpTargetBonus, AffixKind::UniqueKillStreakExtend, AffixKind::UniqueExecute,
                        AffixKind::UniqueDragonsBreath, AffixKind::UniqueChainLightning, AffixKind::UniqueBottomless,
                        AffixKind::UniqueOverkill, AffixKind::UniqueLastWord, AffixKind::UniqueBloodthirst}) {
        if (AffixKindName(k) == name) return k;
    }
    return std::nullopt;
}

bool IsUniqueAffix(AffixKind k) {
    switch (k) {
        case AffixKind::DamagePct:
        case AffixKind::CritChance:
        case AffixKind::CritMultPct:
        case AffixKind::LowHpTargetDamagePct:
        case AffixKind::SuppliesOnKill: return false;
        default: return true;
    }
}

std::string DescribeLevelPerks(const WeaponLevelPerks& pl, int steps) {
    std::string more;
    if (steps <= 0) return more;
    const auto add = [&more](const std::string& part) { more += (more.empty() ? "" : ", ") + part; };
    const auto pct = [steps](double perLevel) { return Num(perLevel * steps) + "%"; };
    const auto metres = [steps](const char* what, double perLevel) { return std::string(what) + " +" + Num(perLevel * steps, 2) + " m"; };
    if (pl.fuel_pct > 0.0) add("fuel +" + pct(pl.fuel_pct));
    if (pl.refill_pct > 0.0) add("refill +" + pct(pl.refill_pct));
    if (pl.reach_m > 0.0) add(metres("reach", pl.reach_m));
    if (pl.extra_every_levels > 0) add(std::to_string(1 + steps / pl.extra_every_levels) + " an arena");
    if (pl.blast_m > 0.0) add(metres("blast", pl.blast_m));
    if (pl.free_round_pct > 0.0) add(pct(pl.free_round_pct) + " a shot keeps its round");
    if (pl.status_pct > 0.0) add(pct(pl.status_pct) + " a hit burns or poisons");
    if (pl.magazine > 0) add("+" + std::to_string(pl.magazine * steps) + " in the magazine");
    if (pl.ramp_pct > 0.0) add("up to +" + pct(pl.ramp_pct) + " while firing");
    if (pl.stagger_pct > 0.0) add(pct(pl.stagger_pct) + " a hit staggers");
    if (pl.crit_pct > 0.0) add("crit +" + pct(pl.crit_pct));
    if (pl.pierce_pct > 0.0) add(pct(pl.pierce_pct) + " to the one behind");
    if (pl.explode_every > 0) add("one in " + std::to_string(std::max(2, pl.explode_every - (steps - 1))) + " explodes");
    if (pl.chain_targets > 0) add("the stun jumps to " + std::to_string(pl.chain_targets * steps) + " more");
    if (pl.stun_s > 0.0) add("stun +" + Num(pl.stun_s * steps) + " s");
    if (pl.stunned_damage_pct > 0.0) add("stunned take +" + pct(pl.stunned_damage_pct));
    if (pl.supplies_per_kill > 0.0) add(std::string("+") + kNairaSign + Num(pl.supplies_per_kill * steps, 2) + " a kill");
    if (pl.headshot_refund_pct > 0.0) add(pct(pl.headshot_refund_pct) + " a headshot gives its round back");
    return more;
}

WeaponInstance MakeStartingWeapon(std::string_view base_id, std::string instance_id) {
    WeaponInstance w;
    w.instance_id = std::move(instance_id);
    w.base_id = std::string(base_id);
    return w;
}

namespace {

double RoundAffix(AffixKind kind, double v) {
    switch (kind) {
        case AffixKind::SuppliesOnKill: return std::max(0.05, RoundTo(v, 20.0));  // kills pay it exactly (KillShare)
        case AffixKind::CritChance: return RoundTo(v, 1000.0);
        default: return RoundTo(v, 100.0);
    }
}

// Elements a gun may get: the content's, none of `exclude`, with a weight above 0.
std::vector<const ElementDef*> ElementPool(const Content& content, const std::vector<Element>& exclude) {
    std::vector<const ElementDef*> pool;
    for (const ElementDef& e : content.elements()) {
        if (e.weight > 0.0 && std::find(exclude.begin(), exclude.end(), e.element) == exclude.end()) pool.push_back(&e);
    }
    return pool;
}

const ElementDef* PickWeighted(Rng& rng, const std::vector<const ElementDef*>& pool) {
    double total = 0.0;
    for (const ElementDef* e : pool) total += e->weight;
    if (pool.empty() || !(total > 0.0)) return nullptr;
    double roll = rng.NextDouble() * total;
    for (const ElementDef* e : pool) {
        if (roll < e->weight) return e;
        roll -= e->weight;
    }
    return pool.back();
}

enum class ElementMode { Roll, Offer };

// Adds what `rarity` has and `w` lacks: regular affixes up to its count (kinds not yet on the
// gun), legendary effects (ids not yet on it), then its element: rolled by weight (a new gun) or
// two offered to choose from (a refine), never one of `exclude`. The element is drawn last, so a
// gun of a tier without one draws as it did before the rarity remake.
void FillToRarity(Rng& rng, const Content& content, const Capabilities& caps, WeaponInstance& w, Rarity rarity,
                  ElementMode mode, const std::vector<Element>& exclude) {
    const EconomyConfig::WeaponRarityRule& rule = content.economy().weapon_rarity[RarityIndex(rarity)];
    int regular = 0;
    int uniques_on = 0;
    for (const Affix& a : w.affixes) {
        if (IsUniqueAffix(a.kind)) {
            ++uniques_on;
        } else {
            ++regular;
        }
    }

    std::vector<const AffixDef*> pool;
    for (const AffixDef& a : content.affixes()) {
        const bool held = std::any_of(w.affixes.begin(), w.affixes.end(), [&a](const Affix& x) { return x.kind == a.kind; });
        if (!held && caps.HasAll(a.requires_capabilities)) pool.push_back(&a);
    }
    for (int i = regular; i < rule.affix_count && !pool.empty(); ++i) {
        const std::size_t k = rng.Index(pool.size());
        const AffixDef* def = pool[k];
        pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(k));
        Affix affix;
        affix.kind = def->kind;
        affix.threshold = def->threshold;
        affix.value = RoundAffix(def->kind, rng.UniformReal(def->min, def->max) * rule.magnitude_mult);
        w.affixes.push_back(std::move(affix));
    }

    std::vector<const UniqueAffixDef*> uniques;
    for (const UniqueAffixDef& u : content.unique_affixes()) {
        const bool held = std::any_of(w.affixes.begin(), w.affixes.end(), [&u](const Affix& x) { return x.unique_id == u.id; });
        if (!held && caps.HasAll(u.requires_capabilities)) uniques.push_back(&u);
    }
    for (int i = uniques_on; i < rule.unique_count && !uniques.empty(); ++i) {
        const std::size_t k = rng.Index(uniques.size());
        const UniqueAffixDef* def = uniques[k];
        uniques.erase(uniques.begin() + static_cast<std::ptrdiff_t>(k));
        Affix affix;
        affix.kind = def->kind;
        affix.value = def->value;
        affix.threshold = def->threshold;
        affix.unique_id = def->id;
        w.affixes.push_back(std::move(affix));
    }

    // One element a gun (2026-11-11): only a gun without one, and without an offer waiting, gets it.
    if (rule.element_count > 0 && w.elements.empty() && w.element_offer.empty()) {
        if (mode == ElementMode::Offer) {
            w.element_offer = OfferElements(rng, content, exclude, 2);
        } else if (const auto e = RollElement(rng, content, exclude)) {
            w.elements.push_back(*e);
        }
    }
    w.element_evolved = w.element_evolved || rule.element_evolved;
}

}  // namespace

std::optional<Element> RollElement(Rng& rng, const Content& content, const std::vector<Element>& exclude) {
    const ElementDef* e = PickWeighted(rng, ElementPool(content, exclude));
    return e != nullptr ? std::optional<Element>(e->element) : std::nullopt;
}

std::vector<Element> OfferElements(Rng& rng, const Content& content, const std::vector<Element>& exclude, int count) {
    std::vector<const ElementDef*> pool = ElementPool(content, exclude);
    std::vector<Element> out;
    while (static_cast<int>(out.size()) < count) {
        const ElementDef* e = PickWeighted(rng, pool);
        if (e == nullptr) break;
        out.push_back(e->element);
        std::erase(pool, e);
    }
    return out;
}

WeaponInstance GenerateWeapon(Rng& rng, const Content& content, const Capabilities& caps,
                              std::string_view base_id, Rarity rarity, std::string instance_id,
                              const std::vector<Element>& exclude) {
    WeaponInstance w;
    w.instance_id = std::move(instance_id);
    w.base_id = std::string(base_id);
    w.rarity = rarity;
    FillToRarity(rng, content, caps, w, rarity, ElementMode::Roll, exclude);
    return w;
}

WeaponInstance RefineWeapon(Rng& rng, const Content& content, const Capabilities& caps, const WeaponInstance& w,
                            const std::vector<Element>& exclude) {
    if (w.rarity == Rarity::Exotic) return w;
    WeaponInstance out = w;
    const Rarity to = kAllRarities[RarityIndex(w.rarity) + 1];
    const auto& rules = content.economy().weapon_rarity;
    const double from_mult = rules[RarityIndex(w.rarity)].magnitude_mult;
    const double scale = from_mult > 0.0 ? rules[RarityIndex(to)].magnitude_mult / from_mult : 1.0;
    for (Affix& a : out.affixes) {
        if (!IsUniqueAffix(a.kind)) a.value = RoundAffix(a.kind, a.value * scale);
    }
    out.rarity = to;
    FillToRarity(rng, content, caps, out, to, ElementMode::Offer, exclude);
    return out;
}

WeaponInstance MakeNamedWeapon(Rng& rng, const Content& content, const Capabilities& caps, const NamedWeaponDef& named,
                               std::string instance_id, const std::vector<Element>& exclude) {
    WeaponInstance w = GenerateWeapon(rng, content, caps, named.base, named.rarity, std::move(instance_id), exclude);
    w.named_id = named.id;
    for (const std::string& id : named.uniques) {
        const UniqueAffixDef* def = content.FindUnique(id);
        if (def == nullptr || std::any_of(w.affixes.begin(), w.affixes.end(), [&id](const Affix& a) { return a.unique_id == id; })) continue;
        Affix a;
        a.kind = def->kind;
        a.value = def->value;
        a.threshold = def->threshold;
        a.unique_id = def->id;
        w.affixes.push_back(std::move(a));
    }
    if (named.damage_pct != 0.0) {
        Affix a;
        a.kind = AffixKind::DamagePct;
        a.value = named.damage_pct;
        w.affixes.push_back(a);
    }
    // Its own stats: in place of any rolled affix of the same kind, so its numbers are always its own.
    for (const Affix& fixed : named.affixes) {
        std::erase_if(w.affixes, [&fixed](const Affix& a) { return a.unique_id.empty() && !IsUniqueAffix(a.kind) && a.kind == fixed.kind; });
    }
    for (const Affix& fixed : named.affixes) w.affixes.push_back(fixed);
    return w;
}

const NamedWeaponDef* NamedOf(const Content& content, const WeaponInstance& w) {
    return w.named_id.empty() ? nullptr : content.FindNamedWeapon(w.named_id);
}

std::string WeaponDisplayName(const Content& content, const WeaponInstance& w) {
    if (const NamedWeaponDef* n = NamedOf(content, w)) return n->name;
    const WeaponBaseDef* def = content.FindWeapon(w.base_id);
    return def != nullptr ? def->name : w.base_id;
}

std::string DescribeAffix(const Affix& affix, const Content* content) {
    std::string unique_name = affix.unique_id;
    if (content != nullptr && !affix.unique_id.empty()) {
        if (const UniqueAffixDef* u = content->FindUnique(affix.unique_id)) unique_name = u->name;
    }
    switch (affix.kind) {
        case AffixKind::DamagePct: return (affix.value < 0.0 ? "" : "+") + Num(affix.value) + "% damage";
        case AffixKind::CritChance: return "+" + Num(affix.value * 100.0) + "% crit chance";
        case AffixKind::CritMultPct: return "+" + Num(affix.value) + "% crit damage";
        case AffixKind::LowHpTargetDamagePct:
            return "+" + Num(affix.value) + "% damage vs targets below " +
                   Num(affix.threshold * 100.0) + "% HP";
        case AffixKind::SuppliesOnKill: return std::string("+") + kNairaSign + Num(affix.value, 2) + " per kill";
        case AffixKind::UniqueLowHpTargetBonus:
            return unique_name + ": +" + Num(affix.value * 100.0) + "% damage vs targets below " +
                   Num(affix.threshold * 100.0) + "% HP";
        case AffixKind::UniqueKillStreakExtend:
            return unique_name + ": kills extend kill-streak windows by " + Num(affix.value) + "s";
        case AffixKind::UniqueExecute:
        case AffixKind::UniqueDragonsBreath:
        case AffixKind::UniqueChainLightning:
        case AffixKind::UniqueBottomless:
        case AffixKind::UniqueOverkill:
        case AffixKind::UniqueLastWord:
        case AffixKind::UniqueBloodthirst: {
            const UniqueAffixDef* u = content != nullptr ? content->FindUnique(affix.unique_id) : nullptr;
            return u != nullptr && !u->description.empty() ? unique_name + ": " + u->description : unique_name;
        }
    }
    return "?";
}

std::string DescribeElement(Element e, const Content* content, bool evolved) {
    const ElementDef* d = content != nullptr ? content->FindElement(e, evolved) : nullptr;
    if (d == nullptr) return std::string(ElementName(e));
    return d->description.empty() ? d->name : d->name + ": " + d->description;
}

}  // namespace rm
