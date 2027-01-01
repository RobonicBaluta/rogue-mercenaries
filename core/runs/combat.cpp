// Damage modifier evaluation for RunController (outgoing/incoming hooks, kill streaks).

#include <algorithm>
#include <cmath>

#include "rm/run_controller.h"

namespace rm {

std::string_view ProcKindName(ProcKind k) {
    switch (k) {
        case ProcKind::Burn: return "burn";
        case ProcKind::Poison: return "poison";
        case ProcKind::Freeze: return "freeze";
        case ProcKind::Shock: return "shock";
        case ProcKind::IgniteAround: return "ignite_around";
        case ProcKind::Arc: return "arc";
        case ProcKind::Execute: return "execute";
        case ProcKind::Explode: return "explode";
        case ProcKind::Shatter: return "shatter";
        case ProcKind::Overkill: return "overkill";
        case ProcKind::Refill: return "refill";
        case ProcKind::PoisonCloud: return "poison_cloud";
        case ProcKind::FreezeAround: return "freeze_around";
    }
    return "burn";
}

bool TargetConditionHolds(const EffectDef& ef, std::string_view target_class, bool target_is_boss) {
    switch (ef.condition) {
        case ConditionKind::TargetBoss: return target_is_boss;
        case ConditionKind::TargetClass:
            return !target_class.empty() &&
                   std::find(ef.target_classes.begin(), ef.target_classes.end(), target_class) != ef.target_classes.end();
        default: return false;
    }
}

double RunController::TargetDamageMult(std::string_view target_class, bool target_is_boss) const {
    double mult = 1.0;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == EffectKind::OutgoingDamageMult && TargetConditionHolds(ef, target_class, target_is_boss)) {
                mult *= std::max(0.0, 1.0 + ef.AtStacks(stacks).value);
            }
        }
    }
    return mult;
}

const WeaponInstance* RunController::ApplicableWeapon(const std::optional<std::string>& weapon_id, const std::optional<bool>& melee,
                                                      const std::optional<std::string>& instance_id) const {
    if (melee.value_or(false)) return nullptr;  // weapon modifiers never apply to melee
    if (WeaponIdMode()) {
        if (!weapon_id) return nullptr;
        // The gun the adapter names (one of two of a base: a unique beside its base gun), else the base's plain one, else its
        // first.
        const WeaponInstance* first = nullptr;
        for (const WeaponInstance& w : run_.weapons) {
            if (w.base_id != *weapon_id) continue;
            if (instance_id && w.instance_id == *instance_id) return &w;
            if (first == nullptr || (!first->named_id.empty() && w.named_id.empty())) first = &w;
        }
        return first;
    }
    return run_.weapons.empty() ? nullptr : &run_.weapons.front();  // sidearm slot
}

int RunController::ActiveKills(double now, double window) const {
    int n = 0;
    for (const KillRecord& r : run_.kill_records) {
        if (r.time <= now && now < r.time + window + r.extra_seconds) ++n;
    }
    return n;
}

double RunController::KillStreakBonus(double now, int* kills_in_longest_window) const {
    double bonus = 0.0;
    double longest = -1.0;
    int kills = 0;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind != EffectKind::OutgoingDamageMult || ef.condition != ConditionKind::KillStreak) continue;
            const EffectParams p = ef.AtStacks(stacks);
            const int n = ActiveKills(now, p.window_seconds);
            bonus += std::min(p.max_bonus, p.per_kill * static_cast<double>(n));
            if (p.window_seconds > longest) {
                longest = p.window_seconds;
                kills = n;
            }
        }
    }
    if (kills_in_longest_window != nullptr) *kills_in_longest_window = kills;
    return bonus;
}

std::vector<ActivePerk> RunController::ActivePerks(double now, std::optional<double> hp_fraction) const {
    std::vector<ActivePerk> out;
    if (!run_.active || run_.phase != Phase::ArenaActive) return out;
    if (run_.last_cheat_death && now >= *run_.last_cheat_death && now - *run_.last_cheat_death < kActivePerkSaved) {
        out.push_back({run_.last_cheat_source, 0.0, kActivePerkSaved - (now - *run_.last_cheat_death), true});
    }
    if (!hp_fraction && run_.player_hp && run_.player_hp_max && *run_.player_hp_max > 0.0) {
        hp_fraction = std::clamp(*run_.player_hp / *run_.player_hp_max, 0.0, 1.0);
    }
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        ActivePerk a;
        a.id = id;
        for (const EffectDef& ef : def->effects) {
            const bool out_of_hand = ef.kind == EffectKind::OutgoingDamageMult;
            if (!out_of_hand && ef.kind != EffectKind::IncomingDamageMult) continue;
            const EffectParams p = ef.AtStacks(stacks);
            // As ComputeOutgoingMultiplier and MakeIncomingProfile count them.
            if (out_of_hand && ef.condition == ConditionKind::KillStreak) {
                a.bonus += std::min(p.max_bonus, p.per_kill * static_cast<double>(ActiveKills(now, p.window_seconds)));
            } else if (out_of_hand && ef.condition == ConditionKind::AfterMelee) {
                if (!run_.last_melee_time || now < *run_.last_melee_time || now - *run_.last_melee_time > p.window_seconds) continue;
                a.bonus += p.value;
                a.seconds_left = std::max(a.seconds_left, p.window_seconds - (now - *run_.last_melee_time));
            } else if (ef.condition == ConditionKind::PlayerHpBelow) {
                if (hp_fraction && *hp_fraction < p.fraction) a.bonus += out_of_hand ? p.value : -p.value;
            }
        }
        if (a.bonus > 0.0) out.push_back(std::move(a));
    }
    return out;
}

// Two get-ups don't add up (the Sherry surge rework, 2026-12-27, the user's "do" on "Two get-ups don't add up", for everyone):
// a player carrying G-Virus and Second Wind gets up once an arena, with the better one (MakeIncomingProfile), not twice.
int RunController::CheatDeathCharges() const {
    int charges = 0;
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            if (ef.kind == EffectKind::CheatDeath) {
                charges = std::max(charges, static_cast<int>(std::floor(ef.AtStacks(stacks).per_arena)));
            }
        }
    }
    return charges;
}

bool RunController::FillSkill(double now, std::string_view source) {
    const int slot = SkillSlot();
    if (slot < 0 || slot >= kSpecialSlots) return false;
    const SkinSpecial& sp = run_.character.build.Special(slot);
    if (!sp.Any() || MoveCharge(slot).kind == "shared") return false;  // a shared one spends another button's charges
    SpecialUse& use = run_.specials[static_cast<std::size_t>(slot)];
    const SkillCharge c = MoveCharge(slot);  // at its level
    if (c.Counted()) {
        if (use.charges >= c.Most()) return false;
        use.charges = c.Most();
        use.fill = 0.0;
        use.last_kill_at = -1.0;
        if (c.kind == "charges") use.charge_at = -1.0;
    } else {
        const double ready = std::max(now, use.active_until);
        if (use.ready_at <= ready) return false;
        use.ready_at = ready;
    }
    Event e = MakeEvent(EventType::PerkTriggered);
    e.Add("source", std::string(source)).Add("trigger", "skill_filled").Add("kind", sp.kind).Add("slot", slot)
        .Add("charges", use.charges).Add("now", now);
    Emit(std::move(e));
    return true;
}

void RunController::MirrorSurge(double now, double left) {
    if (!run_.active || !std::isfinite(now) || !std::isfinite(left) || left <= 0.0 || left > 60.0) return;
    if (left <= SurgeLeft(now) + 0.5) return;
    run_.surge_until = now + left;
    run_.no_reaction_until = std::max(run_.no_reaction_until, run_.surge_until);
}

OutgoingResult RunController::ComputeOutgoingMultiplier(const HitContext& hit) {
    OutgoingResult out;
    if (hit.player_hp && hit.player_hp_max && *hit.player_hp_max > 0.0) {
        run_.player_hp = *hit.player_hp;
        run_.player_hp_max = *hit.player_hp_max;
    }
    if (!run_.active || run_.phase != Phase::ArenaActive || !streams_) return out;
    NoteAchievementHit(hit);  // achievements: Sharp (a boss beaten with the knife only)
    if (hit.target_is_boss || hit.target_is_boss_for_perks) {  // Bonus Time's Mixed Arsenal on a boss
        const std::optional<std::string>& named = hit.card_weapon_id ? hit.card_weapon_id : hit.weapon_id;
        const WeaponBaseDef* gun = named ? content_->FindWeapon(*named) : nullptr;
        const std::string kind = hit.is_melee.value_or(false) ? std::string("melee")
                                 : gun != nullptr             ? std::string(WeaponCategoryName(gun->category))
                                                              : named.value_or(std::string());
        NoteBonusBossHit(kind, hit.now);
    }

    const EconomyConfig& eco = content_->economy();
    const RouteDef* route = Route();
    OutgoingBreakdown& b = out.breakdown;
    b.route_mult = route != nullptr ? route->modifiers.outgoing_damage_mult : 1.0;
    // A long run's later arenas: tougher enemies (EconomyConfig::Ladder).
    b.route_mult /= 1.0 + eco.ladder.toughness_per_arena * eco.ladder.Steps(run_.arena_index);
    // Ascension's Thick hides: regular enemies take more to bring down. Their health stays the game's, so a kill's points
    // still come from it (the user's page: "tougher enemies don't make bigger scores on their own").
    if (!hit.target_is_boss) b.route_mult /= std::max(0.1, Ascension().enemy_hp_mult);
    // A boss scaled past the game's health limit (EconomyConfig::Ladder::boss_hp_cap): it has the limit, and the player's damage
    // to it is divided by how far past it was, so the whole of its health counts.
    if ((hit.target_is_boss || hit.online_boss_bar) && eco.ladder.boss_hp_cap > 0 && director_) {
        const int scaled = hit.target_is_second_boss ? director_->SecondBossHp() : director_->BossHp();
        b.route_mult *= BossBarDamage(scaled, eco.ladder.boss_hp_cap, hit.target_is_second_boss && SeatCount() > 2);
    }

    std::optional<double> target_fraction;
    if (hit.target_hp && hit.target_hp_max && *hit.target_hp_max > 0.0) {
        target_fraction = std::clamp(*hit.target_hp / *hit.target_hp_max, 0.0, 1.0);
    }
    std::optional<double> player_fraction;
    if (run_.player_hp && run_.player_hp_max && *run_.player_hp_max > 0.0) {
        player_fraction = std::clamp(*run_.player_hp / *run_.player_hp_max, 0.0, 1.0);
    }

    double crit_chance = 0.0;
    double best_crit_mult = 0.0;
    double crit_extra = 0.0;
    bool no_crits = false;  // a stop's curse, Shaky Hands
    // The gun's category, for a damage multiplier that names one (a stop's curse, Dull Blades).
    std::string_view gun_category;
    if (hit.weapon_id && !hit.is_melee.value_or(false)) {
        if (const WeaponBaseDef* base = content_->FindWeapon(*hit.weapon_id)) gun_category = WeaponCategoryName(base->category);
    }
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            const EffectParams p = ef.AtStacks(stacks);
            if (ef.kind == EffectKind::Crit) {
                crit_chance += p.chance;
                best_crit_mult = std::max(best_crit_mult, p.multiplier);
                continue;
            }
            if (ef.kind == EffectKind::NoCrits) {
                no_crits = true;
                continue;
            }
            if (ef.kind != EffectKind::OutgoingDamageMult) continue;
            switch (ef.condition) {
                case ConditionKind::Always: b.perk_bonus += p.value; break;
                case ConditionKind::TargetHpBelow:
                    if (target_fraction && *target_fraction < p.fraction) b.perk_bonus += p.value;
                    break;
                case ConditionKind::KillStreak:
                    b.kill_streak_bonus +=
                        std::min(p.max_bonus, p.per_kill * static_cast<double>(ActiveKills(hit.now, p.window_seconds)));
                    break;
                case ConditionKind::PlayerHpBelow:
                    if (player_fraction && *player_fraction < p.fraction) b.perk_bonus += p.value;
                    break;
                case ConditionKind::AfterMelee:
                    if (run_.last_melee_time && hit.now >= *run_.last_melee_time &&
                        hit.now - *run_.last_melee_time <= p.window_seconds) {
                        b.perk_bonus += p.value;
                    }
                    break;
                case ConditionKind::WeaponCategory:
                    if (!gun_category.empty() && gun_category == ef.weapon_category) b.perk_bonus += p.value;
                    break;
                case ConditionKind::TargetClass:
                case ConditionKind::TargetBoss:
                    // A multiplier of its own (the Perk ideas workshop: "x1.5"), whatever else adds up.
                    if (TargetConditionHolds(ef, hit.target_class, hit.target_is_boss || hit.target_is_boss_for_perks)) {
                        b.target_mult *= std::max(0.0, 1.0 + p.value);
                    }
                    break;
            }
        }
    }

    // The skin's build: melee damage, the stats a run gained, a heal's damage buff.
    const SkinBuild& build = run_.character.build;
    if (hit.is_melee.value_or(false)) b.build_bonus += build.melee_damage;
    const RunStats charm = CharmStats();  // a carried charm's kill stacks (the Uroboros Virus)
    b.build_bonus += run_.stats.damage + charm.damage;
    if (hit.now < run_.damage_buff_until) b.build_bonus += run_.damage_buff;
    crit_chance += run_.stats.crit + charm.crit;
    // Damage by the category of the gun that fired (any gun of that kind, instance or not;
    // never melee).
    if (hit.weapon_id && !hit.is_melee.value_or(false) && !run_.character.build.category_damage.empty()) {
        if (const WeaponBaseDef* base = content_->FindWeapon(*hit.weapon_id)) {
            const auto it = run_.character.build.category_damage.find(std::string(WeaponCategoryName(base->category)));
            if (it != run_.character.build.category_damage.end()) b.build_bonus += it->second;
        }
    }

    const WeaponInstance* weapon = ApplicableWeapon(hit.weapon_id, hit.is_melee, hit.weapon_instance_id);
    // The magazine's last round (Last Word), and a hit that kills outright (Execute, Last Word).
    const bool last_round = hit.magazine_left.has_value() && *hit.magazine_left <= 0;
    bool execute = false;
    if (weapon != nullptr) {
        const WeaponBaseDef* base = content_->FindWeapon(weapon->base_id);
        b.weapon_base_mult = base != nullptr ? base->base_damage_mult : 1.0;
        b.weapon_bonus += LevelDamageBonus(eco, weapon->level);
        // A gun the game gives no levels: its crit chance by level (weapons.json per_level crit_pct).
        if (base != nullptr) crit_chance += base->per_level.crit_pct / 100.0 * std::max(0, weapon->level - 1);
        b.weapon_instance_id = weapon->instance_id;
        for (const Affix& af : weapon->affixes) {
            switch (af.kind) {
                case AffixKind::DamagePct: b.weapon_bonus += af.value / 100.0; break;
                case AffixKind::CritChance: crit_chance += af.value; break;
                case AffixKind::CritMultPct: crit_extra += af.value / 100.0; break;
                case AffixKind::LowHpTargetDamagePct:
                    if (target_fraction && *target_fraction < af.threshold) b.weapon_bonus += af.value / 100.0;
                    break;
                case AffixKind::UniqueLowHpTargetBonus:
                    if (target_fraction && *target_fraction < af.threshold) b.weapon_bonus += af.value;
                    break;
                case AffixKind::UniqueExecute:
                    if (target_fraction && *target_fraction < af.threshold) {
                        if (hit.target_is_boss) {
                            b.weapon_bonus += af.value;
                        } else {
                            execute = true;
                        }
                    }
                    break;
                case AffixKind::UniqueLastWord:
                    if (last_round) {
                        if (hit.target_is_boss) {
                            b.weapon_bonus += af.value;
                        } else {
                            execute = true;
                        }
                    }
                    break;
                default: break;  // kill and area effects: below and in OnEnemyKilled
            }
        }
        // Against a boss an element is more damage instead of a status; Incendiary and Toxic burn and poison
        // a boss as anyone (the user, 2026-11-22: "add dot on bosses"), in place of their bonus.
        if (hit.target_is_boss) {
            for (const auto& [el, evolved] : GunElements(*weapon)) {
                if (el == Element::Incendiary || el == Element::Toxic) continue;
                if (const ElementDef* d = content_->FindElement(el, evolved)) b.weapon_bonus += d->boss_bonus;
            }
        }
    }
    // The target's statuses, whatever hits it (melee too).
    if (hit.target_frozen) {
        if (const ElementDef* d = content_->FindElement(Element::Cryo)) b.status_mult *= d->taken_mult;
    }
    if (hit.target_poisoned) {
        if (const ElementDef* d = content_->FindElement(Element::Toxic)) b.status_mult *= d->taken_mult;
    }

    // Ada's Assassin's Mark: while it lasts a gun hit on an enemy under its share of health (no boss) kills it.
    const bool skill_execute = hit.weapon_id && !hit.target_is_boss && !hit.is_melee.value_or(false) && hit.now < run_.execute_until &&
                               target_fraction && *target_fraction < run_.execute_below;
    if (skill_execute && weapon != nullptr) execute = true;
    b.crit_chance = no_crits ? 0.0 : std::clamp(crit_chance, 0.0, eco.damage.max_crit_chance);
    // Roll only when a crit is possible so the combat stream advances only for crit builds.
    if (b.crit_chance > 0.0) b.crit = streams_->combat.NextDouble() < b.crit_chance;
    // Sheva's Scout's Mark: every hit on a marked enemy is a critical (anyone's, melee too).
    if (!no_crits && hit.target_marked) b.crit = true;
    // A perfect dodge's sure crits: the next shots (not a kick) crit whatever the roll. Leon's Lucky Break's crit harder
    // (sure_crit_mult) and are spent even on a hit that rolled a crit of its own.
    double sure_mult = 0.0;
    bool lucky = false;  // a Lucky Break shot (its crits have their own multiplier)
    if (!no_crits && run_.sure_crits > 0 && hit.weapon_id && !hit.is_melee.value_or(false) && (!b.crit || run_.sure_crit_mult > 0.0)) {
        b.crit = true;
        sure_mult = run_.sure_crit_mult;
        lucky = sure_mult > 0.0;
        if (--run_.sure_crits <= 0) run_.sure_crit_mult = 0.0;
    }
    b.crit_multiplier = (best_crit_mult > 0.0 ? best_crit_mult : eco.damage.default_crit_multiplier) + crit_extra;
    b.crit_multiplier = std::max(b.crit_multiplier, sure_mult);
    if (!no_crits && hit.now < run_.lady_death_until) {
        b.crit = true;
        b.crit_multiplier = std::max(2.0, b.crit_multiplier);
    }
    b.target_mult *= BasketMultiplier();

    b.raw = b.route_mult * std::max(0.0, 1.0 + b.perk_bonus + b.kill_streak_bonus + b.build_bonus) * b.weapon_base_mult *
            std::max(0.0, 1.0 + b.weapon_bonus) * (b.crit ? b.crit_multiplier : 1.0) * b.status_mult * b.target_mult;
    b.clamped = std::clamp(b.raw, eco.damage.outgoing_min, eco.damage.outgoing_max);
    out.multiplier = b.clamped;
    out.crit = b.crit;
    // Leon's Lucky Break at Lv 3 (the Skills Upgrade workshop, 2026-12-27, "Lucky streak"): a lucky shot that kills gives that
    // shot back.
    if (lucky && hit.target_hp && hit.base_damage * b.clamped + 1e-9 >= *hit.target_hp) {
        const int slot = run_.character.build.skill_slot;
        if (slot >= 0 && run_.character.build.Special(slot).kind == "lucky_break" && MoveLevel(slot) >= 2) {
            run_.sure_crits = std::min(run_.sure_crits + 1, 20);
            run_.sure_crit_mult = std::max(run_.sure_crit_mult, sure_mult);
        }
    }
    if (weapon != nullptr && !hit.target_is_boss) AddHitProcs(*weapon, hit.base_damage * out.multiplier, execute, out.procs);
    if (skill_execute && weapon == nullptr) {  // a gun the run does not track (the game's own): the skill's kill still
        WeaponProc p;
        p.kind = ProcKind::Execute;
        p.source = "assassin_mark";
        out.procs.push_back(std::move(p));
    }
    if (weapon != nullptr && hit.target_is_boss) {
        // A boss: only the burn and the poison of its elements (no arcs, freezes or legendary effects).
        std::vector<WeaponProc> procs;
        AddHitProcs(*weapon, hit.base_damage * out.multiplier, false, procs);
        for (WeaponProc& p : procs) {
            if ((p.kind == ProcKind::Burn || p.kind == ProcKind::IgniteAround || p.kind == ProcKind::Poison) && !p.element.empty()) {
                if (p.kind == ProcKind::IgniteAround) p.kind = ProcKind::Burn;  // Inferno's spread is for those around a Majini
                out.procs.push_back(std::move(p));
            }
        }
    }

    if (hit.is_melee.value_or(false)) run_.last_melee_time = hit.now;
    ++run_.hits_computed;

    const bool clamped = b.clamped != b.raw;
    const bool sample = damage_sample_every_ > 0 && run_.hits_computed % damage_sample_every_ == 0;
    if (sample || (clamped && !run_.clamp_logged)) {
        if (clamped) run_.clamp_logged = true;
        Event e = MakeEvent(EventType::DamageModified);
        e.Add("base_damage", hit.base_damage).Add("raw", b.raw).Add("clamped", b.clamped).Add("crit", b.crit)
            .Add("perk_bonus", b.perk_bonus).Add("kill_streak_bonus", b.kill_streak_bonus)
            .Add("weapon_bonus", b.weapon_bonus).Add("crit_chance", b.crit_chance)
            .Add("sample_every", damage_sample_every_).Add("hit_index", run_.hits_computed);
        if (!b.weapon_instance_id.empty()) e.Add("weapon_instance", b.weapon_instance_id);
        if (hit.weapon_id) e.Add("weapon_id", *hit.weapon_id);
        Emit(std::move(e));
    }
    return out;
}

std::vector<std::pair<Element, bool>> RunController::GunElements(const WeaponInstance& weapon) const {
    std::vector<std::pair<Element, bool>> out;
    const auto add = [&out](Element e, bool evolved) {
        if (std::none_of(out.begin(), out.end(), [e](const auto& x) { return x.first == e; })) out.emplace_back(e, evolved);
    };
    for (Element e : weapon.elements) add(e, weapon.element_evolved);
    for (Element e : BuildElements(weapon.base_id)) add(e, false);
    if (run_.arena_element >= 0) add(static_cast<Element>(run_.arena_element), false);
    return out;
}

std::vector<Element> RunController::BuildElements() const { return ParseElements(run_.character.build.gun_elements); }

std::vector<Element> RunController::BuildElements(std::string_view base_id) const {
    const SkinBuild& b = run_.character.build;
    return BuildElementsFor(b.gun_elements, b.gun_elements_categories, content_->FindWeapon(base_id));
}

std::vector<std::pair<Element, bool>> RunController::ElementsOf(std::string_view base_id) const {
    for (const WeaponInstance& w : run_.weapons) {
        if (w.base_id == base_id) return GunElements(w);
    }
    return {};
}

void RunController::AddHitProcs(const WeaponInstance& weapon, double dealt, bool execute, std::vector<WeaponProc>& procs) {
    const auto roll = [this](double chance) {
        return chance >= 1.0 || (chance > 0.0 && streams_->combat.NextDouble() < chance);
    };
    const WeaponBaseDef* base = content_->FindWeapon(weapon.base_id);
    const double procMult = base != nullptr ? base->proc_chance_mult : 1.0;  // a slow gun's few hits proc more often
    for (const auto& [el, evolved] : GunElements(weapon)) {
        const ElementDef* d = content_->FindElement(el, evolved);
        if (d == nullptr) continue;
        WeaponProc p;
        p.source = d->name;
        p.element = std::string(ElementName(el));
        p.evolved = evolved;
        p.gun_own = std::find(weapon.elements.begin(), weapon.elements.end(), el) != weapon.elements.end();
        switch (el) {
            case Element::Incendiary:
            case Element::Toxic:
                if (!roll(d->chance)) continue;
                p.kind = el == Element::Incendiary ? ProcKind::Burn : ProcKind::Poison;
                p.dps = dealt * d->dps_fraction;
                p.seconds = d->seconds;
                // Inferno (evolved): the burn spreads to those around the target.
                if (el == Element::Incendiary && d->spread_radius > 0.0) {
                    p.kind = ProcKind::IgniteAround;
                    p.radius = d->spread_radius;
                }
                // Plague (evolved): the poisoned enemy's death, however it comes, poisons those around.
                if (el == Element::Toxic && d->cloud_dps_fraction > 0.0) {
                    p.cloud_dps_fraction = d->cloud_dps_fraction;
                    p.cloud_radius = d->radius;
                }
                break;
            case Element::Shock:
                if (!roll(d->chance * procMult)) continue;
                p.kind = ProcKind::Shock;
                p.damage = dealt * d->damage_fraction;
                p.radius = d->radius;
                p.targets = d->targets;
                break;
            case Element::Cryo:
                if (!roll(d->chance * procMult)) continue;
                p.kind = ProcKind::Freeze;
                p.seconds = d->seconds;
                break;
            case Element::Explosive: continue;  // on a kill
        }
        procs.push_back(std::move(p));
    }
    for (const Affix& af : weapon.affixes) {
        const UniqueAffixDef* u = af.unique_id.empty() ? nullptr : content_->FindUnique(af.unique_id);
        if (u == nullptr) continue;
        if (af.kind == AffixKind::UniqueDragonsBreath) {
            const ElementDef* fire = content_->FindElement(Element::Incendiary);
            WeaponProc p;
            p.kind = ProcKind::IgniteAround;
            p.source = u->id;
            p.dps = dealt * (fire != nullptr ? fire->dps_fraction : 0.35);
            p.seconds = fire != nullptr ? fire->seconds : 3.0;
            p.radius = u->radius;
            procs.push_back(std::move(p));
        } else if (af.kind == AffixKind::UniqueChainLightning && u->every > 0) {
            if (++run_.weapon_hits[weapon.instance_id] % u->every != 0) continue;
            WeaponProc p;
            p.kind = ProcKind::Arc;
            p.source = u->id;
            p.damage = dealt * u->value;
            p.radius = u->radius;
            p.targets = u->targets;
            procs.push_back(std::move(p));
        }
    }
    if (execute) {
        WeaponProc p;
        p.kind = ProcKind::Execute;
        p.source = "execute";
        procs.push_back(std::move(p));
    }
}

void RunController::AddKillProcs(const KillEvent& kill, const WeaponInstance* weapon, KillOutcome& out) {
    if (!kill.by_player || kill.target_is_boss) return;
    // The killing gun's own element (WeaponInstance::elements), not the build's or the arena's (WeaponProc::gun_own).
    const auto own = [weapon](Element e) {
        return weapon != nullptr && std::find(weapon->elements.begin(), weapon->elements.end(), e) != weapon->elements.end();
    };
    const auto blast = [&](ProcKind kind, const ElementDef& d, bool evolved) {
        WeaponProc p;
        p.kind = kind;
        p.source = d.name;
        p.element = std::string(ElementName(d.element));
        p.evolved = evolved;
        p.gun_own = own(d.element);
        p.damage = d.damage_fraction * kill.target_hp_max;
        if (d.damage_cap > 0.0) p.damage = std::min(p.damage, d.damage_cap);
        p.radius = d.radius;
        p.chain = kind == ProcKind::Explode ? d.chain : 0;
        p.freeze_seconds = kind == ProcKind::Shatter ? d.shatter_freeze_seconds : 0.0;
        if (p.damage > 0.0 && p.radius > 0.0) out.procs.push_back(std::move(p));
    };
    std::vector<std::pair<Element, bool>> elements;
    if (weapon != nullptr) elements = GunElements(*weapon);
    const auto evolved_of = [&elements](Element e) {
        return std::any_of(elements.begin(), elements.end(), [e](const auto& x) { return x.first == e && x.second; });
    };
    // A frozen enemy shatters whatever killed it (the player's); Absolute Zero's (an evolved Cryo
    // gun's kill) freezes those it hits.
    if (kill.target_frozen) {
        const bool evolved = evolved_of(Element::Cryo);
        if (const ElementDef* d = content_->FindElement(Element::Cryo, evolved)) blast(ProcKind::Shatter, *d, evolved);
    }
    if (weapon == nullptr) return;
    for (const auto& [el, evolved] : elements) {
        const ElementDef* d = content_->FindElement(el, evolved);
        if (d == nullptr) continue;
        if (el == Element::Explosive) blast(ProcKind::Explode, *d, evolved);
        // A Cryo gun's kill: each enemy around may freeze (its own roll, the adapter's).
        if (el == Element::Cryo && d->kill_freeze_chance > 0.0 && d->kill_freeze_radius > 0.0) {
            WeaponProc p;
            p.kind = ProcKind::FreezeAround;
            p.source = d->name;
            p.element = std::string(ElementName(el));
            p.evolved = evolved;
            p.gun_own = own(el);
            p.radius = d->kill_freeze_radius;
            p.seconds = d->seconds;
            p.chance = d->kill_freeze_chance;
            out.procs.push_back(std::move(p));
        }
    }
    for (const Affix& af : weapon->affixes) {
        const UniqueAffixDef* u = af.unique_id.empty() ? nullptr : content_->FindUnique(af.unique_id);
        if (u == nullptr) continue;
        if (af.kind == AffixKind::UniqueOverkill && kill.overkill > 0.0) {
            WeaponProc p;
            p.kind = ProcKind::Overkill;
            p.source = u->id;
            p.damage = kill.overkill * u->value;
            p.radius = u->radius;
            out.procs.push_back(std::move(p));
            out.triggered.push_back(u->id);
        } else if (af.kind == AffixKind::UniqueBottomless) {
            WeaponProc p;
            p.kind = ProcKind::Refill;
            p.source = u->id;
            out.procs.push_back(std::move(p));
            out.triggered.push_back(u->id);
        } else if (af.kind == AffixKind::UniqueBloodthirst && caps_.Has(cap::kHeal) && u->value > 0.0) {
            run_.heal_requests.push_back(HealRequest{u->value, u->id, true});
            out.heal_fraction_queued += u->value;
            out.triggered.push_back(u->id);
        }
    }
}

IncomingResult RunController::ComputeIncoming(const IncomingContext& incoming) {
    IncomingResult out;
    if (incoming.hp_max > 0.0) {
        run_.player_hp = incoming.hp;
        run_.player_hp_max = incoming.hp_max;
    }
    if (!run_.active || run_.phase != Phase::ArenaActive) return out;
    // A build's heal or dash: no damage at all for a while.
    if (incoming.now < run_.invulnerable_until) {
        out.multiplier = 0.0;
        out.raw_multiplier = 0.0;
        out.no_reaction = Transformed(incoming.now) || incoming.now < run_.no_reaction_until;  // a transformation, a dodge
        return out;
    }

    const IncomingProfile profile = MakeIncomingProfile();
    out = ApplyIncomingProfile(profile, incoming, content_->economy());
    // Unstoppable (Twin Fury's moves, the Twin Fury rebuilt workshop 2026-12-14: "she still takes the damage, but no blow,
    // grab or stun rod knocks her out of it"): the hit hurts, without its reaction.
    if (incoming.now < run_.no_reaction_until) out.no_reaction = true;
    if (out.prevent_death) {
        ArenaMetrics& a = *CurrentArena();
        ++a.cheat_death_used;
        ++run_.cheat_death_used_total;
        run_.last_cheat_death = incoming.now;
        run_.last_cheat_source = profile.cheat_source;
        // Sherry's G-Virus (2026-12-27): she gets up with her surge full, to kill her way back.
        const bool filled = profile.fill_skill && FillSkill(incoming.now, profile.cheat_source);
        Event e = MakeEvent(EventType::PerkTriggered);
        e.Add("source", profile.cheat_source).Add("trigger", "cheat_death").Add("leave_hp", out.leave_hp)
            .Add("hp", incoming.hp).Add("used_this_arena", a.cheat_death_used);  // hp: the health the killing blow found
        if (filled) e.Add("skill_filled", true);
        Emit(std::move(e));
    }
    return out;
}

IncomingProfile RunController::MakeIncomingProfile() const {
    IncomingProfile profile;
    if (!run_.active || run_.phase != Phase::ArenaActive) return profile;
    const EconomyConfig& eco = content_->economy();
    const RouteDef* route = Route();
    profile.active = true;
    profile.base = (route != nullptr ? route->modifiers.incoming_damage_mult : 1.0) *
                   (1.0 + eco.ladder.incoming_per_arena * eco.ladder.Steps(run_.arena_index)) *  // a long run's later arenas
                   Ascension().incoming_mult;  // Ascension's Hard hitters (online: the guest gets it in the profile's base)
    profile.bonus = -(run_.stats.defense + CharmStats().defense);  // a build's gained defense, a charm's stacks
    for (const auto& [id, stacks] : run_.perks) {
        const PerkDef* def = content_->FindPerk(id);
        if (def == nullptr) continue;
        for (const EffectDef& ef : def->effects) {
            const EffectParams p = ef.AtStacks(stacks);
            if (ef.kind == EffectKind::IncomingDamageMult) {
                if (ef.condition == ConditionKind::Always) {
                    profile.bonus += p.value;
                } else if (ef.condition == ConditionKind::PlayerHpBelow) {
                    profile.low_hp.push_back({p.fraction, p.value});
                }
            } else if (ef.kind == EffectKind::CheatDeath &&
                       (p.leave_hp_fraction > profile.leave_fraction ||
                        (p.leave_hp_fraction == profile.leave_fraction && p.fill_skill > 0.0 && !profile.fill_skill))) {
                // The better get-up (they don't add up: CheatDeathCharges); of two that leave as much, the one that also fills
                // the skill (Sherry's G-Virus beside Second Wind, both 25 percent).
                profile.leave_fraction = p.leave_hp_fraction;
                profile.cheat_source = id;
                profile.fill_skill = p.fill_skill > 0.0;
            }
        }
    }
    const ArenaMetrics* a = CurrentArena();
    profile.cheat_deaths_left = std::max(0, CheatDeathCharges() - (a != nullptr ? a->cheat_death_used : 0));
    profile.explosion = run_.character.build.explosion_damage_mult;
    return profile;
}

IncomingResult ApplyIncomingProfile(const IncomingProfile& profile, const IncomingContext& incoming, const EconomyConfig& eco) {
    IncomingResult out;
    if (!profile.active) return out;
    double bonus = profile.bonus;
    for (const IncomingProfile::LowHp& l : profile.low_hp) {
        if (incoming.hp_max > 0.0 && incoming.hp / incoming.hp_max < l.below) bonus += l.value;
    }
    const auto byClass = incoming.attacker_class.empty() ? eco.enemy_damage.end() : eco.enemy_damage.find(incoming.attacker_class);
    out.raw_multiplier = profile.base * std::max(0.0, 1.0 + bonus) *
                         (byClass != eco.enemy_damage.end() ? byClass->second : 1.0);  // the class's own share
    out.multiplier = std::clamp(out.raw_multiplier, eco.damage.incoming_min, eco.damage.incoming_max);
    // The game takes whole points: the adapter rounds amount x (multiplier x a blast's cut), at least 1, in doubles. The
    // same product here, so the hit that leaves the player down is the one that finds the charge, and a hit the blast cut
    // leaves standing spends none (the second read of the "Sherry's G-Virus" fix).
    const double cut = incoming.blast && profile.explosion < 1.0 ? std::max(0.0, profile.explosion) : 1.0;
    // Held in an enemy's grab, hit by another (Discord "grab from behind deal a lot damage", 2026-12-21: a Majini held Mew
    // from behind in arena 6 at Ascension 6 and the next hit, about 252 at x2.23, took 561 of 700): at most the held share of
    // the maximum health, after every multiplier and the blast's cut; a smaller hit as it is. Before the cheat-death check,
    // so a hit the cap leaves standing spends no charge.
    const double held_share = eco.damage.held_hit_max_fraction;
    if (incoming.held && held_share > 0.0 && incoming.hp_max > 0.0 && incoming.amount > 0.0 && cut > 0.0) {
        const double most = std::max(1.0, std::floor(held_share * incoming.hp_max));
        if (incoming.amount * (out.multiplier * cut) > most) {
            out.multiplier = most / (incoming.amount * cut);
            out.held_cut = true;
        }
    }
    const double final_damage = incoming.amount * (out.multiplier * cut);
    const double taken = final_damage > 0.0 ? std::max(1.0, std::round(final_damage)) : 0.0;
    if (incoming.hp > 0.0 && taken > 0.0 && incoming.hp - taken <= std::max(0.0, incoming.down_at_hp) &&
        profile.cheat_deaths_left > 0) {
        out.prevent_death = true;
        // Above the line that puts the player down, or the charge would leave them dying.
        out.leave_hp = std::max(std::floor(std::max(0.0, incoming.down_at_hp)) + 1.0, std::ceil(profile.leave_fraction * incoming.hp_max));
    }
    return out;
}

}  // namespace rm
