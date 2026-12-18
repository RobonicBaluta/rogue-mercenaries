#include "rm/perks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "rm/characters.h"

namespace rm {
namespace {

struct ParamEntry {
    std::string_view name;
    double EffectParams::*field;
};

constexpr std::array<ParamEntry, 13> kParamFields = {{
    {"value", &EffectParams::value},
    {"fraction", &EffectParams::fraction},
    {"window_seconds", &EffectParams::window_seconds},
    {"per_kill", &EffectParams::per_kill},
    {"max_bonus", &EffectParams::max_bonus},
    {"chance", &EffectParams::chance},
    {"multiplier", &EffectParams::multiplier},
    {"amount_fraction_of_max", &EffectParams::amount_fraction_of_max},
    {"amount", &EffectParams::amount},
    {"per_arena", &EffectParams::per_arena},
    {"leave_hp_fraction", &EffectParams::leave_hp_fraction},
    {"game_item", &EffectParams::game_item},
    {"every_kills", &EffectParams::every_kills},
}};

bool Contains(const std::vector<std::string>& list, std::string_view item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

}  // namespace

std::string_view PerkCategoryName(PerkCategory c) {
    switch (c) {
        case PerkCategory::Style: return "style";
        case PerkCategory::Supply: return "supply";
        case PerkCategory::Support: return "support";
        case PerkCategory::Skin: return "skin";
        case PerkCategory::Curse: return "curse";
    }
    return "style";
}

std::optional<PerkCategory> ParsePerkCategory(std::string_view name) {
    for (PerkCategory c : {PerkCategory::Style, PerkCategory::Supply, PerkCategory::Support, PerkCategory::Skin,
                           PerkCategory::Curse}) {
        if (PerkCategoryName(c) == name) return c;
    }
    return std::nullopt;
}

std::string_view EffectKindName(EffectKind k) {
    switch (k) {
        case EffectKind::OutgoingDamageMult: return "outgoing_damage_mult";
        case EffectKind::IncomingDamageMult: return "incoming_damage_mult";
        case EffectKind::Crit: return "crit";
        case EffectKind::HealOnKill: return "heal_on_kill";
        case EffectKind::SuppliesOnKill: return "supplies_on_kill";
        case EffectKind::SuppliesOnArenaClear: return "supplies_on_arena_clear";
        case EffectKind::CheatDeath: return "cheat_death";
        case EffectKind::ItemOnKill: return "item_on_kill";
        case EffectKind::ItemOnArenaClear: return "item_on_arena_clear";
        case EffectKind::ItemOnRunStart: return "item_on_start";
        case EffectKind::SuppliesKillMult: return "supplies_kill_mult";
        case EffectKind::MaxHealthMult: return "max_health_mult";
        case EffectKind::InfiniteAmmo: return "infinite_ammo";
        case EffectKind::SelfDamagePerShot: return "self_damage_per_shot";
        case EffectKind::SuppliesPerDamage: return "supplies_per_damage";
        case EffectKind::BreakInEachArena: return "break_in_each_arena";
        case EffectKind::NoCrits: return "no_crits";
        case EffectKind::ShopDiscount: return "shop_discount";
        case EffectKind::SupplyCratesEverywhere: return "supply_crates_everywhere";
        case EffectKind::ReloadOnMeleeKill: return "reload_on_melee_kill";
        case EffectKind::ChainSeconds: return "chain_seconds";
        case EffectKind::SaleFraction: return "sale_fraction";
    }
    return "outgoing_damage_mult";
}

std::optional<EffectKind> ParseEffectKind(std::string_view name) {
    for (EffectKind k : {EffectKind::OutgoingDamageMult, EffectKind::IncomingDamageMult,
                         EffectKind::Crit, EffectKind::HealOnKill, EffectKind::SuppliesOnKill,
                         EffectKind::SuppliesOnArenaClear, EffectKind::CheatDeath, EffectKind::ItemOnKill,
                         EffectKind::ItemOnArenaClear, EffectKind::ItemOnRunStart, EffectKind::SuppliesKillMult,
                         EffectKind::MaxHealthMult, EffectKind::InfiniteAmmo, EffectKind::SelfDamagePerShot,
                         EffectKind::SuppliesPerDamage, EffectKind::BreakInEachArena, EffectKind::NoCrits,
                         EffectKind::ShopDiscount, EffectKind::SupplyCratesEverywhere, EffectKind::ReloadOnMeleeKill,
                         EffectKind::ChainSeconds, EffectKind::SaleFraction}) {
        if (EffectKindName(k) == name) return k;
    }
    return std::nullopt;
}

std::string_view ConditionKindName(ConditionKind k) {
    switch (k) {
        case ConditionKind::Always: return "always";
        case ConditionKind::TargetHpBelow: return "target_hp_below";
        case ConditionKind::KillStreak: return "kill_streak";
        case ConditionKind::PlayerHpBelow: return "player_hp_below";
        case ConditionKind::AfterMelee: return "after_melee";
        case ConditionKind::WeaponCategory: return "weapon_category";
        case ConditionKind::TargetClass: return "target_class";
        case ConditionKind::TargetBoss: return "target_boss";
    }
    return "always";
}

std::optional<ConditionKind> ParseConditionKind(std::string_view name) {
    for (ConditionKind k : {ConditionKind::Always, ConditionKind::TargetHpBelow,
                            ConditionKind::KillStreak, ConditionKind::PlayerHpBelow,
                            ConditionKind::AfterMelee, ConditionKind::WeaponCategory,
                            ConditionKind::TargetClass, ConditionKind::TargetBoss}) {
        if (ConditionKindName(k) == name) return k;
    }
    return std::nullopt;
}

std::optional<double EffectParams::*> EffectParamField(std::string_view name) {
    for (const ParamEntry& e : kParamFields) {
        if (e.name == name) return e.field;
    }
    return std::nullopt;
}

EffectParams EffectDef::AtStacks(int stacks) const {
    const double extra = stacks > 1 ? static_cast<double>(stacks - 1) : 0.0;
    EffectParams out = params;
    for (const ParamEntry& e : kParamFields) {
        out.*(e.field) += per_stack.*(e.field) * extra;
    }
    return out;
}

std::vector<std::string> ImpliedCapabilities(const EffectDef& effect) {
    std::vector<std::string> caps;
    auto add = [&caps](std::string_view c) { caps.emplace_back(c); };
    switch (effect.kind) {
        case EffectKind::OutgoingDamageMult:
            add(cap::kOutgoingDamage);
            switch (effect.condition) {
                case ConditionKind::TargetHpBelow: add(cap::kEnemyHp); break;
                case ConditionKind::KillStreak: add(cap::kKillEvents); break;
                case ConditionKind::PlayerHpBelow: add(cap::kIncomingDamage); break;
                case ConditionKind::AfterMelee: add(cap::kMeleeDetect); break;
                case ConditionKind::Always: break;
                case ConditionKind::WeaponCategory: break;
                case ConditionKind::TargetClass: break;  // the hit's enemy class (HitContext::target_class)
                case ConditionKind::TargetBoss: break;
            }
            break;
        case EffectKind::IncomingDamageMult: add(cap::kIncomingDamage); break;
        case EffectKind::Crit: add(cap::kOutgoingDamage); break;
        case EffectKind::HealOnKill:
            add(cap::kKillEvents);
            add(cap::kHeal);
            break;
        case EffectKind::SuppliesOnKill:
            add(cap::kKillEvents);
            if (effect.melee_only) add(cap::kMeleeDetect);
            break;
        case EffectKind::SuppliesOnArenaClear:
            if (effect.require_no_damage) add(cap::kIncomingDamage);
            break;
        case EffectKind::CheatDeath: add(cap::kIncomingDamage); break;
        case EffectKind::ItemOnKill:
            add(cap::kKillEvents);
            add(cap::kInventory);
            if (effect.melee_only) add(cap::kMeleeDetect);
            break;
        case EffectKind::ItemOnArenaClear: add(cap::kInventory); break;
        case EffectKind::ItemOnRunStart: add(cap::kInventory); break;
        case EffectKind::SuppliesKillMult: add(cap::kKillEvents); break;
        case EffectKind::MaxHealthMult: break;
        case EffectKind::InfiniteAmmo: add(cap::kInventory); break;
        case EffectKind::SelfDamagePerShot: break;
        case EffectKind::SuppliesPerDamage: add(cap::kOutgoingDamage); break;
        case EffectKind::BreakInEachArena: break;
        case EffectKind::NoCrits: add(cap::kOutgoingDamage); break;
        case EffectKind::ShopDiscount: break;
        case EffectKind::SupplyCratesEverywhere: add(cap::kInventory); break;
        case EffectKind::ReloadOnMeleeKill:
            add(cap::kKillEvents);
            add(cap::kMeleeDetect);
            add(cap::kInventory);
            break;
        case EffectKind::ChainSeconds: add(cap::kKillEvents); break;
        case EffectKind::SaleFraction: break;
    }
    return caps;
}

std::string_view PerkGateName(PerkGate g) {
    switch (g) {
        case PerkGate::Eligible: return "eligible";
        case PerkGate::Disabled: return "disabled";
        case PerkGate::CurseNotAllowed: return "curse_not_allowed";
        case PerkGate::NotCurse: return "not_curse";
        case PerkGate::WrongCharacter: return "wrong_character";
        case PerkGate::MissingCapability: return "missing_capability";
        case PerkGate::Locked: return "locked";
        case PerkGate::MaxStacks: return "max_stacks";
        case PerkGate::Excluded: return "excluded";
        case PerkGate::RunOnly: return "run_only";
    }
    return "eligible";
}

bool CharacterMayUsePerk(const PerkDef& perk, const CharacterDef& character) {
    if (perk.characters.empty()) return true;
    if (Contains(perk.characters, character.id)) return true;
    return Contains(character.skill_pool, perk.id);
}

PerkGate CheckPerk(const PerkDef& perk, const PerkGateInput& input) {
    if (!perk.enabled) return PerkGate::Disabled;
    if (perk.run_only && !input.allow_run_only) return PerkGate::RunOnly;
    if (perk.IsCurse() && input.curses == CursePolicy::Exclude) return PerkGate::CurseNotAllowed;
    if (!perk.IsCurse() && input.curses == CursePolicy::Only) return PerkGate::NotCurse;
    if (input.character != nullptr && !CharacterMayUsePerk(perk, *input.character)) {
        return PerkGate::WrongCharacter;
    }
    if (input.capabilities != nullptr && !input.capabilities->HasAll(perk.requires_capabilities)) {
        return PerkGate::MissingCapability;
    }
    if (!input.ignore_unlock && perk.unlock_cost_credits > 0) {
        if (input.unlocked_perks == nullptr ||
            input.unlocked_perks->find(perk.id) == input.unlocked_perks->end()) {
            return PerkGate::Locked;
        }
    }
    if (input.owned != nullptr) {
        const auto it = input.owned->find(perk.id);
        if (it != input.owned->end() && it->second >= perk.max_stacks) return PerkGate::MaxStacks;
        for (const std::string& other : perk.exclusive_with) {
            const auto o = input.owned->find(other);
            if (o != input.owned->end() && o->second > 0) return PerkGate::Excluded;
        }
    }
    return PerkGate::Eligible;
}

namespace {

bool ChangesHealth(double mult) { return std::fabs(mult - 1.0) > 1e-9; }

// "A", "A and B", "A, B and C".
std::string JoinAnd(const std::vector<std::string>& parts) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i > 0) out += i + 1 == parts.size() ? " and " : ", ";
        out += parts[i];
    }
    return out;
}

// The worn perks besides `self` that change health: "Predator x0.85" each, and their product.
std::vector<std::string> HealthParts(const std::vector<const PerkDef*>& perks, const PerkDef* self, double& product) {
    std::vector<std::string> parts;
    for (const PerkDef* p : perks) {
        if (p == nullptr || p == self || (self != nullptr && p->id == self->id)) continue;
        const double mult = PerkHealthMult(*p);
        if (!ChangesHealth(mult)) continue;
        product *= mult;
        parts.push_back(p->name + " " + HealthMultWords(mult));
    }
    return parts;
}

}  // namespace

double PerkHealthMult(const PerkDef& perk) { return perk.build ? perk.build->max_health_mult : 1.0; }

std::string HealthMultWords(double mult) {
    char text[32];
    std::snprintf(text, sizeof text, "%.3f", mult);
    std::string out = text;
    while (out.size() > 1 && out.back() == '0') out.pop_back();
    if (!out.empty() && out.back() == '.') out.pop_back();
    return "x" + out;
}

std::string PerkHealthText(const PerkDef& perk, const CharacterDef& character, const SkinDef& skin,
                           const std::vector<const PerkDef*>& others) {
    const double own = PerkHealthMult(perk);
    if (!ChangesHealth(own)) return {};
    const double skinMult = skin.build.max_health_mult;
    double product = 1.0;
    const std::vector<std::string> parts = HealthParts(others, &perk, product);
    const bool bySkin = ChangesHealth(skinMult);
    if (!bySkin && parts.empty()) return {};
    const std::string total = HealthMultWords(skinMult * product * own);
    if (!bySkin) {
        return JoinAnd(parts) + (parts.size() == 1 ? " already changes" : " already change") + " health, so with this it is " + total +
               ". They multiply.";
    }
    const std::string who = skin.name + " " + (character.short_name.empty() ? character.name : character.short_name);
    std::string has = who + " has health " + HealthMultWords(skinMult);
    if (!parts.empty()) has += " and " + JoinAnd(parts);
    return has + ", so with this it is " + total + ". They multiply.";
}

std::string SkinHealthText(const SkinDef& skin, const std::vector<const PerkDef*>& worn) {
    const double skinMult = skin.build.max_health_mult;
    if (!ChangesHealth(skinMult)) return {};
    double product = 1.0;
    const std::vector<std::string> parts = HealthParts(worn, nullptr, product);
    if (parts.empty()) return {};
    return "With " + JoinAnd(parts) + " it is " + HealthMultWords(skinMult * product) + ". They multiply.";
}

}  // namespace rm
