#include "rm/characters.h"

#include <algorithm>
#include <cstdio>

#include "rm/profile.h"

namespace rm {

namespace {

constexpr struct {
    ChallengeKind kind;
    const char* name;
} kChallengeNames[] = {
    {ChallengeKind::None, "none"},
    {ChallengeKind::RunsCompleted, "runs_completed"},
    {ChallengeKind::RunsCompletedAs, "runs_completed_as"},
    {ChallengeKind::TotalKills, "total_kills"},
    {ChallengeKind::BestArena, "best_arena"},
    {ChallengeKind::CreditsEarned, "credits_earned"},
    {ChallengeKind::NoDamageArenas, "no_damage_arenas"},
    {ChallengeKind::SRankArenas, "s_rank_arenas"},
    {ChallengeKind::SPlusArenas, "s_plus_arenas"},
    {ChallengeKind::JillMirror, "jill_mirror"},
    {ChallengeKind::BossBeaten, "boss_beaten"},
};

}  // namespace

std::optional<ChallengeKind> ParseChallengeKind(std::string_view name) {
    for (const auto& entry : kChallengeNames) {
        if (name == entry.name) return entry.kind;
    }
    return std::nullopt;
}

std::string_view ChallengeKindName(ChallengeKind k) {
    for (const auto& entry : kChallengeNames) {
        if (entry.kind == k) return entry.name;
    }
    return "none";
}

std::string_view CharacterGateName(CharacterGate g) {
    switch (g) {
        case CharacterGate::Selectable: return "selectable";
        case CharacterGate::Unknown: return "unknown";
        case CharacterGate::Disabled: return "disabled";
        case CharacterGate::Locked: return "locked";
        case CharacterGate::NotInstalled: return "not_installed";
    }
    return "unknown";
}

CharacterGate CheckCharacter(const CharacterDef* def, const StringSet& unlocked_characters) {
    if (def == nullptr) return CharacterGate::Unknown;
    if (!def->enabled) return CharacterGate::Disabled;
    const bool gated = def->unlock_cost_credits > 0 || def->unlock.kind != ChallengeKind::None;
    if (gated && unlocked_characters.find(def->id) == unlocked_characters.end()) {
        return CharacterGate::Locked;
    }
    return CharacterGate::Selectable;
}

CharacterGate CheckSkin(const SkinDef& skin, const StringSet& unlocked_characters) {
    if (skin.unlock.kind != ChallengeKind::None && unlocked_characters.find(skin.id) == unlocked_characters.end()) {
        return CharacterGate::Locked;
    }
    return CharacterGate::Selectable;
}

std::int64_t SPlusClears(const AchievementsRecord& achievements) {
    const auto it = achievements.counters.find("splus_arenas");
    if (it != achievements.counters.end()) return it->second;
    std::int64_t total = 0;
    for (const auto& [key, count] : achievements.counters) {
        if (key.starts_with("splus_as:") && count > 0) total += std::min<std::int64_t>(count, INT32_MAX - total);
    }
    return total;
}

ChallengeProgress CheckChallenge(const Challenge& challenge, const ProfileStats& stats, const AchievementsRecord* achievements) {
    ChallengeProgress p;
    if (challenge.kind == ChallengeKind::None || challenge.count <= 0) return p;
    p.target = challenge.count;
    std::int64_t current = 0;
    switch (challenge.kind) {
        case ChallengeKind::None: break;
        case ChallengeKind::RunsCompleted: current = stats.runs_completed; break;
        case ChallengeKind::RunsCompletedAs: {
            const auto it = stats.runs_completed_as.find(challenge.character);
            current = it == stats.runs_completed_as.end() ? 0 : it->second;
            break;
        }
        case ChallengeKind::TotalKills: current = stats.total_kills; break;
        case ChallengeKind::BestArena: current = stats.best_arena; break;
        case ChallengeKind::CreditsEarned: current = stats.credits_earned; break;
        case ChallengeKind::NoDamageArenas: current = stats.no_damage_arenas; break;
        case ChallengeKind::SRankArenas: current = stats.s_rank_arenas; break;
        case ChallengeKind::SPlusArenas:
            if (achievements) current = SPlusClears(*achievements);
            break;
        case ChallengeKind::JillMirror:
            current = achievements && achievements->earned.count("sec-fairytale") ? 1 : 0;
            break;
        case ChallengeKind::BossBeaten: current = stats.bosses_beaten.count(challenge.boss) != 0 ? 1 : 0; break;
    }
    p.current = std::clamp<std::int64_t>(current, 0, p.target);
    return p;
}

ChallengeProgress CheckChallenge(const CharacterDef& def, const ProfileStats& stats) {
    return CheckChallenge(def.unlock, stats);
}

const SkinDef* FindSkin(const CharacterDef& def, std::string_view skin_id) {
    if (def.skins.empty()) return nullptr;
    if (skin_id.empty()) return &def.skins.front();
    const auto it = std::find_if(def.skins.begin(), def.skins.end(), [&](const SkinDef& s) { return s.id == skin_id; });
    return it == def.skins.end() ? nullptr : &*it;
}

CharacterDef ApplySkin(const CharacterDef& def, const SkinDef& skin) {
    CharacterDef out = def;
    if (!skin.starting_weapons.empty()) out.starting_weapons = skin.starting_weapons;
    if (!skin.starting_passive.empty()) out.starting_passive = skin.starting_passive;
    for (const std::string& perk : skin.skill_pool) {
        if (std::find(out.skill_pool.begin(), out.skill_pool.end(), perk) == out.skill_pool.end()) {
            out.skill_pool.push_back(perk);
        }
    }
    if (skin.costume_index >= 0) out.costume_index = skin.costume_index;
    out.build = skin.build;
    return out;
}

void ApplyPerkBuild(SkinBuild& build, const SkinBuild& perk) {
    for (const auto& [category, value] : perk.category_damage) build.category_damage[category] += value;
    build.melee_damage += perk.melee_damage;
    build.rarity_shift += perk.rarity_shift;
    build.max_health_mult *= perk.max_health_mult;
    build.heal_mult *= perk.heal_mult;
    build.supply_take_mult *= perk.supply_take_mult;
    build.supply_rounds_mult *= perk.supply_rounds_mult;
    build.supplies_mult *= perk.supplies_mult;
    build.ammo_stack_mult *= perk.ammo_stack_mult;
    for (const auto& [item, mult] : perk.stack_mult) {
        const auto it = std::find_if(build.stack_mult.begin(), build.stack_mult.end(), [item = item](const auto& s) { return s.first == item; });
        if (it == build.stack_mult.end()) build.stack_mult.emplace_back(item, mult);
        else it->second *= mult;
    }
    for (const std::string& c : perk.never_offered.categories) build.never_offered.categories.push_back(c);
    for (const std::string& id : perk.never_offered.ids) build.never_offered.ids.push_back(id);
    for (const std::string& c : perk.infinite_ammo.categories) build.infinite_ammo.categories.push_back(c);
    for (const std::string& id : perk.infinite_ammo.ids) build.infinite_ammo.ids.push_back(id);
    // One conversion of drops at a time: a skin's own (Safari's mines) wins over the perk's.
    if (build.drops_as < 0) build.drops_as_held_ammo = build.drops_as_held_ammo || perk.drops_as_held_ammo;
    for (const auto& pick : perk.pickup_as) build.pickup_as.push_back(pick);
    build.break_grabs = build.break_grabs || perk.break_grabs;
    for (const std::string& e : perk.gun_elements) {
        if (std::find(build.gun_elements.begin(), build.gun_elements.end(), e) == build.gun_elements.end()) build.gun_elements.push_back(e);
    }
    build.arena_element = build.arena_element || perk.arena_element;
    build.refine_every_shop = build.refine_every_shop || perk.refine_every_shop;
    build.refine_price_mult *= perk.refine_price_mult;
    build.fuel_regen_mult *= perk.fuel_regen_mult;
    // The grenades' (the Perk Workshop's pouches and Squad Tactics): bonuses add, the blasts take the wider.
    build.grenade_damage += perk.grenade_damage;
    if (perk.grenade_blast_m > build.grenade_blast_m) {
        build.grenade_blast_m = perk.grenade_blast_m;
        build.grenade_blast_fraction = perk.grenade_blast_fraction;
    }
    if (perk.cluster_bomblets > build.cluster_bomblets) {
        build.cluster_bomblets = perk.cluster_bomblets;
        build.cluster_damage_fraction = perk.cluster_damage_fraction;
        build.cluster_radius_m = perk.cluster_radius_m;
    }
    build.incendiary_burns = build.incendiary_burns || perk.incendiary_burns;
    build.flash_masked = build.flash_masked || perk.flash_masked;
    build.flash_extra_seconds = std::max(build.flash_extra_seconds, perk.flash_extra_seconds);
    for (const auto& [category, regen] : perk.empty_ammo_regen) build.empty_ammo_regen.try_emplace(category, regen);
    if (perk.kill_refill_chance > build.kill_refill_chance) {
        build.kill_refill_chance = perk.kill_refill_chance;
        build.kill_refill_fraction = perk.kill_refill_fraction;
        build.kill_refill_source = perk.kill_refill_source;
    }
    for (const auto& [category, chance] : perk.headshot_refund) {
        double& mine = build.headshot_refund[category];
        mine = std::max(mine, chance);
    }
    for (const CharmDef& charm : perk.charms) {
        if (std::none_of(build.charms.begin(), build.charms.end(), [&charm](const CharmDef& c) { return c.id == charm.id; })) {
            build.charms.push_back(charm);
        }
    }
    // The skins round of 2026-11-30: HUNK's Neck Snap, Krauser's Mutated Arm, Piers's Overcharge are style perks.
    build.melee_execute_below = std::max(build.melee_execute_below, perk.melee_execute_below);
    build.melee_kill_heal += perk.melee_kill_heal;
    for (const auto& item : perk.clear_items) build.clear_items.push_back(item);
    build.kill_supplies += perk.kill_supplies;
    build.fifth_survivor |= perk.fifth_survivor;
    build.funded_ammo |= perk.funded_ammo;
    build.elite_training |= perk.elite_training;
    build.shop_price_mult *= perk.shop_price_mult;
    for (const auto& c : perk.chain_items) build.chain_items.push_back(c);
    if (perk.overcharge.every > 0 && build.overcharge.every <= 0) build.overcharge = perk.overcharge;
    // Krauser's Knife Master: more arrows a melee kill; a perk's own start and cap only raise the build's.
    build.bow_arrows.start = std::max(build.bow_arrows.start, perk.bow_arrows.start);
    build.bow_arrows.max = std::max(build.bow_arrows.max, perk.bow_arrows.max);
    build.bow_arrows.per_melee_kill += perk.bow_arrows.per_melee_kill;
    build.bow_arrows.per_clear += perk.bow_arrows.per_clear;
    // Claire's Escape Artist.
    build.chest_keys_exempt = build.chest_keys_exempt || perk.chest_keys_exempt;
    // Sherry's Regeneration (her style trait): the stronger of the two.
    if (perk.regen.per_second > build.regen.per_second) build.regen = perk.regen;
    // Claire's Raccoon City Biker: the likelier push per category; her charge's twists add or join.
    for (const auto& [category, chance] : perk.knockback) {
        double& mine = build.knockback[category];
        mine = std::max(mine, chance);
    }
    build.special_refund_per_kill += perk.special_refund_per_kill;
    build.special_burns = build.special_burns || perk.special_burns;
    build.bow_laser = build.bow_laser || perk.bow_laser;
    build.special_sure_crits = std::max(build.special_sure_crits, perk.special_sure_crits);
    // A perk's special (Krauser's Mutated Arm): the first free button.
    if (perk.special.Any()) {
        if (!build.special.Any()) build.special = perk.special;
        else if (!build.special_2.Any()) build.special_2 = perk.special;
    }
}

void ApplyCharmSpecial(SkinBuild& build) {
    if (!build.special_charm.empty()) return;
    for (const CharmDef& charm : build.charms) {
        if (!charm.special.Any()) continue;
        // The first free button: LB+RB, else LB+R3 (the character's skill has LB+RB).
        if (!build.special.Any()) {
            build.special = charm.special;
            build.special_charm_slot = 0;
        } else if (!build.special_2.Any()) {
            build.special_2 = charm.special;
            build.special_charm_slot = 1;
        } else {
            return;
        }
        build.special_charm = charm.id;
        return;
    }
}

void ApplySkills(std::vector<CharacterDef>& characters, const SkillsConfig& skills, std::vector<std::string>& errors) {
    for (const SkillEntry& entry : skills.characters) {
        const auto c = std::find_if(characters.begin(), characters.end(), [&entry](const CharacterDef& d) { return d.id == entry.character; });
        if (c == characters.end()) {
            errors.push_back("skills.json: unknown character '" + entry.character + "'");
            continue;
        }
        for (const auto& [skin_id, on] : entry.skins) {
            (void)on;
            if (FindSkin(*c, skin_id) == nullptr || skin_id.empty()) {
                errors.push_back("skills.json: " + entry.character + " has no skin '" + skin_id + "'");
            }
        }
        if (!skills.enabled || !entry.enabled) continue;
        for (SkinDef& skin : c->skins) {
            const auto sw = entry.skins.find(skin.id);
            if (sw != entry.skins.end() && !sw->second) continue;
            SkinBuild& b = skin.build;
            if (entry.own_special) {
                b.skill_slot = 0;
                continue;
            }
            if (b.special.Any()) {
                if (b.special_2.Any()) {
                    errors.push_back("skills.json: " + c->id + "'s skin " + skin.id + " has two specials already: no button for " +
                                     entry.skill.name + " (switch it off for this skin)");
                    continue;
                }
                b.special_2 = b.special;  // R2 "both": the skin's own special moves to LB+R3
            }
            b.special = entry.skill;
            b.skill_slot = 0;
        }
    }
}

std::string MoveLevelLine(const SkillsConfig& skills, const MoveUpgrade& u, int level) {
    if (level < 1 || level > 2) return {};
    const std::string& trick = u.text[static_cast<std::size_t>(level - 1)];
    const bool boost = level == 1 ? u.faster : u.harder;
    const double share = level == 1 ? skills.faster : skills.harder;
    char pct[16];
    std::snprintf(pct, sizeof(pct), "%.0f%%", share * 100.0);
    const std::string word = level == 1 ? " faster" : " harder";
    if (!boost || !(share > 0.0)) return trick;
    if (trick.empty()) return (level == 1 ? "Charges " : "Hits ") + std::string(pct) + word;
    return trick + "; " + pct + word;
}

bool AllowedModPage(std::string_view url) {
    for (const std::string_view host : {std::string_view("https://www.nexusmods.com/"), std::string_view("https://residentevilmodding.boards.net/")}) {
        if (url.size() > host.size() && url.substr(0, host.size()) == host) return true;
    }
    return false;
}

double RegenHeal(const SkinBuild::Regen& regen, double unhurt_seconds, double dt, double health) {
    if (regen.per_second <= 0.0 || dt <= 0.0 || unhurt_seconds < regen.after_seconds || health >= regen.cap) return 0.0;
    return std::min(regen.per_second * dt, regen.cap - health);
}

bool WeaponFilter::Allows(std::string_view base_id, std::string_view category) const {
    if (Empty()) return true;
    return std::find(categories.begin(), categories.end(), category) != categories.end() ||
           std::find(ids.begin(), ids.end(), base_id) != ids.end();
}

}  // namespace rm
