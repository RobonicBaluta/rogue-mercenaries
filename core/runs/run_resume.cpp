#include "rm/run_resume.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>

#include <nlohmann/json.hpp>

#include "rm/rarity.h"

namespace rm {
namespace {

using nlohmann::json;

// Finite numbers only (nlohmann writes NaN and infinity as null).
double Fin(double v) { return std::isfinite(v) ? v : 0.0; }

// A field of the expected type, else `def` (missing, null or another type).
template <class T>
T Get(const json& j, const char* key, T def) {
    const auto it = j.find(key);
    if (it == j.end() || it->is_null()) return def;
    if constexpr (std::is_same_v<T, bool>) {
        return it->is_boolean() ? it->get<bool>() : def;
    } else if constexpr (std::is_arithmetic_v<T>) {
        return it->is_number() ? it->get<T>() : def;
    } else if constexpr (std::is_same_v<T, std::string>) {
        return it->is_string() ? it->get<std::string>() : def;
    } else {
        try {
            return it->get<T>();
        } catch (const json::exception&) {
            return def;
        }
    }
}

json MapToJson(const StringMap<int>& m) {
    json out = json::object();
    for (const auto& [k, v] : m) out[k] = v;
    return out;
}

void MapFromJson(const json& j, StringMap<int>& out) {
    if (!j.is_object()) return;
    for (const auto& [k, v] : j.items()) {
        if (v.is_number_integer()) out[k] = v.get<int>();
    }
}

json WeaponToJson(const WeaponInstance& w) {
    json affixes = json::array();
    for (const Affix& a : w.affixes) {
        affixes.push_back({{"kind", static_cast<int>(a.kind)}, {"value", Fin(a.value)}, {"threshold", Fin(a.threshold)}, {"unique_id", a.unique_id}});
    }
    json elements = json::array();
    for (Element e : w.elements) elements.push_back(std::string(ElementName(e)));
    json offer = json::array();
    for (Element e : w.element_offer) offer.push_back(std::string(ElementName(e)));
    return {{"instance_id", w.instance_id}, {"base_id", w.base_id}, {"level", w.level},
            {"rarity", std::string(RarityName(w.rarity))}, {"affixes", std::move(affixes)},
            {"elements", std::move(elements)}, {"element_evolved", w.element_evolved}, {"element_offer", std::move(offer)},
            {"named_id", w.named_id}};
}

WeaponInstance WeaponFromJson(const json& j) {
    WeaponInstance w;
    w.instance_id = Get(j, "instance_id", std::string());
    w.base_id = Get(j, "base_id", std::string());
    w.level = Get(j, "level", 1);
    w.rarity = ParseRarity(Get(j, "rarity", std::string("common"))).value_or(Rarity::Common);
    for (const json& a : Get(j, "affixes", json::array())) {
        Affix affix;
        affix.kind = static_cast<AffixKind>(Get(a, "kind", 0));
        affix.value = Get(a, "value", 0.0);
        affix.threshold = Get(a, "threshold", 0.0);
        affix.unique_id = Get(a, "unique_id", std::string());
        w.affixes.push_back(std::move(affix));
    }
    for (const json& e : Get(j, "elements", json::array())) {
        if (!e.is_string()) continue;
        if (const auto el = ParseElement(e.get<std::string>())) w.elements.push_back(*el);
    }
    w.element_evolved = Get(j, "element_evolved", false);
    w.named_id = Get(j, "named_id", std::string());
    for (const json& e : Get(j, "element_offer", json::array())) {
        if (!e.is_string()) continue;
        if (const auto el = ParseElement(e.get<std::string>())) w.element_offer.push_back(*el);
    }
    return w;
}

json MetricsToJson(const ArenaMetrics& a) {
    return {{"arena", a.arena},
            {"route_id", a.route_id},
            {"budget", a.budget},
            {"start_time", Fin(a.start_time)},
            {"end_time", Fin(a.end_time)},
            {"player_kills", a.player_kills},
            {"seat_kills", a.seat_kills},
            {"budget_kills", a.budget_kills},
            {"non_player_kills", a.non_player_kills},
            {"duplicate_kills", a.duplicate_kills},
            {"damage_events", a.damage_events},
            {"damage_taken", Fin(a.damage_taken)},
            {"seat_damage_taken", a.seat_damage_taken},
            {"hp_max_seen", Fin(a.hp_max_seen)},
            {"deaths", a.deaths},
            {"supplies_awarded", a.supplies_awarded},
            {"seat_supplies", a.seat_supplies},
            {"credits_accrued", a.credits_accrued},
            {"cheat_death_used", a.cheat_death_used},
            {"cult", a.cult},
            {"completed", a.completed}};
}

ArenaMetrics MetricsFromJson(const json& j) {
    ArenaMetrics a;
    a.arena = Get(j, "arena", 0);
    a.route_id = Get(j, "route_id", std::string());
    a.budget = Get(j, "budget", 0);
    a.start_time = Get(j, "start_time", 0.0);
    a.end_time = Get(j, "end_time", 0.0);
    a.player_kills = Get(j, "player_kills", 0);
    a.seat_kills = Get(j, "seat_kills", std::array<int, 4>{});
    a.budget_kills = Get(j, "budget_kills", 0);
    a.non_player_kills = Get(j, "non_player_kills", 0);
    a.duplicate_kills = Get(j, "duplicate_kills", 0);
    a.damage_events = Get(j, "damage_events", 0);
    a.damage_taken = Get(j, "damage_taken", 0.0);
    a.seat_damage_taken = Get(j, "seat_damage_taken", std::array<double, 4>{});
    a.hp_max_seen = Get(j, "hp_max_seen", 0.0);
    a.deaths = Get(j, "deaths", 0);
    a.supplies_awarded = Get(j, "supplies_awarded", std::int64_t{0});
    a.seat_supplies = Get(j, "seat_supplies", std::array<std::int64_t, 4>{});
    a.credits_accrued = Get(j, "credits_accrued", std::int64_t{0});
    a.cheat_death_used = Get(j, "cheat_death_used", 0);
    a.cult = Get(j, "cult", false);
    a.completed = Get(j, "completed", false);
    return a;
}

json ResultToJson(const ArenaResult& r) {
    return {{"arena", r.arena},
            {"route_id", r.route_id},
            {"time_seconds", Fin(r.time_seconds)},
            {"kills", r.kills},
            {"damage_taken", Fin(r.damage_taken)},
            {"no_damage", r.no_damage},
            {"deaths", r.deaths},
            {"rating", static_cast<int>(r.rating)},
            {"supplies_awarded", r.supplies_awarded},
            {"seat_supplies", r.seat_supplies},
            {"credits_accrued", r.credits_accrued},
            {"arena_name", r.arena_name},
            {"boss", r.boss},
            {"nightmare", r.nightmare},
            {"nightmare_credits", r.nightmare_credits},
            {"redone", r.redone},
            // Score climb's (a daily run's score adds them up) and a style stage's (its points, par and rank).
            {"score", r.score},
            {"plus", r.plus},
            {"score_par", r.score_par},
            {"bonus_untouched", r.bonus_untouched},
            {"bonus_quick", r.bonus_quick},
            {"bonus_finisher", r.bonus_finisher},
            {"style", r.style},
            {"style_marks", r.style_marks},
            {"style_peak", r.style_peak},
            // The stage's end screen's (2026-12-01).
            {"melee_kills", r.melee_kills},
            {"hits", r.hits},
            {"best_chain", r.best_chain},
            {"score_marks", r.score_marks},
            {"big_kills", r.big_kills},
            {"letter_kills", r.letter_kills},
            {"letter_points", r.letter_points},
            // A "?" stop's (rm/stops.h).
            {"stop_id", r.stop_id},
            {"stop_title", r.stop_title},
            {"stop_choice", r.stop_choice},
            // Its missions and Bonus Time cards (the results screen's, a resume at it included).
            {"missions_given", r.missions_given},
            {"missions_done", r.missions_done},
            {"mission_points", r.mission_points},
            {"bonus_given", r.bonus_given},
            {"bonus_done", r.bonus_done},
            {"bonus_missed", r.bonus_missed},
            {"bonus_points", r.bonus_points},
            {"bonus_naira", r.bonus_naira}, {"bonus_credits", r.bonus_credits},
            {"style_added", Fin(r.style_added)},
            // A stop's contract on it (the stage's end says whether it paid).
            {"contract", r.contract},
            {"contract_target", r.contract_target},
            {"contract_done", r.contract_done},
            {"contract_naira", r.contract_naira},
            {"contract_reward", r.contract_reward},
            {"contract_deposit", r.contract_deposit}, {"seat_deposits", r.seat_deposits},
            // The Quartermaster's Bet on it (the stage's end says what the rounds kept paid).
            {"round_pay", r.round_pay},
            {"rounds_kept", r.rounds_kept},
            {"rounds_naira", r.rounds_naira},
            {"no_herb_drops", r.no_herb_drops},
            // A stop's weapons rule on it (Wesker's Test: the stage's end says what it paid).
            {"rule", r.rule},
            {"rule_stop", r.rule_stop},
            {"rule_done", r.rule_done},
            {"rule_naira", r.rule_naira},
            {"rule_perk", r.rule_perk},
            {"hold_seconds", Fin(r.hold_seconds)},
            {"held", Fin(r.held)},
            {"crate", r.crate},
            {"crate_taken", r.crate_taken}};
}

// ---- between arenas (version 2): the offers the screens show, as they were drawn ------------------------------------

// A kind by its name (RewardKindName, ShopOfferKindName, PhaseName): `fallback` for an unknown one.
template <class E, class NameFn>
E KindByName(const std::string& name, E first, E last, E fallback, NameFn nameOf) {
    for (int k = static_cast<int>(first); k <= static_cast<int>(last); ++k) {
        if (nameOf(static_cast<E>(k)) == name) return static_cast<E>(k);
    }
    return fallback;
}

// A weapon an offer carries, when it carries one (a gun, a refine, an upgrade's target).
bool HasWeapon(const WeaponInstance& w) { return !w.instance_id.empty() || !w.base_id.empty(); }

json RewardChoiceToJson(const RewardChoice& c) {
    json j = {{"kind", std::string(RewardKindName(c.kind))}, {"rarity", std::string(RarityName(c.rarity))}};
    if (!c.perk_id.empty()) j["perk_id"] = c.perk_id;
    if (HasWeapon(c.weapon)) j["weapon"] = WeaponToJson(c.weapon);
    if (c.supplies != 0) j["supplies"] = c.supplies;
    if (!c.item_id.empty()) j["item_id"] = c.item_id;
    if (c.item_count != 0) j["item_count"] = c.item_count;
    if (!c.target_instance_id.empty()) j["target_instance_id"] = c.target_instance_id;
    return j;
}

RewardChoice RewardChoiceFromJson(const json& j) {
    RewardChoice c;
    c.kind = KindByName(Get(j, "kind", std::string()), RewardKind::Perk, RewardKind::Refine, RewardKind::Supplies, RewardKindName);
    c.rarity = ParseRarity(Get(j, "rarity", std::string("common"))).value_or(Rarity::Common);
    c.perk_id = Get(j, "perk_id", std::string());
    if (const json& w = Get(j, "weapon", json()); w.is_object()) c.weapon = WeaponFromJson(w);
    c.supplies = Get(j, "supplies", std::int64_t{0});
    c.item_id = Get(j, "item_id", std::string());
    c.item_count = Get(j, "item_count", 0);
    c.target_instance_id = Get(j, "target_instance_id", std::string());
    return c;
}

json ShopOfferToJson(const ShopOffer& o) {
    json j = {{"kind", std::string(ShopOfferKindName(o.kind))}, {"price", o.price}, {"purchased", o.purchased},
              {"rarity", std::string(RarityName(o.rarity))}, {"purchases", o.purchases}};
    if (o.heal_fraction != 0.0) j["heal_fraction"] = Fin(o.heal_fraction);
    if (!o.perk_id.empty()) j["perk_id"] = o.perk_id;
    if (!o.item_id.empty()) j["item_id"] = o.item_id;
    if (!o.target_instance_id.empty()) j["target_instance_id"] = o.target_instance_id;
    if (o.target_level != 0) j["target_level"] = o.target_level;
    if (o.target_slot >= 0) j["target_slot"] = o.target_slot;
    if (HasWeapon(o.weapon)) j["weapon"] = WeaponToJson(o.weapon);
    if (o.restricted) j["restricted"] = true;
    return j;
}

ShopOffer ShopOfferFromJson(const json& j) {
    ShopOffer o;
    o.kind = KindByName(Get(j, "kind", std::string()), ShopOfferKind::Heal, ShopOfferKind::SkillUpgrade, ShopOfferKind::Heal, ShopOfferKindName);
    o.price = Get(j, "price", std::int64_t{0});
    o.purchased = Get(j, "purchased", false);
    o.rarity = ParseRarity(Get(j, "rarity", std::string("common"))).value_or(Rarity::Common);
    o.purchases = Get(j, "purchases", std::uint64_t{0});
    o.heal_fraction = Get(j, "heal_fraction", 0.0);
    o.perk_id = Get(j, "perk_id", std::string());
    o.item_id = Get(j, "item_id", std::string());
    o.target_instance_id = Get(j, "target_instance_id", std::string());
    o.target_level = Get(j, "target_level", 0);
    o.target_slot = std::clamp(Get(j, "target_slot", -1), -1, kSpecialSlots - 1);
    if (const json& w = Get(j, "weapon", json()); w.is_object()) o.weapon = WeaponFromJson(w);
    o.restricted = Get(j, "restricted", false);
    return o;
}

// A stop's changes waiting for the next arena (rm/stops.h StopArenaMods).
json StopModsToJson(const StopArenaMods& m) {
    json drop = json::array();
    for (const auto& [item, count] : m.supply_drop) drop.push_back({item, count});
    return {{"enemy_mult", Fin(m.enemy_mult)}, {"kill_naira_mult", Fin(m.kill_naira_mult)}, {"reward_mult", Fin(m.reward_mult)},
            {"break_in_start", m.break_in_start}, {"break_in_class", m.break_in_class}, {"easier", m.easier}, {"partner", m.partner}, {"supply_drop", std::move(drop)},
            {"contract", m.contract}, {"contract_target", m.contract_target}, {"contract_naira", m.contract_naira},
            {"contract_reward", m.contract_reward}, {"contract_deposit", m.contract_deposit}, {"seat_deposits", m.seat_deposits},
            {"fight", m.fight}, {"time_limit", Fin(m.time_limit)},
            {"fight_stop", m.fight_stop}, {"fight_choice", m.fight_choice}, {"swarm_class", m.swarm_class},
            {"swarm_alive", m.swarm_alive}, {"map", m.map}, {"collectors", m.collectors},
            {"no_ammo_drops", m.no_ammo_drops}, {"no_herb_drops", m.no_herb_drops}, {"round_pay", m.round_pay},
            {"weapons", m.weapons}, {"flash_every", Fin(m.flash_every)},
            {"flash_most", m.flash_most}, {"clear_naira", m.clear_naira}, {"clear_perk", m.clear_perk}, {"rule_stop", m.rule_stop},
            {"hold_seconds", Fin(m.hold_seconds)}, {"ring", m.ring ? json{Fin((*m.ring)[0]), Fin((*m.ring)[1]), Fin((*m.ring)[2])} : json()},
            {"ring_radius", Fin(m.ring_radius)}, {"crate", m.crate}, {"blind_seconds", Fin(m.blind_seconds)},
            {"guards", m.guards}, {"champion_hp_mult", Fin(m.champion_hp_mult)}, {"no_adds", m.no_adds}};
}

// A stop's loan (rm/stops.h StopLoan): owed, or its collectors still to come.
json LoanToJson(const StopLoan& l) {
    json j = {{"due", l.due}, {"arenas", l.arenas}, {"break_ins", l.break_ins}, {"lender", l.lender}, {"paid", l.paid},
              {"unpaid", l.unpaid}, {"coming", l.coming}};
    if (!l.stop.empty()) {  // whose it is (2026-12-28: each PC's lines online)
        j["stop"] = l.stop;
        j["choice"] = l.choice;
    }
    return j;
}

StopLoan LoanFromJson(const json& j) {
    StopLoan l;
    l.due = std::max<std::int64_t>(0, Get(j, "due", std::int64_t{0}));
    l.arenas = std::max(0, Get(j, "arenas", 0));
    l.break_ins = std::max(0, Get(j, "break_ins", 0));
    l.lender = Get(j, "lender", std::string());
    l.paid = Get(j, "paid", std::string());
    l.unpaid = Get(j, "unpaid", std::string());
    l.coming = Get(j, "coming", std::string());
    l.stop = Get(j, "stop", std::string());
    l.choice = l.stop.empty() ? -1 : std::max(-1, Get(j, "choice", -1));
    return l;
}

StopArenaMods StopModsFromJson(const json& j) {
    StopArenaMods m;
    m.enemy_mult = Get(j, "enemy_mult", 1.0);
    m.kill_naira_mult = Get(j, "kill_naira_mult", 1.0);
    m.reward_mult = Get(j, "reward_mult", 1.0);
    m.break_in_start = Get(j, "break_in_start", false);
    m.break_in_class = Get(j, "break_in_class", std::string());
    m.easier = Get(j, "easier", false);
    m.partner = Get(j, "partner", false);
    for (const json& d : Get(j, "supply_drop", json::array())) {
        if (d.is_array() && d.size() == 2 && d[0].is_number_integer() && d[1].is_number_integer()) {
            m.supply_drop.emplace_back(d[0].get<std::int64_t>(), d[1].get<int>());
        }
    }
    m.contract = Get(j, "contract", std::string());
    m.contract_target = Get(j, "contract_target", 0);
    m.contract_naira = Get(j, "contract_naira", std::int64_t{0});
    m.contract_reward = Get(j, "contract_reward", std::string());
    m.contract_deposit = Get(j, "contract_deposit", std::int64_t{0});
    m.seat_deposits = Get(j, "seat_deposits", std::array<std::int64_t, 4>{});
    m.fight =Get(j, "fight", std::string());
    m.time_limit = Get(j, "time_limit", 0.0);
    m.fight_stop = Get(j, "fight_stop", std::string());
    m.fight_choice = Get(j, "fight_choice", -1);
    m.swarm_class = Get(j, "swarm_class", std::string());
    m.swarm_alive = Get(j, "swarm_alive", 0);
    m.map = Get(j, "map", -1);
    m.collectors = Get(j, "collectors", std::string());
    m.no_ammo_drops = Get(j, "no_ammo_drops", false);
    m.no_herb_drops = Get(j, "no_herb_drops", false);
    m.round_pay = Get(j, "round_pay", std::int64_t{0});
    m.weapons = Get(j, "weapons", std::string());
    m.flash_every = Get(j, "flash_every", 0.0);
    m.flash_most = Get(j, "flash_most", 0);
    m.clear_naira = Get(j, "clear_naira", std::int64_t{0});
    m.clear_perk = Get(j, "clear_perk", std::string());
    m.rule_stop = Get(j, "rule_stop", std::string());
    m.hold_seconds = Get(j, "hold_seconds", 0.0);
    if (const auto it = j.find("ring"); it != j.end() && it->is_array() && it->size() == 3 &&
                                        std::all_of(it->begin(), it->end(), [](const json& v) { return v.is_number(); })) {
        m.ring = std::array<double, 3>{(*it)[0].get<double>(), (*it)[1].get<double>(), (*it)[2].get<double>()};
    }
    m.ring_radius = Get(j, "ring_radius", 0.0);
    m.crate = Get(j, "crate", false);
    m.blind_seconds = Get(j, "blind_seconds", 0.0);
    // The Executioner's Promise (a save from before it has none: no men, his own health, his adds).
    m.guards = std::clamp(Get(j, "guards", 0), 0, 40);
    m.champion_hp_mult = Get(j, "champion_hp_mult", 1.0);
    if (!(m.champion_hp_mult > 0.0) || m.champion_hp_mult > 4.0) m.champion_hp_mult = 1.0;
    m.no_adds = Get(j, "no_adds", false);
    return m;
}

ArenaResult ResultFromJson(const json& j) {
    ArenaResult r;
    r.arena = Get(j, "arena", 0);
    r.route_id = Get(j, "route_id", std::string());
    r.time_seconds = Get(j, "time_seconds", 0.0);
    r.kills = Get(j, "kills", 0);
    r.damage_taken = Get(j, "damage_taken", 0.0);
    r.no_damage = Get(j, "no_damage", true);
    r.deaths = Get(j, "deaths", 0);
    r.rating = static_cast<Rating>(std::clamp(Get(j, "rating", 3), 0, 3));
    r.supplies_awarded = Get(j, "supplies_awarded", std::int64_t{0});
    r.seat_supplies = Get(j, "seat_supplies", std::array<std::int64_t, 4>{});
    r.credits_accrued = Get(j, "credits_accrued", std::int64_t{0});
    r.arena_name = Get(j, "arena_name", std::string());
    r.boss = Get(j, "boss", false);
    r.nightmare = Get(j, "nightmare", std::string());
    r.nightmare_credits = std::max<std::int64_t>(0, Get(j, "nightmare_credits", std::int64_t{0}));
    r.redone = Get(j, "redone", false);
    r.score = Get(j, "score", std::int64_t{0});
    r.plus = Get(j, "plus", false);
    r.score_par = Get(j, "score_par", std::int64_t{0});
    r.bonus_untouched = Get(j, "bonus_untouched", std::int64_t{0});
    r.bonus_quick = Get(j, "bonus_quick", std::int64_t{0});
    r.bonus_finisher = Get(j, "bonus_finisher", std::int64_t{0});
    r.style = Get(j, "style", false);
    r.style_marks = std::clamp(Get(j, "style_marks", 0), 0, 5);
    r.style_peak = std::clamp(Get(j, "style_peak", 0), 0, 4);
    r.melee_kills = Get(j, "melee_kills", 0);
    r.hits = Get(j, "hits", 0);
    r.best_chain = Get(j, "best_chain", 0);
    r.score_marks = std::clamp(Get(j, "score_marks", 0), 0, 5);
    r.stop_id = Get(j, "stop_id", std::string());
    r.stop_title = Get(j, "stop_title", std::string());
    r.stop_choice = Get(j, "stop_choice", std::string());
    r.big_kills = Get(j, "big_kills", 0);
    r.letter_kills = Get(j, "letter_kills", std::array<int, 5>{});
    r.letter_points = Get(j, "letter_points", std::array<std::int64_t, 5>{});
    r.missions_given = Get(j, "missions_given", 0);
    r.missions_done = Get(j, "missions_done", 0);
    r.mission_points = Get(j, "mission_points", std::int64_t{0});
    r.bonus_given = Get(j, "bonus_given", 0);
    r.bonus_done = Get(j, "bonus_done", 0);
    r.bonus_missed = Get(j, "bonus_missed", 0);
    r.bonus_points = Get(j, "bonus_points", std::int64_t{0});
    r.bonus_naira = Get(j, "bonus_naira", std::int64_t{0});
    r.bonus_credits = Get(j, "bonus_credits", std::array<std::int64_t, 4>{});
    r.style_added = Get(j, "style_added", 0.0);
    r.contract = Get(j, "contract", std::string());
    r.contract_target = Get(j, "contract_target", 0);
    r.contract_done = Get(j, "contract_done", false);
    r.contract_naira = Get(j, "contract_naira", std::int64_t{0});
    r.contract_reward = Get(j, "contract_reward", std::string());
    r.contract_deposit = Get(j, "contract_deposit", std::int64_t{0});
    r.seat_deposits = Get(j, "seat_deposits", std::array<std::int64_t, 4>{});
    r.round_pay = Get(j, "round_pay", std::int64_t{0});
    r.rounds_kept = Get(j, "rounds_kept", -1);
    r.rounds_naira = Get(j, "rounds_naira", std::int64_t{0});
    r.no_herb_drops = Get(j, "no_herb_drops", false);
    r.rule = Get(j, "rule", std::string());
    r.rule_stop = Get(j, "rule_stop", std::string());
    r.rule_done = Get(j, "rule_done", false);
    r.rule_naira = Get(j, "rule_naira", std::int64_t{0});
    r.rule_perk = Get(j, "rule_perk", std::string());
    r.hold_seconds = Get(j, "hold_seconds", 0.0);
    r.held = Get(j, "held", 0.0);
    r.crate = Get(j, "crate", false);
    r.crate_taken = Get(j, "crate_taken", false);
    return r;
}

// One player's own fields (PlayerSeat's that a resume point keeps): the run's own, and in local
// co-op each other seat's in "seats". `offers`: a point between arenas also keeps the player's reward offer and shop, as
// they were drawn (the same offers after the resume).
void PlayerToJson(const RunState& run, json& j, bool offers) {
    j["character_id"] = run.character_id;
    j["skin_id"] = run.skin_id;
    json items = json::array();
    for (const LoadoutItem& i : run.loadout.items) {
        items.push_back({{"id", i.id}, {"name", i.name}, {"count", i.count}, {"game_item", i.game_item}});
    }
    j["loadout"] = {{"weapon_id", run.loadout.weapon_id}, {"items", std::move(items)}, {"budget", run.loadout.budget},
                    {"spent", run.loadout.spent}};
    json grants = json::array();
    for (const ItemGrant& g : run.item_grants) {
        json one = {{"game_item", g.game_item}, {"count", g.count}, {"source", g.source}};
        if (!g.weapon_instance.empty()) one["weapon_instance"] = g.weapon_instance;
        grants.push_back(std::move(one));
    }
    j["item_grants"] = std::move(grants);
    j["perk_kill_counts"] = MapToJson(run.perk_kill_counts);
    j["stats"] = {{"damage", Fin(run.stats.damage)},         {"defense", Fin(run.stats.defense)}, {"max_health", Fin(run.stats.max_health)},
                  {"crit", Fin(run.stats.crit)},             {"move_speed", Fin(run.stats.move_speed)}, {"heal", Fin(run.stats.heal)},
                  {"supplies", Fin(run.stats.supplies)},     {"gains", run.stats.gains}};
    json specials = json::array();
    for (const RunState::SpecialUse& s : run.specials) {
        // A skill's charge goes with the run (R4: it carries over): charges, the way to the next, the shop's level.
        json one = {{"used_arena", s.used_arena}, {"uses", s.uses}};
        if (s.charges != 0) one["charges"] = s.charges;
        if (s.fill != 0.0) one["fill"] = Fin(s.fill);
        if (s.level != 0) one["level"] = s.level;
        specials.push_back(std::move(one));
    }
    j["specials"] = std::move(specials);
    j["perks"] = MapToJson(run.perks);
    if (run.unhurt_kills) j["unhurt_kills"] = run.unhurt_kills;
    // Each curse's note (CurseNote): where it came from and the arena it was first fought in. A save without them: none.
    if (!run.curse_notes.empty()) {
        json notes = json::object();
        for (const auto& [id, n] : run.curse_notes) notes[id] = {{"source", n.source}, {"arena", n.arena}};
        j["curse_notes"] = std::move(notes);
    }
    json weapons = json::array();
    for (const WeaponInstance& w : run.weapons) weapons.push_back(WeaponToJson(w));
    j["weapons"] = std::move(weapons);
    j["reroll_tokens"] = run.reroll_tokens;
    j["cheat_death_used_total"] = run.cheat_death_used_total;
    // A charm's stacks (Wesker's virus) go on with the run (2026-11-30, the user: "Wesker virus progress gets reset then
    // continuing online match").
    j["charm_stacks"] = run.charm_stacks;
    // The Fidelity Card's chest count goes on too: a continued run's next chest is the one the count says (2026-12-28).
    if (run.charm_chests != 0) j["charm_chests"] = run.charm_chests;
    if (run.player_hp) j["player_hp"] = Fin(*run.player_hp);
    if (run.player_hp_max) j["player_hp_max"] = Fin(*run.player_hp_max);
    if (!offers) return;
    json reward = json::array();
    for (const RewardChoice& c : run.reward_offer) reward.push_back(RewardChoiceToJson(c));
    json shop = json::array();
    for (const ShopOffer& o : run.shop_offers) shop.push_back(ShopOfferToJson(o));
    j["offers"] = {{"reward_offer", std::move(reward)},
                   {"reward_rarity_shift", Fin(run.reward_rarity_shift)},
                   {"reward_rank_marks", run.reward_rank_marks},
                   {"reward_refine_sure", run.reward_refine_sure},
                   {"reward_chosen", run.reward_chosen},
                   {"shop_offers", std::move(shop)},
                   {"free_shop_rerolls", run.free_shop_rerolls},
                   {"shop_restocks", run.shop_restocks},
                   {"shop_generation", run.shop_generation}};
}

void PlayerFromJson(const json& j, RunState& r) {
    r.character_id = j.at("character_id").get<std::string>();
    r.skin_id = Get(j, "skin_id", std::string());
    const json& lo = Get(j, "loadout", json::object());
    r.loadout.weapon_id = Get(lo, "weapon_id", std::string());
    r.loadout.budget = Get(lo, "budget", std::int64_t{0});
    r.loadout.spent = Get(lo, "spent", std::int64_t{0});
    for (const json& i : Get(lo, "items", json::array())) {
        r.loadout.items.push_back(LoadoutItem{Get(i, "id", std::string()), Get(i, "name", std::string()), Get(i, "count", 1),
                                              Get(i, "game_item", std::int64_t{-1})});
    }
    for (const json& g : Get(j, "item_grants", json::array())) {
        r.item_grants.push_back(ItemGrant{Get(g, "game_item", std::int64_t{-1}), Get(g, "count", 1), Get(g, "source", std::string()),
                                          Get(g, "weapon_instance", std::string())});
    }
    MapFromJson(Get(j, "perk_kill_counts", json::object()), r.perk_kill_counts);
    const json& st = Get(j, "stats", json::object());
    r.stats.damage = Get(st, "damage", 0.0);
    r.stats.defense = Get(st, "defense", 0.0);
    r.stats.max_health = Get(st, "max_health", 0.0);
    r.stats.crit = Get(st, "crit", 0.0);
    r.stats.move_speed = Get(st, "move_speed", 0.0);
    r.stats.heal = Get(st, "heal", 0.0);
    r.stats.supplies = Get(st, "supplies", 0.0);
    r.stats.gains = Get(st, "gains", 0);
    const json& sp = Get(j, "specials", json::array());
    for (std::size_t i = 0; i < r.specials.size() && i < sp.size(); ++i) {
        r.specials[i].used_arena = Get(sp[i], "used_arena", 0);
        r.specials[i].uses = Get(sp[i], "uses", 0);
        r.specials[i].charges = std::clamp(Get(sp[i], "charges", 0), 0, 9);
        r.specials[i].fill = std::clamp(Get(sp[i], "fill", 0.0), 0.0, 200.0);
        r.specials[i].level = std::clamp(Get(sp[i], "level", 0), 0, 2);
    }
    MapFromJson(Get(j, "perks", json::object()), r.perks);
    r.unhurt_kills = std::clamp(Get(j, "unhurt_kills", 0), 0, 19);
    if (const json notes = Get(j, "curse_notes", json::object()); notes.is_object()) {
        for (const auto& [id, n] : notes.items()) {
            if (!n.is_object()) continue;
            r.curse_notes[id] = CurseNote{Get(n, "source", std::string()), std::max(0, Get(n, "arena", 0))};
        }
    }
    for (const json& w : Get(j, "weapons", json::array())) r.weapons.push_back(WeaponFromJson(w));
    r.reroll_tokens = Get(j, "reroll_tokens", 0);
    r.cheat_death_used_total = Get(j, "cheat_death_used_total", 0);
    r.charm_stacks = std::clamp(Get(j, "charm_stacks", 0), 0, 1000);
    r.charm_chests = std::clamp(Get(j, "charm_chests", 0), 0, 1000000);
    if (j.contains("player_hp") && j.at("player_hp").is_number()) r.player_hp = j.at("player_hp").get<double>();
    if (j.contains("player_hp_max") && j.at("player_hp_max").is_number()) r.player_hp_max = j.at("player_hp_max").get<double>();
    const json& offers = Get(j, "offers", json::object());
    if (!offers.is_object() || offers.empty()) return;
    for (const json& c : Get(offers, "reward_offer", json::array())) r.reward_offer.push_back(RewardChoiceFromJson(c));
    r.reward_rarity_shift = Get(offers, "reward_rarity_shift", 0.0);
    r.reward_rank_marks = Get(offers, "reward_rank_marks", -1);
    r.reward_refine_sure = Get(offers, "reward_refine_sure", false);
    r.reward_chosen = Get(offers, "reward_chosen", false);
    for (const json& o : Get(offers, "shop_offers", json::array())) r.shop_offers.push_back(ShopOfferFromJson(o));
    r.free_shop_rerolls = Get(offers, "free_shop_rerolls", 0);
    r.shop_restocks = Get(offers, "shop_restocks", 0);
    r.shop_generation = Get(offers, "shop_generation", 0);
}

// Seat `i`'s player on a RunState of their own (for a seat that is not the active one).
RunState SeatView(const RunState& run, std::size_t i) {
    RunState view;
    view.own_wallets = run.own_wallets;  // its Naira comes with it
    PlayerSeat copy = run.seats[i];
    SwapSeat(view, copy);
    return view;
}

Phase PhaseByName(const std::string& name) { return KindByName(name, Phase::Idle, Phase::Stop, Phase::Idle, PhaseName); }

}  // namespace

bool ResumesBetweenArenas(const RunState& run) {
    switch (run.phase) {
        case Phase::ArenaResults:
        case Phase::RewardSelection:
        case Phase::Shop:
        case Phase::Stop:
            return true;
        case Phase::RouteSelection:
            return !run.route_chosen;  // chosen: the point before the next arena (version 1)
        case Phase::Idle:
        case Phase::ArenaActive:
        case Phase::RunComplete:
        case Phase::RunFailed:
            break;
    }
    return false;
}

std::string SerializeRunResume(const RunState& run) {
    json j;
    const bool between = ResumesBetweenArenas(run);
    j["version"] = between ? kRunResumeVersion : 1;
    j["resumes"] = run.resumes;
    if (between) {
        // The screen it was left on (S3, 2026-12-09) and what those screens show, as drawn.
        j["phase"] = std::string(PhaseName(run.phase));
        j["route_chosen"] = run.route_chosen;
        json routes = json::array();
        for (const RouteChoice& c : run.route_choices) {
            routes.push_back({{"route_id", c.route_id}, {"curse_perk_id", c.curse_perk_id}, {"map_key", c.map_key}, {"node", c.node}});
        }
        j["route_choices"] = std::move(routes);
        if (!run.stop_id.empty()) j["stop_id"] = run.stop_id;
        if (run.stop_pick) j["stop_pick"] = true;
        if (run.crate_picking != 0) j["crate_picking"] = run.crate_picking;  // the Signal Flare's crate pick on screen
        if (run.nightmare_picking != 0) j["nightmare_picking"] = run.nightmare_picking;  // a Nightmare's run perks on screen
        if (run.style) {
            json boxes = json::array();
            for (const StyleBox& b : run.style_boxes) {
                json loot = json::array();
                for (const RewardChoice& c : b.loot) loot.push_back(RewardChoiceToJson(c));
                boxes.push_back({{"tier", b.tier}, {"rarity", std::string(RarityName(b.rarity))}, {"loot", std::move(loot)}});
            }
            j["style_boxes"] = std::move(boxes);
            j["style_wheel"] = run.style_wheel;
            j["style_spins"] = run.style_spins;
        }
    }
    j["run_id"] = run.run_id;
    j["seed"] = run.seed;
    j["length_id"] = run.length_id;
    if (!run.daily_date.empty()) j["daily_date"] = run.daily_date;
    if (run.style) j["style"] = true;
    if (run.ascension > 0) j["ascension"] = run.ascension;
    if (run.ascension_opened > 0) j["ascension_opened"] = run.ascension_opened;
    // The Cheaters workshop (2026-12-17): fights played again, the seal's and the rule files' word, a trainer's marks.
    if (run.redos > 0) j["redos"] = run.redos;
    if (run.redo_arena > 0) j["redo_arena"] = run.redo_arena;
    if (run.redo_carried) j["redo_carried"] = true;
    if (run.save_mismatch) j["save_mismatch"] = true;
    if (run.rules_changed) j["rules_changed"] = true;
    if (run.enhanced_movement) j["enhanced_movement"] = true;
    if (run.unranked) j["unranked"] = true;  // UNRANKED (2026-12-24): CONTINUE RUN goes on as the same kind
    if (run.random_seats != 0) j["random_seats"] = run.random_seats;  // RANDOM (rm/random_pick.h)
    if (!run.marks.empty()) j["marks"] = run.marks;
    j["bosses_beaten_new"] = run.bosses_beaten_new;
    j["ladder_beaten"] = run.ladder_beaten;
    // The top level is player 1's (seat 0); a co-op run's other players are in "seats".
    const bool coop = run.seats.size() > 1;
    if (coop && run.active_seat != 0) {
        PlayerToJson(SeatView(run, 0), j, between);
    } else {
        PlayerToJson(run, j, between);
    }
    if (coop) {
        json seats = json::array();
        json down = json::array();
        json shopDone = json::array();
        for (std::size_t i = 0; i < run.seats.size(); ++i) {
            down.push_back(i < run.seat_status.size() && run.seat_status[i].down);
            shopDone.push_back(i < run.seat_status.size() && run.seat_status[i].shop_done);
            if (i == 0) continue;
            json s = json::object();
            if (static_cast<int>(i) == run.active_seat) {
                PlayerToJson(run, s, between);
            } else {
                PlayerToJson(SeatView(run, i), s, between);
            }
            seats.push_back(std::move(s));
        }
        j["seats"] = std::move(seats);
        j["seats_down"] = std::move(down);
        if (between) j["seats_shop_done"] = std::move(shopDone);  // who has left this shop visit
    }
    j["chests_opened"] = run.chests_opened;
    j["keys"] = run.keys;
    j["arena_index"] = run.arena_index;
    j["arena_count"] = run.arena_count;
    j["route_id"] = run.route_id;
    j["map_layer"] = run.map_layer;
    j["map_node"] = run.map_node;
    json layers = json::array();
    for (const auto& layer : run.run_map.layers) {
        json nodes = json::array();
        for (const RunMapNode& n : layer) {
            nodes.push_back({{"map_key", n.map_key}, {"route_id", n.route_id}, {"next", n.next}, {"guests", n.guests}, {"champion", n.champion},
                             {"break_in", n.break_in}, {"stop", n.stop}, {"plagas", n.plagas}, {"variants", n.variants},
                             {"mod_enemy", n.mod_enemy}, {"bingo", n.bingo}, {"look", n.look}});
            if (!n.nightmare.empty()) nodes.back()["nightmare"] = n.nightmare;
            if (!n.bingo.empty()) {
                nodes.back()["taken"] = {{"guests", n.taken.guests}, {"break_in", n.taken.break_in}, {"plagas", n.taken.plagas},
                                         {"variants", n.taken.variants}};
            }
        }
        layers.push_back(std::move(nodes));
    }
    j["run_map"] = std::move(layers);
    json txs = json::object();
    for (const auto& [id, amount] : run.supplies.transactions()) txs[id] = amount;
    j["supplies"] = {{"balance", run.supplies.balance()}, {"transactions", std::move(txs)}};
    j["supplies_earned"] = run.supplies_earned;
    j["supplies_spent"] = run.supplies_spent;
    if (run.own_wallets) {  // each player's own, in the seats' order (the active one's is the run's fields)
        json wallets = json::array();
        for (std::size_t i = 0; i < std::max<std::size_t>(1, run.seats.size()); ++i) {
            const bool active = run.seats.empty() || static_cast<int>(i) == run.active_seat;
            const Ledger& ledger = active ? run.supplies : run.seats[i].supplies;
            json log = json::object();
            for (const auto& [id, amount] : ledger.transactions()) log[id] = amount;
            wallets.push_back({{"balance", ledger.balance()}, {"transactions", std::move(log)},
                               {"earned", active ? run.supplies_earned : run.seats[i].supplies_earned},
                               {"spent", active ? run.supplies_spent : run.seats[i].supplies_spent}});
        }
        j["wallets"] = std::move(wallets);
    }
    j["credits_pending"] = run.credits_pending;
    j["next_weapon_serial"] = run.next_weapon_serial;
    json arenas = json::array();
    for (const ArenaMetrics& a : run.arenas) arenas.push_back(MetricsToJson(a));
    j["arenas"] = std::move(arenas);
    json results = json::array();
    for (const ArenaResult& r : run.results) results.push_back(ResultToJson(r));
    j["results"] = std::move(results);
    // "?" stops: those met, what the next arena gets, the flags kept, the next pick's choices.
    j["stops_met"] = run.stops_met;
    j["stop_next"] = StopModsToJson(run.stop_next);
    j["stop_flags"] = std::vector<std::string>(run.stop_flags.begin(), run.stop_flags.end());
    j["next_reward_choices"] = run.next_reward_choices;
    if (run.crate_owed != 0) j["crate_owed"] = run.crate_owed;  // the Signal Flare's crate, its pick still to come
    if (run.nightmares) j["nightmares"] = true;                 // its bosses planned as a simple one and a Nightmare
    if (run.nightmare_owed != 0) j["nightmare_owed"] = run.nightmare_owed;
    if (!run.loan.lender.empty() || run.loan.Any() || run.loan_collectors > 0) {  // its lines after it too (the collectors' arena)
        j["loan"] = LoanToJson(run.loan);
        j["loan_collectors"] = run.loan_collectors;
        // Each player's share already taken back (own wallets): nobody pays twice after a resume.
        if (run.loan_settled != 0) j["loan_settled"] = run.loan_settled;
        if (run.loan_short != 0) j["loan_short"] = run.loan_short;
    }
    return j.dump();
}

Status ParseRunResume(std::string_view text, RunState& out) {
    const json j = json::parse(text, nullptr, false);
    if (!j.is_object()) return Status::Error(ErrorCode::ParseError, "resume point is not a JSON object");
    const int version = Get(j, "version", 0);
    if (version < kRunResumeOldestVersion || version > kRunResumeVersion) {
        return Status::Error(ErrorCode::ParseError, "resume point version " + std::to_string(version) + " is not " +
                                                        std::to_string(kRunResumeOldestVersion) + " to " + std::to_string(kRunResumeVersion));
    }
    try {
        RunState r;
        r.resumes = std::max(0, Get(j, "resumes", 0));
        if (version >= 2 && j.contains("phase")) {
            // Between arenas: the screen it was left on and what its screens show (a version 1 point leaves the phase Idle).
            r.phase = PhaseByName(Get(j, "phase", std::string()));
            r.route_chosen = Get(j, "route_chosen", false);
            for (const json& c : Get(j, "route_choices", json::array())) {
                RouteChoice choice;
                choice.route_id = Get(c, "route_id", std::string());
                choice.curse_perk_id = Get(c, "curse_perk_id", std::string());
                choice.map_key = Get(c, "map_key", -1);
                choice.node = Get(c, "node", -1);
                r.route_choices.push_back(std::move(choice));
            }
            r.stop_id = Get(j, "stop_id", std::string());
            r.stop_pick = Get(j, "stop_pick", false);
            r.crate_picking = std::clamp(Get(j, "crate_picking", 0), 0, 15);
            r.nightmare_picking = std::clamp(Get(j, "nightmare_picking", 0), 0, 15);
            for (const json& b : Get(j, "style_boxes", json::array())) {
                StyleBox box;
                box.tier = Get(b, "tier", 0);
                box.rarity = ParseRarity(Get(b, "rarity", std::string("common"))).value_or(Rarity::Common);
                for (const json& c : Get(b, "loot", json::array())) box.loot.push_back(RewardChoiceFromJson(c));
                r.style_boxes.push_back(std::move(box));
            }
            r.style_wheel = Get(j, "style_wheel", std::vector<int>{});
            r.style_spins = Get(j, "style_spins", std::vector<int>{});
        }
        r.run_id = j.at("run_id").get<std::string>();
        r.seed = j.at("seed").get<std::uint64_t>();
        r.length_id = Get(j, "length_id", std::string());
        r.daily_date = Get(j, "daily_date", std::string());
        r.style = Get(j, "style", false);
        r.ascension = std::max(0, Get(j, "ascension", 0));
        r.ascension_opened = std::max(0, Get(j, "ascension_opened", 0));
        r.redos = std::max(0, Get(j, "redos", 0));
        r.redo_arena = std::max(0, Get(j, "redo_arena", 0));
        r.redo_carried = Get(j, "redo_carried", false);
        r.save_mismatch = Get(j, "save_mismatch", false);
        r.rules_changed = Get(j, "rules_changed", false);
        r.enhanced_movement = Get(j, "enhanced_movement", false);
        r.unranked = Get(j, "unranked", false);
        r.random_seats = std::max(0, Get(j, "random_seats", 0));
        r.marks = Get(j, "marks", std::map<std::string, int>{});
        r.bosses_beaten_new = Get(j, "bosses_beaten_new", std::vector<std::string>{});
        r.ladder_beaten = Get(j, "ladder_beaten", std::vector<std::string>{});
        PlayerFromJson(j, r);
        // A co-op run's other players; seat 0 is the run's own fields (active), its slot a placeholder.
        const json& seats = Get(j, "seats", json::array());
        if (!seats.empty()) {
            r.seats.resize(1);
            for (const json& s : seats) {
                RunState view;
                PlayerFromJson(s, view);
                PlayerSeat seat;
                SwapSeat(view, seat);
                r.seats.push_back(std::move(seat));
            }
            const json& down = Get(j, "seats_down", json::array());
            const json& shopDone = Get(j, "seats_shop_done", json::array());
            r.seat_status.resize(r.seats.size());
            for (std::size_t i = 0; i < r.seat_status.size() && i < down.size(); ++i) {
                r.seat_status[i].down = down[i].is_boolean() && down[i].get<bool>();
            }
            for (std::size_t i = 0; i < r.seat_status.size() && i < shopDone.size(); ++i) {
                r.seat_status[i].shop_done = shopDone[i].is_boolean() && shopDone[i].get<bool>();
            }
            r.active_seat = 0;
        }
        r.chests_opened = Get(j, "chests_opened", 0);
        r.keys = Get(j, "keys", 0);
        r.arena_index = Get(j, "arena_index", 0);
        r.arena_count = Get(j, "arena_count", 3);
        r.route_id = Get(j, "route_id", std::string());
        r.map_layer = Get(j, "map_layer", 0);
        r.map_node = Get(j, "map_node", 0);
        for (const json& layer : Get(j, "run_map", json::array())) {
            std::vector<RunMapNode> nodes;
            for (const json& n : layer) {
                RunMapNode node;
                node.map_key = Get(n, "map_key", -1);
                node.route_id = Get(n, "route_id", std::string());
                node.next = Get(n, "next", std::vector<int>{});
                node.guests = Get(n, "guests", std::vector<std::string>{});
                node.champion = Get(n, "champion", false);
                node.break_in = Get(n, "break_in", std::string());
                node.stop = Get(n, "stop", false);
                node.plagas = Get(n, "plagas", std::vector<int>{});
                node.variants = Get(n, "variants", std::vector<std::string>{});
                node.mod_enemy = Get(n, "mod_enemy", std::string());
                node.bingo = Get(n, "bingo", std::string());
                if (const json taken = Get(n, "taken", json::object()); !node.bingo.empty() && taken.is_object()) {
                    node.taken.guests = Get(taken, "guests", std::vector<std::string>{});
                    node.taken.break_in = Get(taken, "break_in", std::string());
                    node.taken.plagas = Get(taken, "plagas", std::vector<int>{});
                    node.taken.variants = Get(taken, "variants", std::vector<std::string>{});
                }
                node.look = Get(n, "look", std::string());
                node.nightmare = Get(n, "nightmare", std::vector<std::string>{});
                nodes.push_back(std::move(node));
            }
            r.run_map.layers.push_back(std::move(nodes));
        }
        const auto ledgerOf = [](const json& sup) {
            StringMap<std::int64_t> txs;
            const json transactions = Get(sup, "transactions", json::object());  // kept: items() of a temporary dangles
            for (const auto& [id, amount] : transactions.items()) {
                if (amount.is_number_integer()) txs[id] = amount.get<std::int64_t>();
            }
            return Ledger::Restore(std::max<std::int64_t>(0, Get(sup, "balance", std::int64_t{0})), std::move(txs));
        };
        r.supplies = ledgerOf(Get(j, "supplies", json::object()));
        r.supplies_earned = Get(j, "supplies_earned", std::int64_t{0});
        r.supplies_spent = Get(j, "supplies_spent", std::int64_t{0});
        // Each player's own Naira; without it (a run from before own wallets, solo, split screen) one purse, as it was saved.
        const json wallets = Get(j, "wallets", json::array());
        r.own_wallets = !wallets.empty() && wallets.size() == std::max<std::size_t>(1, r.seats.size());
        for (std::size_t i = 0; r.own_wallets && i < wallets.size(); ++i) {
            const std::int64_t earned = Get(wallets[i], "earned", std::int64_t{0}), spent = Get(wallets[i], "spent", std::int64_t{0});
            if (i == 0) {
                r.supplies = ledgerOf(wallets[i]);
                r.supplies_earned = earned;
                r.supplies_spent = spent;
            } else {
                r.seats[i].supplies = ledgerOf(wallets[i]);
                r.seats[i].supplies_earned = earned;
                r.seats[i].supplies_spent = spent;
            }
        }
        r.credits_pending = Get(j, "credits_pending", std::int64_t{0});
        r.next_weapon_serial = Get(j, "next_weapon_serial", 1);
        for (const json& a : Get(j, "arenas", json::array())) r.arenas.push_back(MetricsFromJson(a));
        for (const json& res : Get(j, "results", json::array())) r.results.push_back(ResultFromJson(res));
        r.stops_met = Get(j, "stops_met", std::vector<std::string>{});
        r.stop_next = StopModsFromJson(Get(j, "stop_next", json::object()));
        for (const std::string& f : Get(j, "stop_flags", std::vector<std::string>{})) r.stop_flags.insert(f);
        r.next_reward_choices = Get(j, "next_reward_choices", 0);
        r.crate_owed = std::clamp(Get(j, "crate_owed", 0), 0, 15);
        r.nightmares = Get(j, "nightmares", false);
        r.nightmare_owed = std::clamp(Get(j, "nightmare_owed", 0), 0, 15);
        r.loan = LoanFromJson(Get(j, "loan", json::object()));
        r.loan_collectors = std::max(0, Get(j, "loan_collectors", 0));
        r.loan_settled = std::clamp(Get(j, "loan_settled", 0), 0, 15);
        r.loan_short = std::clamp(Get(j, "loan_short", 0), 0, 15);
        out = std::move(r);
    } catch (const json::exception& e) {
        return Status::Error(ErrorCode::ParseError, std::string("resume point: ") + e.what());
    }
    return Status::Success();
}

}  // namespace rm
