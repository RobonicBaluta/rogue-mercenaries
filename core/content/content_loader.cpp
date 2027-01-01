#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <initializer_list>
#include <set>
#include <sstream>

#include <nlohmann/json.hpp>

#include "rm/nightmare.h"
#include "rm/project_bingo.h"
#include "rm/rosters.h"
#include "rm/ascension.h"
#include "rm/content.h"
#include "rm/daily.h"
#include "rm/fan_maps.h"
#include "rm/version.h"
#include "rm/common.h"

namespace rm {
namespace {

using nlohmann::json;

std::string Num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

std::string Q(std::string_view s) { return "'" + std::string(s) + "'"; }

/// Error/warning collector with a location prefix ("perks.json: perk 'x': effect[0]").
struct Diag {
    std::vector<std::string>* errors;
    std::vector<std::string>* warnings;
    std::string prefix;

    void Error(const std::string& msg) const { errors->push_back(prefix + ": " + msg); }
    void Warn(const std::string& msg) const { warnings->push_back(prefix + ": " + msg); }
    [[nodiscard]] Diag Sub(const std::string& suffix) const {
        return Diag{errors, warnings, prefix + suffix};
    }
};

const json* Get(const json& obj, std::string_view key) {
    if (!obj.is_object()) return nullptr;
    const auto it = obj.find(std::string(key));
    return it == obj.end() ? nullptr : &*it;
}

void CheckKeys(const Diag& d, const json& obj, const std::vector<std::string_view>& allowed) {
    if (!obj.is_object()) return;
    for (const auto& item : obj.items()) {
        const std::string& key = item.key();
        if (!key.empty() && key[0] == '_') continue;  // "_comment" style annotations
        if (std::find(allowed.begin(), allowed.end(), key) == allowed.end()) {
            d.Error("unknown field " + Q(key));
        }
    }
}

void CheckKeys(const Diag& d, const json& obj, std::initializer_list<std::string_view> allowed) {
    CheckKeys(d, obj, std::vector<std::string_view>(allowed));
}

bool GetString(const Diag& d, const json& obj, std::string_view key, std::string& out,
               bool required) {
    const json* v = Get(obj, key);
    if (v == nullptr) {
        if (required) d.Error("missing required field " + Q(key));
        return false;
    }
    if (!v->is_string()) {
        d.Error("field " + Q(key) + " must be a string");
        return false;
    }
    out = v->get<std::string>();
    return true;
}

bool GetNumber(const Diag& d, const json& obj, std::string_view key, double& out, bool required) {
    const json* v = Get(obj, key);
    if (v == nullptr) {
        if (required) d.Error("missing required field " + Q(key));
        return false;
    }
    if (!v->is_number()) {
        d.Error("field " + Q(key) + " must be a number");
        return false;
    }
    const double value = v->get<double>();
    if (!std::isfinite(value)) {
        d.Error("field " + Q(key) + " must be finite");
        return false;
    }
    out = value;
    return true;
}

bool GetInt(const Diag& d, const json& obj, std::string_view key, std::int64_t& out, bool required) {
    const json* v = Get(obj, key);
    if (v == nullptr) {
        if (required) d.Error("missing required field " + Q(key));
        return false;
    }
    if (v->is_number_integer()) {
        out = v->get<std::int64_t>();
        return true;
    }
    if (v->is_number_float()) {
        const double f = v->get<double>();
        if (std::isfinite(f) && std::floor(f) == f && std::fabs(f) < 9.0e15) {
            out = static_cast<std::int64_t>(f);
            return true;
        }
    }
    d.Error("field " + Q(key) + " must be an integer");
    return false;
}

bool GetIntRange(const Diag& d, const json& obj, std::string_view key, int& out, bool required,
                 int lo, int hi) {
    std::int64_t v = out;
    if (!GetInt(d, obj, key, v, required)) return false;
    if (v < lo || v > hi) {
        d.Error("field " + Q(key) + " = " + std::to_string(v) + " must be in [" +
                std::to_string(lo) + ", " + std::to_string(hi) + "]");
        return false;
    }
    out = static_cast<int>(v);
    return true;
}

bool GetBool(const Diag& d, const json& obj, std::string_view key, bool& out, bool required) {
    const json* v = Get(obj, key);
    if (v == nullptr) {
        if (required) d.Error("missing required field " + Q(key));
        return false;
    }
    if (!v->is_boolean()) {
        d.Error("field " + Q(key) + " must be true or false");
        return false;
    }
    out = v->get<bool>();
    return true;
}

bool GetStringList(const Diag& d, const json& obj, std::string_view key,
                   std::vector<std::string>& out, bool required) {
    const json* v = Get(obj, key);
    if (v == nullptr) {
        if (required) d.Error("missing required field " + Q(key));
        return false;
    }
    if (!v->is_array()) {
        d.Error("field " + Q(key) + " must be an array of strings");
        return false;
    }
    out.clear();
    for (const json& e : *v) {
        if (!e.is_string()) {
            d.Error("field " + Q(key) + " must contain only strings");
            return false;
        }
        out.push_back(e.get<std::string>());
    }
    return true;
}

/// Inclusive range check; lo_open makes the lower bound exclusive.
void CheckRange(const Diag& d, std::string_view field, double v, double lo, double hi,
                bool lo_open = false) {
    const bool bad_lo = lo_open ? !(v > lo) : !(v >= lo);
    if (bad_lo || !(v <= hi)) {
        d.Error("field " + Q(field) + " = " + Num(v) + " must be in " + (lo_open ? "(" : "[") +
                Num(lo) + ", " + Num(hi) + "]");
    }
}

bool IsValidId(std::string_view id) {
    if (id.empty()) return false;
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

bool ReadId(const Diag& d, const json& obj, std::string& id) {
    if (!GetString(d, obj, "id", id, true)) return false;
    if (!IsValidId(id)) {
        d.Error("id " + Q(id) + " must be non-empty and use only a-z, 0-9 and '_'");
        return false;
    }
    return true;
}

void ReadCapabilities(const Diag& d, const json& obj, std::vector<std::string>& out) {
    if (!GetStringList(d, obj, "requires_capabilities", out, false)) return;
    for (const std::string& c : out) {
        if (!IsKnownCapability(c)) d.Error("unknown capability " + Q(c));
    }
}

void MergeCapabilities(std::vector<std::string>& declared, const std::vector<std::string>& implied) {
    for (const std::string& c : implied) {
        if (std::find(declared.begin(), declared.end(), c) == declared.end()) declared.push_back(c);
    }
    std::sort(declared.begin(), declared.end());
}

template <class T, class Parse>
bool ReadEnum(const Diag& d, const json& obj, std::string_view key, T& out, Parse parse,
              std::string_view allowed) {
    std::string name;
    if (!GetString(d, obj, key, name, true)) return false;
    const auto parsed = parse(name);
    if (!parsed) {
        d.Error("unsupported " + std::string(key) + " " + Q(name) + " (expected one of: " +
                std::string(allowed) + ")");
        return false;
    }
    out = *parsed;
    return true;
}

bool ReadRarityTable(const Diag& d, const json& obj, std::string_view key, RarityWeights& out) {
    const json* t = Get(obj, key);
    if (t == nullptr || !t->is_object()) {
        d.Error("field " + Q(key) + " must be an object keyed by rarity");
        return false;
    }
    const Diag sub = d.Sub("." + std::string(key));
    CheckKeys(sub, *t, {"common", "uncommon", "rare", "epic", "legendary", "exotic"});
    for (Rarity r : kAllRarities) {
        double v = 0.0;
        if (GetNumber(sub, *t, RarityName(r), v, r != Rarity::Exotic)) {  // exotic: 0 unless given
            CheckRange(sub, RarityName(r), v, 0.0, 1.0e9);
            out[RarityIndex(r)] = v;
        }
    }
    return true;
}

bool ReadRarityPrices(const Diag& d, const json& obj, std::string_view key,
                      std::array<std::int64_t, kRarityCount>& out) {
    const json* t = Get(obj, key);
    if (t == nullptr || !t->is_object()) {
        d.Error("field " + Q(key) + " must be an object keyed by rarity");
        return false;
    }
    const Diag sub = d.Sub("." + std::string(key));
    CheckKeys(sub, *t, {"common", "uncommon", "rare", "epic", "legendary", "exotic"});
    for (Rarity r : kAllRarities) {
        std::int64_t v = 0;
        if (GetInt(sub, *t, RarityName(r), v, r != Rarity::Exotic)) {
            if (v < 0) sub.Error("price for " + Q(RarityName(r)) + " must be >= 0");
            out[RarityIndex(r)] = v;
        }
    }
    return true;
}

bool ReadRatingTable(const Diag& d, const json& obj, std::string_view key,
                     std::array<double, kRatingCount>& out, double lo, double hi) {
    const json* t = Get(obj, key);
    if (t == nullptr || !t->is_object()) {
        d.Error("field " + Q(key) + " must be an object keyed by rating (S, A, B, C)");
        return false;
    }
    const Diag sub = d.Sub("." + std::string(key));
    CheckKeys(sub, *t, {"S", "A", "B", "C"});
    for (Rating r : {Rating::S, Rating::A, Rating::B, Rating::C}) {
        double v = 0.0;
        if (GetNumber(sub, *t, RatingName(r), v, true)) {
            CheckRange(sub, RatingName(r), v, lo, hi);
            out[RatingIndex(r)] = v;
        }
    }
    return true;
}

const json* Section(const Diag& d, const json& obj, std::string_view key) {
    const json* s = Get(obj, key);
    if (s == nullptr || !s->is_object()) {
        d.Error("missing required object " + Q(key));
        return nullptr;
    }
    return s;
}

const json* ListField(const Diag& d, const json& doc, std::string_view key) {
    const json* list = Get(doc, key);
    if (list == nullptr || !list->is_array()) {
        d.Error("missing required array " + Q(key));
        return nullptr;
    }
    return list;
}

std::optional<json> ParseDocument(const Diag& d, const std::string& text) {
    if (text.empty()) {
        d.Error("file is empty or missing");
        return std::nullopt;
    }
    json doc;
    try {
        doc = json::parse(text);
    } catch (const json::exception& e) {
        d.Error(std::string("invalid JSON: ") + e.what());
        return std::nullopt;
    }
    if (!doc.is_object()) {
        d.Error("top level must be a JSON object");
        return std::nullopt;
    }
    std::int64_t version = 0;
    if (GetInt(d, doc, "schema_version", version, true) && version != kContentSchemaVersion) {
        d.Error("schema_version " + std::to_string(version) + " is not supported (expected " +
                std::to_string(kContentSchemaVersion) + ")");
    }
    return doc;
}

// ---- perks -------------------------------------------------------------------------------

struct ParamRule {
    std::string_view name;
    bool required;
    double lo;
    double hi;
    bool lo_open;
};

std::vector<ParamRule> EffectRules(EffectKind kind, ConditionKind cond) {
    std::vector<ParamRule> rules;
    switch (kind) {
        case EffectKind::OutgoingDamageMult:
            rules.push_back({"value", cond != ConditionKind::KillStreak, -0.95, 10.0, false});
            break;
        case EffectKind::IncomingDamageMult: rules.push_back({"value", true, -0.95, 10.0, false}); break;
        case EffectKind::Crit:
            rules.push_back({"chance", true, 0.0, 1.0, true});
            rules.push_back({"multiplier", false, 1.0, 10.0, false});
            break;
        case EffectKind::HealOnKill:
            rules.push_back({"amount_fraction_of_max", true, 0.0, 1.0, true});
            break;
        case EffectKind::SuppliesOnKill:  // a fraction adds up kill by kill (run_controller.cpp KillShare)
            rules.push_back({"amount", true, 0.0, 1000.0, true});
            rules.push_back({"chance", false, 0.0, 1.0, true});
            break;
        case EffectKind::SuppliesOnArenaClear: rules.push_back({"amount", true, 0.0, 10000.0, false}); break;
        case EffectKind::CheatDeath:
            rules.push_back({"per_arena", true, 1.0, 10.0, false});
            rules.push_back({"leave_hp_fraction", true, 0.0, 1.0, true});
            rules.push_back({"fill_skill", false, 0.0, 1.0, false});  // Sherry's G-Virus (2026-12-27): her surge full too
            break;
        case EffectKind::ItemOnKill:
            rules.push_back({"game_item", true, 0.0, 65535.0, false});
            rules.push_back({"amount", true, 1.0, 99.0, false});
            rules.push_back({"every_kills", false, 1.0, 100.0, false});
            rules.push_back({"chance", false, 0.0, 1.0, true});
            break;
        case EffectKind::ItemOnArenaClear:
        case EffectKind::ItemOnRunStart:
            rules.push_back({"game_item", true, 0.0, 65535.0, false});
            rules.push_back({"amount", true, 1.0, 99.0, false});
            break;
        case EffectKind::SuppliesKillMult: rules.push_back({"value", true, -0.95, 10.0, false}); break;
        case EffectKind::MaxHealthMult: rules.push_back({"value", true, -0.9, 5.0, false}); break;
        case EffectKind::HealthPerDamage: rules.push_back({"fraction", true, 0.0, 0.5, true}); break;
        case EffectKind::SuppliesPerDamage: rules.push_back({"value", true, 0.0, 100.0, true}); break;
        case EffectKind::ShopDiscount: rules.push_back({"value", true, 0.0, 0.9, true}); break;
        case EffectKind::ChainSeconds: rules.push_back({"value", true, 0.5, 30.0, false}); break;
        case EffectKind::SaleFraction: rules.push_back({"value", true, 0.0, 1.0, true}); break;
        case EffectKind::BreakInEachArena:
        case EffectKind::NoCrits:
        case EffectKind::SupplyCratesEverywhere:
        case EffectKind::ReloadOnMeleeKill: break;
    }
    switch (cond) {
        case ConditionKind::TargetHpBelow:
        case ConditionKind::PlayerHpBelow: rules.push_back({"fraction", true, 0.0, 1.0, true}); break;
        case ConditionKind::KillStreak:
            rules.push_back({"window_seconds", true, 0.0, 600.0, true});
            rules.push_back({"per_kill", true, 0.0, 5.0, true});
            rules.push_back({"max_bonus", true, 0.0, 10.0, true});
            break;
        case ConditionKind::AfterMelee: rules.push_back({"window_seconds", true, 0.0, 600.0, true}); break;
        case ConditionKind::Always:
        case ConditionKind::TargetBoss:
        case ConditionKind::WeaponCategory:            // its "category" is a name (ParseEffect)
        case ConditionKind::TargetClass: break;        // its "classes" are names (ParseEffect)
    }
    return rules;
}

void ReadParams(const Diag& d, const json& obj, const std::vector<ParamRule>& rules,
                EffectParams& params, std::vector<std::string>& seen) {
    for (const ParamRule& r : rules) {
        double v = 0.0;
        if (GetNumber(d, obj, r.name, v, false)) {
            params.*(*EffectParamField(r.name)) = v;
            seen.emplace_back(r.name);
        }
    }
}

void ValidateParams(const Diag& d, const EffectParams& p, const std::vector<ParamRule>& rules,
                    EffectKind kind) {
    for (const ParamRule& r : rules) {
        const double v = p.*(*EffectParamField(r.name));
        if (r.name == "multiplier" && v == 0.0) continue;  // 0 = economy default crit multiplier
        if (r.name == "chance" && v == 0.0 &&
            (kind == EffectKind::SuppliesOnKill || kind == EffectKind::ItemOnKill)) {
            continue;
        }
        if (!r.required && v == 0.0 && r.name != "chance") continue;
        CheckRange(d, r.name, v, r.lo, r.hi, r.lo_open);
    }
}

bool ParseEffect(const Diag& d, const json& obj, EffectDef& effect) {
    if (!obj.is_object()) {
        d.Error("effect must be an object");
        return false;
    }
    if (!ReadEnum(d, obj, "kind", effect.kind, ParseEffectKind,
                  "outgoing_damage_mult, incoming_damage_mult, crit, heal_on_kill, supplies_on_kill, "
                  "supplies_on_arena_clear, cheat_death, item_on_kill, item_on_arena_clear, item_on_start, "
                  "supplies_kill_mult, max_health_mult, health_per_1000_damage, supplies_per_damage, "
                  "break_in_each_arena, no_crits, shop_discount, supply_crates_everywhere, reload_on_melee_kill, "
                  "chain_seconds, sale_fraction")) {
        return false;
    }

    const json* cond = Get(obj, "condition");
    const json* cond_obj = nullptr;
    if (cond != nullptr) {
        std::string type;
        if (cond->is_string()) {
            type = cond->get<std::string>();
        } else if (cond->is_object()) {
            cond_obj = cond;
            if (!GetString(d.Sub(".condition"), *cond, "type", type, true)) return false;
        } else {
            d.Error("field 'condition' must be a string or an object with 'type'");
            return false;
        }
        const auto parsed = ParseConditionKind(type);
        if (!parsed) {
            d.Error("unsupported condition " + Q(type) +
                    " (expected one of: always, target_hp_below, kill_streak, player_hp_below, after_melee, weapon_category, "
                    "target_class, target_boss)");
            return false;
        }
        effect.condition = *parsed;
        const bool allowed =
            effect.condition == ConditionKind::Always ||
            effect.kind == EffectKind::OutgoingDamageMult ||
            (effect.kind == EffectKind::IncomingDamageMult && effect.condition == ConditionKind::PlayerHpBelow);
        if (!allowed) {
            d.Error("condition " + Q(type) + " is not supported for effect kind " +
                    Q(EffectKindName(effect.kind)));
            return false;
        }
    }

    const std::vector<ParamRule> effect_rules = EffectRules(effect.kind, ConditionKind::Always);
    const std::vector<ParamRule> all_rules = EffectRules(effect.kind, effect.condition);
    std::vector<ParamRule> cond_rules;
    for (const ParamRule& r : all_rules) {
        if (std::none_of(effect_rules.begin(), effect_rules.end(),
                         [&r](const ParamRule& e) { return e.name == r.name; })) {
            cond_rules.push_back(r);
        }
    }

    // Allowed keys at the effect level: kind, condition, per_stack, the kind's own params.
    std::vector<std::string_view> keys = {"kind", "condition", "per_stack"};
    if (effect.kind == EffectKind::SuppliesOnArenaClear) keys.push_back("require_no_damage");
    if (effect.kind == EffectKind::SuppliesOnKill || effect.kind == EffectKind::ItemOnKill) keys.push_back("melee_only");
    for (const ParamRule& r : effect_rules) keys.push_back(r.name);
    for (const auto& item : obj.items()) {
        const std::string& key = item.key();
        if (!key.empty() && key[0] == '_') continue;
        if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
            d.Error("field " + Q(key) + " is not a parameter of " + Q(EffectKindName(effect.kind)) +
                    (cond_rules.empty() ? std::string() : " (condition parameters go inside 'condition')"));
        }
    }
    if (cond_obj != nullptr) {
        std::vector<std::string_view> ckeys = {"type"};
        if (effect.condition == ConditionKind::WeaponCategory) ckeys.push_back("category");
        if (effect.condition == ConditionKind::TargetClass) ckeys.push_back("classes");
        for (const ParamRule& r : cond_rules) ckeys.push_back(r.name);
        for (const auto& item : cond_obj->items()) {
            const std::string& key = item.key();
            if (!key.empty() && key[0] == '_') continue;
            if (std::find(ckeys.begin(), ckeys.end(), key) == ckeys.end()) {
                d.Error("field " + Q(key) + " is not a parameter of condition " +
                        Q(ConditionKindName(effect.condition)));
            }
        }
    }

    std::vector<std::string> seen;
    ReadParams(d, obj, effect_rules, effect.params, seen);
    if (cond_obj != nullptr) ReadParams(d.Sub(".condition"), *cond_obj, cond_rules, effect.params, seen);
    for (const ParamRule& r : all_rules) {
        if (r.required && std::find(seen.begin(), seen.end(), r.name) == seen.end()) {
            d.Error("missing required parameter " + Q(r.name) + " for " +
                    Q(EffectKindName(effect.kind)) +
                    (effect.condition != ConditionKind::Always
                         ? " with condition " + Q(ConditionKindName(effect.condition))
                         : std::string()));
        }
    }
    if ((effect.kind == EffectKind::SuppliesOnKill || effect.kind == EffectKind::ItemOnKill) &&
        std::find(seen.begin(), seen.end(), "chance") == seen.end()) {
        effect.params.chance = 1.0;
    }
    if (effect.kind == EffectKind::ItemOnKill && std::floor(effect.params.every_kills) != effect.params.every_kills) {
        d.Error("field 'every_kills' must be a whole number");
    }
    if ((effect.kind == EffectKind::ItemOnKill || effect.kind == EffectKind::ItemOnArenaClear ||
         effect.kind == EffectKind::ItemOnRunStart) &&
        std::floor(effect.params.game_item) != effect.params.game_item) {
        d.Error("field 'game_item' must be a whole number");
    }
    if (effect.kind == EffectKind::CheatDeath && std::floor(effect.params.per_arena) != effect.params.per_arena) {
        d.Error("field 'per_arena' must be a whole number");
    }
    if (effect.kind == EffectKind::SuppliesOnArenaClear) {
        GetBool(d, obj, "require_no_damage", effect.require_no_damage, false);
    }
    // weapon_category: the gun category it applies to (weapons.json's category names).
    if (effect.condition == ConditionKind::WeaponCategory) {
        if (cond_obj == nullptr || !GetString(d.Sub(".condition"), *cond_obj, "category", effect.weapon_category, true) ||
            !ParseWeaponCategory(effect.weapon_category)) {
            d.Error("condition 'weapon_category' needs a 'category' naming a weapon category");
        }
    }
    // target_class: the enemy classes it applies to (the game's class names, "uEm30").
    if (effect.condition == ConditionKind::TargetClass) {
        if (cond_obj == nullptr || !GetStringList(d.Sub(".condition"), *cond_obj, "classes", effect.target_classes, true) ||
            effect.target_classes.empty() ||
            std::any_of(effect.target_classes.begin(), effect.target_classes.end(), [](const std::string& c) { return c.empty(); })) {
            d.Error("condition 'target_class' needs 'classes', a list of enemy class names");
        }
    }
    if (effect.kind == EffectKind::SuppliesOnKill || effect.kind == EffectKind::ItemOnKill) {
        GetBool(d, obj, "melee_only", effect.melee_only, false);
    }

    if (const json* ps = Get(obj, "per_stack")) {
        if (!ps->is_object()) {
            d.Error("field 'per_stack' must be an object of parameter increments");
        } else {
            for (const auto& item : ps->items()) {
                const std::string& key = item.key();
                const bool known = std::any_of(all_rules.begin(), all_rules.end(),
                                               [&key](const ParamRule& r) { return r.name == key; });
                if (!known) {
                    d.Error("per_stack key " + Q(key) + " is not a parameter of this effect");
                    continue;
                }
                if (!item.value().is_number()) {
                    d.Error("per_stack." + key + " must be a number");
                    continue;
                }
                effect.per_stack.*(*EffectParamField(key)) = item.value().get<double>();
            }
        }
    }
    ValidateParams(d, effect.params, all_rules, effect.kind);
    return true;
}

void ParseBuild(const Diag& d, const json& b, SkinBuild& out);

void ParsePerks(const Diag& file, const json& doc, std::vector<PerkDef>& out) {
    CheckKeys(file, doc, {"schema_version", "perks"});
    const json* list = ListField(file, doc, "perks");
    if (list == nullptr) return;
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": perks[" + std::to_string(i) + "]");
        if (!e.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        PerkDef p;
        if (!ReadId(d, e, p.id)) continue;
        d = file.Sub(": perk " + Q(p.id));
        CheckKeys(d, e, {"id", "name", "description", "category", "rarity", "tags", "max_stacks",
                         "exclusive_with", "characters", "unlock_cost_credits",
                         "requires_capabilities", "enabled", "effects", "icon", "build", "run_only", "stop_prize", "skin_effects",
                         "heal_on_take"});
        GetBool(d, e, "run_only", p.run_only, false);
        if (GetNumber(d, e, "heal_on_take", p.heal_on_take, false)) CheckRange(d, "heal_on_take", p.heal_on_take, 0.0, 1.0, true);
        GetBool(d, e, "stop_prize", p.stop_prize, false);
        if (p.stop_prize && !p.run_only) d.Error("field 'stop_prize' goes with 'run_only' (a stop's own prize)");
        GetString(d, e, "name", p.name, true);
        if (GetString(d, e, "icon", p.icon, false) && !IsValidId(p.icon)) {
            d.Error("field 'icon' " + Q(p.icon) + " must use only a-z, 0-9 and '_'");
        }
        GetString(d, e, "description", p.description, false);
        ReadEnum(d, e, "category", p.category, ParsePerkCategory,
                 "style, supply, support, skin, curse");
        ReadEnum(d, e, "rarity", p.rarity, ParseRarity, "common, uncommon, rare, epic, legendary");
        GetStringList(d, e, "tags", p.tags, false);
        GetIntRange(d, e, "max_stacks", p.max_stacks, false, 1, 99);
        GetStringList(d, e, "exclusive_with", p.exclusive_with, false);
        GetStringList(d, e, "characters", p.characters, false);
        if (GetInt(d, e, "unlock_cost_credits", p.unlock_cost_credits, false) && p.unlock_cost_credits < 0) {
            d.Error("field 'unlock_cost_credits' must be >= 0");
        }
        ReadCapabilities(d, e, p.requires_capabilities);
        GetBool(d, e, "enabled", p.enabled, false);
        // Build changes (a style perk's rule with its cost): only what adds into a run's build.
        if (const json* b = Get(e, "build")) {
            const Diag bd = d.Sub(": build");
            if (!b->is_object()) {
                bd.Error("must be an object");
            } else {
                CheckKeys(bd, *b, {"category_damage", "melee_damage", "rarity_shift", "max_health_mult", "heal_mult",
                                   "supplies_mult", "ammo_stack_mult", "stack_mult", "never_offered", "drops_as_held_ammo",
                                   "pickup_as", "break_grabs", "grenade_damage", "grenade_blast_m", "grenade_blast_fraction",
                                   "cluster_bomblets", "cluster_damage_fraction", "cluster_radius_m", "incendiary_burns",
                                   "flash_masked", "flash_extra_seconds", "empty_ammo_regen", "charms", "kill_refill",
                                   "headshot_refund", "melee_execute_below", "melee_kill_heal", "clear_items", "kill_supplies",
                                   "fifth_survivor", "elite_training", "funded_ammo",
                                   "shop_price_mult", "chain_items", "overcharge", "special", "bow_arrows", "gun_elements",
                                   "chest_keys_exempt", "regen", "knockback", "special_refund_per_kill", "special_burns",
                                   "special_sure_crits", "bow_laser", "supply_take_mult", "supply_rounds_mult"});
                SkinBuild build;
                ParseBuild(bd, *b, build);
                if (build.kill_refill_chance > 0.0) build.kill_refill_source = p.name;  // its card's title (ApplyPerkBuild)
                p.build = std::move(build);
            }
        }

        const json* effects = Get(e, "effects");
        if (effects == nullptr || !effects->is_array() || (effects->empty() && !p.build)) {
            d.Error("field 'effects' must be a non-empty array (or empty with a 'build')");
        } else {
            for (std::size_t j = 0; j < effects->size(); ++j) {
                const Diag ed = d.Sub(": effect[" + std::to_string(j) + "]");
                EffectDef effect;
                if (!ParseEffect(ed, (*effects)[j], effect)) continue;
                if (p.max_stacks > 1) {
                    // Scaled parameters at max stacks must stay within the same ranges.
                    const EffectParams at_max = effect.AtStacks(p.max_stacks);
                    ValidateParams(ed.Sub(" at max_stacks=" + std::to_string(p.max_stacks)), at_max,
                                   EffectRules(effect.kind, effect.condition), effect.kind);
                }
                MergeCapabilities(p.requires_capabilities, ImpliedCapabilities(effect));
                p.effects.push_back(std::move(effect));
            }
        }
        // A skin's own start items (a gun it can hold in place of the perk's): item_on_start effects only.
        if (const json* skins = Get(e, "skin_effects")) {
            const Diag sd = d.Sub(": skin_effects");
            if (!skins->is_object()) {
                sd.Error("must be an object (skin id -> effects)");
            } else {
                for (const auto& [skin, given] : skins->items()) {
                    const Diag ld = sd.Sub(" " + Q(skin));
                    if (!given.is_array() || given.empty()) {
                        ld.Error("must be a non-empty array of effects");
                        continue;
                    }
                    std::vector<EffectDef> skinEffects;
                    for (std::size_t j = 0; j < given.size(); ++j) {
                        const Diag ed = ld.Sub(": effect[" + std::to_string(j) + "]");
                        EffectDef effect;
                        if (!ParseEffect(ed, given[j], effect)) continue;
                        if (effect.kind != EffectKind::ItemOnRunStart) {
                            ed.Error("a skin's effects are item_on_start only");
                            continue;
                        }
                        MergeCapabilities(p.requires_capabilities, ImpliedCapabilities(effect));
                        skinEffects.push_back(std::move(effect));
                    }
                    p.skin_effects[skin] = std::move(skinEffects);
                }
            }
        }
        std::sort(p.requires_capabilities.begin(), p.requires_capabilities.end());
        p.requires_capabilities.erase(
            std::unique(p.requires_capabilities.begin(), p.requires_capabilities.end()),
            p.requires_capabilities.end());
        out.push_back(std::move(p));
    }
}

// ---- weapons -----------------------------------------------------------------------------

std::vector<std::string> AffixImpliedCaps(AffixKind kind) {
    switch (kind) {
        case AffixKind::SuppliesOnKill: return {std::string(cap::kKillEvents)};
        case AffixKind::LowHpTargetDamagePct:
        case AffixKind::UniqueLowHpTargetBonus:
            return {std::string(cap::kOutgoingDamage), std::string(cap::kEnemyHp)};
        case AffixKind::UniqueKillStreakExtend:
            return {std::string(cap::kOutgoingDamage), std::string(cap::kKillEvents)};
        default: return {std::string(cap::kOutgoingDamage)};
    }
}

// An element's numbers (its own, or its "evolved" block's); the element itself is set already.
void ParseElementNumbers(const Diag& d, const json& e, ElementDef& el, bool evolved) {
    std::vector<std::string_view> keys = {"name", "description", "chance", "seconds", "dps_fraction", "damage_fraction",
                                          "damage_cap", "radius", "targets", "taken_mult", "boss_bonus", "stream_seconds",
                                          "stream_dps_fraction", "stream_total_fraction", "stream_stack_seconds", "stream_max_stacks",
                                          "kill_freeze_chance", "kill_freeze_radius"};
    if (evolved) {
        for (std::string_view k : {"spread_radius", "shatter_freeze_seconds", "cloud_dps_fraction", "chain"}) keys.push_back(k);
    } else {
        for (std::string_view k : {"element", "weight", "evolved"}) keys.push_back(k);
    }
    CheckKeys(d, e, keys);
    GetString(d, e, "name", el.name, true);
    GetString(d, e, "description", el.description, false);
    if (GetNumber(d, e, "chance", el.chance, false)) CheckRange(d, "chance", el.chance, 0.0, 1.0, true);
    if (GetNumber(d, e, "seconds", el.seconds, false)) CheckRange(d, "seconds", el.seconds, 0.0, 30.0);
    if (GetNumber(d, e, "dps_fraction", el.dps_fraction, false)) CheckRange(d, "dps_fraction", el.dps_fraction, 0.0, 5.0);
    if (GetNumber(d, e, "damage_fraction", el.damage_fraction, false)) {
        CheckRange(d, "damage_fraction", el.damage_fraction, 0.0, 5.0);
    }
    if (GetNumber(d, e, "damage_cap", el.damage_cap, false)) CheckRange(d, "damage_cap", el.damage_cap, 0.0, 30000.0);
    if (GetNumber(d, e, "radius", el.radius, false)) CheckRange(d, "radius", el.radius, 0.0, 5000.0);
    GetIntRange(d, e, "targets", el.targets, false, 0, 20);
    if (GetNumber(d, e, "taken_mult", el.taken_mult, false)) CheckRange(d, "taken_mult", el.taken_mult, 0.1, 10.0);
    if (GetNumber(d, e, "boss_bonus", el.boss_bonus, false)) CheckRange(d, "boss_bonus", el.boss_bonus, 0.0, 5.0);
    if (GetNumber(d, e, "stream_seconds", el.stream_seconds, false)) CheckRange(d, "stream_seconds", el.stream_seconds, 0.0, 30.0);
    if (GetNumber(d, e, "stream_dps_fraction", el.stream_dps_fraction, false)) {
        CheckRange(d, "stream_dps_fraction", el.stream_dps_fraction, 0.0, 5.0);
    }
    if (GetNumber(d, e, "stream_total_fraction", el.stream_total_fraction, false)) {
        CheckRange(d, "stream_total_fraction", el.stream_total_fraction, 0.0, 20.0);
    }
    if (GetNumber(d, e, "stream_stack_seconds", el.stream_stack_seconds, false)) {
        CheckRange(d, "stream_stack_seconds", el.stream_stack_seconds, 0.1, 30.0);
    }
    GetIntRange(d, e, "stream_max_stacks", el.stream_max_stacks, false, 0, 100);
    if (GetNumber(d, e, "weight", el.weight, false)) CheckRange(d, "weight", el.weight, 0.0, 1000.0);
    if (GetNumber(d, e, "spread_radius", el.spread_radius, false)) CheckRange(d, "spread_radius", el.spread_radius, 0.0, 5000.0);
    if (GetNumber(d, e, "shatter_freeze_seconds", el.shatter_freeze_seconds, false)) {
        CheckRange(d, "shatter_freeze_seconds", el.shatter_freeze_seconds, 0.0, 30.0);
    }
    if (GetNumber(d, e, "cloud_dps_fraction", el.cloud_dps_fraction, false)) {
        CheckRange(d, "cloud_dps_fraction", el.cloud_dps_fraction, 0.0, 1.0);
    }
    GetIntRange(d, e, "chain", el.chain, false, 0, 5);
    if (GetNumber(d, e, "kill_freeze_chance", el.kill_freeze_chance, false)) CheckRange(d, "kill_freeze_chance", el.kill_freeze_chance, 0.0, 1.0);
    if (GetNumber(d, e, "kill_freeze_radius", el.kill_freeze_radius, false)) CheckRange(d, "kill_freeze_radius", el.kill_freeze_radius, 0.0, 5000.0);
    if ((el.kill_freeze_chance > 0.0) != (el.kill_freeze_radius > 0.0)) d.Error("kill_freeze_chance and kill_freeze_radius go together");
    // What each element needs to do anything.
    switch (el.element) {
        case Element::Incendiary:
        case Element::Toxic:
            if (!(el.seconds > 0.0) || !(el.dps_fraction > 0.0)) d.Error("needs 'seconds' and 'dps_fraction' above 0");
            break;
        case Element::Shock:
            if (el.targets <= 0 || !(el.radius > 0.0) || !(el.damage_fraction > 0.0)) {
                d.Error("needs 'targets', 'radius' and 'damage_fraction' above 0");
            }
            break;
        case Element::Cryo:
            if (!(el.seconds > 0.0)) d.Error("needs 'seconds' above 0");
            break;
        case Element::Explosive:
            if (!(el.radius > 0.0) || !(el.damage_fraction > 0.0)) d.Error("needs 'radius' and 'damage_fraction' above 0");
            break;
    }
    if (el.cloud_dps_fraction > 0.0 && !(el.radius > 0.0)) d.Error("a cloud needs 'radius' above 0");
}

// A third-party mod's block (SkinMod, rm/mod_files.h): a skin's costume or a unique gun's look. Its name and page, its
// archives by name and size, a costume's folders of new files and its picture.
void ParseSkinMod(const Diag& md, const json& m, SkinMod& mod) {
    CheckKeys(md, m, {"name", "author", "url", "download", "files", "portrait", "folders", "drop_folder"});
    GetString(md, m, "download", mod.download, false);
    // The folder the package makes for its download (mods\Skins\<it> or mods\Weapons\<it>): one folder's name.
    if (GetString(md, m, "drop_folder", mod.drop_folder, false)) {
        const std::string& f = mod.drop_folder;
        const bool edges = f.empty() || f.front() == ' ' || f.back() == ' ' || f.back() == '.';
        if (edges || f.find_first_of("\\/:*?\"<>|") != std::string::npos || f.find("..") != std::string::npos) {
            md.Error("drop_folder " + Q(f) + " must be one folder's name (no \\ / : * ? \" < > |, no space or dot at its end)");
        }
    }
    if (GetStringList(md, m, "folders", mod.folders, false)) {
        for (const std::string& f : mod.folders) {
            if (f.empty() || f.find("..") != std::string::npos || f.find(':') != std::string::npos || f.front() == '\\' ||
                f.front() == '/') {
                md.Error("folder " + Q(f) + " must be a path under nativePC_MT (\"sound\\\\bgm\\\\...\")");
            }
            // "<game folder>=<a folder of the download>": both sides named.
            if (const std::size_t eq = f.find('='); eq != std::string::npos && (eq == 0 || eq + 1 >= f.size() || f.find('=', eq + 1) != std::string::npos)) {
                md.Error("folder " + Q(f) + " must be \"<game folder>=<the download's folder>\"");
            }
        }
    }
    if (const json* pt = Get(m, "portrait")) {
        SkinModPortrait portrait;
        if (!pt->is_object()) {
            md.Error("field 'portrait' must be an object {file, entry} or {file, crop}");
        } else {
            CheckKeys(md, *pt, {"file", "entry", "crop"});
            GetString(md, *pt, "file", portrait.file, true);
            GetString(md, *pt, "entry", portrait.entry, false);
            if (const json* crop = Get(*pt, "crop")) {
                if (!crop->is_array() || crop->size() != 4) {
                    md.Error("field 'crop' must be [x, y, width, height]");
                } else {
                    for (const json& v : *crop) portrait.crop.push_back(v.is_number_integer() ? v.get<int>() : -1);
                    if (portrait.crop[0] < 0 || portrait.crop[1] < 0 || portrait.crop[2] <= 0 || portrait.crop[3] <= 0) {
                        md.Error("field 'crop' must hold whole numbers, a positive size");
                    }
                }
            }
            if (portrait.file.empty() || portrait.file.find(':') != std::string::npos ||
                portrait.file.find("..") != std::string::npos || portrait.file.front() == '\\' || portrait.file.front() == '/') {
                md.Error("portrait file " + Q(portrait.file) + " must be a file name or the end of a path in the mod");
            }
            mod.portrait = std::move(portrait);
        }
    }
    GetString(md, m, "name", mod.name, true);
    GetString(md, m, "author", mod.author, false);
    GetString(md, m, "url", mod.url, true);
    // Only a mod page: the menu opens it in the browser.
    if (!AllowedModPage(mod.url)) {
        md.Error("field 'url' must be a https://www.nexusmods.com/ page or a https://residentevilmodding.boards.net/ thread");
    }
    const json* files = Get(m, "files");
    if (files == nullptr || !files->is_array() || files->empty()) {
        md.Error("field 'files' must list the mod's archives");
    } else {
        for (const json& f : *files) {
            SkinModFile entry;
            if (!f.is_object()) {
                md.Error("a file must be an object {name, size}");
                continue;
            }
            CheckKeys(md, f, {"name", "size", "sizes", "drop", "rename"});
            const auto entryName = [](const std::string& d) {
                return !d.empty() && d.size() < 64 && d.find(':') == std::string::npos && d.find("..") == std::string::npos &&
                       d.front() != '\\' && d.front() != '/';
            };
            if (GetStringList(md, f, "drop", entry.drop, false)) {
                for (const std::string& d : entry.drop) {
                    if (!entryName(d)) md.Error("drop " + Q(d) + " must be an entry's name in the archive (\"pawn\\pl\\pl14\\model\\pl2100x\")");
                }
            }
            // An entry the costume slot's class asks for under another name (2026-12-18, Leon Jacket's motion sounds).
            if (const json* renames = Get(f, "rename")) {
                if (!renames->is_array() || renames->empty()) md.Error("field 'rename' must list {from, type, to} entries");
                else {
                    for (const json& r : *renames) {
                        SkinModFile::Rename one;
                        if (!r.is_object()) {
                            md.Error("a rename must be an object {from, type, to}");
                            continue;
                        }
                        CheckKeys(md, r, {"from", "type", "to"});
                        GetString(md, r, "from", one.from, true);
                        GetString(md, r, "type", one.type, true);
                        GetString(md, r, "to", one.to, true);
                        for (const std::string* name : {&one.from, &one.to}) {
                            if (!entryName(*name)) {
                                md.Error("rename " + Q(*name) + " must be an entry's name in the archive (\"sound\\se\\pl\\se_pl0006\")");
                            }
                        }
                        if (one.type.size() < 2 || one.type.front() != 'r' || one.type.find_first_of(" \\/:.") != std::string::npos) {
                            md.Error("rename type " + Q(one.type) + " must be a resource type's name (\"rSoundMotionSe\")");
                        }
                        entry.rename.push_back(std::move(one));
                    }
                }
            }
            GetString(md, f, "name", entry.name, true);
            GetInt(md, f, "size", entry.size, false);
            if (const json* sizes = Get(f, "sizes")) {
                if (!sizes->is_array() || sizes->empty()) md.Error("field 'sizes' must list the variants' sizes");
                else {
                    for (const json& v : *sizes) {
                        if (v.is_number_integer() && v.get<std::int64_t>() > 0) entry.sizes.push_back(v.get<std::int64_t>());
                        else md.Error("a size in 'sizes' must be a positive whole number");
                    }
                }
            }
            const bool plain = !entry.name.empty() && entry.name.find_first_of("\\/:") == std::string::npos;
            if (!plain || entry.name.size() < 5 || entry.name.compare(entry.name.size() - 4, 4, ".arc") != 0) {
                md.Error("file " + Q(entry.name) + " must be an archive's bare name (\"uPl05ExcellaNormal.arc\")");
            }
            mod.files.push_back(std::move(entry));
        }
    }
}

// The named guns (weapons.json "named", rm::NamedWeaponDef): each a gun of the list with its own name and trait; their bases
// and uniques are checked against the list later (CrossCheck).
void ParseNamedWeapons(const Diag& file, const json& doc, std::vector<NamedWeaponDef>& named) {
    const json* list = Get(doc, "named");
    if (list == nullptr) return;
    if (!list->is_array()) {
        file.Error("field \"named\" must be an array of named guns");
        return;
    }
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": named[" + std::to_string(i) + "]");
        NamedWeaponDef n;
        if (!ReadId(d, e, n.id)) continue;
        d = file.Sub(": named gun " + Q(n.id));
        CheckKeys(d, e, {"id", "name", "base", "description", "rarity", "uniques", "damage_pct", "pierce_pct", "pierce_count",
                         "knockdown", "magazine", "reload_on_kill", "headshot_kill", "infinite_ammo", "bomblets", "bomblet_fraction",
                         "bomblet_radius_m", "affixes", "mod", "needs_mod", "picture", "custom"});
        GetString(d, e, "name", n.name, true);
        GetString(d, e, "base", n.base, true);
        GetString(d, e, "description", n.description, true);
        std::string rarity = "legendary";
        GetString(d, e, "rarity", rarity, false);
        if (const auto r = ParseRarity(rarity); r && RarityIndex(*r) >= RarityIndex(Rarity::Legendary)) {
            n.rarity = *r;
        } else {
            d.Error("rarity must be legendary or exotic");
        }
        if (const json* u = Get(e, "uniques")) {
            if (!u->is_array()) {
                d.Error("field \"uniques\" must be an array of unique affix ids");
            } else {
                for (const json& id : *u) {
                    if (!id.is_string() || id.get<std::string>().empty()) d.Error("each unique must be a unique affix id");
                    else n.uniques.push_back(id.get<std::string>());
                }
            }
        }
        if (GetNumber(d, e, "damage_pct", n.damage_pct, false)) CheckRange(d, "damage_pct", n.damage_pct, -90.0, 500.0);
        if (GetNumber(d, e, "pierce_pct", n.pierce_pct, false)) CheckRange(d, "pierce_pct", n.pierce_pct, 0.0, 200.0);
        GetIntRange(d, e, "pierce_count", n.pierce_count, false, 0, 10);
        GetBool(d, e, "knockdown", n.knockdown, false);
        GetIntRange(d, e, "magazine", n.magazine, false, 0, 200);
        GetIntRange(d, e, "reload_on_kill", n.reload_on_kill, false, 0, 50);
        GetBool(d, e, "headshot_kill", n.headshot_kill, false);
        GetBool(d, e, "infinite_ammo", n.infinite_ammo, false);
        GetIntRange(d, e, "bomblets", n.bomblets, false, 0, 8);
        if (GetNumber(d, e, "bomblet_fraction", n.bomblet_fraction, false)) CheckRange(d, "bomblet_fraction", n.bomblet_fraction, 0.0, 2.0);
        if (GetNumber(d, e, "bomblet_radius_m", n.bomblet_radius_m, false)) CheckRange(d, "bomblet_radius_m", n.bomblet_radius_m, 0.0, 10.0);
        if (n.bomblets > 0 && (n.bomblet_fraction <= 0.0 || n.bomblet_radius_m <= 0.0)) d.Error("bomblets need bomblet_fraction and bomblet_radius_m");
        if (n.pierce_count > 0 && n.pierce_pct <= 0.0) d.Error("pierce_count needs pierce_pct");
        // Its own stats (fixed regular affixes); damage is its damage_pct.
        if (const json* affixList = Get(e, "affixes")) {
            if (!affixList->is_array()) {
                d.Error("field \"affixes\" must be an array of {kind, value}");
            } else {
                for (const json& a : *affixList) {
                    const auto kind = a.is_object() && a.contains("kind") && a["kind"].is_string() ? ParseAffixKind(a["kind"].get<std::string>())
                                                                                                   : std::nullopt;
                    if (!kind || !a.contains("value") || !a["value"].is_number()) {
                        d.Error("an affix must be {kind, value} with a regular affix kind (crit_chance, crit_mult_pct, supplies_on_kill, ...)");
                        continue;
                    }
                    if (*kind == AffixKind::DamagePct) {
                        d.Error("its damage is its damage_pct, not an affix");
                        continue;
                    }
                    CheckKeys(d, a, {"kind", "value", "threshold"});
                    Affix affix;
                    affix.kind = *kind;
                    affix.value = a["value"].get<double>();
                    if (a.contains("threshold") && a["threshold"].is_number()) affix.threshold = a["threshold"].get<double>();
                    const double most = *kind == AffixKind::CritChance ? 1.0 : *kind == AffixKind::SuppliesOnKill ? 10000.0 : 500.0;
                    if (!(affix.value > 0.0) || affix.value > most) d.Error("affix " + std::string(AffixKindName(*kind)) + " value out of range");
                    if (std::any_of(n.affixes.begin(), n.affixes.end(), [&](const Affix& x) { return x.kind == affix.kind; })) {
                        d.Error("affix " + std::string(AffixKindName(*kind)) + " twice");
                    }
                    n.affixes.push_back(affix);
                }
            }
        }
        // Its look from a weapon mod, and whether it is only offered with it.
        if (const json* m = Get(e, "mod")) {
            const Diag md = d.Sub(": mod");
            if (!m->is_object()) {
                md.Error("must be an object");
            } else {
                SkinMod mod;
                ParseSkinMod(md, *m, mod);
                if (!mod.folders.empty()) md.Error("a gun's look takes its archives only (no folders)");
                // Its picture: the base gun's cut of the mod's own item picture sheet (an archive's texture entry).
                if (mod.portrait && (mod.portrait->entry.empty() || !mod.portrait->crop.empty())) {
                    md.Error("a gun's portrait is the mod's item picture sheet: {file, entry} (its base gun's cut is taken)");
                }
                n.mod = std::move(mod);
            }
        }
        GetBool(d, e, "needs_mod", n.needs_mod, false);
        if (n.needs_mod && !n.mod) d.Error("needs_mod needs its mod");
        GetBool(d, e, "custom", n.custom, false);
        if (GetString(d, e, "picture", n.picture, false)) {
            const auto& f = n.picture;
            const bool png = f.size() > 4 && f.compare(f.size() - 4, 4, ".png") == 0;
            if (!png || f.find_first_of("\\/:") != std::string::npos || f.find("..") != std::string::npos) {
                d.Error("picture " + Q(f) + " must be a .png file name in configs\\guns");
            }
            if (!n.mod && !n.custom) d.Error("a picture is its mod's look's: it needs its mod");
        }
        named.push_back(std::move(n));
    }
}

void ParseWeapons(const Diag& file, const json& doc, std::vector<WeaponBaseDef>& weapons,
                  std::vector<AffixDef>& affixes, std::vector<UniqueAffixDef>& uniques,
                  std::vector<ElementDef>& elements, std::vector<ElementDef>& evolved_elements) {
    CheckKeys(file, doc, {"_comment", "schema_version", "weapons", "affixes", "unique_affixes", "elements", "named"});
    if (const json* list = ListField(file, doc, "weapons")) {
        for (std::size_t i = 0; i < list->size(); ++i) {
            const json& e = (*list)[i];
            Diag d = file.Sub(": weapons[" + std::to_string(i) + "]");
            if (!e.is_object()) {
                d.Error("entry must be an object");
                continue;
            }
            WeaponBaseDef w;
            if (!ReadId(d, e, w.id)) continue;
            d = file.Sub(": weapon " + Q(w.id));
            CheckKeys(d, e, {"id", "name", "category", "base_damage_mult", "unlock_cost_credits", "enabled", "game_item",
                             "build_only", "restocks", "per_level", "proc_chance_mult", "game_price"});
            if (GetInt(d, e, "game_price", w.game_price, false) && w.game_price < 0) d.Error("field 'game_price' must be >= 0");
            if (const auto pl = e.find("per_level"); pl != e.end()) {
                const Diag pd = d.Sub(" per_level");
                if (!pl->is_object()) {
                    pd.Error("must be an object");
                } else {
                    CheckKeys(pd, *pl, {"fuel_pct", "refill_pct", "reach_m", "extra_every_levels", "blast_m", "blast_fraction", "free_round_pct",
                                        "status_pct", "magazine", "ramp_pct", "ramp_seconds", "stagger_pct", "crit_pct", "pierce_pct",
                                        "explode_every", "explode_radius_m", "explode_fraction", "chain_targets", "chain_m", "stun_s",
                                        "stunned_damage_pct", "supplies_per_kill", "headshot_refund_pct"});
                    WeaponLevelPerks& lp = w.per_level;
                    const auto num = [&](const char* key, double& out, double hi) {
                        if (GetNumber(pd, *pl, key, out, false)) CheckRange(pd, key, out, 0.0, hi);
                    };
                    num("fuel_pct", lp.fuel_pct, 200.0);
                    num("refill_pct", lp.refill_pct, 200.0);
                    num("reach_m", lp.reach_m, 5.0);
                    GetIntRange(pd, *pl, "extra_every_levels", lp.extra_every_levels, false, 0, 10);
                    num("blast_m", lp.blast_m, 5.0);
                    num("blast_fraction", lp.blast_fraction, 2.0);
                    num("free_round_pct", lp.free_round_pct, 50.0);
                    num("status_pct", lp.status_pct, 50.0);
                    GetIntRange(pd, *pl, "magazine", lp.magazine, false, 0, 50);
                    num("ramp_pct", lp.ramp_pct, 100.0);
                    num("ramp_seconds", lp.ramp_seconds, 30.0);
                    num("stagger_pct", lp.stagger_pct, 50.0);
                    num("crit_pct", lp.crit_pct, 25.0);
                    num("pierce_pct", lp.pierce_pct, 100.0);
                    GetIntRange(pd, *pl, "explode_every", lp.explode_every, false, 0, 50);
                    num("explode_radius_m", lp.explode_radius_m, 10.0);
                    num("explode_fraction", lp.explode_fraction, 5.0);
                    GetIntRange(pd, *pl, "chain_targets", lp.chain_targets, false, 0, 10);
                    num("chain_m", lp.chain_m, 10.0);
                    num("stun_s", lp.stun_s, 10.0);
                    num("stunned_damage_pct", lp.stunned_damage_pct, 100.0);
                    num("supplies_per_kill", lp.supplies_per_kill, 500.0);
                    num("headshot_refund_pct", lp.headshot_refund_pct, 100.0);
                    if (lp.blast_m > 0.0 && !(lp.blast_fraction > 0.0)) pd.Error("blast_m needs a blast_fraction above 0");
                    if (lp.ramp_pct > 0.0 && !(lp.ramp_seconds > 0.0)) pd.Error("ramp_pct needs ramp_seconds above 0");
                    if (lp.explode_every > 0 && (!(lp.explode_radius_m > 0.0) || !(lp.explode_fraction > 0.0))) {
                        pd.Error("explode_every needs explode_radius_m and explode_fraction above 0");
                    }
                    if (lp.chain_targets > 0 && !(lp.chain_m > 0.0)) pd.Error("chain_targets needs chain_m above 0");
                }
            }
            GetBool(d, e, "build_only", w.build_only, false);
            GetBool(d, e, "restocks", w.restocks, false);
            if (GetInt(d, e, "game_item", w.game_item, false) && w.game_item < 0) d.Error("field 'game_item' must be >= 0");
            GetString(d, e, "name", w.name, true);
            ReadEnum(d, e, "category", w.category, ParseWeaponCategory,
                     "handgun, shotgun, smg, rifle, machine_gun, magnum, bow");
            if (GetNumber(d, e, "base_damage_mult", w.base_damage_mult, false)) {
                CheckRange(d, "base_damage_mult", w.base_damage_mult, 0.1, 10.0);
            }
            if (GetNumber(d, e, "proc_chance_mult", w.proc_chance_mult, false)) {
                CheckRange(d, "proc_chance_mult", w.proc_chance_mult, 0.1, 5.0);
            }
            if (GetInt(d, e, "unlock_cost_credits", w.unlock_cost_credits, false) && w.unlock_cost_credits < 0) {
                d.Error("field 'unlock_cost_credits' must be >= 0");
            }
            GetBool(d, e, "enabled", w.enabled, false);
            weapons.push_back(std::move(w));
        }
    }
    if (const json* list = ListField(file, doc, "affixes")) {
        std::set<AffixKind> kinds;
        for (std::size_t i = 0; i < list->size(); ++i) {
            const json& e = (*list)[i];
            const Diag d = file.Sub(": affixes[" + std::to_string(i) + "]");
            AffixDef a;
            if (!ReadEnum(d, e, "kind", a.kind, ParseAffixKind,
                          "damage_pct, crit_chance, crit_mult_pct, low_hp_target_damage_pct, supplies_on_kill")) {
                continue;
            }
            CheckKeys(d, e, {"kind", "min", "max", "threshold", "requires_capabilities"});
            if (!kinds.insert(a.kind).second) d.Error("duplicate affix kind " + Q(AffixKindName(a.kind)));
            GetNumber(d, e, "min", a.min, true);
            GetNumber(d, e, "max", a.max, true);
            if (a.min < 0.0 || a.max < a.min) d.Error("affix range must satisfy 0 <= min <= max");
            if (a.kind == AffixKind::CritChance) CheckRange(d, "max", a.max, 0.0, 1.0);
            if (a.kind == AffixKind::LowHpTargetDamagePct) {
                if (GetNumber(d, e, "threshold", a.threshold, true)) {
                    CheckRange(d, "threshold", a.threshold, 0.0, 1.0, true);
                }
            } else if (Get(e, "threshold") != nullptr) {
                d.Error("field 'threshold' only applies to low_hp_target_damage_pct");
            }
            ReadCapabilities(d, e, a.requires_capabilities);
            MergeCapabilities(a.requires_capabilities, AffixImpliedCaps(a.kind));
            affixes.push_back(std::move(a));
        }
    }
    if (const json* list = ListField(file, doc, "unique_affixes")) {
        for (std::size_t i = 0; i < list->size(); ++i) {
            const json& e = (*list)[i];
            Diag d = file.Sub(": unique_affixes[" + std::to_string(i) + "]");
            UniqueAffixDef u;
            if (!ReadId(d, e, u.id)) continue;
            d = file.Sub(": unique affix " + Q(u.id));
            CheckKeys(d, e, {"id", "name", "description", "effect", "value", "threshold", "seconds", "radius",
                             "every", "targets", "requires_capabilities"});
            GetString(d, e, "name", u.name, true);
            GetString(d, e, "description", u.description, false);
            if (!ReadEnum(d, e, "effect", u.kind, ParseUniqueEffect,
                          "low_hp_target_bonus, kill_streak_extend, execute, dragons_breath, chain_lightning, "
                          "bottomless, overkill, last_word, bloodthirst")) {
                continue;
            }
            const bool remake = u.kind != AffixKind::UniqueLowHpTargetBonus && u.kind != AffixKind::UniqueKillStreakExtend;
            if (remake) {
                // The rarity remake's effects: what each reads (the others must be absent).
                const bool wants_value = u.kind == AffixKind::UniqueExecute || u.kind == AffixKind::UniqueChainLightning ||
                                         u.kind == AffixKind::UniqueOverkill || u.kind == AffixKind::UniqueLastWord ||
                                         u.kind == AffixKind::UniqueBloodthirst;
                const bool wants_threshold = u.kind == AffixKind::UniqueExecute;
                const bool wants_radius = u.kind == AffixKind::UniqueDragonsBreath || u.kind == AffixKind::UniqueChainLightning ||
                                          u.kind == AffixKind::UniqueOverkill;
                const bool wants_arcs = u.kind == AffixKind::UniqueChainLightning;
                if (wants_value) {
                    if (GetNumber(d, e, "value", u.value, true)) CheckRange(d, "value", u.value, 0.0, 10.0, true);
                } else if (Get(e, "value") != nullptr) {
                    d.Error("field 'value' does not apply to " + Q(AffixKindName(u.kind)));
                }
                if (wants_threshold) {
                    if (GetNumber(d, e, "threshold", u.threshold, true)) CheckRange(d, "threshold", u.threshold, 0.0, 1.0, true);
                } else if (Get(e, "threshold") != nullptr) {
                    d.Error("field 'threshold' does not apply to " + Q(AffixKindName(u.kind)));
                }
                if (wants_radius) {
                    if (GetNumber(d, e, "radius", u.radius, true)) CheckRange(d, "radius", u.radius, 0.0, 5000.0, true);
                } else if (Get(e, "radius") != nullptr) {
                    d.Error("field 'radius' does not apply to " + Q(AffixKindName(u.kind)));
                }
                if (wants_arcs) {
                    GetIntRange(d, e, "every", u.every, true, 1, 100);
                    GetIntRange(d, e, "targets", u.targets, true, 1, 20);
                } else if (Get(e, "every") != nullptr || Get(e, "targets") != nullptr) {
                    d.Error("fields 'every' and 'targets' only apply to chain_lightning");
                }
                if (Get(e, "seconds") != nullptr) d.Error("field 'seconds' only applies to kill_streak_extend");
            } else if (u.kind == AffixKind::UniqueLowHpTargetBonus) {
                if (GetNumber(d, e, "value", u.value, true)) CheckRange(d, "value", u.value, 0.0, 10.0, true);
                if (GetNumber(d, e, "threshold", u.threshold, true)) {
                    CheckRange(d, "threshold", u.threshold, 0.0, 1.0, true);
                }
                if (Get(e, "seconds") != nullptr) d.Error("field 'seconds' only applies to kill_streak_extend");
            } else {
                if (GetNumber(d, e, "seconds", u.value, true)) CheckRange(d, "seconds", u.value, 0.0, 60.0, true);
                if (Get(e, "value") != nullptr || Get(e, "threshold") != nullptr) {
                    d.Error("kill_streak_extend takes only 'seconds'");
                }
            }
            if (!remake && (Get(e, "radius") != nullptr || Get(e, "every") != nullptr || Get(e, "targets") != nullptr)) {
                d.Error("fields 'radius', 'every' and 'targets' do not apply to " + Q(AffixKindName(u.kind)));
            }
            ReadCapabilities(d, e, u.requires_capabilities);
            MergeCapabilities(u.requires_capabilities, AffixImpliedCaps(u.kind));
            uniques.push_back(std::move(u));
        }
    }
    // Elements (optional: without them no gun has one).
    if (const json* list = Get(doc, "elements")) {
        if (!list->is_array()) {
            file.Error("field 'elements' must be an array");
            return;
        }
        std::set<Element> seen;
        for (std::size_t i = 0; i < list->size(); ++i) {
            const json& e = (*list)[i];
            Diag d = file.Sub(": elements[" + std::to_string(i) + "]");
            ElementDef el;
            if (!ReadEnum(d, e, "element", el.element, ParseElement, "incendiary, shock, cryo, explosive, toxic")) continue;
            d = file.Sub(": element " + Q(ElementName(el.element)));
            if (!seen.insert(el.element).second) d.Error("duplicate element");
            ParseElementNumbers(d, e, el, false);
            // Its evolution (a Legendary gun's): optional; without one it keeps its own numbers.
            if (const json* ev = Get(e, "evolved")) {
                const Diag ed = d.Sub(".evolved");
                if (!ev->is_object()) {
                    ed.Error("must be an object");
                } else {
                    ElementDef evolved;
                    evolved.element = el.element;
                    evolved.weight = el.weight;
                    ParseElementNumbers(ed, *ev, evolved, true);
                    evolved_elements.push_back(std::move(evolved));
                }
            }
            elements.push_back(std::move(el));
        }
    }
}

// ---- characters / routes -------------------------------------------------------------------

void ParseChallenge(const Diag& d, const json& e, Challenge& out) {
    std::string kind;
    GetString(d, e, "unlock_kind", kind, false);
    if (!kind.empty()) {
        if (const auto parsed = ParseChallengeKind(kind)) {
            out.kind = *parsed;
        } else {
            d.Error("unknown unlock_kind " + Q(kind));
        }
    }
    if (GetInt(d, e, "unlock_count", out.count, false) && out.count < 0) d.Error("field 'unlock_count' must be >= 0");
    GetString(d, e, "unlock_character", out.character, false);
    GetString(d, e, "unlock_boss", out.boss, false);
    GetString(d, e, "unlock_text", out.text, false);
    if (out.kind == ChallengeKind::BossBeaten && out.count < 1) out.count = 1;  // a boss is beaten or not
    if (out.kind != ChallengeKind::None && out.count < 1) d.Error("unlock_count must be >= 1 with an unlock_kind");
    if (out.kind == ChallengeKind::RunsCompletedAs && out.character.empty()) {
        d.Error("unlock_kind runs_completed_as needs unlock_character");
    }
    if (out.kind == ChallengeKind::BossBeaten && out.boss.empty()) d.Error("unlock_kind boss_beaten needs unlock_boss");
}

void CheckChallengeTarget(const Diag& d, const Challenge& c, const std::set<std::string>& character_ids) {
    if (c.kind == ChallengeKind::RunsCompletedAs && character_ids.count(c.character) == 0) {
        d.Error("unlock_character " + Q(c.character) + " is not a character");
    }
}

// {"categories": [...], "ids": [...]}; categories are checked here, ids by CrossCheck.
void ParseWeaponFilter(const Diag& d, const json& b, std::string_view key, WeaponFilter& out) {
    const json* f = Get(b, key);
    if (f == nullptr) return;
    if (!f->is_object()) {
        d.Error("field " + Q(key) + " must be an object");
        return;
    }
    const Diag fd = d.Sub(" " + std::string(key));
    CheckKeys(fd, *f, {"categories", "ids"});
    GetStringList(fd, *f, "categories", out.categories, false);
    GetStringList(fd, *f, "ids", out.ids, false);
    for (const std::string& cat : out.categories) {
        if (!ParseWeaponCategory(cat)) fd.Error("unknown weapon category " + Q(cat));
    }
    if (out.Empty()) fd.Error("must list at least one category or id");
}

// A game item id given as an integer or a string ("0x010A"); -1 when it is neither.
std::int64_t ItemIdValue(const json& v) {
    if (v.is_number_integer()) return v.get<std::int64_t>();
    if (!v.is_string()) return -1;
    try {
        std::size_t used = 0;
        const std::string text = v.get<std::string>();
        const std::int64_t id = std::stoll(text, &used, 0);
        return used == text.size() ? id : -1;
    } catch (...) {
        return -1;
    }
}

// A transformation's own moves' kinds (FormMove).
bool KnownFormMove(const std::string& kind) {
    return kind == "lash" || kind == "javelin" || kind == "slam" || kind == "tornado" || kind == "surge" || kind == "eruption" ||
           kind == "arm_dance" || kind == "leap" || kind == "end";
}

// `only`: the one kind allowed (a charm's transformation's "transform" and "uroboros_strike"); `form`: a transformation's
// own move (KnownFormMove); else a build's kinds.
// A build's special kinds; the Character Skills workshop's skills (2026-12-10) from "haymaker" on.
constexpr std::string_view kSpecialKinds[] = {"dash", "dual_smg", "backup", "burst", "element_pick", "flip", "perfect_dodge",
                                              "arm_sweep", "charge", "haymaker", "scout_mark", "sweep_flip", "cobra_chain",
                                              "max_straight", "demolition", "field_surgery", "disco_spin", "lucky_break",
                                              "assassin_mark", "umbrella_strike", "overcharge", "g_surge", "gas_grenade", "smg_spin", "smg_slide",
                                              "smg_stream"};
bool KnownSpecial(const std::string& kind) {
    return std::find(std::begin(kSpecialKinds), std::end(kSpecialKinds), kind) != std::end(kSpecialKinds);
}

// A skill's charge (SkillCharge): its kind's own numbers are required, the others refused.
void ParseCharge(const Diag& d, const json& c, SkillCharge& out) {
    CheckKeys(d, c, {"kind", "kills", "stock", "seconds_per_kill", "window_seconds", "hurt_share", "style", "seconds", "cost", "from"});
    GetString(d, c, "kind", out.kind, true);
    const std::string& k = out.kind;
    if (k != "time" && k != "long" && k != "kills" && k != "style" && k != "stock" && k != "streak" && k != "hurt" && k != "charges" &&
        k != "shared") {
        d.Error("unknown charge kind " + Q(k) + " (time, long, kills, style, stock, streak, hurt, charges, shared)");
        return;
    }
    // Twin Fury's (2026-12-14): "charges" come back on a clock, `seconds` each; "shared" spends the button `from`'s; a counted
    // kind's use takes `cost` of them (at most its stock: the loader's build check).
    if (GetNumber(d, c, "seconds", out.seconds, k == "charges")) {
        if (k != "charges") d.Error("field 'seconds' belongs to the charges charge");
        CheckRange(d, "seconds", out.seconds, 1.0, 600.0);
    }
    if (GetIntRange(d, c, "from", out.from, k == "shared", 0, kSpecialSlots - 1) && k != "shared") {
        d.Error("field 'from' belongs to the shared charge");
    }
    if (GetIntRange(d, c, "cost", out.cost, false, 1, 9) && (k == "time" || k == "long" || k == "hurt")) {
        d.Error("field 'cost' belongs to a charge with charges (kills, style, stock, streak, charges, shared)");
    }
    const bool counted = k == "kills" || k == "style" || k == "stock" || k == "streak";
    std::int64_t kills = 0;
    if (GetInt(d, c, "kills", kills, counted)) {
        if (!counted) d.Error("field 'kills' belongs to the kills, style, stock and streak charges");
        CheckRange(d, "kills", static_cast<double>(kills), 1, 200);
        out.kills = static_cast<int>(kills);
    }
    std::int64_t stock = 0;
    if (GetInt(d, c, "stock", stock, k == "stock" || k == "charges")) {
        if (k != "stock" && k != "charges") d.Error("field 'stock' belongs to the stock and charges charges");
        CheckRange(d, "stock", static_cast<double>(stock), 1, 9);
        out.stock = static_cast<int>(stock);
    }
    if (GetNumber(d, c, "seconds_per_kill", out.seconds_per_kill, k == "long")) {
        if (k != "long") d.Error("field 'seconds_per_kill' belongs to the long charge");
        CheckRange(d, "seconds_per_kill", out.seconds_per_kill, 0.0, 60.0);
    }
    if (GetNumber(d, c, "window_seconds", out.window_seconds, k == "streak")) {
        if (k != "streak") d.Error("field 'window_seconds' belongs to the streak charge");
        CheckRange(d, "window_seconds", out.window_seconds, 0.5, 30.0);
    }
    if (GetNumber(d, c, "hurt_share", out.hurt_share, k == "hurt")) {
        if (k != "hurt") d.Error("field 'hurt_share' belongs to the hurt charge");
        CheckRange(d, "hurt_share", out.hurt_share, 0.05, 5.0);
    }
    if (GetString(d, c, "style", out.style, k == "style")) {
        if (k != "style") d.Error("field 'style' belongs to the style charge");
        else if (out.style != "melee" && out.style != "headshot") d.Error("style " + Q(out.style) + " (melee, headshot)");
    }
}

void ParseSpecial(const Diag& d, const json& sp, SkinSpecial& out, std::string_view only = {}, bool form = false) {
    CheckKeys(d, sp, {"kind", "name", "icon", "cooldown_seconds", "every_arenas", "power", "duration_seconds", "slot", "text", "needs_chain", "charge"});
    GetString(d, sp, "kind", out.kind, true);
    if (form) {
        if (!KnownFormMove(out.kind)) {
            d.Error("unknown move kind " + Q(out.kind) + " (lash, javelin, slam, tornado, surge, eruption, arm_dance, leap, end)");
        }
        GetIntRange(d, sp, "needs_chain", out.needs_chain, false, 0, 10);
        if (out.needs_chain > 0 && out.kind == "end") d.Error("an end move needs no chain");
    } else if (Get(sp, "needs_chain") != nullptr) {
        d.Error("field 'needs_chain' belongs to a transformation's moves");
    } else if (Get(sp, "slot") != nullptr) {
        d.Error("field 'slot' belongs to a transformation's moves");
    } else if (!only.empty()) {
        if (out.kind != only) d.Error("special kind " + Q(out.kind) + " must be " + Q(std::string(only)) + " here");
    } else if (!out.kind.empty() && !KnownSpecial(out.kind)) {
        std::string kinds;
        for (std::string_view k : kSpecialKinds) kinds += (kinds.empty() ? "" : ", ") + std::string(k);
        d.Error("unknown special kind " + Q(out.kind) + " (" + kinds + ")");
    }
    if (const json* c = Get(sp, "charge")) {
        if (!c->is_object()) d.Error("field 'charge' must be an object");
        else if (form || !only.empty()) d.Error("field 'charge' belongs to a build's specials");
        else ParseCharge(d.Sub(" charge"), *c, out.charge);
    }
    GetString(d, sp, "name", out.name, true);
    if (GetString(d, sp, "icon", out.icon, false) && !IsValidId(out.icon)) d.Error("special icon " + Q(out.icon) + " is not a valid name");
    if (GetNumber(d, sp, "cooldown_seconds", out.cooldown_seconds, false)) CheckRange(d, "cooldown_seconds", out.cooldown_seconds, 0.0, 600.0);
    std::int64_t every = 0;
    if (GetInt(d, sp, "every_arenas", every, false)) {
        CheckRange(d, "every_arenas", static_cast<double>(every), 0, 10);
        out.every_arenas = static_cast<int>(every);
    }
    if (GetNumber(d, sp, "power", out.power, false)) CheckRange(d, "power", out.power, 0.0, 100000.0);
    if (GetNumber(d, sp, "duration_seconds", out.duration_seconds, false)) CheckRange(d, "duration_seconds", out.duration_seconds, 0.0, 60.0);
    // One line on the SKINS screen's moves list.
    if (GetString(d, sp, "text", out.text, false) && out.text.size() > 80) d.Error("special text is longer than 80 characters");
}

// The run stats a build or a charm can raise.
bool KnownRunStat(const std::string& stat) {
    return stat == "damage" || stat == "defense" || stat == "max_health" || stat == "crit" || stat == "move_speed" || stat == "heal" ||
           stat == "supplies";
}
constexpr const char* kRunStatNames = "damage, defense, max_health, crit, move_speed, heal, supplies";

void ParseTransform(const Diag& d, const json& t, CharmTransform& out) {
    CheckKeys(d, t, {"skin", "stacks", "slot", "special", "cinematic_seconds", "attack", "moves", "spends_stacks", "kill_seconds",
                     "longest_seconds", "damage_grows", "big_damage"});
    if (GetString(d, t, "skin", out.skin, true) && !IsValidId(out.skin)) d.Error("transform skin " + Q(out.skin) + " is not a valid id");
    GetIntRange(d, t, "stacks", out.stacks, false, 1, 100);
    GetIntRange(d, t, "slot", out.slot, false, 0, kSpecialSlots - 1);
    GetBool(d, t, "spends_stacks", out.spends_stacks, false);
    if (GetNumber(d, t, "cinematic_seconds", out.cinematic_seconds, false)) CheckRange(d, "cinematic_seconds", out.cinematic_seconds, 0.0, 6.0);
    // Kills feed it, its hits grow (the Uroboros Wesker Oomph workshop, 2026-12-10).
    if (GetNumber(d, t, "kill_seconds", out.kill_seconds, false)) CheckRange(d, "kill_seconds", out.kill_seconds, 0.0, 10.0);
    if (GetNumber(d, t, "longest_seconds", out.longest_seconds, false)) CheckRange(d, "longest_seconds", out.longest_seconds, 0.0, 120.0);
    GetBool(d, t, "damage_grows", out.damage_grows, false);
    if (GetNumber(d, t, "big_damage", out.big_damage, false)) CheckRange(d, "big_damage", out.big_damage, 0.0, 5.0);
    if (const json* sp = Get(t, "special"); sp != nullptr && sp->is_object()) {
        ParseSpecial(d.Sub(" special"), *sp, out.special, "transform");
        if (out.special.duration_seconds <= 0.0) d.Error("a transformation needs duration_seconds");
        if (out.cinematic_seconds >= out.special.duration_seconds && out.special.duration_seconds > 0.0) {
            d.Error("cinematic_seconds must be shorter than the transformation");
        }
        if (out.longest_seconds > 0.0 && out.longest_seconds < out.special.duration_seconds) {
            d.Error("longest_seconds must be at least the transformation's own duration_seconds");
        }
    } else {
        d.Error("transform needs a 'special' object");
    }
    if (const json* at = Get(t, "attack")) {
        if (at->is_object()) {
            ParseSpecial(d.Sub(" attack"), *at, out.attack, "uroboros_strike");
        } else {
            d.Error("field 'attack' must be an object");
        }
    }
    // Its own moves (FormMove, 2026-11-30): each on a button of its own, 0..kFormSlots-1.
    if (const json* moves = Get(t, "moves")) {
        if (!moves->is_array()) {
            d.Error("field 'moves' must be an array");
        } else {
            for (std::size_t i = 0; i < moves->size(); ++i) {
                const json& m = (*moves)[i];
                const Diag md = d.Sub(" moves[" + std::to_string(i) + "]");
                if (!m.is_object()) {
                    md.Error("a move must be an object");
                    continue;
                }
                FormMove fm;
                GetIntRange(md, m, "slot", fm.slot, true, 0, kFormSlots - 1);
                ParseSpecial(md, m, fm.move, {}, true);
                if (fm.move.kind == "end" && fm.move.duration_seconds <= 0.0) md.Error("an end move needs duration_seconds (the end's own length)");
                if (out.MoveOn(fm.slot) != nullptr) md.Error("two moves on button " + std::to_string(fm.slot));
                out.moves.push_back(std::move(fm));
            }
            if (!out.moves.empty() && out.attack.Any()) d.Error("a transformation has 'moves' or an 'attack', not both");
        }
    }
}

void ParseCharm(const Diag& d, const json& c, CharmDef& out) {
    CheckKeys(d, c, {"id", "name", "description", "game_item", "picture", "chest_weapon_every", "chest_weapon_rarity",
                     "kill_stack_stats", "kill_stack_max", "stacks_end_on_hit", "breaks_grabs", "special", "transform",
                     "craft_every_kills", "craft_items", "craft_amount"});
    if (GetString(d, c, "id", out.id, true) && !IsValidId(out.id)) d.Error("charm id " + Q(out.id) + " is not a valid id");
    GetString(d, c, "name", out.name, true);
    GetString(d, c, "description", out.description, false);
    if (const json* gi = Get(c, "game_item")) {
        out.game_item = ItemIdValue(*gi);
        // A treasure (category 4): no run hands one out, so carrying it is the charm.
        if (out.game_item < 0x0400 || out.game_item > 0x04FF) d.Error("charm game_item must be a treasure, 0x0400..0x04FF");
    } else {
        d.Error("charm needs a game_item");
    }
    if (GetString(d, c, "picture", out.picture, false) && (out.picture.find("..") != std::string::npos || out.picture.find('/') == 0)) {
        d.Error("charm picture " + Q(out.picture) + " must be a file name");
    }
    GetIntRange(d, c, "chest_weapon_every", out.chest_weapon_every, false, 1, 20);
    if (GetString(d, c, "chest_weapon_rarity", out.chest_weapon_rarity, false) && !ParseRarity(out.chest_weapon_rarity)) {
        d.Error("charm chest_weapon_rarity " + Q(out.chest_weapon_rarity) + " is not a rarity");
    }
    if (const json* ks = Get(c, "kill_stack_stats")) {
        if (!ks->is_object()) {
            d.Error("field 'kill_stack_stats' must be an object");
        } else {
            for (const auto& [stat, v] : ks->items()) {
                if (!KnownRunStat(stat) || stat == "max_health" || stat == "heal" || stat == "supplies") {
                    d.Error(std::string("kill_stack_stats: stat ") + Q(stat) + " is not damage, defense, crit or move_speed");
                } else if (!v.is_number()) {
                    d.Error("kill_stack_stats " + Q(stat) + " must be a number");
                } else {
                    CheckRange(d, "kill_stack_stats " + stat, v.get<double>(), 0.0, 0.5, true);
                    out.kill_stack_stats[stat] = v.get<double>();
                }
            }
        }
    }
    GetIntRange(d, c, "kill_stack_max", out.kill_stack_max, false, 1, 100);
    if (!out.kill_stack_stats.empty() && out.kill_stack_max <= 0) d.Error("kill_stack_stats need a kill_stack_max");
    GetBool(d, c, "stacks_end_on_hit", out.stacks_end_on_hit, false);
    GetBool(d, c, "breaks_grabs", out.breaks_grabs, false);
    GetIntRange(d, c, "craft_every_kills", out.craft_every_kills, false, 1, 100);
    GetIntRange(d, c, "craft_amount", out.craft_amount, false, 1, 20);
    if (const json* ci = Get(c, "craft_items")) {
        if (!ci->is_array() || ci->empty()) {
            d.Error("field 'craft_items' must be a list of game items");
        } else {
            for (const json& item : *ci) {
                const std::int64_t id = ItemIdValue(item);
                if (id <= 0 || id > 0xFFFF) d.Error("craft_items: " + item.dump() + " is not a game item");
                else out.craft_items.push_back(id);
            }
        }
    }
    if ((out.craft_every_kills > 0) != !out.craft_items.empty()) d.Error("craft_every_kills and craft_items go together");
    if (const json* sp = Get(c, "special")) {
        if (sp->is_object()) {
            ParseSpecial(d.Sub(" special"), *sp, out.special);
        } else {
            d.Error("field 'special' must be an object");
        }
    }
    if (const json* t = Get(c, "transform")) {
        if (t->is_object()) {
            ParseTransform(d.Sub(" transform"), *t, out.transform);
            if (out.kill_stack_max <= 0) d.Error("a charm's transform needs its kill stacks (kill_stack_max)");
            if (out.transform.stacks > out.kill_stack_max) d.Error("transform stacks above the charm's kill_stack_max");
        } else {
            d.Error("field 'transform' must be an object");
        }
    }
}

void ParseBuild(const Diag& d, const json& b, SkinBuild& out) {
    CheckKeys(d, b, {"grenade_damage", "grenade_blast_m", "grenade_blast_fraction", "cluster_bomblets", "cluster_damage_fraction",
                     "cluster_radius_m", "incendiary_burns", "flash_masked", "flash_extra_seconds", "empty_ammo_regen", "charms",
                     "kill_refill", "headshot_refund", "gun_elements_categories",
                     "name", "icon", "summary", "offered_weapons", "usable_weapons", "category_damage", "supplies_mult",
                     "free_shop_rerolls", "rarity_shift", "uncapped_upgrades", "starting_weapon",
                     "starting_weapon_rarity", "starting_weapon_level", "starting_items", "starting_supplies", "max_health_mult", "stack_max", "ammo_stack_mult", "extra_weapons",
                     "melee_damage", "melee_kill_stats", "melee_kill_caps", "melee_kill_gains_by_length", "heal_mult", "heal_buff_fraction", "heal_invulnerable_seconds",
                     "dodge_seconds", "supply_take_mult", "supply_rounds_mult",
                     "heal_damage_bonus", "heal_damage_seconds", "drops_as", "chest_keys_exempt", "extra_chests", "special",
                     "special_2", "special_3", "special_4", "stack_mult", "never_offered", "drops_as_held_ammo", "pickup_as", "break_grabs",
                     "shop_weapon", "shop_weapon_price", "gun_elements", "arena_element", "refine_every_shop",
                     "fifth_survivor", "elite_training", "funded_ammo",
                     "refine_price_mult", "fuel_regen_mult", "pistol_in_hand", "more_starting_weapons", "infinite_ammo",
                     "only_build_weapons", "items_as", "mine_damage", "mine_blast_m", "mine_blast_fraction", "kill_item", "kill_item_every",
                     "kill_item_amount", "explosion_damage_mult", "melee_execute_below", "melee_kill_heal", "clear_items",
                     "kill_supplies", "shop_price_mult", "chain_items", "overcharge", "bow_arrows", "regen", "knockback",
                     "special_refund_per_kill", "special_burns", "special_sure_crits", "bow_laser"});
    GetString(d, b, "shop_weapon", out.shop_weapon, false);
    if (GetStringList(d, b, "gun_elements", out.gun_elements, false)) {
        for (const std::string& e : out.gun_elements) {
            if (!ParseElement(e)) d.Error("unknown element " + Q(e) + " in gun_elements");
        }
    }
    GetBool(d, b, "arena_element", out.arena_element, false);
    GetBool(d, b, "refine_every_shop", out.refine_every_shop, false);
    GetBool(d, b, "fifth_survivor", out.fifth_survivor, false);
    GetBool(d, b, "funded_ammo", out.funded_ammo, false);
    GetBool(d, b, "elite_training", out.elite_training, false);
    GetBool(d, b, "pistol_in_hand", out.pistol_in_hand, false);
    GetBool(d, b, "only_build_weapons", out.only_build_weapons, false);
    if (GetNumber(d, b, "refine_price_mult", out.refine_price_mult, false)) {
        CheckRange(d, "refine_price_mult", out.refine_price_mult, 0.0, 5.0);
    }
    if (GetNumber(d, b, "fuel_regen_mult", out.fuel_regen_mult, false)) CheckRange(d, "fuel_regen_mult", out.fuel_regen_mult, 0.1, 10.0);
    if (GetInt(d, b, "shop_weapon_price", out.shop_weapon_price, false)) {
        CheckRange(d, "shop_weapon_price", static_cast<double>(out.shop_weapon_price), 0, 1000000);
    }
    GetString(d, b, "name", out.name, false);
    if (GetString(d, b, "icon", out.icon, false) && !IsValidId(out.icon)) d.Error("icon " + Q(out.icon) + " is not a valid name");
    if (GetNumber(d, b, "ammo_stack_mult", out.ammo_stack_mult, false)) CheckRange(d, "ammo_stack_mult", out.ammo_stack_mult, 1.0, 20.0);
    GetStringList(d, b, "extra_weapons", out.extra_weapons, false);
    GetStringList(d, b, "more_starting_weapons", out.more_starting_weapons, false);
    if (GetNumber(d, b, "melee_damage", out.melee_damage, false)) CheckRange(d, "melee_damage", out.melee_damage, -0.9, 20.0);
    // The run stats a melee kill can raise, and their caps.
    const auto knownStat = KnownRunStat;
    constexpr const char* kStatNames = kRunStatNames;
    if (const json* ms = Get(b, "melee_kill_stats")) {
        if (!ms->is_object()) {
            d.Error("field 'melee_kill_stats' must be an object");
        } else {
            for (const auto& [stat, v] : ms->items()) {
                if (!knownStat(stat)) {
                    d.Error("melee_kill_stats: unknown stat " + Q(stat) + " (" + kStatNames + ")");
                    continue;
                }
                if (!v.is_number()) {
                    d.Error("melee_kill_stats " + Q(stat) + " must be a number");
                    continue;
                }
                CheckRange(d, "melee_kill_stats " + stat, v.get<double>(), 0.0, 1.0, true);
                out.melee_kill_stats[stat] = v.get<double>();
            }
        }
    }
    if (const json* mc = Get(b, "melee_kill_caps")) {
        if (!mc->is_object()) {
            d.Error("field 'melee_kill_caps' must be an object");
        } else {
            for (const auto& [stat, v] : mc->items()) {
                if (!knownStat(stat)) {
                    d.Error("melee_kill_caps: unknown stat " + Q(stat) + " (" + kStatNames + ")");
                } else if (!v.is_number()) {
                    d.Error("melee_kill_caps " + Q(stat) + " must be a number");
                } else {
                    CheckRange(d, "melee_kill_caps " + stat, v.get<double>(), 0.0, 5.0, true);
                    out.melee_kill_caps[stat] = v.get<double>();
                }
            }
        }
    }
    // A run length's pace: the gains that bring each stat to its cap (so every stat it names needs one).
    if (const json* pace = Get(b, "melee_kill_gains_by_length")) {
        if (!pace->is_object()) {
            d.Error("field 'melee_kill_gains_by_length' must be an object of run length ids");
        } else {
            for (const auto& [length, gains] : pace->items()) {
                const std::string where = "melee_kill_gains_by_length." + length;
                if (!gains.is_object()) {
                    d.Error(where + " must be an object of stats");
                    continue;
                }
                StringMap<int>& mine = out.melee_kill_gains_by_length[length];
                for (const auto& [stat, v] : gains.items()) {
                    if (!knownStat(stat)) {
                        d.Error(where + ": unknown stat " + Q(stat) + " (" + kStatNames + ")");
                    } else if (!v.is_number_integer()) {
                        d.Error(where + " " + Q(stat) + " must be a whole number");
                    } else if (out.melee_kill_caps.find(stat) == out.melee_kill_caps.end()) {
                        d.Error(where + " " + Q(stat) + " needs a cap in melee_kill_caps");
                    } else {
                        CheckRange(d, where + " " + stat, static_cast<double>(v.get<std::int64_t>()), 1.0, 1000.0);
                        mine[stat] = static_cast<int>(v.get<std::int64_t>());
                    }
                }
            }
        }
    }
    if (GetNumber(d, b, "heal_mult", out.heal_mult, false)) CheckRange(d, "heal_mult", out.heal_mult, 0.1, 10.0);
    if (GetNumber(d, b, "supply_take_mult", out.supply_take_mult, false)) {
        CheckRange(d, "supply_take_mult", out.supply_take_mult, 0.1, 10.0);
    }
    if (GetNumber(d, b, "supply_rounds_mult", out.supply_rounds_mult, false)) {
        CheckRange(d, "supply_rounds_mult", out.supply_rounds_mult, 0.1, 10.0);
    }
    if (GetNumber(d, b, "heal_buff_fraction", out.heal_buff_fraction, false)) CheckRange(d, "heal_buff_fraction", out.heal_buff_fraction, 0.0, 1.0);
    if (GetNumber(d, b, "heal_invulnerable_seconds", out.heal_invulnerable_seconds, false)) {
        CheckRange(d, "heal_invulnerable_seconds", out.heal_invulnerable_seconds, 0.0, 60.0);
    }
    if (GetNumber(d, b, "dodge_seconds", out.dodge_seconds, false)) CheckRange(d, "dodge_seconds", out.dodge_seconds, 0.0, 60.0);
    if (GetNumber(d, b, "heal_damage_bonus", out.heal_damage_bonus, false)) CheckRange(d, "heal_damage_bonus", out.heal_damage_bonus, 0.0, 5.0);
    if (GetNumber(d, b, "heal_damage_seconds", out.heal_damage_seconds, false)) {
        CheckRange(d, "heal_damage_seconds", out.heal_damage_seconds, 0.0, 120.0);
    }
    if (const json* da = Get(b, "drops_as")) {
        out.drops_as = ItemIdValue(*da);
        if (out.drops_as < 0 || out.drops_as > 0xFFFF) d.Error("drops_as is not a game item id");
    }
    GetBool(d, b, "chest_keys_exempt", out.chest_keys_exempt, false);
    GetIntRange(d, b, "extra_chests", out.extra_chests, false, 0, 6);
    GetBool(d, b, "drops_as_held_ammo", out.drops_as_held_ammo, false);
    GetBool(d, b, "break_grabs", out.break_grabs, false);
    if (out.drops_as_held_ammo && out.drops_as >= 0) d.Error("drops_as and drops_as_held_ammo exclude each other");
    // Objects keyed by game item id (hex strings allowed).
    const auto itemKey = [](const std::string& key) {
        try {
            std::size_t used = 0;
            const std::int64_t item = std::stoll(key, &used, 0);
            return used == key.size() && item >= 0 && item <= 0xFFFF ? item : std::int64_t{-1};
        } catch (...) {
            return std::int64_t{-1};
        }
    };
    if (const json* sm = Get(b, "stack_mult")) {
        if (!sm->is_object()) {
            d.Error("field 'stack_mult' must be an object");
        } else {
            for (const auto& [key, v] : sm->items()) {
                const std::int64_t item = itemKey(key);
                if (item < 0) {
                    d.Error("stack_mult key " + Q(key) + " is not a game item id");
                } else if (!v.is_number() || v.get<double>() < 1.0 || v.get<double>() > 10.0) {
                    d.Error("stack_mult " + Q(key) + " must be a number in [1, 10]");
                } else {
                    out.stack_mult.emplace_back(item, v.get<double>());
                }
            }
        }
    }
    if (const json* pa = Get(b, "pickup_as")) {
        if (!pa->is_object()) {
            d.Error("field 'pickup_as' must be an object");
        } else {
            for (const auto& [key, v] : pa->items()) {
                const std::int64_t from = itemKey(key);
                const std::int64_t to = ItemIdValue(v);
                if (from < 0) {
                    d.Error("pickup_as key " + Q(key) + " is not a game item id");
                } else if (to < 0 || to > 0xFFFF || to == from) {
                    d.Error("pickup_as " + Q(key) + " must name another game item id");
                } else {
                    out.pickup_as.emplace_back(from, to);
                }
            }
        }
    }
    if (const json* ia = Get(b, "items_as")) {
        if (!ia->is_object()) {
            d.Error("field 'items_as' must be an object");
        } else {
            for (const auto& [key, v] : ia->items()) {
                const std::int64_t from = itemKey(key);
                const std::int64_t to = ItemIdValue(v);
                if (from < 0) {
                    d.Error("items_as key " + Q(key) + " is not a game item id");
                } else if (to < 0 || to > 0xFFFF || to == from) {
                    d.Error("items_as " + Q(key) + " must name another game item id");
                } else {
                    out.items_as.emplace_back(from, to);
                }
            }
        }
    }
    if (GetNumber(d, b, "mine_damage", out.mine_damage, false)) CheckRange(d, "mine_damage", out.mine_damage, 0.0, 10.0);
    if (GetNumber(d, b, "mine_blast_m", out.mine_blast_m, false)) CheckRange(d, "mine_blast_m", out.mine_blast_m, 0.0, 10.0);
    if (GetNumber(d, b, "mine_blast_fraction", out.mine_blast_fraction, false)) {
        CheckRange(d, "mine_blast_fraction", out.mine_blast_fraction, 0.0, 1.0);
    }
    if (const json* ki = Get(b, "kill_item")) {
        out.kill_item = ItemIdValue(*ki);
        if (out.kill_item < 0 || out.kill_item > 0xFFFF) d.Error("kill_item is not a game item id");
    }
    std::int64_t every = 0;
    if (GetInt(d, b, "kill_item_every", every, false)) {
        CheckRange(d, "kill_item_every", static_cast<double>(every), 1, 100);
        out.kill_item_every = static_cast<int>(every);
    }
    std::int64_t amount = 1;
    if (GetInt(d, b, "kill_item_amount", amount, false)) {
        CheckRange(d, "kill_item_amount", static_cast<double>(amount), 1, 20);
        out.kill_item_amount = static_cast<int>(amount);
    }
    if ((out.kill_item >= 0) != (out.kill_item_every > 0)) d.Error("kill_item and kill_item_every go together");
    if (GetNumber(d, b, "explosion_damage_mult", out.explosion_damage_mult, false)) {
        CheckRange(d, "explosion_damage_mult", out.explosion_damage_mult, 0.0, 1.0);
    }
    if (GetNumber(d, b, "grenade_damage", out.grenade_damage, false)) CheckRange(d, "grenade_damage", out.grenade_damage, 0.0, 10.0);
    if (GetNumber(d, b, "grenade_blast_m", out.grenade_blast_m, false)) CheckRange(d, "grenade_blast_m", out.grenade_blast_m, 0.0, 10.0);
    if (GetNumber(d, b, "grenade_blast_fraction", out.grenade_blast_fraction, false)) {
        CheckRange(d, "grenade_blast_fraction", out.grenade_blast_fraction, 0.0, 1.0);
    }
    GetIntRange(d, b, "cluster_bomblets", out.cluster_bomblets, false, 0, 8);
    if (GetNumber(d, b, "cluster_damage_fraction", out.cluster_damage_fraction, false)) {
        CheckRange(d, "cluster_damage_fraction", out.cluster_damage_fraction, 0.0, 2.0);
    }
    if (GetNumber(d, b, "cluster_radius_m", out.cluster_radius_m, false)) CheckRange(d, "cluster_radius_m", out.cluster_radius_m, 0.0, 10.0);
    if (out.cluster_bomblets > 0 && (out.cluster_damage_fraction <= 0.0 || out.cluster_radius_m <= 0.0)) {
        d.Error("cluster_bomblets need cluster_damage_fraction and cluster_radius_m");
    }
    GetBool(d, b, "incendiary_burns", out.incendiary_burns, false);
    GetBool(d, b, "flash_masked", out.flash_masked, false);
    if (GetNumber(d, b, "flash_extra_seconds", out.flash_extra_seconds, false)) {
        CheckRange(d, "flash_extra_seconds", out.flash_extra_seconds, 0.0, 30.0);
    }
    if (const json* kr = Get(b, "kill_refill")) {
        if (kr->is_object()) CheckKeys(d, *kr, {"chance", "fraction", "categories"});
        if (!kr->is_object() || !GetNumber(d, *kr, "chance", out.kill_refill_chance, true) ||
            !GetNumber(d, *kr, "fraction", out.kill_refill_fraction, true)) {
            d.Error("field 'kill_refill' must be {chance, fraction}");
        } else {
            CheckRange(d, "kill_refill chance", out.kill_refill_chance, 0.0, 1.0);
            CheckRange(d, "kill_refill fraction", out.kill_refill_fraction, 0.05, 1.0);
            // Only for kills with these guns (Claire's Shotgun Rush, 2026-11-30).
            if (GetStringList(d, *kr, "categories", out.kill_refill_categories, false)) {
                for (const std::string& c : out.kill_refill_categories) {
                    if (!ParseWeaponCategory(c)) d.Error("kill_refill categories: unknown weapon category " + Q(c));
                }
            }
        }
    }
    if (const json* hr = Get(b, "headshot_refund")) {
        if (!hr->is_object()) {
            d.Error("field 'headshot_refund' must be an object of weapon categories");
        } else {
            for (const auto& [category, v] : hr->items()) {
                if (!ParseWeaponCategory(category)) d.Error("headshot_refund: unknown weapon category " + Q(category));
                else if (!v.is_number() || v.get<double>() <= 0.0 || v.get<double>() > 1.0) d.Error("headshot_refund " + Q(category) + " must be a chance above 0, up to 1");
                else out.headshot_refund[category] = v.get<double>();
            }
        }
    }
    if (GetStringList(d, b, "gun_elements_categories", out.gun_elements_categories, false)) {
        for (const std::string& c : out.gun_elements_categories) {
            if (!ParseWeaponCategory(c)) d.Error("gun_elements_categories: unknown weapon category " + Q(c));
        }
        if (out.gun_elements.empty()) d.Error("gun_elements_categories needs gun_elements");
    }
    if (const json* er = Get(b, "empty_ammo_regen")) {
        if (!er->is_object()) {
            d.Error("field 'empty_ammo_regen' must be an object of weapon categories");
        } else {
            for (const auto& [category, v] : er->items()) {
                if (!ParseWeaponCategory(category)) {
                    d.Error("empty_ammo_regen: unknown weapon category " + Q(category));
                } else if (!v.is_array() || v.size() != 2 || !v[0].is_number() || !v[1].is_number_integer()) {
                    d.Error("empty_ammo_regen " + Q(category) + " must be [seconds, rounds]");
                } else {
                    AmmoRegen r;
                    r.seconds = v[0].get<double>();
                    r.rounds = static_cast<int>(v[1].get<std::int64_t>());
                    CheckRange(d, "empty_ammo_regen " + category + " seconds", r.seconds, 1.0, 120.0);
                    CheckRange(d, "empty_ammo_regen " + category + " rounds", static_cast<double>(r.rounds), 1.0, 100.0);
                    out.empty_ammo_regen[category] = r;
                }
            }
        }
    }
    if (const json* charms = Get(b, "charms")) {
        if (!charms->is_array()) {
            d.Error("field 'charms' must be an array");
        } else {
            for (std::size_t i = 0; i < charms->size(); ++i) {
                const Diag cd = d.Sub(" charm[" + std::to_string(i) + "]");
                if (!(*charms)[i].is_object()) {
                    cd.Error("must be an object");
                    continue;
                }
                CharmDef charm;
                ParseCharm(cd, (*charms)[i], charm);
                out.charms.push_back(std::move(charm));
            }
        }
    }
    ParseWeaponFilter(d, b, "never_offered", out.never_offered);
    ParseWeaponFilter(d, b, "infinite_ammo", out.infinite_ammo);
    if (const json* sp = Get(b, "special")) {
        if (sp->is_object()) {
            ParseSpecial(d.Sub(" special"), *sp, out.special);
        } else {
            d.Error("field 'special' must be an object");
        }
    }
    if (const json* sp = Get(b, "special_2")) {
        if (sp->is_object()) {
            ParseSpecial(d.Sub(" special_2"), *sp, out.special_2);
        } else {
            d.Error("field 'special_2' must be an object");
        }
    }
    // A third and a fourth on their own buttons (LB+L3, LB+A: Battle Suit Jill's Twin Fury moves, 2026-12-14).
    for (const auto& [key, field] : {std::pair<const char*, SkinSpecial*>{"special_3", &out.special_3}, {"special_4", &out.special_4}}) {
        if (const json* sp = Get(b, key)) {
            if (sp->is_object()) {
                ParseSpecial(d.Sub(std::string(" ") + key), *sp, *field);
            } else {
                d.Error(std::string("field '") + key + "' must be an object");
            }
        }
    }
    if (const json* sm = Get(b, "stack_max")) {
        if (!sm->is_object()) {
            d.Error("field 'stack_max' must be an object");
        } else {
            for (const auto& [key, v] : sm->items()) {
                std::int64_t item = -1;
                try {
                    std::size_t used = 0;
                    item = std::stoll(key, &used, 0);
                    if (used != key.size()) item = -1;
                } catch (...) {
                    item = -1;
                }
                if (item < 0 || item > 0xFFFF) {
                    d.Error("stack_max key " + Q(key) + " is not a game item id");
                    continue;
                }
                if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 999) {
                    d.Error("stack_max " + Q(key) + " must be an integer in [1, 999]");
                    continue;
                }
                out.stack_max.emplace_back(item, static_cast<int>(v.get<std::int64_t>()));
            }
        }
    }
    GetString(d, b, "summary", out.summary, false);
    ParseWeaponFilter(d, b, "offered_weapons", out.offered_weapons);
    ParseWeaponFilter(d, b, "usable_weapons", out.usable_weapons);
    ParseWeaponFilter(d, b, "uncapped_upgrades", out.uncapped_upgrades);
    if (const json* cd = Get(b, "category_damage")) {
        if (!cd->is_object()) {
            d.Error("field 'category_damage' must be an object");
        } else {
            for (const auto& [cat, v] : cd->items()) {
                if (!ParseWeaponCategory(cat)) d.Error("category_damage: unknown weapon category " + Q(cat));
                if (!v.is_number()) {
                    d.Error("category_damage " + Q(cat) + " must be a number");
                    continue;
                }
                CheckRange(d, "category_damage " + cat, v.get<double>(), -0.9, 5.0);
                out.category_damage[cat] = v.get<double>();
            }
        }
    }
    if (GetNumber(d, b, "supplies_mult", out.supplies_mult, false)) CheckRange(d, "supplies_mult", out.supplies_mult, 0.0, 10.0, true);
    std::int64_t rerolls = 0;
    if (GetInt(d, b, "free_shop_rerolls", rerolls, false)) {
        CheckRange(d, "free_shop_rerolls", static_cast<double>(rerolls), 0, 10);
        out.free_shop_rerolls = static_cast<int>(rerolls);
    }
    if (GetNumber(d, b, "rarity_shift", out.rarity_shift, false)) CheckRange(d, "rarity_shift", out.rarity_shift, -4.0, 4.0);
    GetString(d, b, "starting_weapon", out.starting_weapon, false);
    if (GetString(d, b, "starting_weapon_rarity", out.starting_weapon_rarity, false) &&
        !ParseRarity(out.starting_weapon_rarity)) {
        d.Error("unknown starting_weapon_rarity " + Q(out.starting_weapon_rarity));
    }
    if (!out.starting_weapon_rarity.empty() && out.starting_weapon.empty()) {
        d.Error("starting_weapon_rarity without a starting_weapon");
    }
    if (GetIntRange(d, b, "starting_weapon_level", out.starting_weapon_level, false, 1, 99) && out.starting_weapon.empty()) {
        d.Error("starting_weapon_level without a starting_weapon");
    }
    if (GetInt(d, b, "starting_supplies", out.starting_supplies, false)) {
        CheckRange(d, "starting_supplies", static_cast<double>(out.starting_supplies), 0, 100000);
    }
    if (const json* si = Get(b, "starting_items")) {
        if (!si->is_object()) {
            d.Error("field 'starting_items' must be an object of game item: count");
        } else {
            for (const auto& [key, v] : si->items()) {
                std::int64_t item = -1;
                try {
                    std::size_t used = 0;
                    item = std::stoll(key, &used, 0);
                    if (used != key.size()) item = -1;
                } catch (...) {
                    item = -1;
                }
                if (item <= 0 || item > 0xFFFF) {
                    d.Error("starting_items key " + Q(key) + " is not a game item id");
                    continue;
                }
                if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 9999) {
                    d.Error("starting_items " + Q(key) + " must be an integer in [1, 9999]");
                    continue;
                }
                out.starting_items.emplace_back(item, static_cast<int>(v.get<std::int64_t>()));
            }
        }
    }
    if (GetNumber(d, b, "max_health_mult", out.max_health_mult, false)) {
        CheckRange(d, "max_health_mult", out.max_health_mult, 0.1, 5.0);
    }
    // The skins round of 2026-11-30.
    if (GetNumber(d, b, "melee_execute_below", out.melee_execute_below, false)) {
        CheckRange(d, "melee_execute_below", out.melee_execute_below, 0.0, 0.95);
    }
    if (GetNumber(d, b, "melee_kill_heal", out.melee_kill_heal, false)) CheckRange(d, "melee_kill_heal", out.melee_kill_heal, 0.0, 1.0);
    if (GetInt(d, b, "kill_supplies", out.kill_supplies, false)) {
        CheckRange(d, "kill_supplies", static_cast<double>(out.kill_supplies), 0, 100000);
    }
    if (GetNumber(d, b, "shop_price_mult", out.shop_price_mult, false)) CheckRange(d, "shop_price_mult", out.shop_price_mult, 0.1, 5.0);
    if (const json* ci = Get(b, "clear_items")) {
        if (!ci->is_object()) {
            d.Error("field 'clear_items' must be an object of game item: count");
        } else {
            for (const auto& [key, v] : ci->items()) {
                std::int64_t item = -1;
                try {
                    std::size_t used = 0;
                    item = std::stoll(key, &used, 0);
                    if (used != key.size()) item = -1;
                } catch (...) {
                    item = -1;
                }
                if (item <= 0 || item > 0xFFFF) {
                    d.Error("clear_items key " + Q(key) + " is not a game item id");
                } else if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 99) {
                    d.Error("clear_items " + Q(key) + " must be an integer in [1, 99]");
                } else {
                    out.clear_items.emplace_back(item, static_cast<int>(v.get<std::int64_t>()));
                }
            }
        }
    }
    if (const json* ch = Get(b, "chain_items")) {
        if (!ch->is_array()) {
            d.Error("field 'chain_items' must be an array of {at, item, amount}");
        } else {
            for (const json& e : *ch) {
                if (!e.is_object()) {
                    d.Error("each chain_items entry must be an object of at, item and amount");
                    continue;
                }
                CheckKeys(d, e, {"at", "item", "amount"});
                SkinBuild::ChainItem one;
                GetIntRange(d, e, "at", one.at, true, 2, 999);
                if (const json* it = Get(e, "item")) one.item = ItemIdValue(*it);
                if (one.item <= 0 || one.item > 0xFFFF) d.Error("chain_items item is not a game item id");
                GetIntRange(d, e, "amount", one.amount, false, 1, 99);
                out.chain_items.push_back(one);
            }
        }
    }
    if (const json* oc = Get(b, "overcharge")) {
        if (!oc->is_object()) {
            d.Error("field 'overcharge' must be an object of every, damage, width_m and range_m");
        } else {
            CheckKeys(d, *oc, {"every", "damage", "width_m", "range_m"});
            GetIntRange(d, *oc, "every", out.overcharge.every, true, 1, 100);
            if (GetNumber(d, *oc, "damage", out.overcharge.damage, true)) CheckRange(d, "overcharge damage", out.overcharge.damage, 1.0, 100000.0);
            if (GetNumber(d, *oc, "width_m", out.overcharge.width_m, false)) CheckRange(d, "overcharge width_m", out.overcharge.width_m, 0.1, 10.0);
            if (GetNumber(d, *oc, "range_m", out.overcharge.range_m, false)) CheckRange(d, "overcharge range_m", out.overcharge.range_m, 1.0, 100.0);
        }
    }
    // Krauser's arrows: a start and a cap (a perk may only add per kill or clear), more a melee kill and a clear.
    if (const json* ba = Get(b, "bow_arrows")) {
        if (!ba->is_object()) {
            d.Error("field 'bow_arrows' must be an object of start, max, per_melee_kill and per_clear");
        } else {
            CheckKeys(d, *ba, {"start", "max", "per_melee_kill", "per_clear"});
            GetIntRange(d, *ba, "start", out.bow_arrows.start, false, 0, 999);
            GetIntRange(d, *ba, "max", out.bow_arrows.max, false, 0, 999);
            GetIntRange(d, *ba, "per_melee_kill", out.bow_arrows.per_melee_kill, false, 0, 99);
            GetIntRange(d, *ba, "per_clear", out.bow_arrows.per_clear, false, 0, 999);
            if (out.bow_arrows.start > 0 && out.bow_arrows.max < out.bow_arrows.start) {
                d.Error("bow_arrows max must be at least its start");
            }
            if (out.bow_arrows.max > 0 && out.bow_arrows.start <= 0 && out.bow_arrows.per_melee_kill <= 0 && out.bow_arrows.per_clear <= 0) {
                d.Error("bow_arrows with a max needs a start or a way to get arrows");
            }
        }
    }
    // Claire's Raccoon City Biker: shotgun hits that push enemies back, and her charge's twists.
    if (const json* kb = Get(b, "knockback")) {
        if (!kb->is_object()) {
            d.Error("field 'knockback' must be an object of weapon categories");
        } else {
            for (const auto& [category, v] : kb->items()) {
                if (!ParseWeaponCategory(category)) {
                    d.Error("knockback: unknown weapon category " + Q(category));
                } else if (!v.is_number() || v.get<double>() <= 0.0 || v.get<double>() > 1.0) {
                    d.Error("knockback " + Q(category) + " must be a chance in (0, 1]");
                } else {
                    out.knockback[category] = v.get<double>();
                }
            }
        }
    }
    if (GetNumber(d, b, "special_refund_per_kill", out.special_refund_per_kill, false)) {
        CheckRange(d, "special_refund_per_kill", out.special_refund_per_kill, 0.0, 10.0);
    }
    GetBool(d, b, "special_burns", out.special_burns, false);
    GetIntRange(d, b, "special_sure_crits", out.special_sure_crits, false, 0, 10);
    GetBool(d, b, "bow_laser", out.bow_laser, false);
    // Sherry's Regeneration.
    if (const json* rg = Get(b, "regen")) {
        if (!rg->is_object()) {
            d.Error("field 'regen' must be an object of after_seconds, per_second and cap");
        } else {
            CheckKeys(d, *rg, {"after_seconds", "per_second", "cap"});
            if (GetNumber(d, *rg, "per_second", out.regen.per_second, true)) CheckRange(d, "regen per_second", out.regen.per_second, 0.001, 0.5);
            if (GetNumber(d, *rg, "after_seconds", out.regen.after_seconds, false)) {
                CheckRange(d, "regen after_seconds", out.regen.after_seconds, 0.0, 60.0);
            }
            if (GetNumber(d, *rg, "cap", out.regen.cap, false)) CheckRange(d, "regen cap", out.regen.cap, 0.1, 1.0);
        }
    }
}

void ParseSkins(const Diag& file, const json& e, CharacterDef& c) {
    const auto it = e.find("skins");
    if (it == e.end()) return;
    if (!it->is_array()) {
        file.Error("field 'skins' must be a list");
        return;
    }
    for (std::size_t i = 0; i < it->size(); ++i) {
        const json& s = (*it)[i];
        Diag d = file.Sub(": skins[" + std::to_string(i) + "]");
        if (!s.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        SkinDef skin;
        if (!ReadId(d, s, skin.id)) continue;
        d = file.Sub(" skin " + Q(skin.id));
        CheckKeys(d, s, {"id", "name", "costume_index", "starting_weapons", "starting_passive", "skill_pool",
                         "unlock_kind", "unlock_count", "unlock_character", "unlock_boss", "unlock_text", "build", "mod"});
        if (const json* m = Get(s, "mod")) {
            const Diag md = d.Sub(": mod");
            if (!m->is_object()) {
                md.Error("must be an object");
            } else {
                SkinMod mod;
                ParseSkinMod(md, *m, mod);
                skin.mod = std::move(mod);
            }
        }
        if (const json* b = Get(s, "build")) {
            if (b->is_object()) {
                ParseBuild(d.Sub(": build"), *b, skin.build);
            } else {
                d.Error("field 'build' must be an object");
            }
        }
        GetString(d, s, "name", skin.name, true);
        if (GetInt(d, s, "costume_index", skin.costume_index, false) && skin.costume_index < 0) {
            d.Error("field 'costume_index' must be >= 0");
        }
        GetStringList(d, s, "starting_weapons", skin.starting_weapons, false);
        GetString(d, s, "starting_passive", skin.starting_passive, false);
        GetStringList(d, s, "skill_pool", skin.skill_pool, false);
        ParseChallenge(d, s, skin.unlock);
        if (skin.mod && skin.costume_index < 0) d.Error("a mod skin needs the costume_index it stands in for");
        c.skins.push_back(std::move(skin));
    }
}

void ParseCharacters(const Diag& file, const json& doc, std::vector<CharacterDef>& out) {
    CheckKeys(file, doc, {"schema_version", "characters"});
    const json* list = ListField(file, doc, "characters");
    if (list == nullptr) return;
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": characters[" + std::to_string(i) + "]");
        if (!e.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        CharacterDef c;
        if (!ReadId(d, e, c.id)) continue;
        d = file.Sub(": character " + Q(c.id));
        CheckKeys(d, e, {"id", "name", "enabled", "starting_weapons", "starting_passive", "skill_pool",
                         "exclusive_mechanic", "unlock_cost_credits", "unlock_kind", "unlock_count",
                         "unlock_character", "unlock_boss", "unlock_text", "costume_index", "skins", "tester_only",
                         "short_name", "possessive"});
        GetString(d, e, "name", c.name, true);
        GetString(d, e, "short_name", c.short_name, false);
        if (GetString(d, e, "possessive", c.possessive, false) && c.possessive != "his" && c.possessive != "her" &&
            c.possessive != "their") {
            d.Error("field 'possessive' must be his, her or their");
        }
        GetBool(d, e, "enabled", c.enabled, false);
        GetBool(d, e, "tester_only", c.tester_only, false);
        GetStringList(d, e, "starting_weapons", c.starting_weapons, true);
        GetString(d, e, "starting_passive", c.starting_passive, false);
        GetStringList(d, e, "skill_pool", c.skill_pool, false);
        GetString(d, e, "exclusive_mechanic", c.exclusive_mechanic, false);
        if (GetInt(d, e, "unlock_cost_credits", c.unlock_cost_credits, false) && c.unlock_cost_credits < 0) {
            d.Error("field 'unlock_cost_credits' must be >= 0");
        }
        ParseChallenge(d, e, c.unlock);
        if (GetInt(d, e, "costume_index", c.costume_index, false) && c.costume_index < 0) {
            d.Error("field 'costume_index' must be >= 0");
        }
        if (c.starting_weapons.empty()) d.Error("starting_weapons must list at least one weapon");
        ParseSkins(d, e, c);
        if (c.skins.empty()) {
            // Every character has a default skin, so runs and the UI never special-case it.
            SkinDef base;
            base.id = c.id + "_base";
            base.name = "Default";
            base.costume_index = c.costume_index;
            c.skins.push_back(std::move(base));
        }
        out.push_back(std::move(c));
    }
    std::set<std::string> ids;
    for (const CharacterDef& c : out) ids.insert(c.id);
    for (const CharacterDef& c : out) {
        const Diag d = file.Sub(": character " + Q(c.id));
        CheckChallengeTarget(d, c.unlock, ids);
        for (const SkinDef& s : c.skins) {
            CheckChallengeTarget(d.Sub(" skin " + Q(s.id)), s.unlock, ids);
            // Skin ids share the profile's unlocked set with character ids.
            if (!ids.insert(s.id).second) d.Error("skin id " + Q(s.id) + " duplicates a character or skin id");
        }
    }
}


// ---- stops.json: the "?" stops (rm/stops.h) ----
bool ReadItemPairs(const Diag& d, const json& obj, std::string_view key, std::vector<std::pair<std::int64_t, int>>& out) {
    const json* v = Get(obj, key);
    if (v == nullptr) return true;
    if (!v->is_array()) {
        d.Error("field " + Q(key) + " must be a list of [game item, count] pairs");
        return false;
    }
    for (const json& pair : *v) {
        if (!pair.is_array() || pair.size() != 2 || !pair[0].is_number_integer() || !pair[1].is_number_integer() ||
            pair[0].get<std::int64_t>() < 0 || pair[0].get<std::int64_t>() > 65535 || pair[1].get<int>() < 1 || pair[1].get<int>() > 99) {
            d.Error("field " + Q(key) + " has an entry that is not [game item 0..65535, count 1..99]");
            return false;
        }
        out.emplace_back(pair[0].get<std::int64_t>(), pair[1].get<int>());
    }
    return true;
}

void ParseStopMods(const Diag& d, const json& obj, StopArenaMods& m) {
    CheckKeys(d, obj, {"enemy_mult", "kill_naira_mult", "reward_mult", "break_in_start", "easier", "partner", "supply_drop", "contract",
                       "contract_target", "contract_naira", "contract_reward", "fight", "time_limit", "swarm_class", "swarm_alive",
                       "map", "no_drops", "round_pay", "weapons", "flash_every", "flash_most", "clear_naira", "clear_perk",
                       "hold_seconds", "ring", "ring_radius", "crate", "blind_seconds", "break_in_class", "guards",
                       "champion_hp_mult", "no_adds"});
    if (GetNumber(d, obj, "enemy_mult", m.enemy_mult, false)) CheckRange(d, "enemy_mult", m.enemy_mult, 0.25, 4.0, false);
    if (GetNumber(d, obj, "kill_naira_mult", m.kill_naira_mult, false)) CheckRange(d, "kill_naira_mult", m.kill_naira_mult, 0.0, 10.0, false);
    if (GetNumber(d, obj, "reward_mult", m.reward_mult, false)) CheckRange(d, "reward_mult", m.reward_mult, 0.5, 5.0, false);
    GetBool(d, obj, "break_in_start", m.break_in_start, false);
    // A big one named by the stop (The Executioner's Promise's "Slip away": "he breaks into your next arena"): that one breaks
    // into the next arena midway, as the Marked curse's do (with break_in_start: at its start). The class is checked against
    // economy break_ins once everything is loaded.
    GetString(d, obj, "break_in_class", m.break_in_class, false);
    GetBool(d, obj, "easier", m.easier, false);
    GetBool(d, obj, "partner", m.partner, false);
    ReadItemPairs(d, obj, "supply_drop", m.supply_drop);
    if (GetString(d, obj, "contract", m.contract, false) && m.contract != "melee" && m.contract != "no_hit") {
        d.Error("field 'contract' must be 'melee' or 'no_hit'");
    }
    GetIntRange(d, obj, "contract_target", m.contract_target, false, 0, 500);
    if (GetInt(d, obj, "contract_naira", m.contract_naira, false) && m.contract_naira < 0) d.Error("field 'contract_naira' must be >= 0");
    if (GetString(d, obj, "contract_reward", m.contract_reward, false) && !ParseRarity(m.contract_reward)) {
        d.Error("field 'contract_reward' must name a rarity");
    }
    if (GetString(d, obj, "fight", m.fight, false) && m.fight != "ambush" && m.fight != "champion" && m.fight != "swarm" &&
        m.fight != "hold") {
        d.Error("field 'fight' must be 'ambush', 'champion', 'swarm' or 'hold'");
    }
    if (GetNumber(d, obj, "time_limit", m.time_limit, false)) CheckRange(d, "time_limit", m.time_limit, 10.0, 600.0, false);
    GetString(d, obj, "swarm_class", m.swarm_class, false);
    GetIntRange(d, obj, "swarm_alive", m.swarm_alive, false, 1, 8);
    GetIntRange(d, obj, "map", m.map, false, 0, 100000);
    if (m.fight == "swarm" && (m.swarm_class.empty() || m.swarm_alive <= 0 || m.time_limit <= 0.0)) {
        d.Error("a swarm fight needs 'swarm_class', 'swarm_alive' and 'time_limit'");
    }
    if (m.fight != "swarm" && (!m.swarm_class.empty() || m.swarm_alive > 0)) d.Error("'swarm_class' and 'swarm_alive' go with a swarm fight");
    if (m.map >= 0 && m.fight.empty()) d.Error("field 'map' goes with a fight (the map it is fought on)");
    if (m.contract == "melee" && m.contract_target <= 0) d.Error("a melee contract needs 'contract_target'");
    // The Quartermaster's Bet: the drops the arena goes without, and what each round kept pays at its clear.
    std::vector<std::string> noDrops;
    if (GetStringList(d, obj, "no_drops", noDrops, false)) {
        for (const std::string& kind : noDrops) {
            if (kind == "ammo") m.no_ammo_drops = true;
            else if (kind == "herbs") m.no_herb_drops = true;
            else d.Error("field 'no_drops' takes \"ammo\" and \"herbs\", not " + Q(kind));
        }
    }
    if (GetInt(d, obj, "round_pay", m.round_pay, false) && (m.round_pay < 0 || m.round_pay > 1000)) {
        d.Error("field 'round_pay' must be 0 to 1000 (Naira a round kept)");
    }
    if ((m.no_ammo_drops || m.no_herb_drops || m.round_pay > 0) && !m.fight.empty()) {
        d.Error("'no_drops' and 'round_pay' are for the next arena, not a stop's own fight");
    }
    // An arena's weapons (Wesker's Test): the knife and flash grenades only, or handguns only; its flash grenades; its prize.
    if (GetString(d, obj, "weapons", m.weapons, false) && m.weapons != "knife" && m.weapons != "handguns") {
        d.Error("field 'weapons' must be 'knife' or 'handguns'");
    }
    if (GetNumber(d, obj, "flash_every", m.flash_every, false)) CheckRange(d, "flash_every", m.flash_every, 5.0, 120.0, false);
    GetIntRange(d, obj, "flash_most", m.flash_most, false, 1, 9);
    if (GetInt(d, obj, "clear_naira", m.clear_naira, false) && (m.clear_naira < 0 || m.clear_naira > 1000000)) {
        d.Error("field 'clear_naira' must be 0 to 1000000");
    }
    GetString(d, obj, "clear_perk", m.clear_perk, false);
    if ((m.flash_every > 0.0) != (m.flash_most > 0)) d.Error("'flash_every' and 'flash_most' go together");
    if (m.flash_every > 0.0 && m.weapons.empty()) d.Error("'flash_every' goes with 'weapons' (the arena's flash grenades)");
    if (m.RulePays() && m.weapons.empty()) d.Error("'clear_naira' and 'clear_perk' go with 'weapons' (what its clear pays)");
    if (!m.weapons.empty() && !m.fight.empty()) d.Error("'weapons' is for the next arena, not a stop's own fight");
    // The Signal Flare: a hold fight's clock and its ring; the next arena's crate; the next arena's Majini blinded.
    if (GetNumber(d, obj, "hold_seconds", m.hold_seconds, false)) CheckRange(d, "hold_seconds", m.hold_seconds, 5.0, 600.0, false);
    if (const json* ring = Get(obj, "ring")) {
        if (!ring->is_array() || ring->size() != 3 || !std::all_of(ring->begin(), ring->end(), [](const json& v) { return v.is_number(); })) {
            d.Error("field 'ring' must be [x, y, z]");
        } else {
            m.ring = std::array<double, 3>{(*ring)[0].get<double>(), (*ring)[1].get<double>(), (*ring)[2].get<double>()};
        }
    }
    if (GetNumber(d, obj, "ring_radius", m.ring_radius, false)) CheckRange(d, "ring_radius", m.ring_radius, 150.0, 2000.0, false);
    GetBool(d, obj, "crate", m.crate, false);
    if (GetNumber(d, obj, "blind_seconds", m.blind_seconds, false)) CheckRange(d, "blind_seconds", m.blind_seconds, 1.0, 30.0, false);
    if ((m.fight == "hold") != (m.hold_seconds > 0.0)) d.Error("a hold fight needs 'hold_seconds', and 'hold_seconds' a hold fight");
    if ((m.ring || m.ring_radius > 0.0) && m.fight != "hold") d.Error("'ring' and 'ring_radius' go with a hold fight");
    if ((m.crate || m.blind_seconds > 0.0) && !m.fight.empty()) d.Error("'crate' and 'blind_seconds' are for the next arena, not a stop's own fight");
    // A champion fight's rules (The Executioner's Promise): his men, his health, no adds.
    GetIntRange(d, obj, "guards", m.guards, false, 1, 40);
    if (GetNumber(d, obj, "champion_hp_mult", m.champion_hp_mult, false)) CheckRange(d, "champion_hp_mult", m.champion_hp_mult, 0.25, 4.0, false);
    GetBool(d, obj, "no_adds", m.no_adds, false);
    if ((m.guards > 0 || m.champion_hp_mult != 1.0 || m.no_adds) && m.fight != "champion") {
        d.Error("'guards', 'champion_hp_mult' and 'no_adds' go with a champion fight");
    }
    if (m.guards > 0 && m.no_adds) d.Error("'guards' and 'no_adds' do not go together (his men are his adds)");
    if (!m.break_in_class.empty() && !m.fight.empty()) d.Error("'break_in_class' is for the next arena, not a stop's own fight");
}

void ParseStopOutcome(const Diag& d, const json& obj, StopOutcome& o) {
    if (!obj.is_object()) {
        d.Error("must be an object");
        return;
    }
    CheckKeys(d, obj, {"text", "naira", "credits", "heal", "hurt", "items", "ammo_all", "ammo_in_hand", "perk", "perk_rarity", "perk_offer",
                       "curse", "reward", "reward_choices", "next_reward_choices", "gun", "gun_element", "named_gun", "refine",
                       "element_pick", "reroll_tokens", "next", "loan", "remember", "crate"});
    GetString(d, obj, "text", o.text, false);
    if (GetInt(d, obj, "naira", o.naira, false) && o.naira < 0) d.Error("field 'naira' must be >= 0 (a cost is the choice's cost_naira)");
    if (GetInt(d, obj, "credits", o.credits, false) && o.credits < 0) d.Error("field 'credits' must be >= 0");
    if (GetNumber(d, obj, "heal", o.heal, false)) CheckRange(d, "heal", o.heal, 0.0, 1.0, true);
    if (GetNumber(d, obj, "hurt", o.hurt, false)) CheckRange(d, "hurt", o.hurt, 0.0, 0.95, true);
    ReadItemPairs(d, obj, "items", o.items);
    GetBool(d, obj, "ammo_all", o.ammo_all, false);
    GetBool(d, obj, "ammo_in_hand", o.ammo_in_hand, false);
    GetString(d, obj, "perk", o.perk, false);
    if (GetString(d, obj, "perk_rarity", o.perk_rarity, false) && !ParseRarity(o.perk_rarity)) d.Error("field 'perk_rarity' must name a rarity");
    GetIntRange(d, obj, "perk_offer", o.perk_offer, false, 0, 4);
    GetString(d, obj, "curse", o.curse, false);
    if (GetString(d, obj, "reward", o.reward, false) && o.reward != "bump" && !ParseRarity(o.reward)) {
        d.Error("field 'reward' must name a rarity or be 'bump'");
    }
    GetIntRange(d, obj, "reward_choices", o.reward_choices, false, 0, 6);
    GetIntRange(d, obj, "next_reward_choices", o.next_reward_choices, false, 0, 6);
    if (GetString(d, obj, "gun", o.gun, false) && o.gun != "shop+1" && !ParseRarity(o.gun)) d.Error("field 'gun' must name a rarity or be 'shop+1'");
    GetBool(d, obj, "gun_element", o.gun_element, false);
    GetBool(d, obj, "named_gun", o.named_gun, false);
    GetBool(d, obj, "refine", o.refine, false);
    GetBool(d, obj, "element_pick", o.element_pick, false);
    GetIntRange(d, obj, "reroll_tokens", o.reroll_tokens, false, 0, 10);
    GetString(d, obj, "remember", o.remember, false);
    GetBool(d, obj, "crate", o.crate, false);
    if (o.crate && (o.perk_offer > 0 || o.refine || !o.gun.empty() || o.named_gun || !o.reward.empty())) {
        d.Error("'crate' is a pick of its own: no other pick beside it");
    }
    if (const json* next = Get(obj, "next")) {
        if (!next->is_object()) d.Error("field 'next' must be an object");
        else ParseStopMods(d.Sub(".next"), *next, o.next);
    }
    // A loan (Irving's Loan): the outcome's `naira` lent now, `due` back after `arenas` arenas, the lender's men breaking into
    // `break_ins` arenas when it can't be paid.
    if (const json* loan = Get(obj, "loan")) {
        const Diag ld = d.Sub(".loan");
        if (!loan->is_object()) {
            ld.Error("must be an object");
        } else {
            CheckKeys(ld, *loan, {"due", "arenas", "break_ins", "lender", "paid", "unpaid", "coming"});
            if (GetInt(ld, *loan, "due", o.loan.due, true) && o.loan.due <= 0) ld.Error("field 'due' must be > 0");
            GetIntRange(ld, *loan, "arenas", o.loan.arenas, true, 1, 12);
            GetIntRange(ld, *loan, "break_ins", o.loan.break_ins, false, 0, 6);
            GetString(ld, *loan, "lender", o.loan.lender, true);
            GetString(ld, *loan, "paid", o.loan.paid, true);
            GetString(ld, *loan, "unpaid", o.loan.unpaid, true);
            GetString(ld, *loan, "coming", o.loan.coming, o.loan.break_ins > 0);
            if (o.naira <= 0) ld.Error("a loan lends the outcome's 'naira' (> 0)");
            if (o.loan.due > 0 && o.loan.due < o.naira) ld.Error("field 'due' must be at least the Naira lent");
            if (!o.next.fight.empty()) ld.Error("a loan goes with no fight (its arenas count from the next one)");
        }
    }
}

// ---- skills.json: the characters' skills (rm/characters.h SkillsConfig) ----
void ParseSkills(const Diag& file, const json& doc, SkillsConfig& out) {
    if (!doc.is_object()) {
        file.Error("the document must be an object");
        return;
    }
    CheckKeys(file, doc, {"schema_version", "enabled", "upgrades", "moves", "characters"});
    out.enabled = true;
    GetBool(file, doc, "enabled", out.enabled, false);
    if (const json* up = Get(doc, "upgrades")) {
        const Diag d = file.Sub(" upgrades");
        if (!up->is_object()) {
            d.Error("must be an object");
        } else {
            CheckKeys(d, *up, {"faster", "harder", "prices", "prices_by_moves"});
            if (GetNumber(d, *up, "faster", out.faster, false)) CheckRange(d, "faster", out.faster, 0.0, 0.9);
            if (GetNumber(d, *up, "harder", out.harder, false)) CheckRange(d, "harder", out.harder, 0.0, 5.0);
            if (const json* prices = Get(*up, "prices")) {
                if (!prices->is_array() || prices->size() != out.prices.size()) {
                    d.Error("field 'prices' must list one price for each of the two levels");
                } else {
                    for (std::size_t i = 0; i < out.prices.size(); ++i) {
                        if (!(*prices)[i].is_number_integer() || (*prices)[i].get<std::int64_t>() < 0) d.Error("prices must be whole numbers, 0 or more");
                        else out.prices[i] = (*prices)[i].get<std::int64_t>();
                    }
                }
            }
            // A character with several moves: each level's price once it has so many (the Skills Upgrade workshop, 2026-12-27).
            if (const json* tiers = Get(*up, "prices_by_moves")) {
                if (!tiers->is_array()) d.Error("field 'prices_by_moves' must be an array");
                for (std::size_t i = 0; tiers->is_array() && i < tiers->size(); ++i) {
                    const json& t = (*tiers)[i];
                    const Diag td = d.Sub(" prices_by_moves[" + std::to_string(i) + "]");
                    if (!t.is_object()) {
                        td.Error("must be an object");
                        continue;
                    }
                    CheckKeys(td, t, {"moves", "prices"});
                    MovePrices mp;
                    GetIntRange(td, t, "moves", mp.moves, true, 2, kSpecialSlots);
                    const json* p = Get(t, "prices");
                    if (p == nullptr || !p->is_array() || p->size() != mp.prices.size()) {
                        td.Error("field 'prices' must list one price for each of the two levels");
                        continue;
                    }
                    for (std::size_t k = 0; k < mp.prices.size(); ++k) {
                        if (!(*p)[k].is_number_integer() || (*p)[k].get<std::int64_t>() < 0) td.Error("prices must be whole numbers, 0 or more");
                        else mp.prices[k] = (*p)[k].get<std::int64_t>();
                    }
                    for (const MovePrices& other : out.prices_by_moves) {
                        if (other.moves == mp.moves) td.Error("moves " + std::to_string(mp.moves) + " is listed twice");
                    }
                    out.prices_by_moves.push_back(mp);
                }
            }
        }
    }
    // Each move's two levels (rm::MoveUpgrade): its kind, or "kind@character".
    if (const json* moves = Get(doc, "moves")) {
        const Diag d = file.Sub(" moves");
        if (!moves->is_object()) {
            d.Error("must be an object of move kinds");
        } else {
            for (const auto& [key, m] : moves->items()) {
                if (key.empty() || key[0] == '_') continue;
                const Diag md = d.Sub(" " + Q(key));
                if (!m.is_object()) {
                    md.Error("must be an object");
                    continue;
                }
                CheckKeys(md, m, {"trick", "lv2", "lv3", "faster", "harder"});
                MoveUpgrade u;
                GetString(md, m, "trick", u.trick, false);
                if (!u.trick.empty() && u.trick != "wesker_dash" && u.trick != "piers_dash") md.Error("unknown trick " + Q(u.trick));
                GetString(md, m, "lv2", u.text[0], false);
                GetString(md, m, "lv3", u.text[1], false);
                GetBool(md, m, "faster", u.faster, false);
                GetBool(md, m, "harder", u.harder, false);
                // The shop's line online carries 56 characters: the trick, then "; 25% faster" or "; 50% harder".
                for (const std::string& t : u.text) {
                    if (t.size() > 44) md.Error("a level's text " + Q(t) + " is longer than 44 characters");
                }
                out.moves[key] = std::move(u);
            }
        }
    }
    const json* chars = Get(doc, "characters");
    if (chars == nullptr || !chars->is_array()) {
        file.Error("field 'characters' must be an array");
        return;
    }
    for (std::size_t i = 0; i < chars->size(); ++i) {
        const json& c = (*chars)[i];
        const Diag d = file.Sub(" characters[" + std::to_string(i) + "]");
        if (!c.is_object()) {
            d.Error("must be an object");
            continue;
        }
        CheckKeys(d, c, {"character", "enabled", "own_special", "skill", "skins"});
        SkillEntry e;
        GetString(d, c, "character", e.character, true);
        GetBool(d, c, "enabled", e.enabled, false);
        GetBool(d, c, "own_special", e.own_special, false);
        if (const json* sk = Get(c, "skill")) {
            if (e.own_special) d.Error("an own_special entry has no 'skill' of its own");
            else if (!sk->is_object()) d.Error("field 'skill' must be an object");
            else ParseSpecial(d.Sub(" skill"), *sk, e.skill);
            if (!e.own_special && e.skill.kind.empty()) d.Error("its skill needs a kind");
        } else if (!e.own_special) {
            d.Error("missing required field 'skill' (or \"own_special\": true)");
        }
        if (const json* skins = Get(c, "skins")) {
            if (!skins->is_object()) {
                d.Error("field 'skins' must be an object of skin ids and true or false");
            } else {
                for (const auto& [id, on] : skins->items()) {
                    if (!id.empty() && id[0] == '_') continue;
                    if (!on.is_boolean()) d.Error("skin " + Q(id) + " must be true or false");
                    else e.skins[id] = on.get<bool>();
                }
            }
        }
        if (out.Of(e.character) != nullptr) d.Error("character " + Q(e.character) + " is listed twice");
        out.characters.push_back(std::move(e));
    }
}

void ParseStops(const Diag& file, const json& doc, StopsConfig& out) {
    if (!doc.is_object()) {
        file.Error("the document must be an object");
        return;
    }
    CheckKeys(file, doc, {"schema_version", "enabled", "layer_chance", "min_gap", "curses", "gifts", "crate", "stops"});
    out.enabled = true;
    GetBool(file, doc, "enabled", out.enabled, false);
    if (GetNumber(file, doc, "layer_chance", out.layer_chance, false)) CheckRange(file, "layer_chance", out.layer_chance, 0.0, 1.0, false);
    GetIntRange(file, doc, "min_gap", out.min_gap, false, 1, 10);
    GetStringList(file, doc, "curses", out.curses, false);
    if (const json* gifts = Get(doc, "gifts"); gifts != nullptr && gifts->is_array()) {
        for (const json& g : *gifts) {
            StopGift gift;
            const Diag d = file.Sub(": gift");
            CheckKeys(d, g, {"flag", "text", "items"});
            GetString(d, g, "flag", gift.flag, true);
            GetString(d, g, "text", gift.text, true);
            ReadItemPairs(d, g, "items", gift.items);
            out.gifts.push_back(std::move(gift));
        }
    }
    // The Signal Flare's crate (StopCrate): its perk and its items ([equipment id, count]).
    if (const json* crate = Get(doc, "crate")) {
        const Diag d = file.Sub(": crate");
        if (!crate->is_object()) {
            d.Error("must be an object");
        } else {
            CheckKeys(d, *crate, {"_comment", "perk", "items"});
            GetString(d, *crate, "perk", out.crate.perk, false);
            if (const json* items = Get(*crate, "items")) {
                if (!items->is_array()) d.Error("field 'items' must be a list of [equipment id, count]");
                else {
                    for (const json& pair : *items) {
                        if (!pair.is_array() || pair.size() != 2 || !pair[0].is_string() || !pair[1].is_number_integer() ||
                            pair[1].get<int>() < 1 || pair[1].get<int>() > 9) {
                            d.Error("field 'items' has an entry that is not [equipment id, count 1..9]");
                            continue;
                        }
                        out.crate.items.emplace_back(pair[0].get<std::string>(), pair[1].get<int>());
                    }
                }
            }
        }
    }
    const json* stops = Get(doc, "stops");
    if (stops == nullptr || !stops->is_array()) {
        file.Error("field 'stops' must be a list");
        return;
    }
    for (const json& e : *stops) {
        StopDef s;
        if (!ReadId(file, e, s.id)) continue;
        const Diag d = file.Sub(": stop " + Q(s.id));
        CheckKeys(d, e, {"id", "kind", "title", "scene", "weight", "after_bosses", "arenas_after", "map", "choices"});
        GetString(d, e, "kind", s.kind, true);
        GetString(d, e, "title", s.title, true);
        GetString(d, e, "scene", s.scene, true);
        if (GetNumber(d, e, "weight", s.weight, false)) CheckRange(d, "weight", s.weight, 0.0, 100.0, true);
        GetIntRange(d, e, "after_bosses", s.after_bosses, false, 0, 3);
        GetIntRange(d, e, "arenas_after", s.arenas_after, false, 0, 12);
        GetIntRange(d, e, "map", s.map, false, 0, 100000);
        const json* choices = Get(e, "choices");
        if (choices == nullptr || !choices->is_array() || choices->empty() || choices->size() > 3) {
            d.Error("field 'choices' must list one to three choices");
            continue;
        }
        for (std::size_t i = 0; i < choices->size(); ++i) {
            const json& c = (*choices)[i];
            const Diag cd = d.Sub(": choice " + std::to_string(i + 1));
            StopChoice choice;
            CheckKeys(cd, c, {"label", "odds", "chance", "cost_naira", "needs_item", "needs_item_name", "win", "lose", "fight_win", "online"});
            GetString(cd, c, "label", choice.label, true);
            GetString(cd, c, "odds", choice.odds, false);
            if (GetNumber(cd, c, "chance", choice.chance, false)) CheckRange(cd, "chance", choice.chance, 0.0, 1.0, true);
            if (GetInt(cd, c, "cost_naira", choice.cost_naira, false) && choice.cost_naira < 0) cd.Error("field 'cost_naira' must be >= 0");
            GetInt(cd, c, "needs_item", choice.needs_item, false);
            GetString(cd, c, "needs_item_name", choice.needs_item_name, false);
            if (const json* w = Get(c, "win")) ParseStopOutcome(cd.Sub(".win"), *w, choice.win);
            if (const json* l = Get(c, "lose")) ParseStopOutcome(cd.Sub(".lose"), *l, choice.lose);
            if (const json* f = Get(c, "fight_win")) ParseStopOutcome(cd.Sub(".fight_win"), *f, choice.fight_win);
            if (choice.chance < 1.0 && choice.odds.empty()) cd.Error("a chance under 1 needs its 'odds' in words");
            if (!choice.win.next.fight.empty() && !choice.win.OffersPick() && choice.fight_win.text.empty()) {
                cd.Error("a fight needs its 'fight_win' prize");
            }
            // The choice in an online run (rm::StopChoiceOnline; the Online: Next Moves workshop, E1 and E2): its label and
            // any of its outcomes in place of the solo ones.
            if (const json* on = Get(c, "online")) {
                const Diag od = cd.Sub(".online");
                if (!on->is_object()) {
                    od.Error("must be an object");
                } else {
                    CheckKeys(od, *on, {"label", "win", "lose", "fight_win"});
                    StopChoiceOnline online;
                    GetString(od, *on, "label", online.label, false);
                    const auto outcome = [&](const char* key, std::optional<StopOutcome>& into) {
                        if (const json* o = Get(*on, key)) {
                            StopOutcome parsed;
                            ParseStopOutcome(od.Sub(std::string(".") + key), *o, parsed);
                            into = std::move(parsed);
                        }
                    };
                    outcome("win", online.win);
                    outcome("lose", online.lose);
                    outcome("fight_win", online.fight_win);
                    if (online.label.empty() && !online.win && !online.lose && !online.fight_win) od.Error("changes nothing");
                    if (online.lose && choice.chance >= 1.0) od.Error("a sure choice has no 'lose'");
                    const StopOutcome& win = online.win ? *online.win : choice.win;
                    const StopOutcome& prize = online.fight_win ? *online.fight_win : choice.fight_win;
                    if (!win.next.fight.empty() && !win.OffersPick() && prize.text.empty()) od.Error("a fight needs its 'fight_win' prize");
                    choice.online = std::move(online);
                }
            }
            s.choices.push_back(std::move(choice));
        }
        out.stops.push_back(std::move(s));
    }
}

// ---- missions.json: a style stage's missions (rm/missions.h) ----
void ParseMissions(const Diag& file, const json& doc, MissionsConfig& out) {
    if (!doc.is_object()) {
        file.Error("the document must be an object");
        return;
    }
    CheckKeys(file, doc, {"schema_version", "enabled", "first_at", "length", "gap", "letters", "points", "streak_step", "streak_max",
                          "chain_seconds", "double_seconds", "edge_fraction", "showboat_seconds", "knee_seconds", "climb_letter",
                          "category_skip", "missions", "bonus_time", "_comment"});
    GetStringList(file, doc, "category_skip", out.category_skip, false);
    if (const json* bt = Get(doc, "bonus_time")) {
        const Diag d = file.Sub(": bonus_time");
        if (!bt->is_object()) {
            d.Error("must be an object");
        } else {
            BonusTimeConfig& b = out.bonus_time;
            CheckKeys(d, *bt, {"_comment", "enabled", "game_item", "par_share", "naira_chest_mult", "reward_tier_up", "miss_enemy_mult",
                               "campaign_per_arena", "online_per_arena", "boss_per_arena", "sign_meters", "sign_fight_meters",
                               "sign_hit_seconds", "sign_near_seconds", "sign_seen_seconds", "sign_fade_in", "sign_fade_out",
                               "boss_taunt_meters",
                               "no_melee_bosses", "pair_share", "step_seconds", "high_five_meters", "high_five_seconds", "next_delay",
                               "pickup_seconds", "stage_cap", "miss_seconds", "finale_cards", "finale_count_mult", "finale_pay_mult",
                               "spare_second_points"});
            b.enabled = true;
            GetBool(d, *bt, "enabled", b.enabled, false);
            if (const json* gi = Get(*bt, "game_item")) {
                b.game_item = ItemIdValue(*gi);
                if (b.game_item < 0 || b.game_item > 0xFFFF) d.Error("game_item must be an item id, 0x0000..0xFFFF");
            }
            const auto number = [&](const char* key, double& v, double lo, double hi) {
                if (GetNumber(d, *bt, key, v, false)) CheckRange(d, key, v, lo, hi, true);
            };
            number("par_share", b.par_share, 0.0, 1.0);
            number("naira_chest_mult", b.naira_chest_mult, 0.0, 10.0);
            number("reward_tier_up", b.reward_tier_up, 0.0, 4.0);
            number("miss_enemy_mult", b.miss_enemy_mult, 1.0, 3.0);
            GetIntRange(d, *bt, "campaign_per_arena", b.campaign_per_arena, false, 0, 4);
            GetIntRange(d, *bt, "online_per_arena", b.online_per_arena, false, 0, 4);
            GetIntRange(d, *bt, "boss_per_arena", b.boss_per_arena, false, 0, 4);
            number("sign_meters", b.sign_meters, 0.0, 200.0);
            number("sign_fight_meters", b.sign_fight_meters, 0.0, 100.0);  // 0: no enemy is near enough
            number("sign_hit_seconds", b.sign_hit_seconds, 0.0, 60.0);     // 0: hits never hide it
            number("sign_near_seconds", b.sign_near_seconds, 0.0, 60.0);
            number("sign_seen_seconds", b.sign_seen_seconds, 0.0, 10.0);
            number("sign_fade_in", b.sign_fade_in, 0.0, 5.0);    // 0: at once
            number("sign_fade_out", b.sign_fade_out, 0.0, 5.0);
            number("boss_taunt_meters", b.boss_taunt_meters, 1.0, 100.0);
            if (GetNumber(d, *bt, "pair_share", b.pair_share, false)) CheckRange(d, "pair_share", b.pair_share, 0.0, 1.0);  // 0: none
            number("step_seconds", b.step_seconds, 0.1, 30.0);
            number("high_five_meters", b.high_five_meters, 1.0, 100.0);
            number("high_five_seconds", b.high_five_seconds, 0.1, 30.0);
            if (GetNumber(d, *bt, "next_delay", b.next_delay, false)) CheckRange(d, "next_delay", b.next_delay, 0.0, 30.0);
            GetStringList(d, *bt, "no_melee_bosses", b.no_melee_bosses, false);
            number("pickup_seconds", b.pickup_seconds, 0.0, 120.0);
            number("stage_cap", b.stage_cap, 0.0, 600.0);
            number("miss_seconds", b.miss_seconds, 0.0, 60.0);
            GetIntRange(d, *bt, "finale_cards", b.finale_cards, false, 0, 4);
            number("finale_count_mult", b.finale_count_mult, 1.0, 5.0);
            number("finale_pay_mult", b.finale_pay_mult, 1.0, 10.0);
            if (GetInt(d, *bt, "spare_second_points", b.spare_second_points, false) && b.spare_second_points < 0) {
                d.Error("field 'spare_second_points' must be >= 0");
            }
        }
    }
    out.enabled = true;
    GetBool(file, doc, "enabled", out.enabled, false);
    const auto seconds = [&](const char* key, double& v, double lo, double hi) {
        if (GetNumber(file, doc, key, v, false)) CheckRange(file, key, v, lo, hi, true);
    };
    seconds("first_at", out.first_at, 0.0, 600.0);
    seconds("length", out.length, 1.0, 600.0);
    seconds("gap", out.gap, 0.0, 600.0);
    GetIntRange(file, doc, "letters", out.letters, false, 0, 4);
    GetIntRange(file, doc, "points", out.points, false, 0, 100000);
    seconds("streak_step", out.streak_step, 0.0, 10.0);
    seconds("streak_max", out.streak_max, 1.0, 10.0);
    seconds("chain_seconds", out.chain_seconds, 0.1, 30.0);
    seconds("double_seconds", out.double_seconds, 0.05, 10.0);
    seconds("edge_fraction", out.edge_fraction, 0.01, 1.0);
    seconds("showboat_seconds", out.showboat_seconds, 0.1, 30.0);
    seconds("knee_seconds", out.knee_seconds, 0.1, 30.0);
    GetIntRange(file, doc, "climb_letter", out.climb_letter, false, 1, 4);
    const json* list = Get(doc, "missions");
    if (list == nullptr || !list->is_array()) {
        file.Error("field 'missions' must be a list");
        return;
    }
    for (const json& e : *list) {
        MissionDef m;
        if (!ReadId(file, e, m.id)) continue;
        const Diag d = file.Sub(": mission " + Q(m.id));
        CheckKeys(d, e, {"id", "name", "kind", "ask", "count", "weight", "melee", "seconds", "bonus"});
        if (GetNumber(d, e, "seconds", m.seconds, false)) CheckRange(d, "seconds", m.seconds, 5.0, 300.0, true);
        if (GetNumber(d, e, "bonus", m.bonus_seconds, false)) CheckRange(d, "bonus", m.bonus_seconds, 0.0, 120.0, true);
        GetString(d, e, "name", m.name, true);
        GetString(d, e, "ask", m.ask, true);
        std::string kind;
        if (GetString(d, e, "kind", kind, true) && !missions::KindFromName(kind, m.kind)) d.Error("unknown kind " + Q(kind));
        if (GetNumber(d, e, "weight", m.weight, false)) CheckRange(d, "weight", m.weight, 0.0, 100.0, true);
        GetBool(d, e, "melee", m.melee, false);
        if (const json* count = Get(e, "count")) {
            if (count->is_number_integer()) {
                m.count_first = m.count_last = count->get<int>();
            } else if (count->is_array() && count->size() == 2 && (*count)[0].is_number_integer() && (*count)[1].is_number_integer()) {
                m.count_first = (*count)[0].get<int>();
                m.count_last = (*count)[1].get<int>();
            } else {
                d.Error("field 'count' must be a whole number or [stage 1's, the last stage's]");
            }
            if (m.count_first < 1 || m.count_last < 1 || m.count_first > 50 || m.count_last > 50) d.Error("field 'count' must be 1 to 50");
        }
        // Seconds on the card itself: its time has to hold them.
        if ((m.kind == MissionKind::BossUntouched || m.kind == MissionKind::BossTaunt) && m.seconds < std::max(m.count_first, m.count_last)) {
            d.Error("field 'seconds' must be at least its count");
        }
        if (m.kind == MissionKind::Category && m.ask.find("{category}") == std::string::npos) d.Error("a category mission's ask needs {category}");
        if (out.Find(m.id) != nullptr) {
            d.Error("is listed twice");
            continue;
        }
        out.missions.push_back(std::move(m));
    }
}

void ParseRoutes(const Diag& file, const json& doc, std::vector<RouteDef>& out) {
    CheckKeys(file, doc, {"schema_version", "routes"});
    const json* list = ListField(file, doc, "routes");
    if (list == nullptr) return;
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": routes[" + std::to_string(i) + "]");
        if (!e.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        RouteDef r;
        if (!ReadId(d, e, r.id)) continue;
        d = file.Sub(": route " + Q(r.id));
        CheckKeys(d, e, {"id", "name", "description", "enabled", "difficulty_tier", "enemy_budget",
                         "reward_mult", "rarity_bonus", "elite_chance", "modifiers", "credit_mult",
                         "curse_chance"});
        GetString(d, e, "name", r.name, true);
        GetString(d, e, "description", r.description, false);
        GetBool(d, e, "enabled", r.enabled, false);
        GetIntRange(d, e, "difficulty_tier", r.difficulty_tier, true, 1, 3);
        GetIntRange(d, e, "enemy_budget", r.enemy_budget, true, 1, 1000);
        if (GetNumber(d, e, "reward_mult", r.reward_mult, true)) CheckRange(d, "reward_mult", r.reward_mult, 0.0, 10.0, true);
        if (GetNumber(d, e, "rarity_bonus", r.rarity_bonus, false)) CheckRange(d, "rarity_bonus", r.rarity_bonus, -0.9, 3.0);
        if (GetNumber(d, e, "elite_chance", r.elite_chance, false) && r.elite_chance != 0.0) {
            d.Error("field 'elite_chance' is reserved and must be 0 until an adapter supports elites");
        }
        if (GetNumber(d, e, "credit_mult", r.credit_mult, true)) CheckRange(d, "credit_mult", r.credit_mult, 0.0, 10.0, true);
        if (GetNumber(d, e, "curse_chance", r.curse_chance, false)) CheckRange(d, "curse_chance", r.curse_chance, 0.0, 1.0);
        if (const json* m = Section(d, e, "modifiers")) {
            const Diag md = d.Sub(".modifiers");
            CheckKeys(md, *m, {"incoming_damage_mult", "outgoing_damage_mult", "par_time_seconds"});
            if (GetNumber(md, *m, "incoming_damage_mult", r.modifiers.incoming_damage_mult, true)) {
                CheckRange(md, "incoming_damage_mult", r.modifiers.incoming_damage_mult, 0.0, 10.0, true);
            }
            if (GetNumber(md, *m, "outgoing_damage_mult", r.modifiers.outgoing_damage_mult, true)) {
                CheckRange(md, "outgoing_damage_mult", r.modifiers.outgoing_damage_mult, 0.0, 10.0, true);
            }
            if (GetNumber(md, *m, "par_time_seconds", r.modifiers.par_time_seconds, true)) {
                CheckRange(md, "par_time_seconds", r.modifiers.par_time_seconds, 0.0, 3600.0, true);
            }
        }
        out.push_back(std::move(r));
    }
}

// How the adapter makes a boss harder (MapBoss::tuning, EconomyConfig::Nightmare::Own): known names, numbers in range.
void ParseBossTuning(const Diag& d, const json& tuning, StringMap<std::vector<double>>& out) {
    struct Known {
        const char* key;
        std::size_t count;
        double min;
        double max;
    };
    static constexpr Known kBossTuningKeys[] = {
        {"second_form_at", 1, 0.0, 1.0}, {"body_damage", 1, 0.0, 1.0}, {"rage_every", 1, 5.0, 600.0},
        {"rage_seconds", 1, 1.0, 60.0}, {"specials_every", 1, 3.0, 300.0}, {"attack_chance", 6, 0.0, 1.0},
        {"fire_cooldown_max", 1, 0.1, 5.0}, {"melee_every", 1, 1.0, 120.0}, {"melee_range", 1, 100.0, 2000.0},
        {"wide_fire_every", 1, 1.0, 120.0}, {"flinch_only_explosives", 1, 0.0, 1.0}, {"dodge_chance", 1, 0.0, 1.0},
        {"dodge_aim_seconds", 1, 0.2, 10.0}, {"arm_dance", 1, 0.0, 1.0}, {"explosive_damage", 1, 0.0, 1.0},
        // Uroboros Aheri (adapters/re5 DriveAheri): seconds she waits before her cores come out, the share
        // of her health a break of her cores takes, and the shop bundles of ammo her adds' deaths and each
        // break give.
        {"core_wait", 1, 5.0, 600.0}, {"core_break_damage", 1, 0.0, 0.9}, {"slime_ammo", 1, 0.0, 5.0},
        {"tentacle_ammo", 1, 0.0, 5.0}, {"round_ammo", 1, 0.0, 5.0},
        // The boss Jill (adapters/re5 boss_armor.h): one in armor_every of her attacks cannot be broken by
        // gunfire; each hit after the first in one animation takes repeat_damage of the one before, never
        // below repeat_damage_floor (her aimed fire in full).
        {"armor_every", 1, 1.0, 20.0}, {"repeat_damage", 1, 0.05, 1.0}, {"repeat_damage_floor", 1, 0.0, 1.0},
        // ... and 1: no saving her (the story's rescue refused, boss_armor.h RescueStep).
        {"no_rescue", 1, 0.0, 1.0},
        // Jill's clone in Nightmare Jill (a Nightmare's "second": {"tuning"}; adapters/re5 jill_pair.h, the Nightmare Jill
        // workshop, 2026-12-18). The gunner (1): she keeps range_near to range_far (cm) from her player, pauses fire_every s
        // after each burst, kicks within kick_range (at most every kick_every s) and rolls back after, rolls at most every
        // roll_every s, never idle past idle_max s. The team moves (0: off): cover fire as Jill goes in close (at most every
        // cover_every s), Jill's finisher on a player the clone's kick hit within finisher_range, the clone rushing whoever
        // made Jill reel (at most every guard_every s), both firing together every crossfire_every s after a beat of
        // crossfire_beat s, one Jill for each player in split screen (split_players), and the clone running to the player's
        // back or side, pincer_distance from them, every pincer_every s for at most pincer_seconds.
        {"gunner", 1, 0.0, 1.0}, {"range_near", 1, 100.0, 3000.0}, {"range_far", 1, 200.0, 5000.0}, {"kick_range", 1, 0.0, 800.0},
        {"kick_every", 1, 0.5, 60.0}, {"fire_every", 1, 0.5, 30.0}, {"idle_max", 1, 0.3, 10.0}, {"roll_every", 1, 0.5, 30.0},
        {"cover_every", 1, 0.0, 60.0}, {"finisher_range", 1, 0.0, 2000.0}, {"guard_every", 1, 0.0, 120.0},
        {"crossfire_every", 1, 0.0, 300.0}, {"crossfire_beat", 1, 0.2, 5.0}, {"split_players", 1, 0.0, 1.0},
        {"pincer_every", 1, 0.0, 300.0}, {"pincer_distance", 1, 200.0, 2000.0}, {"pincer_seconds", 1, 1.0, 15.0},
        // El Gigante as a Nightmare's second (Project Bingo; adapters/re5 bingo_cuts.h, the Nightmare El Gigante workshop,
        // 2026-12-23): the share of his health shots take before he kneels, and each climb's (0.5 and 0.5: one mark at half,
        // one climb). Left out: project_bingo.giant's.
        {"shot_share", 1, 0.05, 0.9}, {"cut_share", 1, 0.05, 1.0},
        // Nemesis (EconomyConfig::Nemesis; adapters/re5 nemesis_fight.h, the Nemesis as a boss workshop, 2026-12-25): his acts by
        // the knees he has had (0 the first act). Rockets from act rockets_from, one every rocket_every s (that act's, the last
        // act's), his laser on a player rocket_aim s (aiming, then locked where it points), the blast rocket_radius cm wide taking
        // rocket_damage of a player's health; the hunt from act hunt_from: out of sight of everyone hunt_lost_seconds or
        // hunt_far cm from the nearest player, he comes back hunt_behind cm (nearest, farthest) behind one, at most every
        // hunt_every s; armored until act armored_until (his hits take armor_share); enrage_speed times as fast from act enrage_from; a player's rocket
        // takes him to his next knee (rocket_knee 1); a supply case at each knee (supply_case 1).
        {"rockets_from", 1, 0.0, 3.0}, {"rocket_every", 2, 2.0, 60.0}, {"rocket_aim", 2, 0.0, 5.0}, {"rocket_radius", 1, 100.0, 1000.0},
        {"rocket_damage", 1, 0.0, 1.0}, {"hunt_from", 1, 0.0, 3.0}, {"hunt_lost_seconds", 1, 1.0, 60.0}, {"hunt_far", 1, 500.0, 10000.0},
        {"hunt_behind", 2, 200.0, 3000.0}, {"hunt_every", 1, 3.0, 120.0}, {"armored_until", 1, 0.0, 3.0}, {"enrage_from", 1, 0.0, 3.0},
        {"enrage_speed", 1, 1.0, 2.0}, {"rocket_knee", 1, 0.0, 1.0}, {"supply_case", 1, 0.0, 1.0}, {"armor_share", 1, 0.05, 1.0},
    };
    if (!tuning.is_object()) {
        d.Error("field 'tuning' must be an object");
    } else {
        for (const auto& [key, value] : tuning.items()) {
            const Known* known = nullptr;
            for (const Known& k : kBossTuningKeys) {
                if (key == k.key) known = &k;
            }
            if (known == nullptr) {
                d.Error("unknown tuning " + Q(key));
                continue;
            }
            std::vector<double> numbers;
            if (value.is_number()) {
                numbers.push_back(value.get<double>());
            } else if (value.is_array() && std::all_of(value.begin(), value.end(), [](const json& v) { return v.is_number(); })) {
                for (const json& v : value) numbers.push_back(v.get<double>());
            }
            if (numbers.size() != known->count) {
                d.Error("tuning " + Q(key) + " must be " + (known->count == 1 ? std::string("a number") : std::to_string(known->count) + " numbers"));
                continue;
            }
            for (const double v : numbers) CheckRange(d, "tuning " + key, v, known->min, known->max);
            out[key] = std::move(numbers);
        }
    }
}

// ---- economy -------------------------------------------------------------------------------

// A boss block (maps.json's "boss"; EconomyConfig::Nemesis' "boss" too).
void ParseMapBoss(const Diag& bd, const json& boss, MapBoss& b) {
    CheckKeys(bd, boss, {"class", "name", "article", "hp", "spawn", "facing", "trigger", "trigger_box", "trigger_wait", "phases", "tuning",
                           "music"});
    GetString(bd, boss, "class", b.unit_class, true);
    if (b.unit_class.rfind("uEm", 0) != 0) bd.Error("class must be an enemy class (uEm..)");
    GetString(bd, boss, "name", b.name, true);
    GetString(bd, boss, "article", b.article, false);
    std::int64_t hp = 0;
    if (GetInt(bd, boss, "hp", hp, false) && (hp < 0 || hp > 32767)) bd.Error("hp must be 0..32767");
    b.hp = static_cast<int>(hp);
    // Its story spot (and turn); with "trigger" it appears once the player comes that near.
    if (const auto sp = boss.find("spawn"); sp != boss.end()) {
        if (!sp->is_array() || sp->size() != 3 || !(*sp)[0].is_number() || !(*sp)[1].is_number() || !(*sp)[2].is_number()) {
            bd.Error("field 'spawn' must be [x, y, z]");
        } else {
            b.spawn = std::array<double, 3>{(*sp)[0].get<double>(), (*sp)[1].get<double>(), (*sp)[2].get<double>()};
        }
    }
    double facing = 0.0;
    if (GetNumber(bd, boss, "facing", facing, false)) b.facing = facing;
    if (GetNumber(bd, boss, "trigger", b.trigger, false) && b.trigger < 0) bd.Error("field 'trigger' must be >= 0");
    if (GetNumber(bd, boss, "trigger_wait", b.trigger_wait, false) && b.trigger_wait < 0) {
        bd.Error("field 'trigger_wait' must be >= 0");
    }
    // The story's own trigger volume: [min x, min y, min z, max x, max y, max z].
    if (const auto tb = boss.find("trigger_box"); tb != boss.end()) {
        const bool numbers = tb->is_array() && tb->size() == 6 &&
                             std::all_of(tb->begin(), tb->end(), [](const json& v) { return v.is_number(); });
        if (!numbers || (*tb)[0].get<double>() >= (*tb)[3].get<double>() || (*tb)[1].get<double>() >= (*tb)[4].get<double>() ||
            (*tb)[2].get<double>() >= (*tb)[5].get<double>()) {
            bd.Error("field 'trigger_box' must be [min x, min y, min z, max x, max y, max z]");
        } else {
            std::array<double, 6> box{};
            for (std::size_t k = 0; k < 6; ++k) box[k] = (*tb)[k].get<double>();
            b.trigger_box = box;
        }
    }
    if (!b.spawn && (b.facing || boss.contains("trigger") || boss.contains("trigger_box") || boss.contains("trigger_wait"))) {
        bd.Error("'facing', 'trigger', 'trigger_box' and 'trigger_wait' need 'spawn'");
    }
    // Its arena's track: a stream's file name (letters, digits and '_', as "s_bgm001").
    if (GetString(bd, boss, "music", b.music, false)) {
        const bool name = !b.music.empty() && b.music.size() <= 32 &&
                          std::all_of(b.music.begin(), b.music.end(), [](char c) {
                              return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                          });
        if (!name) bd.Error("field 'music' must be a track's file name (lower-case letters, digits and '_')");
    }
    if (const json* tuning = Get(boss, "tuning")) ParseBossTuning(bd, *tuning, b.tuning);
    // Its deaths before the real one (MapBoss phases).
    if (const json* phases = Get(boss, "phases")) {
        if (!phases->is_array() || phases->size() > 5) {
            bd.Error("field 'phases' must be a list of at most 5");
        } else {
            for (std::size_t pi = 0; pi < phases->size(); ++pi) {
                const json& ph = (*phases)[pi];
                const Diag pd = bd.Sub(": phases[" + std::to_string(pi) + "]");
                if (!ph.is_object()) {
                    pd.Error("must be an object");
                    continue;
                }
                CheckKeys(pd, ph, {"down_seconds", "hp_fraction", "down_action", "rise_action", "adds", "transform", "add_every"});
                BossPhase phase;
                GetBool(pd, ph, "transform", phase.transform, false);
                if (GetNumber(pd, ph, "down_seconds", phase.down_seconds, false)) CheckRange(pd, "down_seconds", phase.down_seconds, 0.0, 60.0);
                if (GetNumber(pd, ph, "hp_fraction", phase.hp_fraction, false)) CheckRange(pd, "hp_fraction", phase.hp_fraction, 0.01, 1.0);
                if (GetNumber(pd, ph, "add_every", phase.add_every, false)) CheckRange(pd, "add_every", phase.add_every, 0.0, 30.0);
                GetString(pd, ph, "down_action", phase.down_action, false);
                GetString(pd, ph, "rise_action", phase.rise_action, false);
                if (const json* adds = Get(ph, "adds")) {
                    if (!adds->is_array()) {
                        pd.Error("field 'adds' must be a list");
                    } else {
                        for (const json& a : *adds) {
                            BossAdd add;
                            if (!a.is_object()) {
                                pd.Error("an add must be an object");
                                continue;
                            }
                            CheckKeys(pd, a, {"class", "count"});
                            GetString(pd, a, "class", add.unit_class, true);
                            if (add.unit_class.rfind("uEm", 0) != 0) pd.Error("an add's class must be an enemy class (uEm..)");
                            std::int64_t count = 1;
                            if (GetInt(pd, a, "count", count, false)) CheckRange(pd, "count", static_cast<double>(count), 1, 10);
                            add.count = static_cast<int>(std::clamp<std::int64_t>(count, 1, 10));
                            phase.adds.push_back(std::move(add));
                        }
                    }
                }
                b.phases.push_back(std::move(phase));
            }
        }
    }
}

void ParseMaps(const Diag& file, const json& doc, std::vector<MapDef>& out) {
    CheckKeys(file, doc, {"schema_version", "_comment", "maps"});
    const json* list = ListField(file, doc, "maps");
    if (list == nullptr) return;
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": maps[" + std::to_string(i) + "]");
        if (!e.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        MapDef map;
        if (!ReadId(d, e, map.id)) continue;
        d = file.Sub(": map " + Q(map.id));
        CheckKeys(d, e, {"id", "name", "stage", "loads", "fan", "area", "pack", "home_of", "rotation", "start", "start2", "points", "small_only_points", "special_points", "chests", "preload", "layouts", "hide_models", "no_jump_down", "water", "roster", "boss", "max_alive", "narrow", "min_player_distance", "max_player_distance", "special_after", "max_specials"});
        if (const auto s = e.find("start"); s != e.end()) {
            if (!s->is_array() || s->size() != 3 || !(*s)[0].is_number() || !(*s)[1].is_number() || !(*s)[2].is_number()) {
                d.Error("field 'start' must be [x, y, z]");
            } else {
                map.start = std::array<double, 3>{(*s)[0].get<double>(), (*s)[1].get<double>(), (*s)[2].get<double>()};
            }
        }
        // Where player 2 starts in a co-op run (the map editor's, folded in: scripts/fold_map_edits.py).
        if (const auto s2 = e.find("start2"); s2 != e.end()) {
            if (!s2->is_array() || s2->size() != 3 || !(*s2)[0].is_number() || !(*s2)[1].is_number() || !(*s2)[2].is_number()) {
                d.Error("field 'start2' must be [x, y, z]");
            } else {
                map.start2 = std::array<double, 3>{(*s2)[0].get<double>(), (*s2)[1].get<double>(), (*s2)[2].get<double>()};
            }
        }
        GetBool(d, e, "rotation", map.rotation, false);
        GetString(d, e, "name", map.name, true);
        std::int64_t stage = -1;
        if (GetInt(d, e, "stage", stage, true) && stage < 0) d.Error("field 'stage' must be >= 0");
        map.stage = static_cast<int>(stage);
        // A fan-made map (MapDef::fan; rm::fanmaps::AddMaps writes it, never maps.json itself).
        std::int64_t loads = -1;
        if (const auto f = e.find("fan"); f != e.end()) {
            if (!f->is_object()) {
                d.Error("field 'fan' must be an object");
            } else {
                const Diag fd = d.Sub(" fan");
                CheckKeys(fd, *f, {"maker", "hourglasses", "cult"});
                MapDef::Fan fan;
                GetString(fd, *f, "maker", fan.maker, false);
                GetIntRange(fd, *f, "hourglasses", fan.hourglasses, false, 0, 1000);
                GetBool(fd, *f, "cult", fan.cult, false);
                map.fan = std::move(fan);
            }
            GetInt(d, e, "loads", loads, true);
            if (stage < fanmaps::kFirstKey || stage > fanmaps::kLastKey || loads < 0 || loads >= fanmaps::kStages) {
                d.Error("a fan map's 'stage' must be its key, " + std::to_string(fanmaps::kFirstKey) + " to " + std::to_string(fanmaps::kLastKey) +
                        ", and its 'loads' the Mercenaries stage it is made over");
            } else {
                map.loads = static_cast<int>(loads);
            }
        // A yard of a longer campaign stage: its own key, the stage it loads, its bounds (MapDef::loads, area).
        } else if (GetInt(d, e, "loads", loads, false)) {
            // The same chapter as its key: the engine's own chapter checks then read the key's as the loaded stage's. Under 30
            // in it, the keys an online run's packets can name (adapters/re5/src/online_maps.h IsCampaign).
            const auto campaign = [](std::int64_t s) { return s >= 100 && s < 800 && s / 100 != 4 && s % 100 < 30; };
            if (!campaign(stage) || !campaign(loads) || loads / 100 != stage / 100 || loads == stage) {
                d.Error("field 'loads' must be another campaign stage of the same chapter as 'stage', both under its number 30");
            } else {
                map.loads = static_cast<int>(loads);
            }
        }
        if (const auto a = e.find("area"); a != e.end()) {
            const bool numbers = a->is_array() && a->size() == 6 && std::all_of(a->begin(), a->end(), [](const json& v) { return v.is_number(); });
            if (!numbers || (*a)[0].get<double>() >= (*a)[3].get<double>() || (*a)[1].get<double>() >= (*a)[4].get<double>() ||
                (*a)[2].get<double>() >= (*a)[5].get<double>()) {
                d.Error("field 'area' must be [min x, min y, min z, max x, max y, max z]");
            } else {
                MapDef::Area area;
                for (std::size_t k = 0; k < 3; ++k) {
                    area.min[k] = (*a)[k].get<double>();
                    area.max[k] = (*a)[k + 3].get<double>();
                }
                map.area = area;
            }
        }
        std::int64_t pack = 0;
        if (GetInt(d, e, "pack", pack, false) && (pack < 0 || pack > 99)) d.Error("field 'pack' must be 0..99");
        map.pack = static_cast<int>(pack);
        GetString(d, e, "home_of", map.home_of, false);
        std::int64_t maxAlive = 8;
        if (GetInt(d, e, "max_alive", maxAlive, false) && (maxAlive < 1 || maxAlive > 40)) d.Error("field 'max_alive' must be 1..40");
        map.max_alive = static_cast<int>(maxAlive);
        GetBool(d, e, "narrow", map.narrow, false);
        if (GetNumber(d, e, "min_player_distance", map.min_player_distance, false) && map.min_player_distance < 0) {
            d.Error("field 'min_player_distance' must be >= 0");
        }
        if (GetNumber(d, e, "max_player_distance", map.max_player_distance, false) && map.max_player_distance < 0) {
            d.Error("field 'max_player_distance' must be >= 0");
        }
        if (GetNumber(d, e, "special_after", map.special_after, false) && (map.special_after < 0 || map.special_after > 1)) {
            d.Error("field 'special_after' must be 0..1");
        }
        std::int64_t maxSpecials = 1;
        if (GetInt(d, e, "max_specials", maxSpecials, false) && (maxSpecials < 0 || maxSpecials > 10)) d.Error("field 'max_specials' must be 0..10");
        map.max_specials = static_cast<int>(maxSpecials);
        if (const json* pts = ListField(d, e, "points")) {
            for (const json& p : *pts) {
                if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) {
                    d.Error("every point must be [x, y, z]");
                    continue;
                }
                map.points.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
            }
            if (map.points.empty()) d.Error("needs at least one spawn point");
        }
        if (const auto preload = e.find("preload"); preload != e.end()) {
            if (!preload->is_array()) d.Error("field 'preload' must be a list of archive names");
            for (const json& p : preload->is_array() ? *preload : json::array()) {
                const std::string name = p.is_string() ? p.get<std::string>() : std::string();
                if (name.empty() || name.size() > 48 ||
                    !std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) {
                    d.Error("every preload entry must be an archive name (letters, digits, _)");
                    continue;
                }
                map.preload.push_back(name);
            }
        }
        if (const auto layouts = e.find("layouts"); layouts != e.end()) {
            if (!layouts->is_array()) d.Error("field 'layouts' must be a list of layout names");
            for (const json& p : layouts->is_array() ? *layouts : json::array()) {
                const std::string name = p.is_string() ? p.get<std::string>() : std::string();
                if (name.empty() || name.size() > 48 ||
                    !std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) {
                    d.Error("every layouts entry must be a layout name (letters, digits, _)");
                    continue;
                }
                map.layouts.push_back(name);
            }
        }
        if (const auto hide = e.find("hide_models"); hide != e.end()) {
            if (!hide->is_array()) d.Error("field 'hide_models' must be a list of model names");
            for (const json& p : hide->is_array() ? *hide : json::array()) {
                const std::string name = p.is_string() ? p.get<std::string>() : std::string();
                if (name.size() < 4 || name.size() > 64 ||
                    !std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) {
                    d.Error("every hide_models entry must be a set record name or its start (letters, digits, _; 4 or more)");
                    continue;
                }
                map.hide_models.push_back(name);
            }
        }
        if (const auto blocks = e.find("no_jump_down"); blocks != e.end()) {
            if (!blocks->is_array()) d.Error("field 'no_jump_down' must be a list of {at, radius}");
            for (const json& b : blocks->is_array() ? *blocks : json::array()) {
                const json* at = b.is_object() ? Get(b, "at") : nullptr;
                const json* radius = b.is_object() ? Get(b, "radius") : nullptr;
                if (at == nullptr || !at->is_array() || at->size() != 3 || !(*at)[0].is_number() || !(*at)[1].is_number() ||
                    !(*at)[2].is_number() || radius == nullptr || !radius->is_number() || radius->get<double>() <= 0.0 ||
                    radius->get<double>() > 20000.0) {
                    d.Error("every no_jump_down entry must be {\"at\": [x, y, z], \"radius\": 0..20000}");
                    continue;
                }
                MapDef::JumpBlock jb;
                jb.at = {(*at)[0].get<double>(), (*at)[1].get<double>(), (*at)[2].get<double>()};
                jb.radius = radius->get<double>();
                map.no_jump_down.push_back(jb);
            }
        }
        if (const auto small = e.find("small_only_points"); small != e.end()) {
            if (!small->is_array()) d.Error("field 'small_only_points' must be a list of [x, y, z]");
            for (const json& p : small->is_array() ? *small : json::array()) {
                if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) {
                    d.Error("every small_only_points entry must be [x, y, z]");
                    continue;
                }
                map.small_only_points.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
            }
        }
        if (const auto special = e.find("special_points"); special != e.end()) {
            if (!special->is_array()) d.Error("field 'special_points' must be a list of [x, y, z]");
            for (const json& p : special->is_array() ? *special : json::array()) {
                if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) {
                    d.Error("every special_points entry must be [x, y, z]");
                    continue;
                }
                map.special_points.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
            }
        }
        if (const auto chests = e.find("chests"); chests != e.end()) {
            if (!chests->is_array()) d.Error("field 'chests' must be a list of [x, y, z]");
            for (const json& p : chests->is_array() ? *chests : json::array()) {
                if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) {
                    d.Error("every chest must be [x, y, z]");
                    continue;
                }
                map.chests.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
            }
        }
        if (const auto boss = e.find("boss"); boss != e.end()) {
            const Diag bd = d.Sub(" boss");
            if (!boss->is_object()) {
                bd.Error("must be an object");
            } else {
                MapBoss b;
                ParseMapBoss(bd, *boss, b);
                map.boss = std::move(b);
            }
        }
        // A boss map spawns only its boss: its roster is optional.
        if (const json* roster = map.boss && !e.contains("roster") ? nullptr : ListField(d, e, "roster")) {
            for (const json& r : *roster) {
                const Diag rd = d.Sub(" roster entry");
                if (!r.is_object()) {
                    rd.Error("must be an object");
                    continue;
                }
                CheckKeys(rd, r, {"class", "arms", "profiles", "min_tier", "weight", "special", "ground", "max_alive", "offline", "look",
                                  "montages"});
                MapEnemy enemy;
                GetString(rd, r, "class", enemy.unit_class, true);
                if (enemy.unit_class.rfind("uEm", 0) != 0) rd.Error("class must be an enemy class (uEm..)");
                if (const auto arms = r.find("arms"); arms != r.end()) {
                    if (!arms->is_array()) {
                        rd.Error("arms must be an array of weapon ids");
                    } else {
                        for (const json& a : *arms) {
                            if (a.is_number_integer()) enemy.arms.push_back(a.get<std::int64_t>());
                            else rd.Error("arms must contain integers");
                        }
                    }
                }
                if (const auto profiles = r.find("profiles"); profiles != r.end()) {
                    if (!profiles->is_array()) {
                        rd.Error("profiles must be an array");
                    } else {
                        for (const json& p : *profiles) {
                            const Diag pd = rd.Sub(" profile");
                            if (!p.is_object()) {
                                pd.Error("must be an object");
                                continue;
                            }
                            CheckKeys(pd, p, {"weight", "fields"});
                            EnemyProfile profile;
                            if (GetNumber(pd, p, "weight", profile.weight, false) && profile.weight < 0) pd.Error("weight must be >= 0");
                            const auto fields = p.find("fields");
                            if (fields == p.end() || !fields->is_object()) {
                                pd.Error("needs a 'fields' object");
                                continue;
                            }
                            for (const auto& [name, value] : fields->items()) {
                                const bool identifier = !name.empty() && std::all_of(name.begin(), name.end(), [](char c) {
                                    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
                                });
                                if (!identifier) pd.Error("field name '" + name + "' must be lower_case");
                                else if (!value.is_number()) pd.Error("field '" + name + "' must be a number");
                                else profile.fields.emplace_back(name, value.get<double>());
                            }
                            enemy.profiles.push_back(std::move(profile));
                        }
                    }
                }
                if (const auto montages = r.find("montages"); montages != r.end()) {
                    // MapEnemy::montages: the game's own looks (mMontageNo) for a class that has no random one.
                    if (!montages->is_array() || montages->empty()) {
                        rd.Error("montages must be a non-empty array of look numbers");
                    } else {
                        for (const json& m : *montages) {
                            if (m.is_number_integer() && m.get<std::int64_t>() >= 0 && m.get<std::int64_t>() <= 255) {
                                enemy.montages.push_back(m.get<std::int64_t>());
                            } else {
                                rd.Error("montages must contain look numbers 0..255");
                            }
                        }
                    }
                }
                std::int64_t tier = 1;
                if (GetInt(rd, r, "min_tier", tier, false) && tier < 1) rd.Error("min_tier must be >= 1");
                enemy.min_tier = static_cast<int>(tier);
                if (GetNumber(rd, r, "weight", enemy.weight, false) && enemy.weight < 0) rd.Error("weight must be >= 0");
                GetBool(rd, r, "special", enemy.special, false);
                GetBool(rd, r, "ground", enemy.ground, false);
                GetBool(rd, r, "offline", enemy.offline, false);
                GetBool(rd, r, "look", enemy.look, false);
                if (enemy.look && enemy.montages.empty()) {
                    // The Kijuju Town looks spawned with the descriptor's random look stood in a T-pose with no lower body:
                    // without the list, every profile that can be picked names a look of its own (not -1, the random one).
                    const auto named = [](const EnemyProfile& p) {
                        return p.weight <= 0.0 || std::any_of(p.fields.begin(), p.fields.end(), [](const auto& f) {
                                   return f.first == "montage" && f.second >= 0.0;
                               });
                    };
                    if (enemy.profiles.empty() || !std::all_of(enemy.profiles.begin(), enemy.profiles.end(), named)) {
                        rd.Error("a look needs its montages (the game's own looks of " + enemy.unit_class + ")");
                    }
                }
                std::int64_t enemyMax = 0;
                if (GetInt(rd, r, "max_alive", enemyMax, false) && (enemyMax < 0 || enemyMax > 40)) rd.Error("max_alive must be 0..40");
                enemy.max_alive = static_cast<int>(enemyMax);
                map.roster.push_back(std::move(enemy));
            }
            if (map.roster.empty()) d.Error("needs at least one roster entry");
        }
        if (std::any_of(out.begin(), out.end(), [&](const MapDef& o) { return o.id == map.id || o.stage == map.stage; })) {
            d.Error("duplicate map id or stage");
        }
        // Whoever appears outside the yard would be where the player may not go.
        if (map.area) {
            const auto inside = [&](const std::array<double, 3>& p) { return map.area->Holds(p[0], p[1], p[2]); };
            const auto all = [&](const std::vector<std::array<double, 3>>& list) { return std::all_of(list.begin(), list.end(), inside); };
            if (!map.start || !inside(*map.start) || (map.start2 && !inside(*map.start2))) d.Error("a map with an 'area' needs its start inside it");
            if (!all(map.points) || !all(map.small_only_points) || !all(map.special_points) || !all(map.chests)) d.Error("every point and chest of a map with an 'area' must be inside it");
        }
        // The water's own rules: a spot, and those who use it are regular ones of the map that are not bound to the ground.
        if (const auto w = e.find("water"); w != e.end()) {
            const Diag wd = d.Sub(" water");
            MapDef::Water water;
            if (!w->is_object()) {
                wd.Error("must be an object");
            } else {
                CheckKeys(wd, *w, {"points", "classes", "share", "attribute"});
                const json* spots = ListField(wd, *w, "points");
                for (const json& p : spots != nullptr ? *spots : json::array()) {
                    if (!p.is_array() || p.size() != 3 || !p[0].is_number() || !p[1].is_number() || !p[2].is_number()) {
                        wd.Error("every point must be [x, y, z]");
                        continue;
                    }
                    water.points.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
                    const auto& at = water.points.back();
                    if (map.area && !map.area->Holds(at[0], at[1], at[2])) {
                        wd.Error("every point must be inside the map's area (its height too: who steps in there is not sent back)");
                    }
                }
                if (water.points.empty()) wd.Error("needs at least one point");
                const json* who = ListField(wd, *w, "classes");
                for (const json& c : who != nullptr ? *who : json::array()) {
                    const std::string name = c.is_string() ? c.get<std::string>() : std::string();
                    const bool fits = std::any_of(map.roster.begin(), map.roster.end(), [&](const MapEnemy& r) { return r.unit_class == name; }) &&
                                      std::none_of(map.roster.begin(), map.roster.end(),
                                                   [&](const MapEnemy& r) { return r.unit_class == name && (r.special || r.ground); });
                    if (!fits) {
                        wd.Error("every class must be a regular one of the map's roster, neither special nor ground");
                        continue;
                    }
                    water.classes.push_back(name);
                }
                if (water.classes.empty()) wd.Error("needs at least one class");
                if (GetNumber(wd, *w, "share", water.share, true) && (water.share <= 0.0 || water.share > 1.0)) wd.Error("field 'share' must be over 0, up to 1");
                GetIntRange(wd, *w, "attribute", water.attribute, false, 0, 0x7FFFFFFF);
                map.water = std::move(water);
            }
        }
        if (!map.home_of.empty() &&
            std::none_of(map.roster.begin(), map.roster.end(), [&](const MapEnemy& r) { return r.unit_class == map.home_of; })) {
            d.Error("field 'home_of' must be a class of its roster");
        }
        out.push_back(std::move(map));
    }
}

void ParseLoadouts(const Diag& file, const json& doc, LoadoutConfig& out) {
    CheckKeys(file, doc, {"schema_version", "budget", "default_weapon_cost", "max_items", "weapon_cost", "equipment", "values"});
    if (GetInt(file, doc, "budget", out.budget, false) && out.budget < 0) file.Error("field 'budget' must be >= 0");
    std::int64_t max_items = 0;
    if (GetInt(file, doc, "max_items", max_items, false) && (max_items < 0 || max_items > 24)) {
        file.Error("field 'max_items' must be 0..24");
    }
    out.max_items = static_cast<int>(max_items);
    if (GetInt(file, doc, "default_weapon_cost", out.default_weapon_cost, false) && out.default_weapon_cost < 0) {
        file.Error("field 'default_weapon_cost' must be >= 0");
    }
    if (const auto costs = doc.find("weapon_cost"); costs != doc.end()) {
        if (!costs->is_object()) {
            file.Error("field 'weapon_cost' must be an object of category -> points");
        } else {
            for (const auto& item : costs->items()) {
                if (!ParseWeaponCategory(item.key())) file.Error("weapon_cost: unknown category " + Q(item.key()));
                if (!item.value().is_number_integer() || item.value().get<std::int64_t>() < 0) {
                    file.Error("weapon_cost " + Q(item.key()) + " must be a non-negative integer");
                    continue;
                }
                out.weapon_cost[item.key()] = item.value().get<std::int64_t>();
            }
        }
    }
    const json* list = ListField(file, doc, "equipment");
    if (list == nullptr) return;
    for (std::size_t i = 0; i < list->size(); ++i) {
        const json& e = (*list)[i];
        Diag d = file.Sub(": equipment[" + std::to_string(i) + "]");
        if (!e.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        EquipmentDef item;
        if (!ReadId(d, e, item.id)) continue;
        d = file.Sub(": equipment " + Q(item.id));
        CheckKeys(d, e, {"id", "name", "cost", "max", "game_item", "price", "bundle", "for_weapons"});
        GetString(d, e, "name", item.name, true);
        GetStringList(d, e, "for_weapons", item.for_weapons, false);
        if (GetInt(d, e, "cost", item.cost, true) && item.cost < 0) d.Error("field 'cost' must be >= 0");
        if (GetInt(d, e, "price", item.price, false) && item.price < 0) d.Error("field 'price' must be >= 0");
        std::int64_t bundle = 1;
        if (GetInt(d, e, "bundle", bundle, false) && (bundle < 1 || bundle > 99)) d.Error("field 'bundle' must be 1..99");
        item.bundle = static_cast<int>(bundle);
        if (GetInt(d, e, "game_item", item.game_item, false) && item.game_item < 0) {
            d.Error("field 'game_item' must be >= 0");
        }
        if (item.price > 0 && item.game_item < 0) d.Error("a priced item needs a game_item");
        std::int64_t max = 1;
        if (GetInt(d, e, "max", max, false) && (max < 1 || max > 99)) d.Error("field 'max' must be 1..99");
        item.max_count = static_cast<int>(max);
        if (std::any_of(out.equipment.begin(), out.equipment.end(), [&](const EquipmentDef& o) { return o.id == item.id; })) {
            d.Error("duplicate equipment id");
        }
        out.equipment.push_back(std::move(item));
    }
    // What a unit of an item the shop never sells is worth (rm::ItemValueDef): not one the catalog prices, never twice.
    if (doc.find("values") == doc.end()) return;
    const json* values = ListField(file, doc, "values");
    if (values == nullptr) return;
    for (std::size_t i = 0; i < values->size(); ++i) {
        const json& v = (*values)[i];
        Diag d = file.Sub(": values[" + std::to_string(i) + "]");
        if (!v.is_object()) {
            d.Error("entry must be an object");
            continue;
        }
        CheckKeys(d, v, {"game_item", "name", "price"});
        ItemValueDef value;
        if (GetInt(d, v, "game_item", value.game_item, true) && value.game_item < 0) d.Error("field 'game_item' must be >= 0");
        GetString(d, v, "name", value.name, true);
        if (GetInt(d, v, "price", value.price, true) && value.price < 0) d.Error("field 'price' must be >= 0");
        if (std::any_of(out.equipment.begin(), out.equipment.end(),
                        [&](const EquipmentDef& e) { return e.game_item == value.game_item && e.price > 0; })) {
            d.Error("the catalog (equipment) prices this item already");
        }
        if (out.FindValue(value.game_item) != nullptr) d.Error("duplicate game_item");
        out.values.push_back(std::move(value));
    }
}


// The New Enemies workshop's sections (2026-12-12): plagas, variants, enemy_mods, enemy_notes, flash_grenades.
bool IsEnemyClass(std::string_view c) { return c.size() == 5 && c.rfind("uEm", 0) == 0; }

void GetClassSet(const Diag& d, const json& obj, std::string_view key, StringSet& out, bool required) {
    std::vector<std::string> list;
    if (!GetStringList(d, obj, key, list, required)) return;
    for (const std::string& c : list) {
        if (!IsEnemyClass(c)) d.Error("field " + Q(key) + ": " + Q(c) + " is no enemy class (uEmNN)");
        else out.insert(c);
    }
}

void GetLevelList(const Diag& d, const json& obj, std::string_view key, std::vector<int>& out, int hi) {
    const json* v = Get(obj, key);
    if (v == nullptr) return;
    if (!v->is_array()) {
        d.Error("field " + Q(key) + " must be an array of whole numbers, threat level 1 first");
        return;
    }
    for (const json& n : *v) {
        if (!n.is_number_integer() || n.get<int>() < 0 || n.get<int>() > hi) {
            d.Error("field " + Q(key) + " must hold whole numbers in [0, " + std::to_string(hi) + "]");
            out.clear();
            return;
        }
        out.push_back(n.get<int>());
    }
}

bool IsAffix(std::string_view a) {
    return a == "armored" || a == "swift" || a == "regenerating" || a == "vampiric" || a == "volatile";
}

// Nightmare bosses (EconomyConfig::Nightmare); their classes are checked once everything is read.
void ParseNightmare(const Diag& d, const json& s, EconomyConfig::Nightmare& n) {
    CheckKeys(d, s, {"_comment", "enabled", "name", "mutators", "swift_speed", "burn_seconds", "escort", "last_stand", "hunter", "own", "pay",
                     "mixed_after", "only_from"});
    GetBool(d, s, "enabled", n.enabled, false);
    GetString(d, s, "name", n.name, false);
    const auto number = [](const Diag& at, const json& o, std::string_view key, double& out, double lo, double hi) {
        if (GetNumber(at, o, key, out, false)) CheckRange(at, key, out, lo, hi);
    };
    const auto enemy = [](const Diag& at, std::string_view key, const std::string& cls) {
        if (!cls.empty() && cls.rfind("uEm", 0) != 0) at.Error(std::string(key) + " " + Q(cls) + " is no enemy class (uEm..)");
    };
    const auto object = [&](const json& o, std::string_view key) -> const json* {
        const json* v = Get(o, key);
        if (v != nullptr && !v->is_object()) {
            d.Error("field " + Q(std::string(key)) + " must be an object");
            return nullptr;
        }
        return v;
    };
    if (const json* list = Get(s, "mutators")) {
        if (!list->is_array()) {
            d.Error("field \"mutators\" must be an array");
        } else {
            for (const json& m : *list) {
                const Diag md = d.Sub(": mutators");
                if (!m.is_object()) {
                    md.Error("each must be an object of id, name and text");
                    continue;
                }
                CheckKeys(md, m, {"id", "name", "text", "never"});
                EconomyConfig::Nightmare::Mutator one;
                GetString(md, m, "id", one.id, true);
                GetString(md, m, "name", one.name, true);
                GetString(md, m, "text", one.text, true);
                std::vector<std::string> never;
                GetStringList(md, m, "never", never, false);
                for (const std::string& c : never) {
                    enemy(md, "never", c);
                    one.never.insert(c);
                }
                if (std::find(std::begin(nightmare::kMutators), std::end(nightmare::kMutators), one.id) == std::end(nightmare::kMutators))
                    md.Error(Q(one.id) + " is no mutator the mod has");
                else if (n.Find(one.id) != nullptr) md.Error(Q(one.id) + " is listed twice");
                else n.mutators.push_back(std::move(one));
            }
        }
    }
    number(d, s, "swift_speed", n.swift_speed, 1.0, 3.0);
    number(d, s, "burn_seconds", n.burn_seconds, 0.0, 20.0);
    if (const json* e = object(s, "escort")) {
        const Diag ed = d.Sub(": escort");
        CheckKeys(ed, *e, {"class", "count", "at"});
        GetString(ed, *e, "class", n.escort_class, true);
        enemy(ed, "class", n.escort_class);
        GetIntRange(ed, *e, "count", n.escort_count, false, 1, 12);
        if (const json* at = Get(*e, "at")) {
            double last = 1.0;
            bool ok = at->is_array();
            for (const json& v : ok ? *at : json::array()) {
                ok = ok && v.is_number() && v.get<double>() > 0.0 && v.get<double>() < last;
                if (!ok) break;
                last = v.get<double>();
                n.escort_at.push_back(last);
            }
            if (!ok) ed.Error("field \"at\" must be an array of falling shares in (0, 1)");
        }
    }
    if (const json* l = object(s, "last_stand")) {
        const Diag ld = d.Sub(": last_stand");
        CheckKeys(ld, *l, {"at", "speed"});
        number(ld, *l, "at", n.last_stand_at, 0.01, 0.95);
        number(ld, *l, "speed", n.last_stand_speed, 1.0, 3.0);
    }
    GetString(d, s, "hunter", n.hunter_class, false);
    enemy(d, "hunter", n.hunter_class);
    if (const json* list = Get(s, "own")) {
        if (!list->is_array()) {
            d.Error("field \"own\" must be an array");
        } else {
            for (const json& o : *list) {
                const Diag od = d.Sub(": own");
                if (!o.is_object()) {
                    od.Error("each must be an object of boss and text");
                    continue;
                }
                CheckKeys(od, o, {"boss", "text", "second", "crew", "tuning"});
                EconomyConfig::Nightmare::Own one;
                GetString(od, o, "boss", one.boss, true);
                enemy(od, "boss", one.boss);
                GetString(od, o, "text", one.text, true);
                if (const json* b = Get(o, "second"); b != nullptr && b->is_object()) {
                    const Diag bd = od.Sub(": second");
                    CheckKeys(bd, *b, {"class", "name", "hp", "damage", "left_speed", "tint", "after", "line", "tuning"});
                    GetString(bd, *b, "class", one.second_class, true);
                    enemy(bd, "class", one.second_class);
                    GetString(bd, *b, "name", one.second_name, true);
                    number(bd, *b, "hp", one.second_hp, 0.05, 2.0);
                    number(bd, *b, "damage", one.second_damage, 0.05, 2.0);
                    number(bd, *b, "left_speed", one.left_speed, 1.0, 3.0);
                    // Its tint: true (Jill's clone's violet, "clone"), false, or a kind by name.
                    if (const json* t = Get(*b, "tint"); t != nullptr && t->is_boolean()) {
                        one.second_tint = t->get<bool>() ? "clone" : "";
                    } else if (t != nullptr && t->is_string()) {
                        one.second_tint = t->get<std::string>();
                        if (one.second_tint != "clone" && one.second_tint != "ash") bd.Error("tint must be true, false, \"clone\" or \"ash\"");
                    } else if (t != nullptr) {
                        bd.Error("tint must be true, false, \"clone\" or \"ash\"");
                    }
                    GetString(bd, *b, "after", one.second_after, false);
                    if (!one.second_after.empty() && one.second_after != "climb") bd.Error("after must be \"climb\" (or left out: with the boss)");
                    GetString(bd, *b, "line", one.second_line, false);
                    if (const json* t = Get(*b, "tuning")) ParseBossTuning(bd, *t, one.second_tuning);
                    if (one.SecondTuning("range_near", 0.0) > 0.0 && one.SecondTuning("range_far", 1.0e9) <= one.SecondTuning("range_near", 0.0))
                        bd.Error("tuning range_far must be more than range_near");
                } else if (b != nullptr) {
                    od.Error("field \"second\" must be an object");
                }
                if (const json* c = Get(o, "crew"); c != nullptr && c->is_object()) {
                    const Diag cd = od.Sub(": crew");
                    CheckKeys(cd, *c, {"class", "alive", "refill", "paid", "ammo", "packs", "first", "line", "warn", "finish"});
                    GetString(cd, *c, "class", one.crew_class, true);
                    enemy(cd, "class", one.crew_class);
                    GetIntRange(cd, *c, "alive", one.crew_alive, true, 1, 12);
                    number(cd, *c, "refill", one.crew_refill, 0.0, 120.0);
                    GetIntRange(cd, *c, "paid", one.crew_paid, false, 0, 200);
                    number(cd, *c, "ammo", one.crew_ammo, 0.0, 10.0);
                    GetBool(cd, *c, "packs", one.crew_packs, false);
                    number(cd, *c, "first", one.crew_first, 0.0, 300.0);
                    GetString(cd, *c, "line", one.crew_line, false);
                    number(cd, *c, "warn", one.crew_warn, 0.0, 30.0);
                    GetBool(cd, *c, "finish", one.crew_finish, false);
                    if (!one.crew_packs && (Get(*c, "first") != nullptr || Get(*c, "line") != nullptr || Get(*c, "warn") != nullptr))
                        cd.Error("first, line and warn are for packs (\"packs\": true)");
                    if (one.crew_packs && one.crew_warn > 0.0 && one.crew_line.empty()) cd.Error("warn needs a line to say");
                } else if (c != nullptr) {
                    od.Error("field \"crew\" must be an object");
                }
                if (const json* t = Get(o, "tuning")) ParseBossTuning(od, *t, one.tuning);
                if (n.OwnOf(one.boss) != nullptr) od.Error(Q(one.boss) + " is listed twice");
                else n.own.push_back(std::move(one));
            }
        }
    }
    if (const json* p = object(s, "pay")) {
        const Diag pd = d.Sub(": pay");
        CheckKeys(pd, *p, {"reward_mult", "floor", "keys", "run_perks", "last_credits_mult"});
        number(pd, *p, "reward_mult", n.pay.reward_mult, 1.0, 10.0);
        if (GetString(pd, *p, "floor", n.pay.floor, false) && !ParseRarity(n.pay.floor)) pd.Error("floor " + Q(n.pay.floor) + " is no rarity");
        GetIntRange(pd, *p, "keys", n.pay.keys, false, 0, 10);
        GetIntRange(pd, *p, "run_perks", n.pay.run_perks, false, 0, 6);
        number(pd, *p, "last_credits_mult", n.pay.last_credits_mult, 1.0, 10.0);
    }
    GetIntRange(d, s, "mixed_after", n.mixed_after, false, 0, 1000);
    GetIntRange(d, s, "only_from", n.only_from, false, 0, 1000);
    if (n.enabled && n.mutators.empty()) d.Error("enabled needs at least one mutator");
    if (n.Find(nightmare::kEscort) != nullptr && (n.escort_class.empty() || n.escort_at.empty())) d.Error("the escort mutator needs \"escort\" with a class and \"at\"");
    if (n.Find(nightmare::kHunter) != nullptr && n.hunter_class.empty()) d.Error("the hunter mutator needs \"hunter\"");
}

// Project Bingo's numbers (EconomyConfig::ProjectBingo); its map, length and friends are checked once everything is read.
void ParseProjectBingo(const Diag& d, const json& s, EconomyConfig::ProjectBingo& pb) {
    CheckKeys(d, s, {"_comment", "enabled", "mod", "cult", "sisters", "giant"});
    GetBool(d, s, "enabled", pb.enabled, true);
    const auto part = [&](const char* name) -> const json* {
        const json* p = Get(s, name);
        if (p == nullptr) d.Error("missing required field '" + std::string(name) + "'");
        else if (!p->is_object()) d.Error("field \"" + std::string(name) + "\" must be an object");
        else return p;
        return nullptr;
    };
    const auto number = [](const Diag& nd, const json& j, const char* key, double& out, double lo, double hi) {
        if (GetNumber(nd, j, key, out, true)) CheckRange(nd, key, out, lo, hi);
    };
    const auto enemy = [](const Diag& ed, const json& j, std::string& out) {
        if (GetString(ed, j, "class", out, true) && !IsEnemyClass(out)) ed.Error(Q(out) + " is no enemy class");
    };
    if (const json* m = part("mod")) {
        const Diag md = d.Sub(".mod");
        CheckKeys(md, *m, {"name", "author", "credits", "url", "drop_folder", "plugin"});
        GetString(md, *m, "name", pb.mod_name, true);
        GetString(md, *m, "author", pb.author, true);
        GetStringList(md, *m, "credits", pb.credits, true);
        GetString(md, *m, "url", pb.url, true);
        GetString(md, *m, "drop_folder", pb.drop_folder, true);
        GetString(md, *m, "plugin", pb.plugin, true);
    }
    if (const json* j = part("cult")) {
        const Diag cd = d.Sub(".cult");
        auto& c = pb.cult;
        CheckKeys(cd, *j, {"_comment", "name", "line", "line_away", "from_arena", "per_arenas", "chance", "reward_mult", "maps", "home_chance",
                           "mix_share", "class", "arms", "max_alive", "zealot_name", "leader_name", "hp_mult", "leader_hp_mult", "leader_weight",
                           "guard_radius", "guard_cut", "friends", "friend_chance"});
        GetString(cd, *j, "name", c.name, true);
        GetString(cd, *j, "line", c.line, true);
        GetString(cd, *j, "line_away", c.line_away, false);
        if (GetNumber(cd, *j, "home_chance", c.home_chance, false)) CheckRange(cd, "home_chance", c.home_chance, 0.0, 1.0);
        // A Zealot in every arena would be their arena without its name or pay.
        if (GetNumber(cd, *j, "mix_share", c.mix_share, false)) CheckRange(cd, "mix_share", c.mix_share, 0.0, 0.5);
        GetIntRange(cd, *j, "from_arena", c.from_arena, true, 2, 100);  // arena 1's stage loads before the run is made
        GetIntRange(cd, *j, "per_arenas", c.per_arenas, true, 1, 100);
        number(cd, *j, "chance", c.chance, 0.0, 1.0);
        number(cd, *j, "reward_mult", c.reward_mult, 1.0, 5.0);
        if (const json* maps = Get(*j, "maps")) {
            // A key no map has yet is no error: the fan maps' wait here for their card.
            if (!maps->is_array() || !std::all_of(maps->begin(), maps->end(), [](const json& k) { return k.is_number_integer(); })) {
                cd.Error("field \"maps\" must be an array of map keys");
            } else {
                for (const json& k : *maps) c.maps.push_back(k.get<int>());
            }
        }
        enemy(cd, *j, c.unit_class);
        if (const json* arms = Get(*j, "arms"); arms == nullptr || !arms->is_array() || arms->empty()) {
            cd.Error("field \"arms\" must be an array of weapon ids (hex strings)");
        } else {
            for (const json& a : *arms) {
                const std::string text = a.is_string() ? a.get<std::string>() : std::string();
                char* end = nullptr;
                const unsigned long id = std::strtoul(text.c_str(), &end, 16);
                if (text.rfind("0x", 0) != 0 || end == nullptr || *end != '\0' || id == 0) cd.Error("arms: " + Q(text) + " is no hex id (\"0x7015F\")");
                else c.arms.push_back(static_cast<std::int64_t>(id));
            }
        }
        GetIntRange(cd, *j, "max_alive", c.max_alive, false, 0, 40);
        GetString(cd, *j, "zealot_name", c.zealot_name, true);
        GetString(cd, *j, "leader_name", c.leader_name, true);
        number(cd, *j, "hp_mult", c.hp_mult, 0.1, 10.0);
        number(cd, *j, "leader_hp_mult", c.leader_hp_mult, 0.1, 10.0);
        number(cd, *j, "leader_weight", c.leader_weight, 0.0, 10.0);
        number(cd, *j, "guard_radius", c.guard_radius, 0.0, 10000.0);
        number(cd, *j, "guard_cut", c.guard_cut, 0.0, 0.9);
        GetStringList(cd, *j, "friends", c.friends, false);
        if (GetNumber(cd, *j, "friend_chance", c.friend_chance, false)) CheckRange(cd, "friend_chance", c.friend_chance, 0.0, 1.0);
    }
    if (const json* j = part("sisters")) {
        const Diag sd = d.Sub(".sisters");
        auto& x = pb.sisters;
        CheckKeys(sd, *j, {"_comment", "name", "line", "from_level", "chance", "at", "min_span", "class", "hp", "enrage_speed"});
        GetString(sd, *j, "name", x.name, true);
        GetString(sd, *j, "line", x.line, true);
        GetIntRange(sd, *j, "from_level", x.from_level, true, 1, 10);
        number(sd, *j, "chance", x.chance, 0.0, 1.0);
        number(sd, *j, "at", x.at, 0.0, 1.0);
        number(sd, *j, "min_span", x.min_span, 0.0, 100000.0);
        enemy(sd, *j, x.unit_class);
        GetIntRange(sd, *j, "hp", x.hp, true, 1, 32000);
        number(sd, *j, "enrage_speed", x.enrage_speed, 1.0, 3.0);
    }
    if (const json* j = part("giant")) {
        const Diag gd = d.Sub(".giant");
        auto& g = pb.giant;
        CheckKeys(gd, *j, {"_comment", "key", "map", "length", "class", "name", "article", "line", "music", "hp", "points", "shot_share", "cut_share", "kneel_mult", "retry_mult",
                           "parasite_hp"});
        GetIntRange(gd, *j, "key", g.key, true, 8, 99);  // no Mercenaries stage (0..7) and no campaign area (100 and up)
        GetIntRange(gd, *j, "map", g.map, true, 0, 9999);
        GetString(gd, *j, "length", g.length, true);
        enemy(gd, *j, g.unit_class);
        GetString(gd, *j, "name", g.name, true);
        GetString(gd, *j, "article", g.article, false);
        GetString(gd, *j, "line", g.line, true);
        GetString(gd, *j, "music", g.music, false);
        GetIntRange(gd, *j, "hp", g.hp, true, 1, 32000);
        if (const json* points = Get(*j, "points")) {
            for (const json& p : points->is_array() ? *points : json::array()) {
                if (p.is_array() && p.size() == 3 && std::all_of(p.begin(), p.end(), [](const json& v) { return v.is_number(); })) {
                    g.points.push_back({p[0].get<double>(), p[1].get<double>(), p[2].get<double>()});
                } else {
                    gd.Error("points must be [x, y, z] numbers");
                }
            }
        }
        number(gd, *j, "shot_share", g.shot_share, 0.01, 1.0);
        number(gd, *j, "cut_share", g.cut_share, 0.05, 1.0);
        number(gd, *j, "kneel_mult", g.kneel_mult, 0.01, 10.0);
        number(gd, *j, "retry_mult", g.retry_mult, 0.01, 1.0);
        GetIntRange(gd, *j, "parasite_hp", g.parasite_hp, true, 1, 8000);
    }
}

void ParseFanMaps(const Diag& d, const json& s, EconomyConfig::FanMaps& fm) {
    CheckKeys(d, s, {"_comment", "enabled", "without_4gb_patch", "floor_items", "known"});
    GetBool(d, s, "enabled", fm.enabled, true);
    if (const json* w = Section(d, s, "without_4gb_patch")) {
        const Diag wd = d.Sub(".without_4gb_patch");
        CheckKeys(wd, *w, {"file_mb", "textures_mb", "heap_mb"});
        if (GetNumber(wd, *w, "file_mb", fm.plain_file_mb, true)) CheckRange(wd, "file_mb", fm.plain_file_mb, 0.0, 4000.0);
        if (GetNumber(wd, *w, "textures_mb", fm.plain_textures_mb, true)) CheckRange(wd, "textures_mb", fm.plain_textures_mb, 0.0, 4000.0);
        if (GetNumber(wd, *w, "heap_mb", fm.plain_heap_mb, true)) CheckRange(wd, "heap_mb", fm.plain_heap_mb, 0.0, 4000.0);
    }
    if (const json* f = Section(d, s, "floor_items")) {
        const Diag fd = d.Sub(".floor_items");
        CheckKeys(fd, *f, {"grenades", "herbs"});
        GetIntRange(fd, *f, "grenades", fm.floor_grenades, true, 0, 99);
        GetIntRange(fd, *f, "herbs", fm.floor_herbs, true, 0, 99);
    }
    const json* list = ListField(d, s, "known");
    for (const json& item : list != nullptr ? *list : json::array()) {
        if (!item.is_object()) {
            d.Error("each known map must be an object");
            continue;
        }
        EconomyConfig::FanMaps::Known k;
        GetString(d, item, "id", k.id, true);
        const Diag kd = d.Sub(" " + Q(k.id));
        CheckKeys(kd, item, {"_comment", "id", "name", "match", "cult", "mod"});
        GetString(kd, item, "name", k.name, true);
        GetString(kd, item, "match", k.match, false);
        GetBool(kd, item, "cult", k.cult, false);
        if (const json* mod = Section(kd, item, "mod")) {
            CheckKeys(kd, *mod, {"name", "author", "url", "drop_folder"});
            GetString(kd, *mod, "name", k.mod_name, true);
            GetString(kd, *mod, "author", k.author, true);
            GetString(kd, *mod, "url", k.url, true);
            GetString(kd, *mod, "drop_folder", k.drop_folder, true);
            const std::string number = k.Number();
            if (number.empty() || number.find_first_not_of("0123456789") != std::string::npos) kd.Error("mod.url must end with the page's number");
        }
        if (!IsValidId(k.id) || k.id.rfind("fan_", 0) != 0) kd.Error("id " + Q(k.id) + " must be a valid id that starts with fan_");
        else if (std::any_of(fm.known.begin(), fm.known.end(), [&](const auto& o) { return o.id == k.id; })) kd.Error("duplicate known map");
        else fm.known.push_back(std::move(k));
    }
}

// Nemesis as a boss (EconomyConfig::Nemesis): his arenas are checked against the maps, the ladder and the enemy mods once all
// of them are read (Content::LoadFromStrings).
void ParseNemesis(const Diag& d, const json& s, EconomyConfig::Nemesis& n) {
    CheckKeys(d, s, {"_comment", "enabled", "mod", "length", "key", "map", "arena_name", "look", "fan_key", "fan_map", "boss"});
    GetBool(d, s, "enabled", n.enabled, true);
    GetString(d, s, "mod", n.mod, true);
    GetString(d, s, "length", n.length, true);
    GetIntRange(d, s, "key", n.key, true, 0, 799);
    GetIntRange(d, s, "map", n.map, true, 0, 799);
    GetString(d, s, "arena_name", n.arena_name, false);
    GetString(d, s, "look", n.look, false);
    GetIntRange(d, s, "fan_key", n.fan_key, false, 0, 799);
    GetString(d, s, "fan_map", n.fan_map, false);
    if ((n.fan_key >= 0) != !n.fan_map.empty()) d.Error("fan_key and fan_map go together");
    if (n.fan_key >= 0 && n.fan_key == n.key) d.Error("fan_key must not be key");
    if (const json* b = Section(d, s, "boss")) ParseMapBoss(d.Sub(".boss"), *b, n.boss);
    if (n.boss.phases.size() > 3) d.Error(".boss: at most 3 phases (his knees between the acts)");
}

void ParseNewEnemies(const Diag& d, const json& doc, EconomyConfig& eco) {
    if (const json* s = Get(doc, "plagas"); s != nullptr && Section(d, doc, "plagas") != nullptr) {
        const Diag pd = d.Sub(": plagas");
        auto& pl = eco.plagas;
        CheckKeys(pd, *s, {"_comment", "enabled", "carriers", "chance_by_level", "forms", "extra_forms"});
        GetBool(pd, *s, "enabled", pl.enabled, false);
        GetClassSet(pd, *s, "carriers", pl.carriers, pl.enabled);
        GetIntRange(pd, *s, "extra_forms", pl.extra_forms, false, 0, 3);
        if (const json* c = Get(*s, "chance_by_level")) {
            if (!c->is_array()) pd.Error("field \"chance_by_level\" must be an array of chances, threat level 1 first");
            else {
                for (const json& v : *c) {
                    if (!v.is_number() || v.get<double>() < 0.0 || v.get<double>() > 1.0) {
                        pd.Error("field \"chance_by_level\" must hold chances in [0, 1]");
                        pl.chance_by_level.clear();
                        break;
                    }
                    pl.chance_by_level.push_back(v.get<double>());
                }
            }
        }
        if (const json* f = Get(*s, "forms")) {
            if (!f->is_array()) pd.Error("field \"forms\" must be an array of {type, class, name, from_level}");
            else {
                for (const json& item : *f) {
                    const Diag fd = pd.Sub(": forms");
                    if (!item.is_object()) {
                        fd.Error("each form must be an object");
                        continue;
                    }
                    CheckKeys(fd, item, {"type", "class", "name", "from_level"});
                    EconomyConfig::Plagas::Form form;
                    GetIntRange(fd, item, "type", form.type, true, 1, 8);
                    GetString(fd, item, "class", form.unit_class, true);
                    GetString(fd, item, "name", form.name, true);
                    GetIntRange(fd, item, "from_level", form.from_level, false, 1, 10);
                    if (form.type != 1 && form.type != 2 && form.type != 4 && form.type != 8) fd.Error("type must be 1, 2, 4 or 8 (mPlagaType)");
                    else if (!IsEnemyClass(form.unit_class)) fd.Error(Q(form.unit_class) + " is no enemy class");
                    else if (pl.FindType(form.type) != nullptr) fd.Error("type " + std::to_string(form.type) + " twice");
                    else pl.forms.push_back(std::move(form));
                }
            }
        }
        if (pl.enabled && (pl.forms.empty() || pl.chance_by_level.empty())) pd.Error("plagas need their forms and chance_by_level");
    }
    if (const json* s = Get(doc, "variants"); s != nullptr && Section(d, doc, "variants") != nullptr) {
        const Diag vd = d.Sub(": variants");
        auto& va = eco.variants;
        CheckKeys(vd, *s, {"_comment", "enabled", "from_arena", "chance", "kinds_by_level", "kinds"});
        GetBool(vd, *s, "enabled", va.enabled, false);
        GetIntRange(vd, *s, "from_arena", va.from_arena, false, 1, 50);
        if (GetNumber(vd, *s, "chance", va.chance, false)) CheckRange(vd, "chance", va.chance, 0.0, 1.0);
        GetLevelList(vd, *s, "kinds_by_level", va.kinds_by_level, 5);
        if (const json* list = Get(*s, "kinds")) {
            if (!list->is_array()) vd.Error("field \"kinds\" must be an array of kinds");
            else {
                for (const json& item : *list) {
                    const Diag kd = vd.Sub(": kinds");
                    if (!item.is_object()) {
                        kd.Error("each kind must be an object");
                        continue;
                    }
                    CheckKeys(kd, item, {"_comment", "id", "name", "text", "classes", "from_level", "fields", "hp_mult", "scale", "speed",
                                         "vampiric_heal", "blast"});
                    EconomyConfig::Variants::Kind k;
                    GetString(kd, item, "id", k.id, true);
                    GetString(kd, item, "name", k.name, true);
                    GetString(kd, item, "text", k.text, true);
                    GetClassSet(kd, item, "classes", k.classes, true);
                    GetIntRange(kd, item, "from_level", k.from_level, false, 1, 10);
                    if (GetNumber(kd, item, "hp_mult", k.hp_mult, false)) CheckRange(kd, "hp_mult", k.hp_mult, 0.1, 10.0);
                    if (GetNumber(kd, item, "scale", k.scale, false)) CheckRange(kd, "scale", k.scale, 0.5, 2.0);
                    if (GetNumber(kd, item, "speed", k.speed, false)) CheckRange(kd, "speed", k.speed, 0.3, 3.0);
                    if (GetNumber(kd, item, "vampiric_heal", k.vampiric_heal, false)) CheckRange(kd, "vampiric_heal", k.vampiric_heal, 0.0, 10.0);
                    GetBool(kd, item, "blast", k.blast, false);
                    if (const json* f = Get(item, "fields")) {
                        if (!f->is_object()) kd.Error("field \"fields\" must be an object of descriptor field to number");
                        else {
                            for (const auto& [name, value] : f->items()) {
                                if (!value.is_number()) kd.Error("field '" + name + "' must be a number");
                                else k.fields.emplace_back(name, value.get<double>());
                            }
                        }
                    }
                    if (!IsValidId(k.id)) kd.Error("id " + Q(k.id) + " is not a valid id");
                    else if (va.Find(k.id) != nullptr) kd.Error("duplicate kind " + Q(k.id));
                    else va.kinds.push_back(std::move(k));
                }
            }
        }
        if (va.enabled && (va.kinds.empty() || va.kinds_by_level.empty())) vd.Error("variants need their kinds and kinds_by_level");
    }
    if (const json* list = Get(doc, "enemy_mods")) {
        const Diag md = d.Sub(": enemy_mods");
        if (!list->is_array()) md.Error("must be an array of enemy mods");
        else {
            for (const json& item : *list) {
                if (!item.is_object()) {
                    md.Error("each enemy mod must be an object");
                    continue;
                }
                CheckKeys(md, item, {"_comment", "id", "name", "bases", "heavy", "hp", "hp_mult", "speed", "affixes", "regen_per_second",
                                     "regen_after", "rule", "speed_after", "title", "line", "text", "from_ascension", "chance", "mod"});
                EconomyConfig::EnemyMod m;
                GetString(md, item, "id", m.id, true);
                const Diag od = md.Sub(" " + Q(m.id));
                GetString(od, item, "name", m.name, true);
                GetStringList(od, item, "bases", m.bases, true);
                GetBool(od, item, "heavy", m.heavy, false);
                GetIntRange(od, item, "hp", m.hp, m.heavy, 0, 32000);
                if (GetNumber(od, item, "hp_mult", m.hp_mult, false)) CheckRange(od, "hp_mult", m.hp_mult, 0.1, 10.0);
                if (GetNumber(od, item, "speed", m.speed, false)) CheckRange(od, "speed", m.speed, 0.3, 3.0);
                GetStringList(od, item, "affixes", m.affixes, false);
                if (GetNumber(od, item, "regen_per_second", m.regen_per_second, false)) CheckRange(od, "regen_per_second", m.regen_per_second, 0.0, 0.5);
                if (GetNumber(od, item, "regen_after", m.regen_after, false)) CheckRange(od, "regen_after", m.regen_after, 0.0, 60.0);
                GetString(od, item, "rule", m.rule, false);
                if (GetNumber(od, item, "speed_after", m.speed_after, false)) CheckRange(od, "speed_after", m.speed_after, 0.3, 3.0);
                GetString(od, item, "title", m.title, false);
                GetString(od, item, "line", m.line, false);
                GetString(od, item, "text", m.text, false);
                GetIntRange(od, item, "from_ascension", m.from_ascension, false, 0, 30);
                if (GetNumber(od, item, "chance", m.chance, false)) CheckRange(od, "chance", m.chance, 0.0, 1.0);
                if (const json* mod = Get(item, "mod")) {
                    if (!mod->is_object()) od.Error("field \"mod\" must be an object");
                    else {
                        CheckKeys(od, *mod, {"name", "author", "url", "download", "drop_folder", "files"});
                        GetString(od, *mod, "name", m.mod_name, true);
                        GetString(od, *mod, "author", m.author, true);
                        GetString(od, *mod, "url", m.url, true);
                        GetString(od, *mod, "download", m.download, false);
                        GetString(od, *mod, "drop_folder", m.drop_folder, true);
                        GetStringList(od, *mod, "files", m.files, false);
                    }
                } else {
                    od.Error("missing required field 'mod'");
                }
                for (const std::string& b : m.bases)
                    if (!IsEnemyClass(b)) od.Error(Q(b) + " is no enemy class");
                for (const std::string& a : m.affixes)
                    if (!IsAffix(a)) od.Error("affix " + Q(a) + " is none of the elites' (armored, swift, regenerating, vampiric, volatile)");
                if (!m.rule.empty() && m.rule != "mutate_half" && m.rule != "call_two") od.Error("rule " + Q(m.rule) + " is unknown");
                if (!IsValidId(m.id)) od.Error("id " + Q(m.id) + " is not a valid id");
                else if (eco.FindEnemyMod(m.id) != nullptr) od.Error("duplicate enemy mod");
                else if (!m.bases.empty()) eco.enemy_mods.push_back(std::move(m));
            }
        }
    }
    if (const json* notes = Get(doc, "enemy_notes")) {
        const Diag nd = d.Sub(": enemy_notes");
        if (!notes->is_object()) nd.Error("must be an object of a kind's key to {name, text}");
        else {
            for (const auto& [key, v] : notes->items()) {
                if (key == "_comment") continue;
                if (!v.is_object()) {
                    nd.Error(Q(key) + " must be an object of name and text");
                    continue;
                }
                CheckKeys(nd, v, {"name", "text"});
                EconomyConfig::EnemyNote note;
                GetString(nd, v, "name", note.name, true);
                GetString(nd, v, "text", note.text, true);
                eco.enemy_notes[key] = std::move(note);
            }
        }
    }
    if (Get(doc, "nightmare") != nullptr) {
        if (const json* s = Section(d, doc, "nightmare")) ParseNightmare(d.Sub(": nightmare"), *s, eco.nightmare);
    }
    if (Get(doc, "project_bingo") != nullptr) {
        if (const json* s = Section(d, doc, "project_bingo")) ParseProjectBingo(d.Sub(": project_bingo"), *s, eco.project_bingo);
    }
    if (Get(doc, "fan_maps") != nullptr) {
        if (const json* s = Section(d, doc, "fan_maps")) ParseFanMaps(d.Sub(": fan_maps"), *s, eco.fan_maps);
    }
    if (Get(doc, "nemesis") != nullptr) {
        if (const json* s = Section(d, doc, "nemesis")) ParseNemesis(d.Sub(": nemesis"), *s, eco.nemesis);
    }
    if (const json* s = Get(doc, "flash_grenades"); s != nullptr && Section(d, doc, "flash_grenades") != nullptr) {
        const Diag fd = d.Sub(": flash_grenades");
        CheckKeys(fd, *s, {"_comment", "item", "from_level", "weight_mult"});
        GetString(fd, *s, "item", eco.flash_grenades.item, true);
        GetIntRange(fd, *s, "from_level", eco.flash_grenades.from_level, false, 0, 10);
        if (GetNumber(fd, *s, "weight_mult", eco.flash_grenades.weight_mult, false)) CheckRange(fd, "weight_mult", eco.flash_grenades.weight_mult, 0.0, 20.0);
    }
}

void ParseEconomy(const Diag& file, const json& doc, EconomyConfig& eco) {
    const Diag d = file.Sub("");
    ParseNewEnemies(d, doc, eco);
    CheckKeys(d, doc, {"schema_version", "run", "rewards", "weapon_rarity", "upgrades", "supplies",
                       "credits", "rating", "damage", "shop", "run_map", "chests", "keys", "supply_crates", "enemy_threat",
                       "run_rosters", "ladder", "refine", "coop", "enemy_health", "enemy_damage", "elites", "champions", "break_ins", "anchor_grab", "map_looks",
                       "daily", "style", "ascension", "plagas", "variants", "enemy_mods", "enemy_notes", "flash_grenades", "project_bingo", "nightmare", "fan_maps",
                       "nemesis", "_comment"});
    if (Get(doc, "ascension") != nullptr) {
        // Ascension (EconomyConfig::Ascension, rm/ascension.h); its lengths are checked against the ladder later.
        if (const json* s = Section(d, doc, "ascension")) {
            const Diag ad = d.Sub(": ascension");
            auto& asc = eco.ascension;
            CheckKeys(ad, *s, {"_comment", "enabled", "unlock", "levels", "climb_lengths", "endless_climb_arenas", "credits_per_level",
                               "score_per_level", "debuffs", "bands"});
            if (const json* bands = Get(*s, "bands")) {
                if (!bands->is_array()) {
                    ad.Error("field \"bands\" must be an array of bands, lowest first");
                } else {
                    for (const json& item : *bands) {
                        const Diag bd = ad.Sub(" band");
                        if (!item.is_object()) {
                            bd.Error("each band must be an object");
                            continue;
                        }
                        CheckKeys(bd, item, {"_comment", "from_level", "text", "bow_elites", "packs", "common_plaga", "champion_affixes",
                                             "mod_heavyweights", "heavy_specials"});
                        EconomyConfig::Ascension::Band band;
                        GetIntRange(bd, item, "from_level", band.from_level, true, 1, 30);
                        GetString(bd, item, "text", band.text, false);
                        GetClassSet(bd, item, "bow_elites", band.bow_elites, false);
                        GetIntRange(bd, item, "common_plaga", band.common_plaga, false, 0, 8);
                        GetIntRange(bd, item, "champion_affixes", band.champion_affixes, false, 0, 5);
                        GetBool(bd, item, "mod_heavyweights", band.mod_heavyweights, false);
                        GetStringList(bd, item, "heavy_specials", band.heavy_specials, false);
                        for (const std::string& c : band.heavy_specials)
                            if (!IsEnemyClass(c)) bd.Error("heavy_specials: " + Q(c) + " is no enemy class");
                        if (const json* packs = Get(item, "packs")) {
                            if (!packs->is_object()) bd.Error("field \"packs\" must be an object of class to how many at once");
                            else {
                                for (const auto& [cls, n] : packs->items()) {
                                    if (!IsEnemyClass(cls) || !n.is_number_integer() || n.get<int>() < 1 || n.get<int>() > 6) bd.Error("packs: " + Q(cls) + " needs 1..6");
                                    else band.packs[cls] = n.get<int>();
                                }
                            }
                        }
                        if (!asc.bands.empty() && band.from_level <= asc.bands.back().from_level) bd.Error("bands must rise in from_level");
                        else asc.bands.push_back(std::move(band));
                    }
                }
            }
            GetBool(ad, *s, "enabled", asc.enabled, false);
            GetString(ad, *s, "unlock", asc.unlock, false);
            GetIntRange(ad, *s, "levels", asc.levels, false, 0, 30);
            GetStringList(ad, *s, "climb_lengths", asc.climb_lengths, false);
            GetIntRange(ad, *s, "endless_climb_arenas", asc.endless_climb_arenas, false, 0, 1000);
            if (GetNumber(ad, *s, "credits_per_level", asc.credits_per_level, false)) CheckRange(ad, "credits_per_level", asc.credits_per_level, 0.0, 5.0);
            if (GetNumber(ad, *s, "score_per_level", asc.score_per_level, false)) CheckRange(ad, "score_per_level", asc.score_per_level, 0.0, 5.0);
            if (const json* list = Get(*s, "debuffs")) {
                if (!list->is_array()) {
                    ad.Error("field \"debuffs\" must be an array of debuffs, level 1 first");
                } else {
                    for (const json& item : *list) {
                        const Diag dd = ad.Sub(" debuff");
                        if (!item.is_object()) {
                            dd.Error("each debuff must be an object");
                            continue;
                        }
                        EconomyConfig::Ascension::Debuff deb;
                        GetString(dd, item, "id", deb.id, true);
                        const auto& ids = AscensionDebuffIds();
                        if (std::find(ids.begin(), ids.end(), deb.id) == ids.end()) {
                            dd.Error("unknown debuff id " + Q(deb.id));
                            continue;
                        }
                        if (std::any_of(asc.debuffs.begin(), asc.debuffs.end(), [&](const auto& o) { return o.id == deb.id; })) {
                            dd.Error("duplicate debuff " + Q(deb.id));
                            continue;
                        }
                        std::vector<std::string_view> allowed{"_comment", "id", "name", "text"};
                        const std::vector<std::string_view> keys = AscensionDebuffKeys(deb.id);
                        allowed.insert(allowed.end(), keys.begin(), keys.end());
                        if (deb.id == "bosses") allowed.push_back("add_at");
                        CheckKeys(dd, item, allowed);
                        GetString(dd, item, "name", deb.name, true);
                        GetString(dd, item, "text", deb.text, true);
                        for (const std::string_view key : keys) {
                            double v = 0.0;
                            if (GetNumber(dd, item, key, v, false)) {
                                CheckRange(dd, key, v, 0.0, 100.0);
                                deb.numbers[std::string(key)] = v;
                            }
                        }
                        if (const json* at = Get(item, "add_at")) {
                            if (!at->is_array()) {
                                dd.Error("field \"add_at\" must be an array of health shares");
                            } else {
                                for (const json& v : *at) {
                                    if (!v.is_number() || v.get<double>() <= 0.0 || v.get<double>() >= 1.0) dd.Error("each add_at must be a share in (0, 1)");
                                    else deb.add_at.push_back(v.get<double>());
                                }
                            }
                        }
                        asc.debuffs.push_back(std::move(deb));
                    }
                }
            }
            if (asc.enabled && asc.debuffs.empty()) ad.Error("ascension needs its debuffs");
        }
    }
    if (Get(doc, "style") != nullptr) {
        // The style mode (EconomyConfig::Style, rm/style.h).
        if (const json* s = Section(d, doc, "style")) {
            const Diag sd = d.Sub(": style");
            auto& st = eco.style;
            CheckKeys(sd, *s, {"_comment", "enabled", "stages", "seconds", "step", "drain", "mult", "kill_gain", "melee_gain", "big_gain",
                               "big_hp", "repeat_gain", "variety", "hit_letters", "par_per_second", "par_per_level", "marks", "tiers",
                               "wheel", "splus_min", "splus_max", "loot", "named_chance"});
            GetBool(sd, *s, "enabled", st.enabled, false);
            GetIntRange(sd, *s, "stages", st.stages, false, 1, 50);
            if (GetNumber(sd, *s, "seconds", st.seconds, false)) CheckRange(sd, "seconds", st.seconds, 10.0, 900.0);
            if (GetNumber(sd, *s, "step", st.step, false)) CheckRange(sd, "step", st.step, 1.0, 100000.0);
            if (GetNumber(sd, *s, "kill_gain", st.kill_gain, false)) CheckRange(sd, "kill_gain", st.kill_gain, 0.0, 100000.0);
            if (GetNumber(sd, *s, "melee_gain", st.melee_gain, false)) CheckRange(sd, "melee_gain", st.melee_gain, 0.0, 20.0);
            if (GetNumber(sd, *s, "big_gain", st.big_gain, false)) CheckRange(sd, "big_gain", st.big_gain, 0.0, 20.0);
            GetIntRange(sd, *s, "big_hp", st.big_hp, false, 1, 100000);
            if (GetNumber(sd, *s, "repeat_gain", st.repeat_gain, false)) CheckRange(sd, "repeat_gain", st.repeat_gain, 0.0, 1.0);
            GetIntRange(sd, *s, "variety", st.variety, false, 0, 20);
            GetIntRange(sd, *s, "hit_letters", st.hit_letters, false, 0, 5);
            if (GetNumber(sd, *s, "par_per_second", st.par_per_second, false)) CheckRange(sd, "par_per_second", st.par_per_second, 1.0, 100000.0);
            if (GetNumber(sd, *s, "par_per_level", st.par_per_level, false)) CheckRange(sd, "par_per_level", st.par_per_level, 0.0, 5.0);
            GetIntRange(sd, *s, "splus_min", st.splus_min, false, 1, 9);
            GetIntRange(sd, *s, "splus_max", st.splus_max, false, 1, 9);
            if (st.splus_max < st.splus_min) sd.Error("splus_max must be at least splus_min");
            GetIntRange(sd, *s, "loot", st.loot, false, 1, 9);
            if (GetNumber(sd, *s, "named_chance", st.named_chance, false)) CheckRange(sd, "named_chance", st.named_chance, 0.0, 1.0);
            // Five numbers (D to S, or C to S+): each in [lo, hi], rising when `rising`.
            const auto five = [&](const char* name, std::array<double, 5>& out, double lo, double hi, bool rising) {
                const json* list = Get(*s, name);
                if (list == nullptr) return;
                if (!list->is_array() || list->size() != 5) {
                    sd.Error(std::string("field \"") + name + "\" must be an array of five numbers");
                    return;
                }
                for (std::size_t i = 0; i < 5; ++i) {
                    const json& v = (*list)[i];
                    if (!v.is_number() || v.get<double>() < lo || v.get<double>() > hi) {
                        sd.Error(std::string(name) + "[" + std::to_string(i) + "] must be a number in " + std::to_string(lo) + ".." + std::to_string(hi));
                        return;
                    }
                    out[i] = v.get<double>();
                    if (rising && i > 0 && out[i] <= out[i - 1]) sd.Error(std::string(name) + " must rise from one to the next");
                }
            };
            five("drain", st.drain, 0.0, 100000.0, false);
            five("mult", st.mult, 0.0, 100.0, false);
            five("marks", st.marks, 0.01, 10.0, true);
            if (const json* tiers = Get(*s, "tiers")) {
                if (!tiers->is_array() || tiers->size() != 5) {
                    sd.Error("field \"tiers\" must be an array of five rarity names, worst first");
                } else {
                    for (std::size_t i = 0; i < 5; ++i) {
                        const auto r = (*tiers)[i].is_string() ? ParseRarity((*tiers)[i].get<std::string>()) : std::nullopt;
                        if (!r) {
                            sd.Error("tiers[" + std::to_string(i) + "] must be a rarity name");
                            continue;
                        }
                        st.tiers[i] = *r;
                        if (i > 0 && RarityIndex(st.tiers[i]) <= RarityIndex(st.tiers[i - 1])) sd.Error("tiers must rise from the worst to the best");
                    }
                }
            }
            if (const json* wheel = Get(*s, "wheel")) {
                static constexpr std::array<const char*, 5> kRanks{"none", "C", "B", "A", "S"};
                if (!wheel->is_object()) {
                    sd.Error("field \"wheel\" must be an object: none, C, B, A and S, each five box counts (worst tier first)");
                } else {
                    for (const auto& [rank, row] : wheel->items()) {
                        if (std::find(kRanks.begin(), kRanks.end(), rank) == kRanks.end()) sd.Error("wheel." + rank + " is no rank (none, C, B, A, S)");
                    }
                    for (std::size_t r = 0; r < kRanks.size(); ++r) {
                        const json* row = Get(*wheel, kRanks[r]);
                        if (row == nullptr || !row->is_array() || row->size() != 5) {
                            sd.Error(std::string("wheel.") + kRanks[r] + " must be five box counts");
                            continue;
                        }
                        int total = 0;
                        for (std::size_t t = 0; t < 5; ++t) {
                            const json& n = (*row)[t];
                            if (!n.is_number_integer() || n.get<int>() < 0 || n.get<int>() > 50) {
                                sd.Error(std::string("wheel.") + kRanks[r] + "[" + std::to_string(t) + "] must be a count 0..50");
                                continue;
                            }
                            st.wheel[r][t] = n.get<int>();
                            total += st.wheel[r][t];
                        }
                        if (total <= 0) sd.Error(std::string("wheel.") + kRanks[r] + " needs at least one box");
                    }
                }
            } else if (st.enabled) {
                sd.Error("field \"wheel\" is needed");
            }
        }
    }
    if (Get(doc, "daily") != nullptr) {
        // The daily run (EconomyConfig::Daily); its lengths and ids are checked against the ladder and characters later.
        if (const json* s = Section(d, doc, "daily")) {
            const Diag dd = d.Sub(": daily");
            auto& daily = eco.daily;
            CheckKeys(dd, *s, {"_comment", "enabled", "fixed_character", "fixed_perks", "retries", "ladder", "lengths", "exclude", "keep_days",
                               "mods_from"});
            GetBool(dd, *s, "enabled", daily.enabled, false);
            GetBool(dd, *s, "fixed_character", daily.fixed_character, false);
            GetBool(dd, *s, "fixed_perks", daily.fixed_perks, false);
            GetBool(dd, *s, "retries", daily.retries, false);
            GetBool(dd, *s, "ladder", daily.ladder, false);
            GetIntRange(dd, *s, "keep_days", daily.keep_days, false, 1, 400);
            if (GetString(dd, *s, "mods_from", daily.mods_from, false) && !daily.mods_from.empty() && !ValidDailyDate(daily.mods_from)) {
                dd.Error("field \"mods_from\" must be a day, YYYY-MM-DD");
            }
            if (const json* lengths = Get(*s, "lengths")) {
                if (!lengths->is_object()) {
                    dd.Error("field \"lengths\" must be an object of length id: weight");
                } else {
                    for (const auto& [id, weight] : lengths->items()) {
                        if (!weight.is_number() || weight.get<double>() <= 0.0 || weight.get<double>() > 1000.0) {
                            dd.Error("lengths." + id + " must be a weight above 0 (up to 1000)");
                        } else {
                            daily.lengths.emplace_back(id, weight.get<double>());
                        }
                    }
                }
            }
            if (const json* list = Get(*s, "exclude")) {
                if (!list->is_array()) {
                    dd.Error("field \"exclude\" must be an array of character or skin ids");
                } else {
                    for (const json& id : *list) {
                        if (!id.is_string() || id.get<std::string>().empty()) dd.Error("each exclude entry must be a character or skin id");
                        else daily.exclude.insert(id.get<std::string>());
                    }
                }
            }
        }
    }
    if (Get(doc, "champions") != nullptr) {
        // Online runs' champion fights (EconomyConfig::Champions).
        if (const json* s = Section(d, doc, "champions")) {
            const Diag cd = d.Sub(": champions");
            auto& ch = eco.champions;
            CheckKeys(cd, *s, {"_comment", "hp_mult", "add_at", "adds", "classes", "route_chance", "home_chance", "route_from_arena", "route_reward_mult",
                               "adds_by_level", "growth_from_arena", "growth_per_arena", "growth_max", "pay_with_health", "boss"});
            GetLevelList(cd, *s, "adds_by_level", ch.adds_by_level, 12);
            GetIntRange(cd, *s, "growth_from_arena", ch.growth_from_arena, false, 1, 50);
            if (GetNumber(cd, *s, "growth_per_arena", ch.growth_per_arena, false)) CheckRange(cd, "growth_per_arena", ch.growth_per_arena, 0.0, 1.0);
            if (GetNumber(cd, *s, "growth_max", ch.growth_max, false)) CheckRange(cd, "growth_max", ch.growth_max, 1.0, 10.0);
            GetBool(cd, *s, "pay_with_health", ch.pay_with_health, false);
            if (const json* b = Get(*s, "boss")) {
                const Diag bd = cd.Sub(": boss");
                if (!b->is_object()) {
                    bd.Error("must be an object");
                } else {
                    auto& cb = ch.boss;
                    CheckKeys(bd, *b, {"_comment", "enabled", "affix_arenas", "affixes", "enrage_at", "enrage_speed", "pause_seconds", "floor",
                                       "named_as_boss"});
                    GetBool(bd, *b, "enabled", cb.enabled, false);
                    GetLevelList(bd, *b, "affix_arenas", cb.affix_arenas, 1000);
                    GetStringList(bd, *b, "affixes", cb.affixes, false);
                    for (const std::string& a : cb.affixes)
                        if (!IsAffix(a)) bd.Error("affix " + Q(a) + " is none of the elites'");
                    if (GetNumber(bd, *b, "enrage_at", cb.enrage_at, false)) CheckRange(bd, "enrage_at", cb.enrage_at, 0.0, 0.95);
                    if (GetNumber(bd, *b, "enrage_speed", cb.enrage_speed, false)) CheckRange(bd, "enrage_speed", cb.enrage_speed, 0.5, 3.0);
                    if (GetNumber(bd, *b, "pause_seconds", cb.pause_seconds, false)) CheckRange(bd, "pause_seconds", cb.pause_seconds, 0.0, 20.0);
                    if (GetString(bd, *b, "floor", cb.floor, false) && !ParseRarity(cb.floor)) bd.Error("floor " + Q(cb.floor) + " is no rarity");
                    GetBool(bd, *b, "named_as_boss", cb.named_as_boss, false);
                }
            }
            if (GetNumber(cd, *s, "hp_mult", ch.hp_mult, false)) CheckRange(cd, "hp_mult", ch.hp_mult, 0.1, 20.0);
            GetIntRange(cd, *s, "adds", ch.adds, false, 0, 12);
            if (GetNumber(cd, *s, "route_chance", ch.route_chance, false)) CheckRange(cd, "route_chance", ch.route_chance, 0.0, 1.0);
            if (GetNumber(cd, *s, "home_chance", ch.home_chance, false)) CheckRange(cd, "home_chance", ch.home_chance, 0.0, 1.0);
            GetIntRange(cd, *s, "route_from_arena", ch.route_from_arena, false, 2, 50);
            if (GetNumber(cd, *s, "route_reward_mult", ch.route_reward_mult, false))
                CheckRange(cd, "route_reward_mult", ch.route_reward_mult, 1.0, 5.0);
            if (const json* at = Get(*s, "add_at")) {
                if (!at->is_array()) {
                    cd.Error("field \"add_at\" must be an array of falling shares in (0, 1)");
                } else {
                    double last = 1.0;
                    for (const json& v : *at) {
                        if (!v.is_number() || !(v.get<double>() > 0.0) || !(v.get<double>() < last)) {
                            cd.Error("field \"add_at\" must be an array of falling shares in (0, 1)");
                            ch.add_at.clear();
                            break;
                        }
                        last = v.get<double>();
                        ch.add_at.push_back(last);
                    }
                }
            }
            if (const json* list = Get(*s, "classes")) {
                if (!list->is_array()) {
                    cd.Error("field \"classes\" must be an array of {class, name, hp}");
                } else {
                    for (const json& c : *list) {
                        const Diag ccd = cd.Sub(": classes");
                        if (!c.is_object()) {
                            ccd.Error("each entry must be an object of class, name and hp");
                            continue;
                        }
                        CheckKeys(ccd, c, {"class", "name", "hp", "hp_mult", "title", "online"});
                        EconomyConfig::Champions::Class one;
                        GetString(ccd, c, "class", one.unit_class, true);
                        GetString(ccd, c, "name", one.name, true);
                        GetIntRange(ccd, c, "hp", one.hp, true, 1, 32000);
                        if (GetNumber(ccd, c, "hp_mult", one.hp_mult, false)) CheckRange(ccd, "hp_mult", one.hp_mult, 0.1, 20.0);
                        GetString(ccd, c, "title", one.title, false);
                        GetBool(ccd, c, "online", one.online, false);
                        if (one.unit_class.rfind("uEm", 0) != 0) {
                            ccd.Error(Q(one.unit_class) + " is no enemy class (uEm..)");
                        } else if (!one.name.empty() && one.hp > 0) {
                            ch.classes.push_back(std::move(one));
                        }
                    }
                }
            }
        }
    }
    if (Get(doc, "break_ins") != nullptr) {
        // Big ones breaking in (EconomyConfig::BreakIns); each class is checked against champions and run_rosters later.
        if (const json* s = Section(d, doc, "break_ins")) {
            const Diag bd = d.Sub(": break_ins");
            auto& b = eco.break_ins;
            CheckKeys(bd, *s, {"_comment", "enabled", "from_arena", "from_level", "chance", "at", "hp_mult", "classes", "warnings", "warning",
                               "boss_elite"});
            GetString(bd, *s, "warning", b.warning, false);
            GetBool(bd, *s, "boss_elite", b.boss_elite, false);
            if (const json* w = Get(*s, "warnings")) {
                if (!w->is_object()) {
                    bd.Error("field \"warnings\" must be an object of enemy class to its line");
                } else {
                    for (const auto& [cls, line] : w->items()) {
                        if (cls.rfind("uEm", 0) != 0 || !line.is_string() || line.get<std::string>().empty()) {
                            bd.Error("each warning must be an enemy class (uEm..) and its line");
                        } else {
                            b.warnings.emplace_back(cls, line.get<std::string>());
                        }
                    }
                }
            }
            GetBool(bd, *s, "enabled", b.enabled, false);
            GetIntRange(bd, *s, "from_arena", b.from_arena, false, 2, 50);
            GetIntRange(bd, *s, "from_level", b.from_level, false, 1, 10);
            if (GetNumber(bd, *s, "chance", b.chance, false)) CheckRange(bd, "chance", b.chance, 0.0, 1.0);
            if (GetNumber(bd, *s, "at", b.at, false)) CheckRange(bd, "at", b.at, 0.05, 0.95);
            if (GetNumber(bd, *s, "hp_mult", b.hp_mult, false)) CheckRange(bd, "hp_mult", b.hp_mult, 0.1, 10.0);
            if (const json* list = Get(*s, "classes")) {
                if (!list->is_array()) {
                    bd.Error("field \"classes\" must be an array of enemy classes");
                } else {
                    for (const json& c : *list) {
                        if (!c.is_string() || c.get<std::string>().rfind("uEm", 0) != 0) bd.Error("each class must be an enemy class (uEm..)");
                        else b.classes.push_back(c.get<std::string>());
                    }
                }
            }
        }
    }
    if (Get(doc, "anchor_grab") != nullptr) {
        // Mashing out of the anchor monster's grab (EconomyConfig::AnchorGrab).
        if (const json* s = Section(d, doc, "anchor_grab")) {
            const Diag ad = d.Sub(": anchor_grab");
            auto& a = eco.anchor_grab;
            CheckKeys(ad, *s, {"_comment", "enabled", "presses", "hurt"});
            GetBool(ad, *s, "enabled", a.enabled, false);
            GetIntRange(ad, *s, "presses", a.presses, false, 1, 40);
            if (GetNumber(ad, *s, "hurt", a.hurt, false)) CheckRange(ad, "hurt", a.hurt, 0.0, 1.0);
        }
    }
    if (Get(doc, "map_looks") != nullptr) {
        // Night and fog (EconomyConfig::MapLooks); each look's maps are checked once they are loaded.
        if (const json* s = Section(d, doc, "map_looks")) {
            const Diag md = d.Sub(": map_looks");
            auto& m = eco.map_looks;
            CheckKeys(md, *s, {"_comment", "enabled", "chance", "looks"});
            GetBool(md, *s, "enabled", m.enabled, false);
            if (GetNumber(md, *s, "chance", m.chance, false)) CheckRange(md, "chance", m.chance, 0.0, 1.0);
            const auto colour = [](const Diag& cd, const json& from, const char* key, std::array<double, 3>& out) {
                const json* v = Get(from, key);
                if (v == nullptr) return;
                if (!v->is_array() || v->size() != 3 ||
                    std::any_of(v->begin(), v->end(), [](const json& c) { return !c.is_number() || !(c.get<double>() >= 0.0) || c.get<double>() > 4.0; })) {
                    cd.Error("field " + Q(key) + " must be red, green and blue, each 0..4");
                    return;
                }
                for (std::size_t i = 0; i < 3; ++i) out[i] = (*v)[i].get<double>();
            };
            const json* looks = Get(*s, "looks");
            if (looks != nullptr && !looks->is_array()) {
                md.Error("field \"looks\" must be an array of looks");
                looks = nullptr;
            }
            for (std::size_t i = 0; looks != nullptr && i < looks->size(); ++i) {
                const json& l = (*looks)[i];
                const Diag ld = md.Sub(": looks");
                if (!l.is_object()) {
                    ld.Error("each look must be an object");
                    continue;
                }
                CheckKeys(ld, l, {"_comment", "id", "name", "line", "weight", "maps", "light", "least_light", "saturation", "tint", "fog", "dim"});
                EconomyConfig::MapLooks::Look look;
                if (!ReadId(ld, l, look.id)) continue;
                GetString(ld, l, "name", look.name, true);
                GetString(ld, l, "line", look.line, true);
                const Diag nd = ld.Sub(" " + Q(look.id));
                if (m.Find(look.id) != nullptr) nd.Error("is there twice");
                if (look.name.size() > 12) nd.Error("field \"name\" must be 12 letters at most (its tag on the run map)");
                if (GetNumber(nd, l, "weight", look.weight, false)) CheckRange(nd, "weight", look.weight, 0.01, 100.0);
                if (GetNumber(nd, l, "light", look.light, false)) CheckRange(nd, "light", look.light, 0.05, 4.0);
                if (GetNumber(nd, l, "least_light", look.least_light, false)) CheckRange(nd, "least_light", look.least_light, 0.0, 10.0);
                if (GetNumber(nd, l, "saturation", look.saturation, false)) CheckRange(nd, "saturation", look.saturation, 0.0, 2.0);
                colour(nd, l, "tint", look.tint);
                if (const json* dim = Get(l, "dim")) {
                    if (!dim->is_object()) {
                        nd.Error("field \"dim\" must be an object of map: times (0.1..1)");
                    } else {
                        for (const auto& [key, v] : dim->items()) {
                            int map = 0;
                            const auto [end, ec] = std::from_chars(key.data(), key.data() + key.size(), map);
                            if (ec != std::errc() || end != key.data() + key.size() || map < 0 || std::to_string(map) != key) {
                                nd.Error("field \"dim\": " + Q(key) + " is no map key");
                            } else if (!v.is_number() || !(v.get<double>() >= 0.1) || v.get<double>() > 1.0) {
                                nd.Error("field \"dim\": map " + key + " must be 0.1..1");
                            } else {
                                look.dim.emplace_back(map, v.get<double>());
                            }
                        }
                    }
                }
                if (const json* f = Get(l, "fog")) {
                    if (!f->is_object()) {
                        nd.Error("field \"fog\" must be an object");
                    } else {
                        const Diag fd = nd.Sub(": fog");
                        CheckKeys(fd, *f, {"start", "end", "most", "color", "share", "least"});
                        if (GetNumber(fd, *f, "start", look.fog_start, true)) CheckRange(fd, "start", look.fog_start, 0.0, 100000.0);
                        if (GetNumber(fd, *f, "end", look.fog_end, true)) CheckRange(fd, "end", look.fog_end, 100.0, 1000000.0);
                        if (look.fog_end <= look.fog_start) fd.Error("field \"end\" must be past its start");
                        if (GetNumber(fd, *f, "most", look.fog_most, true)) CheckRange(fd, "most", look.fog_most, 0.0, 1.0);
                        if (GetNumber(fd, *f, "share", look.fog_share, false)) CheckRange(fd, "share", look.fog_share, 0.0, 10.0);
                        if (GetNumber(fd, *f, "least", look.fog_least, false)) CheckRange(fd, "least", look.fog_least, 0.0, 10.0);
                        colour(fd, *f, "color", look.fog_color);
                    }
                } else {
                    nd.Error("needs its fog (start, end, most)");
                }
                const json* maps = Get(l, "maps");
                if (maps == nullptr || !maps->is_array() || maps->empty()) {
                    nd.Error("field \"maps\" must be an array of map stages");
                } else {
                    for (const json& k : *maps) {
                        if (!k.is_number_integer()) nd.Error("field \"maps\" must be an array of map stages");
                        else look.maps.push_back(k.get<int>());
                    }
                }
                m.looks.push_back(std::move(look));
            }
            if (m.looks.size() > EconomyConfig::MapLooks::kMost) md.Error("at most " + std::to_string(EconomyConfig::MapLooks::kMost) + " looks");
            if (m.enabled && m.looks.empty()) md.Error("enabled map_looks need at least one look");
        }
    }
    if (const json* h = Get(doc, "enemy_health")) {
        const Diag hd = d.Sub(": enemy_health");
        if (!h->is_object()) {
            hd.Error("must be an object of class: health");
        } else {
            for (const auto& [cls, v] : h->items()) {
                if (cls == "_comment") continue;
                if (cls.rfind("uEm", 0) != 0) {
                    hd.Error(Q(cls) + " is no enemy class (uEm..)");
                } else if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 32767) {
                    hd.Error(Q(cls) + " must be a health of 1..32767");
                } else {
                    eco.enemy_health[cls] = v.get<int>();
                }
            }
        }
    }
    if (const json* h = Get(doc, "enemy_damage")) {
        const Diag hd = d.Sub(": enemy_damage");
        if (!h->is_object()) {
            hd.Error("must be an object of class: share");
        } else {
            for (const auto& [cls, v] : h->items()) {
                if (cls == "_comment") continue;
                if (cls.rfind("uEm", 0) != 0) {
                    hd.Error(Q(cls) + " is no enemy class (uEm..)");
                } else if (!v.is_number() || v.get<double>() < 0.05 || v.get<double>() > 5.0) {
                    hd.Error(Q(cls) + " must be a share of 0.05..5");
                } else {
                    eco.enemy_damage[cls] = v.get<double>();
                }
            }
        }
    }
    if (const json* s = Section(d, doc, "run")) {
        const Diag sd = d.Sub(": run");
        CheckKeys(sd, *s, {"arena_count", "starting_route", "starting_supplies",
                           "non_player_kills_count_toward_budget", "max_reroll_tokens"});
        GetIntRange(sd, *s, "arena_count", eco.run.arena_count, true, 1, 20);
        GetString(sd, *s, "starting_route", eco.run.starting_route, true);
        if (GetInt(sd, *s, "starting_supplies", eco.run.starting_supplies, true) && eco.run.starting_supplies < 0) {
            sd.Error("field 'starting_supplies' must be >= 0");
        }
        GetBool(sd, *s, "non_player_kills_count_toward_budget", eco.run.non_player_kills_count_toward_budget, false);
        GetIntRange(sd, *s, "max_reroll_tokens", eco.run.max_reroll_tokens, true, 0, 10);
    }
    if (const json* s = Section(d, doc, "rewards")) {
        const Diag sd = d.Sub(": rewards");
        CheckKeys(sd, *s, {"choices", "rarity_weights", "rating_rarity_bonus", "kind_weights", "supplies_bundle", "named", "rank"});
        if (const json* rk = Get(*s, "rank")) {
            // The arena's rank on its offer (EconomyConfig::Rewards::Rank).
            const Diag rd = sd.Sub(".rank");
            CheckKeys(rd, *rk, {"floor", "floor_legendary", "splus_no_common", "legendary_from"});
            auto& rank = eco.rewards.rank;
            rank.enabled = true;
            static constexpr std::array<std::string_view, 6> kRanks{"none", "C", "B", "A", "S", "S+"};
            const auto marksOf = [](std::string_view name) -> std::optional<int> {
                for (std::size_t i = 0; i < kRanks.size(); ++i) {
                    if (kRanks[i] == name) return static_cast<int>(i);
                }
                return std::nullopt;
            };
            if (const json* f = Get(*rk, "floor")) {
                const Diag fd = rd.Sub(".floor");
                if (!f->is_object()) {
                    fd.Error("must be an object of rank: rarity");
                } else {
                    for (const auto& item : f->items()) {
                        if (!item.key().empty() && item.key()[0] == '_') continue;
                        const auto marks = marksOf(item.key());
                        const auto rarity = item.value().is_string() ? ParseRarity(item.value().get<std::string>()) : std::nullopt;
                        if (!marks) fd.Error("unknown rank " + Q(item.key()));
                        else if (!rarity) fd.Error(Q(item.key()) + " needs a rarity name");
                        else rank.floor[static_cast<std::size_t>(*marks)] = *rarity;
                    }
                }
            }
            if (GetNumber(rd, *rk, "floor_legendary", rank.floor_legendary, false)) CheckRange(rd, "floor_legendary", rank.floor_legendary, 0.0, 1.0);
            GetBool(rd, *rk, "splus_no_common", rank.splus_no_common, false);
            std::string from;
            if (GetString(rd, *rk, "legendary_from", from, false)) {
                if (const auto marks = marksOf(from)) rank.legendary_from = *marks;
                else rd.Error("legendary_from: unknown rank " + Q(from));
            }
        }
        if (const json* n = Get(*s, "named")) {
            const Diag nd = sd.Sub(".named");
            CheckKeys(nd, *n, {"_comment", "boss", "champion", "other"});
            auto& named = eco.rewards.named;
            if (GetNumber(nd, *n, "boss", named.boss, false)) CheckRange(nd, "boss", named.boss, 0.0, 1.0);
            if (GetNumber(nd, *n, "champion", named.champion, false)) CheckRange(nd, "champion", named.champion, 0.0, 1.0);
            if (GetNumber(nd, *n, "other", named.other, false)) CheckRange(nd, "other", named.other, 0.0, 1.0);
        }
        GetIntRange(sd, *s, "choices", eco.rewards.choices, true, 2, 5);
        ReadRarityTable(sd, *s, "rarity_weights", eco.rewards.rarity_weights);
        double total = 0.0;
        for (double w : eco.rewards.rarity_weights) total += w;
        if (!(total > 0.0)) sd.Error("rarity_weights must have a positive total");
        ReadRatingTable(sd, *s, "rating_rarity_bonus", eco.rewards.rating_rarity_bonus, -0.9, 3.0);
        if (const json* k = Section(sd, *s, "kind_weights")) {
            const Diag kd = sd.Sub(".kind_weights");
            CheckKeys(kd, *k, {"perk", "weapon", "supplies", "item"});
            if (GetNumber(kd, *k, "perk", eco.rewards.perk_weight, true)) CheckRange(kd, "perk", eco.rewards.perk_weight, 0.0, 1.0e6);
            if (GetNumber(kd, *k, "weapon", eco.rewards.weapon_weight, true)) CheckRange(kd, "weapon", eco.rewards.weapon_weight, 0.0, 1.0e6);
            if (GetNumber(kd, *k, "supplies", eco.rewards.supplies_weight, true)) CheckRange(kd, "supplies", eco.rewards.supplies_weight, 0.0, 1.0e6);
            if (GetNumber(kd, *k, "item", eco.rewards.item_weight, false)) CheckRange(kd, "item", eco.rewards.item_weight, 0.0, 1.0e6);
            if (!(eco.rewards.perk_weight + eco.rewards.weapon_weight + eco.rewards.supplies_weight + eco.rewards.item_weight > 0.0)) {
                kd.Error("kind weights must have a positive total");
            }
        }
        if (GetInt(sd, *s, "supplies_bundle", eco.rewards.supplies_bundle, true) && eco.rewards.supplies_bundle < 1) {
            sd.Error("field 'supplies_bundle' must be >= 1");
        }
    }
    if (const json* s = Section(d, doc, "weapon_rarity")) {
        const Diag sd = d.Sub(": weapon_rarity");
        CheckKeys(sd, *s, {"common", "uncommon", "rare", "epic", "legendary", "exotic"});
        for (Rarity r : kAllRarities) {
            // Exotic is optional: without it refining stops at Legendary.
            const json* t = r == Rarity::Exotic ? Get(*s, RarityName(r)) : Section(sd, *s, RarityName(r));
            if (t == nullptr) continue;
            const Diag td = sd.Sub("." + std::string(RarityName(r)));
            CheckKeys(td, *t, {"affix_count", "magnitude_mult", "unique_count", "element_count", "element_evolved"});
            EconomyConfig::WeaponRarityRule& rule = eco.weapon_rarity[RarityIndex(r)];
            GetIntRange(td, *t, "affix_count", rule.affix_count, true, 0, 5);
            if (GetNumber(td, *t, "magnitude_mult", rule.magnitude_mult, true)) {
                CheckRange(td, "magnitude_mult", rule.magnitude_mult, 0.0, 10.0, true);
            }
            GetIntRange(td, *t, "unique_count", rule.unique_count, false, 0, 3);
            GetIntRange(td, *t, "element_count", rule.element_count, false, 0, 5);
            GetBool(td, *t, "element_evolved", rule.element_evolved, false);
        }
    }
    if (const json* s = Get(doc, "refine")) {  // optional: without it no gun is refined
        const Diag sd = d.Sub(": refine");
        CheckKeys(sd, *s, {"_comment", "reward_chance", "reward_rating", "reward_rated_chance", "chances_for_arenas", "shop_chance_by_length", "shop_chance", "chest_chance", "price",
                           "exotic_unlocked_by"});
        eco.refine.enabled = true;
        GetIntRange(sd, *s, "chances_for_arenas", eco.refine.chances_for_arenas, false, 0, 99);
        if (const auto by_length = s->find("shop_chance_by_length"); by_length != s->end()) {
            if (!by_length->is_object()) {
                sd.Error("shop_chance_by_length must be an object of chances by run length id");
            } else {
                for (const auto& [id, value] : by_length->items()) {
                    if (!value.is_number()) {
                        sd.Error("shop_chance_by_length." + id + " must be a number");
                        continue;
                    }
                    CheckRange(sd, "shop_chance_by_length", value.get<double>(), 0.0, 1.0);
                    eco.refine.shop_chance_by_length[id] = value.get<double>();
                }
            }
        }
        if (GetNumber(sd, *s, "reward_rated_chance", eco.refine.reward_rated_chance, false)) {
            CheckRange(sd, "reward_rated_chance", eco.refine.reward_rated_chance, 0.0, 1.0);
        }
        if (GetNumber(sd, *s, "reward_chance", eco.refine.reward_chance, false)) {
            CheckRange(sd, "reward_chance", eco.refine.reward_chance, 0.0, 1.0);
        }
        if (GetString(sd, *s, "reward_rating", eco.refine.reward_rating, false) && !ParseRating(eco.refine.reward_rating)) {
            sd.Error("unknown reward_rating " + Q(eco.refine.reward_rating) + " (S, A, B or C)");
        }
        if (GetNumber(sd, *s, "shop_chance", eco.refine.shop_chance, false)) CheckRange(sd, "shop_chance", eco.refine.shop_chance, 0.0, 1.0);
        if (GetNumber(sd, *s, "chest_chance", eco.refine.chest_chance, false)) {
            CheckRange(sd, "chest_chance", eco.refine.chest_chance, 0.0, 1.0);
        }
        ReadRarityPrices(sd, *s, "price", eco.refine.price);
        GetString(sd, *s, "exotic_unlocked_by", eco.refine.exotic_unlocked_by, false);
    }
    if (const json* s = Section(d, doc, "upgrades")) {
        const Diag sd = d.Sub(": upgrades");
        CheckKeys(sd, *s, {"max_level", "cost_to_next", "damage_pct_per_level"});
        GetIntRange(sd, *s, "max_level", eco.upgrades.max_level, true, 1, 10);
        const json* costs = Get(*s, "cost_to_next");
        if (costs == nullptr || !costs->is_array()) {
            sd.Error("field 'cost_to_next' must be an array of integers");
        } else {
            eco.upgrades.cost_to_next.clear();
            for (const json& c : *costs) {
                if (!c.is_number_integer() || c.get<std::int64_t>() < 1) {
                    sd.Error("cost_to_next entries must be integers >= 1");
                    break;
                }
                eco.upgrades.cost_to_next.push_back(c.get<std::int64_t>());
            }
            if (eco.upgrades.cost_to_next.size() != static_cast<std::size_t>(eco.upgrades.max_level - 1)) {
                sd.Error("cost_to_next must have max_level - 1 = " + std::to_string(eco.upgrades.max_level - 1) +
                         " entries (has " + std::to_string(eco.upgrades.cost_to_next.size()) + ")");
            }
        }
        if (GetNumber(sd, *s, "damage_pct_per_level", eco.upgrades.damage_pct_per_level, true)) {
            CheckRange(sd, "damage_pct_per_level", eco.upgrades.damage_pct_per_level, 0.0, 100.0);
        }
    }
    if (const json* s = Section(d, doc, "supplies")) {
        const Diag sd = d.Sub(": supplies");
        CheckKeys(sd, *s, {"per_kill", "per_arena_clear"});
        if (GetNumber(sd, *s, "per_kill", eco.supplies.per_kill, true) && eco.supplies.per_kill < 0.0) sd.Error("per_kill must be >= 0");
        if (GetInt(sd, *s, "per_arena_clear", eco.supplies.per_arena_clear, true) && eco.supplies.per_arena_clear < 0) {
            sd.Error("per_arena_clear must be >= 0");
        }
    }
    if (const json* s = Section(d, doc, "credits")) {
        const Diag sd = d.Sub(": credits");
        CheckKeys(sd, *s, {"per_kill", "per_arena_clear", "run_complete_bonus", "death_rate", "rating_mult"});
        if (GetInt(sd, *s, "per_kill", eco.credits.per_kill, true) && eco.credits.per_kill < 0) sd.Error("per_kill must be >= 0");
        if (GetInt(sd, *s, "per_arena_clear", eco.credits.per_arena_clear, true) && eco.credits.per_arena_clear < 0) {
            sd.Error("per_arena_clear must be >= 0");
        }
        if (GetInt(sd, *s, "run_complete_bonus", eco.credits.run_complete_bonus, true) && eco.credits.run_complete_bonus < 0) {
            sd.Error("run_complete_bonus must be >= 0");
        }
        if (GetNumber(sd, *s, "death_rate", eco.credits.death_rate, true)) CheckRange(sd, "death_rate", eco.credits.death_rate, 0.0, 1.0);
        ReadRatingTable(sd, *s, "rating_mult", eco.credits.rating_mult, 0.0, 10.0);
    }
    if (const json* s = Section(d, doc, "rating")) {
        const Diag sd = d.Sub(": rating");
        CheckKeys(sd, *s, {"s_time_fraction", "a_time_fraction", "low_damage_fraction", "score"});
        // Score climb (rm/score.h): every field optional, the defaults in EconomyConfig::RatingRules::Score.
        if (const json* sc = Get(*s, "score"); sc != nullptr) {
            const Diag scd = sd.Sub(".score");
            auto& r = eco.rating.score;
            if (!sc->is_object()) {
                scd.Error("must be an object");
            } else {
                CheckKeys(scd, *sc, {"enabled", "hp_per_point", "default_points", "min_points", "max_points", "boss_points",
                                     "elite_mult", "chain_seconds", "chain_full", "chain_max", "clean_step_seconds",
                                     "clean_step", "clean_max", "untouched_bonus", "quick_per_second", "quick_max",
                                     "finisher_points", "par_mult", "marks", "plus_credits_mult", "taunt_meters", "taunt_cooldown",
                                     "taunt_style_seconds", "_comment"});
                GetBool(scd, *sc, "enabled", r.enabled, false);
                const auto number = [&](const char* key, double& out, double lo, double hi) {
                    if (GetNumber(scd, *sc, key, out, false)) CheckRange(scd, key, out, lo, hi);
                };
                const auto integer = [&](const char* key, int& out, std::int64_t lo, std::int64_t hi) {
                    std::int64_t v = out;
                    if (!GetInt(scd, *sc, key, v, false)) return;
                    if (v < lo || v > hi) scd.Error(std::string(key) + " is out of range");
                    else out = static_cast<int>(v);
                };
                number("hp_per_point", r.hp_per_point, 0.01, 1000.0);
                number("default_points", r.default_points, 1.0, 100000.0);
                integer("min_points", r.min_points, 0, 100000);
                integer("max_points", r.max_points, 1, 1000000);
                integer("boss_points", r.boss_points, 0, 1000000);
                number("elite_mult", r.elite_mult, 0.0, 100.0);
                number("chain_seconds", r.chain_seconds, 0.0, 60.0);
                integer("chain_full", r.chain_full, 2, 1000);
                number("chain_max", r.chain_max, 1.0, 100.0);
                number("clean_step_seconds", r.clean_step_seconds, 0.1, 600.0);
                number("clean_step", r.clean_step, 0.0, 10.0);
                number("clean_max", r.clean_max, 0.0, 100.0);
                number("untouched_bonus", r.untouched_bonus, 0.0, 100.0);
                number("quick_per_second", r.quick_per_second, 0.0, 1.0);
                number("quick_max", r.quick_max, 0.0, 100.0);
                integer("finisher_points", r.finisher_points, 0, 1000000);
                number("par_mult", r.par_mult, 0.01, 100.0);
                number("plus_credits_mult", r.plus_credits_mult, 0.0, 100.0);
                number("taunt_meters", r.taunt_meters, 0.0, 50.0);
                number("taunt_cooldown", r.taunt_cooldown, 0.0, 600.0);
                number("taunt_style_seconds", r.taunt_style_seconds, 0.0, 10.0);
                if (r.min_points > r.max_points) scd.Error("min_points must be <= max_points");
                if (const json* m = Get(*sc, "marks"); m != nullptr) {
                    if (!m->is_array() || m->size() != r.marks.size()) {
                        scd.Error("marks must be 5 numbers (C, B, A, S, S+), rising");
                    } else {
                        for (std::size_t i = 0; i < r.marks.size(); ++i) {
                            if (!(*m)[i].is_number() || (i > 0 && (*m)[i].get<double>() <= (*m)[i - 1].get<double>())) {
                                scd.Error("marks must be 5 numbers (C, B, A, S, S+), rising");
                                break;
                            }
                            r.marks[i] = (*m)[i].get<double>();
                        }
                    }
                }
            }
        }
        if (GetNumber(sd, *s, "s_time_fraction", eco.rating.s_time_fraction, true)) {
            CheckRange(sd, "s_time_fraction", eco.rating.s_time_fraction, 0.0, 10.0, true);
        }
        if (GetNumber(sd, *s, "a_time_fraction", eco.rating.a_time_fraction, true)) {
            CheckRange(sd, "a_time_fraction", eco.rating.a_time_fraction, eco.rating.s_time_fraction, 10.0);
        }
        if (GetNumber(sd, *s, "low_damage_fraction", eco.rating.low_damage_fraction, true)) {
            CheckRange(sd, "low_damage_fraction", eco.rating.low_damage_fraction, 0.0, 10.0, true);
        }
    }
    if (const json* s = Section(d, doc, "damage")) {
        const Diag sd = d.Sub(": damage");
        auto& dm = eco.damage;
        CheckKeys(sd, *s, {"outgoing_min", "outgoing_max", "incoming_min", "incoming_max", "held_hit_max_fraction",
                           "default_crit_multiplier", "max_crit_chance"});
        GetNumber(sd, *s, "outgoing_min", dm.outgoing_min, true);
        GetNumber(sd, *s, "outgoing_max", dm.outgoing_max, true);
        GetNumber(sd, *s, "incoming_min", dm.incoming_min, true);
        GetNumber(sd, *s, "incoming_max", dm.incoming_max, true);
        if (!(dm.outgoing_min > 0.0 && dm.outgoing_min < dm.outgoing_max && dm.outgoing_max <= 100.0)) {
            sd.Error("outgoing clamp must satisfy 0 < outgoing_min < outgoing_max <= 100");
        }
        if (!(dm.incoming_min > 0.0 && dm.incoming_min < dm.incoming_max && dm.incoming_max <= 100.0)) {
            sd.Error("incoming clamp must satisfy 0 < incoming_min < incoming_max <= 100");
        }
        if (GetNumber(sd, *s, "held_hit_max_fraction", dm.held_hit_max_fraction, false)) {  // optional: 0, no cap
            CheckRange(sd, "held_hit_max_fraction", dm.held_hit_max_fraction, 0.0, 1.0);  // 0: no cap
        }
        if (GetNumber(sd, *s, "default_crit_multiplier", dm.default_crit_multiplier, true)) {
            CheckRange(sd, "default_crit_multiplier", dm.default_crit_multiplier, 1.0, 10.0);
        }
        if (GetNumber(sd, *s, "max_crit_chance", dm.max_crit_chance, true)) {
            CheckRange(sd, "max_crit_chance", dm.max_crit_chance, 0.0, 1.0);
        }
    }
    if (const json* s = Section(d, doc, "shop")) {
        const Diag sd = d.Sub(": shop");
        CheckKeys(sd, *s, {"heal_fraction", "heal_price", "reroll_price", "perk_price", "weapon_price", "perk_offers",
                           "item_offers", "restock_price", "restock_price_step", "unlisted_sale", "weapon_reference_price",
                           "weapon_ease_above"});
        if (GetInt(sd, *s, "weapon_reference_price", eco.shop.weapon_reference_price, false) && eco.shop.weapon_reference_price < 0) {
            sd.Error("weapon_reference_price must be >= 0");
        }
        if (GetInt(sd, *s, "weapon_ease_above", eco.shop.weapon_ease_above, false) && eco.shop.weapon_ease_above < 0) {
            sd.Error("weapon_ease_above must be >= 0");
        }
        if (GetInt(sd, *s, "unlisted_sale", eco.shop.unlisted_sale, false) && eco.shop.unlisted_sale < 0) sd.Error("unlisted_sale must be >= 0");
        if (GetInt(sd, *s, "restock_price", eco.shop.restock_price, false) && eco.shop.restock_price < 0) {
            sd.Error("restock_price must be >= 0");
        }
        if (GetInt(sd, *s, "restock_price_step", eco.shop.restock_price_step, false) && eco.shop.restock_price_step < 0) {
            sd.Error("restock_price_step must be >= 0");
        }
        GetIntRange(sd, *s, "item_offers", eco.shop.item_offers, false, 0, 6);
        if (GetNumber(sd, *s, "heal_fraction", eco.shop.heal_fraction, true)) {
            CheckRange(sd, "heal_fraction", eco.shop.heal_fraction, 0.0, 1.0, true);
        }
        if (GetInt(sd, *s, "heal_price", eco.shop.heal_price, true) && eco.shop.heal_price < 0) sd.Error("heal_price must be >= 0");
        if (GetInt(sd, *s, "reroll_price", eco.shop.reroll_price, true) && eco.shop.reroll_price < 0) sd.Error("reroll_price must be >= 0");
        ReadRarityPrices(sd, *s, "perk_price", eco.shop.perk_price);
        ReadRarityPrices(sd, *s, "weapon_price", eco.shop.weapon_price);
        GetIntRange(sd, *s, "perk_offers", eco.shop.perk_offers, true, 0, 6);
    }
    if (Get(doc, "coop") != nullptr) {
        if (const json* s = Section(d, doc, "coop")) {
            const Diag cd = d.Sub(": coop");
            CheckKeys(cd, *s, {"enemy_mult", "alive_mult", "boss_hp_mult", "revive_health", "max_players", "groups", "_comment"});
            if (GetNumber(cd, *s, "enemy_mult", eco.coop.enemy_mult, false)) CheckRange(cd, "enemy_mult", eco.coop.enemy_mult, 1.0, 4.0);
            if (GetNumber(cd, *s, "alive_mult", eco.coop.alive_mult, false)) CheckRange(cd, "alive_mult", eco.coop.alive_mult, 1.0, 3.0);
            if (GetNumber(cd, *s, "boss_hp_mult", eco.coop.boss_hp_mult, false)) CheckRange(cd, "boss_hp_mult", eco.coop.boss_hp_mult, 1.0, 4.0);
            if (GetNumber(cd, *s, "revive_health", eco.coop.revive_health, false)) CheckRange(cd, "revive_health", eco.coop.revive_health, 0.05, 1.0);
            std::int64_t players = eco.coop.max_players;
            if (GetInt(cd, *s, "max_players", players, false)) CheckRange(cd, "max_players", static_cast<double>(players), 1, 4);
            eco.coop.max_players = static_cast<int>(players);
            // Three and four players online (economy.h Coop::groups): each size once, above a pair, up to max_players.
            eco.coop.groups.clear();
            if (const json* groups = Get(*s, "groups")) {
                if (!groups->is_array()) cd.Error("field 'groups' must list {players, enemy_mult, alive_mult, boss_hp_mult} entries");
                for (std::size_t i = 0; groups->is_array() && i < groups->size(); ++i) {
                    const json& g = (*groups)[i];
                    const Diag gd = cd.Sub(": groups[" + std::to_string(i) + "]");
                    if (!g.is_object()) {
                        gd.Error("must be an object");
                        continue;
                    }
                    CheckKeys(gd, g, {"players", "enemy_mult", "alive_mult", "boss_hp_mult", "_comment"});
                    EconomyConfig::Coop::Group group;
                    GetIntRange(gd, g, "players", group.players, true, 3, 4);
                    if (GetNumber(gd, g, "enemy_mult", group.enemy_mult, true)) CheckRange(gd, "enemy_mult", group.enemy_mult, 1.0, 6.0);
                    if (GetNumber(gd, g, "alive_mult", group.alive_mult, true)) CheckRange(gd, "alive_mult", group.alive_mult, 1.0, 4.0);
                    if (GetNumber(gd, g, "boss_hp_mult", group.boss_hp_mult, true)) CheckRange(gd, "boss_hp_mult", group.boss_hp_mult, 1.0, 6.0);
                    if (group.players > eco.coop.max_players) gd.Error("players " + std::to_string(group.players) + " is more than max_players");
                    for (const auto& seen : eco.coop.groups) {
                        if (seen.players == group.players) gd.Error("players " + std::to_string(group.players) + " is listed twice");
                    }
                    eco.coop.groups.push_back(group);
                }
            }
        }
    }
    if (Get(doc, "elites") != nullptr) {
        if (const json* s = Section(d, doc, "elites")) {
            const Diag ed = d.Sub(": elites");
            auto& el = eco.elites;
            CheckKeys(ed, *s, {"_comment", "unlock", "from_arena", "chance", "chance_per_arena", "max_chance", "elements", "supplies_mult",
                               "aura_every", "burn_seconds", "burn_fraction", "shock_every", "shock_charge", "shock_radius", "shock_fraction",
                               "chill_seconds", "chill_slow", "blast_delay", "blast_radius", "blast_fraction", "blast_enemy_damage",
                               "cloud_seconds", "cloud_radius", "cloud_fraction", "affixes", "max_alive", "hp_mult", "scale", "key",
                               "armored_damage", "armor_fraction", "swift_speed", "regen_per_second", "regen_after", "vampiric_heal"});
            GetString(ed, *s, "unlock", el.unlock, false);
            std::int64_t from = el.from_arena;
            if (GetInt(ed, *s, "from_arena", from, false)) CheckRange(ed, "from_arena", static_cast<double>(from), 1, 100);
            el.from_arena = static_cast<int>(from);
            const auto num = [&](const char* key, double& v, double lo, double hi) {
                if (GetNumber(ed, *s, key, v, false)) CheckRange(ed, key, v, lo, hi);
            };
            num("chance", el.chance, 0.0, 1.0);
            num("chance_per_arena", el.chance_per_arena, 0.0, 1.0);
            num("max_chance", el.max_chance, 0.0, 1.0);
            num("supplies_mult", el.supplies_mult, 0.0, 20.0);
            num("aura_every", el.aura_every, 0.2, 30.0);
            num("burn_seconds", el.burn_seconds, 0.0, 30.0);
            num("burn_fraction", el.burn_fraction, 0.0, 1.0);
            num("shock_every", el.shock_every, 1.0, 60.0);
            num("shock_charge", el.shock_charge, 0.0, 10.0);
            num("shock_radius", el.shock_radius, 0.0, 3000.0);
            num("shock_fraction", el.shock_fraction, 0.0, 1.0);
            num("chill_seconds", el.chill_seconds, 0.0, 30.0);
            num("chill_slow", el.chill_slow, 0.0, 0.9);
            num("blast_delay", el.blast_delay, 0.0, 10.0);
            num("blast_radius", el.blast_radius, 0.0, 3000.0);
            num("blast_fraction", el.blast_fraction, 0.0, 1.0);
            num("blast_enemy_damage", el.blast_enemy_damage, 0.0, 30000.0);
            num("cloud_seconds", el.cloud_seconds, 0.0, 60.0);
            num("cloud_radius", el.cloud_radius, 0.0, 3000.0);
            num("cloud_fraction", el.cloud_fraction, 0.0, 1.0);
            GetStringList(ed, *s, "elements", el.elements, false);
            for (const std::string& e : el.elements) {
                if (!ParseElement(e)) ed.Error("unknown element " + Q(e));
            }
            GetStringList(ed, *s, "affixes", el.affixes, false);
            for (const std::string& a : el.affixes) {
                if (a != "armored" && a != "swift" && a != "regenerating" && a != "vampiric" && a != "volatile") {
                    ed.Error("unknown affix " + Q(a) + " (armored, swift, regenerating, vampiric, volatile)");
                }
            }
            std::int64_t maxAlive = el.max_alive;
            if (GetInt(ed, *s, "max_alive", maxAlive, false)) CheckRange(ed, "max_alive", static_cast<double>(maxAlive), 0, 20);
            el.max_alive = static_cast<int>(maxAlive);
            num("hp_mult", el.hp_mult, 0.5, 10.0);
            num("scale", el.scale, 0.5, 2.0);
            GetBool(ed, *s, "key", el.key, false);
            num("armored_damage", el.armored_damage, 0.0, 1.0);
            num("armor_fraction", el.armor_fraction, 0.0, 1.0);
            num("swift_speed", el.swift_speed, 1.0, 3.0);
            num("regen_per_second", el.regen_per_second, 0.0, 0.5);
            num("regen_after", el.regen_after, 0.0, 30.0);
            num("vampiric_heal", el.vampiric_heal, 0.0, 20.0);
            if (el.chance > 0.0 && el.elements.empty() && el.affixes.empty()) ed.Error("elites with a chance need at least one element or affix");
            if (el.max_chance < el.chance) el.max_chance = el.chance;
        }
    }
    if (Get(doc, "keys") != nullptr) {
        if (const json* s = Section(d, doc, "keys")) {
            const Diag kd = d.Sub(": keys");
            CheckKeys(kd, *s, {"enabled", "drop_chance", "classes", "start", "max"});
            GetBool(kd, *s, "enabled", eco.keys.enabled, false);
            if (GetNumber(kd, *s, "drop_chance", eco.keys.drop_chance, false)) CheckRange(kd, "drop_chance", eco.keys.drop_chance, 0.0, 1.0);
            GetStringList(kd, *s, "classes", eco.keys.classes, false);
            std::int64_t start = eco.keys.start, max = eco.keys.max;
            if (GetInt(kd, *s, "start", start, false)) CheckRange(kd, "start", static_cast<double>(start), 0, 99);
            if (GetInt(kd, *s, "max", max, false)) CheckRange(kd, "max", static_cast<double>(max), 1, 99);
            eco.keys.start = static_cast<int>(start);
            eco.keys.max = static_cast<int>(max);
            if (eco.keys.enabled && eco.keys.classes.empty()) kd.Error("enabled keys need at least one enemy class prefix");
        }
    }
    if (Get(doc, "supply_crates") != nullptr) {
        if (const json* s = Section(d, doc, "supply_crates")) {
            const Diag sd = d.Sub(": supply_crates");
            auto& sc = eco.supply_crates;
            CheckKeys(sd, *s, {"_comment", "enabled", "wait_seconds", "take_seconds", "still_radius", "reach", "min_distance",
                               "max_distance", "rounds", "boss"});
            GetBool(sd, *s, "enabled", sc.enabled, false);
            const auto num = [&](const char* key, double& v, double lo, double hi) {
                if (GetNumber(sd, *s, key, v, false)) CheckRange(sd, key, v, lo, hi);
            };
            num("wait_seconds", sc.wait_seconds, 0.0, 60.0);
            num("take_seconds", sc.take_seconds, 0.25, 30.0);
            num("still_radius", sc.still_radius, 10.0, 1000.0);
            num("reach", sc.reach, 50.0, 2000.0);
            num("min_distance", sc.min_distance, 0.0, 20000.0);
            num("max_distance", sc.max_distance, 0.0, 50000.0);
            if (sc.max_distance < sc.min_distance) sd.Error("max_distance must be >= min_distance");
            const auto rounds = [](const Diag& rd, const json& obj, StringMap<int>& out) {
                const json* r = Get(obj, "rounds");
                if (r == nullptr) return;
                if (!r->is_object()) {
                    rd.Error("field 'rounds' must be an object of weapon categories");
                    return;
                }
                for (const auto& [category, v] : r->items()) {
                    if (!ParseWeaponCategory(category)) {
                        rd.Error("rounds: unknown weapon category " + Q(category));
                    } else if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 999) {
                        rd.Error("rounds " + Q(category) + " must be a whole number 1..999");
                    } else {
                        out[category] = static_cast<int>(v.get<std::int64_t>());
                    }
                }
            };
            rounds(sd, *s, sc.rounds);
            if (sc.enabled && sc.rounds.empty()) sd.Error("enabled supply crates need rounds for at least one gun class");
            // A boss arena's own (the Better Resupply on Bosses workshop, 2026-12-25).
            if (const json* b = Get(*s, "boss")) {
                const Diag bd = sd.Sub(": boss");
                if (!b->is_object()) {
                    bd.Error("must be an object");
                } else {
                    CheckKeys(bd, *b, {"_comment", "rounds", "low_share", "max_distance"});
                    rounds(bd, *b, sc.boss.rounds);
                    if (GetNumber(bd, *b, "low_share", sc.boss.low_share, false)) CheckRange(bd, "low_share", sc.boss.low_share, 0.0, 1.0);
                    if (GetNumber(bd, *b, "max_distance", sc.boss.max_distance, false)) {
                        CheckRange(bd, "max_distance", sc.boss.max_distance, 0.0, 50000.0);
                    }
                    if (sc.boss.max_distance < sc.min_distance) bd.Error("max_distance must be >= the crates' min_distance");
                    // Every class the other crates give, so a gun that gets a crate elsewhere gets one on a boss too.
                    if (!sc.boss.rounds.empty()) {
                        for (const auto& entry : sc.rounds) {
                            if (sc.boss.rounds.count(entry.first) == 0) bd.Error("rounds: no count for " + Q(entry.first) + " (the crates' rounds have one)");
                        }
                    }
                }
            }
        }
    }
    if (Get(doc, "chests") != nullptr) {
        if (const json* s = Section(d, doc, "chests")) {
            const Diag sd = d.Sub(": chests");
            CheckKeys(sd, *s, {"per_arena", "supplies_base", "supplies_per_arena", "item_chance", "weapon_chance"});
            std::int64_t perArena = eco.chests.per_arena;
            if (GetInt(sd, *s, "per_arena", perArena, false) && (perArena < 0 || perArena > 16)) sd.Error("per_arena must be 0..16");
            eco.chests.per_arena = static_cast<int>(perArena);
            if (GetInt(sd, *s, "supplies_base", eco.chests.supplies_base, false) && eco.chests.supplies_base < 0) {
                sd.Error("supplies_base must be >= 0");
            }
            if (GetInt(sd, *s, "supplies_per_arena", eco.chests.supplies_per_arena, false) && eco.chests.supplies_per_arena < 0) {
                sd.Error("supplies_per_arena must be >= 0");
            }
            if (GetNumber(sd, *s, "item_chance", eco.chests.item_chance, false)) CheckRange(sd, "item_chance", eco.chests.item_chance, 0.0, 1.0);
            if (GetNumber(sd, *s, "weapon_chance", eco.chests.weapon_chance, false)) CheckRange(sd, "weapon_chance", eco.chests.weapon_chance, 0.0, 1.0);
            if (eco.chests.item_chance + eco.chests.weapon_chance > 1.0) sd.Error("item_chance + weapon_chance must be <= 1");
        }
    }
    if (Get(doc, "enemy_threat") != nullptr) {
        if (const json* s = Section(d, doc, "enemy_threat")) {
            const Diag td = d.Sub(": enemy_threat");
            CheckKeys(td, *s, {"enabled", "later_arena_bonus", "max_level", "max_alive_by_level", "specials_from_level",
                               "default", "weapons", "classes", "class_weight_by_level", "max_per_arena"});
            EconomyConfig::EnemyThreat& t = eco.enemy_threat;
            GetBool(td, *s, "enabled", t.enabled, false);
            GetIntRange(td, *s, "max_level", t.max_level, false, 1, 9);
            GetIntRange(td, *s, "later_arena_bonus", t.later_arena_bonus, false, 0, 9);
            GetIntRange(td, *s, "specials_from_level", t.specials_from_level, false, 1, 10);
            GetIntRange(td, *s, "default", t.table.fallback, false, 1, t.max_level);
            auto level = [&](const Diag& ld, const json& v, const std::string& what, int& out) {
                if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > t.max_level) {
                    ld.Error(what + " must be a level 1.." + std::to_string(t.max_level));
                    return false;
                }
                out = v.get<int>();
                return true;
            };
            if (const json* m = Get(*s, "max_alive_by_level")) {
                if (!m->is_array() || m->size() != static_cast<std::size_t>(t.max_level)) {
                    td.Error("max_alive_by_level must hold one count per level (" + std::to_string(t.max_level) + ")");
                } else {
                    for (const json& v : *m) {
                        if (!v.is_number_integer() || v.get<std::int64_t>() < 1 || v.get<std::int64_t>() > 40) {
                            td.Error("max_alive_by_level entries must be 1..40");
                            break;
                        }
                        t.max_alive_by_level.push_back(v.get<int>());
                    }
                }
            }
            if (const json* w = Get(*s, "weapons")) {
                if (!w->is_object()) {
                    td.Error("weapons must be an object");
                } else {
                    for (const auto& [key, value] : w->items()) {
                        int lv = 0;
                        if (!level(td, value, "weapon " + Q(key), lv)) continue;
                        if (key == "none") {
                            t.table.none = lv;
                            continue;
                        }
                        const bool hex = key.size() == 2 && std::all_of(key.begin(), key.end(), [](char c) {
                            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                        });
                        if (!hex) td.Error("weapon " + Q(key) + " must be \"none\" or two lower-case hex digits");
                        else t.table.weapons[std::stoi(key, nullptr, 16)] = lv;
                    }
                }
            }
            if (const json* c = Get(*s, "classes")) {
                if (!c->is_object()) {
                    td.Error("classes must be an object");
                } else {
                    for (const auto& [key, value] : c->items()) {
                        int lv = 0;
                        if (key.rfind("uEm", 0) != 0) td.Error("class " + Q(key) + " must be an enemy class (uEm..)");
                        else if (level(td, value, "class " + Q(key), lv)) t.table.classes[key] = lv;
                    }
                }
            }
            if (const json* cw = Get(*s, "class_weight_by_level")) {
                if (!cw->is_object()) {
                    td.Error("class_weight_by_level must be an object (enemy class -> a weight per level)");
                } else {
                    for (const auto& [key, value] : cw->items()) {
                        std::vector<double> by;
                        bool ok = key.rfind("uEm", 0) == 0 && value.is_array() && !value.empty() &&
                                  value.size() <= static_cast<std::size_t>(std::max(1, t.max_level));
                        for (const json& w : ok ? value : json::array()) {
                            if (!w.is_number() || w.get<double>() < 0.0 || w.get<double>() > 20.0) ok = false;
                            else by.push_back(w.get<double>());
                        }
                        if (!ok) td.Error("class_weight_by_level " + Q(key) + " must be an enemy class with 1..max_level weights of 0..20");
                        else t.table.class_weight[key] = std::move(by);
                    }
                }
            }
            if (const json* mp = Get(*s, "max_per_arena")) {
                if (!mp->is_object()) {
                    td.Error("max_per_arena must be an object (enemy class -> the most one arena fields)");
                } else {
                    for (const auto& [key, value] : mp->items()) {
                        if (key.rfind("uEm", 0) != 0 || !value.is_number_integer() || value.get<std::int64_t>() < 1 || value.get<std::int64_t>() > 99)
                            td.Error("max_per_arena " + Q(key) + " must be an enemy class with a count of 1..99");
                        else t.table.max_per_arena[key] = value.get<int>();
                    }
                }
            }
            if (t.specials_from_level > t.max_level + 1) td.Error("specials_from_level must be at most max_level + 1");
        }
    }
    if (Get(doc, "run_rosters") != nullptr) {
        if (const json* s = Section(d, doc, "run_rosters")) {
            const Diag rd = d.Sub(": run_rosters");
            CheckKeys(rd, *s, {"enabled", "from_arena", "normal_guests", "special_guests", "max_classes", "normal_share",
                               "special_share", "guests", "always_from_level", "normal_guests_by_level",
                               "special_guests_by_level", "max_classes_by_level"});
            EconomyConfig::RunRosters& r = eco.run_rosters;
            GetBool(rd, *s, "enabled", r.enabled, false);
            GetIntRange(rd, *s, "from_arena", r.from_arena, false, 1, 9);
            GetIntRange(rd, *s, "normal_guests", r.normal_guests, false, 0, 3);
            GetIntRange(rd, *s, "special_guests", r.special_guests, false, 0, 3);
            GetIntRange(rd, *s, "max_classes", r.max_classes, false, 1, 12);
            auto byLevel = [&](const char* key, std::vector<int>& out, int lo, int hi) {
                const json* a = Get(*s, key);
                if (a == nullptr) return;
                if (!a->is_array() || a->empty() || a->size() > 10) {
                    rd.Error(std::string(key) + " must hold one count per threat level (1..10 of them)");
                    return;
                }
                for (const json& v : *a) {
                    if (!v.is_number_integer() || v.get<std::int64_t>() < lo || v.get<std::int64_t>() > hi) {
                        rd.Error(std::string(key) + " entries must be " + std::to_string(lo) + ".." + std::to_string(hi));
                        out.clear();
                        return;
                    }
                    out.push_back(v.get<int>());
                }
            };
            byLevel("normal_guests_by_level", r.normal_guests_by_level, 0, 3);
            byLevel("special_guests_by_level", r.special_guests_by_level, 0, 3);
            byLevel("max_classes_by_level", r.max_classes_by_level, 1, 12);
            // Below 1: a share of 1 would leave the map's own enemies no picks at all.
            if (GetNumber(rd, *s, "normal_share", r.normal_share, false)) CheckRange(rd, "normal_share", r.normal_share, 0.0, 0.9);
            if (GetNumber(rd, *s, "special_share", r.special_share, false)) CheckRange(rd, "special_share", r.special_share, 0.0, 0.9);
            if (const json* g = Get(*s, "guests")) {
                if (!g->is_object()) {
                    rd.Error("guests must be an object (enemy class -> home map key)");
                } else {
                    for (const auto& [key, value] : g->items()) {
                        if (key.rfind("uEm", 0) != 0) rd.Error("guest " + Q(key) + " must be an enemy class (uEm..)");
                        else if (!value.is_number_integer()) rd.Error("guest " + Q(key) + " needs its home map key (a number)");
                        else r.guests[key] = value.get<int>();
                    }
                }
            }
            if (const json* a = Get(*s, "always_from_level")) {
                if (!a->is_object()) {
                    rd.Error("always_from_level must be an object (guest class -> threat level)");
                } else {
                    for (const auto& [key, value] : a->items()) {
                        if (r.guests.count(key) == 0) rd.Error("always_from_level " + Q(key) + " must be one of the guests");
                        else if (!value.is_number_integer() || value.get<int>() < 1 || value.get<int>() > 10) rd.Error("always_from_level " + Q(key) + " must be a level 1..10");
                        else r.always_from_level[key] = value.get<int>();
                    }
                }
            }
            if (r.enabled && r.guests.empty()) rd.Error("enabled run_rosters need at least one guest class");
        }
    }
    if (Get(doc, "ladder") != nullptr) {
        if (const json* s = Section(d, doc, "ladder")) {
            const Diag ld = d.Sub(": ladder");
            CheckKeys(ld, *s, {"enabled", "lengths", "finale", "endless", "growth_from_arena", "incoming_per_arena", "toughness_per_arena",
                               "budget_per_arena", "boss_hp_cap", "_comment"});
            EconomyConfig::Ladder& l = eco.ladder;
            GetBool(ld, *s, "enabled", l.enabled, false);
            GetIntRange(ld, *s, "boss_hp_cap", l.boss_hp_cap, false, 0, 1000000);
            GetIntRange(ld, *s, "growth_from_arena", l.growth_from_arena, false, 2, 20);
            if (GetNumber(ld, *s, "incoming_per_arena", l.incoming_per_arena, false)) CheckRange(ld, "incoming_per_arena", l.incoming_per_arena, 0.0, 1.0);
            if (GetNumber(ld, *s, "toughness_per_arena", l.toughness_per_arena, false)) CheckRange(ld, "toughness_per_arena", l.toughness_per_arena, 0.0, 1.0);
            GetIntRange(ld, *s, "budget_per_arena", l.budget_per_arena, false, 0, 20);
            if (const json* lengths = Get(*s, "lengths")) {
                if (!lengths->is_array()) ld.Error("lengths must be an array");
                else {
                    for (const json& e : *lengths) {
                        const Diag ed = ld.Sub(": lengths");
                        CheckKeys(ed, e, {"id", "name", "arenas", "easy_boss", "hard_boss", "unlocked_by", "boss_hp_mult"});
                        EconomyConfig::Ladder::Length len;
                        GetString(ed, e, "id", len.id, true);
                        GetString(ed, e, "name", len.name, true);
                        GetIntRange(ed, e, "arenas", len.arenas, true, 2, 20);
                        GetIntRange(ed, e, "easy_boss", len.easy_boss, true, 0, 9999);
                        // One boss map key or a list of them.
                        if (const auto hb = e.find("hard_boss"); hb != e.end()) {
                            const json list = hb->is_array() ? *hb : json::array({*hb});
                            for (const json& k : list) {
                                if (!k.is_number_integer() || k.get<std::int64_t>() < 0 || k.get<std::int64_t>() > 9999) {
                                    ed.Error("hard_boss must be a map key 0..9999 or a list of them");
                                } else if (!len.IsHard(k.get<int>())) {
                                    len.hard_bosses.push_back(k.get<int>());
                                }
                            }
                        }
                        GetString(ed, e, "unlocked_by", len.unlocked_by, false);
                        if (GetNumber(ed, e, "boss_hp_mult", len.boss_hp_mult, false)) CheckRange(ed, "boss_hp_mult", len.boss_hp_mult, 0.1, 10.0);
                        if (l.Find(len.id) != nullptr) ed.Error("duplicate length " + Q(len.id));
                        l.lengths.push_back(std::move(len));
                    }
                }
            }
            if (const json* f = Get(*s, "finale")) {
                const Diag fd = ld.Sub(": finale");
                CheckKeys(fd, *f, {"boss", "after", "needs_hard", "boss_hp_mult"});
                GetIntRange(fd, *f, "boss", l.finale.boss, false, -1, 9999);
                GetString(fd, *f, "after", l.finale.after, false);
                GetStringList(fd, *f, "needs_hard", l.finale.needs_hard, false);
                if (GetNumber(fd, *f, "boss_hp_mult", l.finale.boss_hp_mult, false)) CheckRange(fd, "boss_hp_mult", l.finale.boss_hp_mult, 0.1, 10.0);
            }
            if (const json* en = Get(*s, "endless")) {
                const Diag nd = ld.Sub(": endless");
                CheckKeys(nd, *en, {"id", "name", "unlocked_by", "boss_every", "boss_hp_per_round", "paced_as", "scramble_after",
                                    "scramble_choices"});
                GetIntRange(nd, *en, "scramble_after", l.endless.scramble_after, false, 0, 1000);
                if (const json* sc = Get(*en, "scramble_choices")) {
                    l.endless.scramble_choices.clear();
                    if (!sc->is_array() || sc->empty()) nd.Error("scramble_choices must be a list of counts");
                    for (const json& c : sc->is_array() ? *sc : json::array()) {
                        if (!c.is_number_integer() || c.get<int>() < 1 || c.get<int>() > 8) nd.Error("each scramble_choices count must be 1 to 8");
                        else l.endless.scramble_choices.push_back(c.get<int>());
                    }
                }
                GetString(nd, *en, "id", l.endless.id, true);
                GetString(nd, *en, "name", l.endless.name, false);
                GetString(nd, *en, "unlocked_by", l.endless.unlocked_by, false);
                GetIntRange(nd, *en, "boss_every", l.endless.boss_every, false, 2, 10);
                if (GetNumber(nd, *en, "boss_hp_per_round", l.endless.boss_hp_per_round, false)) {
                    CheckRange(nd, "boss_hp_per_round", l.endless.boss_hp_per_round, 0.0, 5.0);
                }
                GetString(nd, *en, "paced_as", l.endless.paced_as, false);
                if (l.Find(l.endless.id) != nullptr) nd.Error("endless id " + Q(l.endless.id) + " is also a length");
                if (!l.endless.paced_as.empty() && l.Find(l.endless.paced_as) == nullptr) {
                    nd.Error("paced_as names unknown length " + Q(l.endless.paced_as));
                }
                if (!l.endless.unlocked_by.empty() && l.endless.unlocked_by != "finale") {
                    const auto colon = l.endless.unlocked_by.find(':');
                    if (colon == std::string::npos || l.Find(l.endless.unlocked_by.substr(0, colon)) == nullptr) {
                        nd.Error("unlocked by unknown key " + Q(l.endless.unlocked_by));
                    }
                }
            }
            if (l.enabled && l.lengths.empty()) ld.Error("an enabled ladder needs at least one length");
            if (!l.lengths.empty() && !l.lengths.front().unlocked_by.empty()) ld.Error("the first length must be open from the start (no unlocked_by)");
            for (const auto& len : l.lengths) {
                if (len.unlocked_by.empty()) continue;
                const auto colon = len.unlocked_by.find(':');
                const auto* base = colon == std::string::npos ? nullptr : l.Find(len.unlocked_by.substr(0, colon));
                if (base == nullptr) ld.Error("length " + Q(len.id) + " is unlocked by unknown key " + Q(len.unlocked_by));
            }
            // A run fights a boss at every length's arenas: the lengths must grow.
            for (std::size_t i = 1; i < l.lengths.size(); ++i) {
                if (l.lengths[i].arenas <= l.lengths[i - 1].arenas) {
                    ld.Error("length " + Q(l.lengths[i].id) + " must have more arenas than " + Q(l.lengths[i - 1].id));
                }
            }
            if (l.finale.boss >= 0) {
                const auto* after = l.Find(l.finale.after);
                if (after == nullptr) ld.Error("finale.after names unknown length " + Q(l.finale.after));
                for (const std::string& id : l.finale.needs_hard) {
                    const auto* tier = l.Find(id);
                    if (tier == nullptr || tier->hard_bosses.empty() || (after != nullptr && tier->arenas >= after->arenas)) {
                        ld.Error("finale.needs_hard: " + Q(id) + " must be a shorter length with a hard boss");
                    }
                }
            }
        }
    }
    if (const json* s = Section(d, doc, "run_map")) {
        const Diag sd = d.Sub(": run_map");
        CheckKeys(sd, *s, {"width"});
        GetIntRange(sd, *s, "width", eco.run_map.width, true, 1, 5);
    }
}

template <class T>
void IndexById(const Diag& d, const std::vector<T>& items, StringMap<std::size_t>& index,
               std::string_view what) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!index.emplace(items[i].id, i).second) d.Error("duplicate " + std::string(what) + " id " + Q(items[i].id));
    }
}

bool ReadFile(const std::filesystem::path& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream ss;
    ss << in.rdbuf();
    out = ss.str();
    return true;
}

}  // namespace

/// Builds a Content from parsed definitions and runs the cross-file checks.
class ContentBuilder {
public:
    static ContentLoadResult Build(const ContentSources& src) {
        ContentLoadResult result;
        auto content = std::make_shared<Content>();
        std::vector<std::string>& errors = result.errors;
        std::vector<std::string>& warnings = result.warnings;
        auto file = [&](const char* name) { return Diag{&errors, &warnings, name}; };

        if (auto doc = ParseDocument(file("perks.json"), src.perks)) ParsePerks(file("perks.json"), *doc, content->perks_);
        if (auto doc = ParseDocument(file("weapons.json"), src.weapons)) {
            ParseWeapons(file("weapons.json"), *doc, content->weapons_, content->affixes_, content->uniques_,
                         content->elements_, content->evolved_elements_);
            ParseNamedWeapons(file("weapons.json"), *doc, content->named_);
        }
        if (auto doc = ParseDocument(file("characters.json"), src.characters)) {
            ParseCharacters(file("characters.json"), *doc, content->characters_);
        }
        if (auto doc = ParseDocument(file("routes.json"), src.routes)) ParseRoutes(file("routes.json"), *doc, content->routes_);
        if (auto doc = ParseDocument(file("economy.json"), src.economy)) ParseEconomy(file("economy.json"), *doc, content->economy_);
        if (!src.loadouts.empty()) {
            if (auto doc = ParseDocument(file("loadouts.json"), src.loadouts)) ParseLoadouts(file("loadouts.json"), *doc, content->loadouts_);
        }
        if (!src.maps.empty()) {
            if (auto doc = ParseDocument(file("maps.json"), src.maps)) ParseMaps(file("maps.json"), *doc, content->maps_);
        }
        if (!src.stops.empty()) {
            if (auto doc = ParseDocument(file("stops.json"), src.stops)) ParseStops(file("stops.json"), *doc, content->stops_);
        }
        if (!src.missions.empty()) {
            if (auto doc = ParseDocument(file("missions.json"), src.missions)) ParseMissions(file("missions.json"), *doc, content->missions_);
        }
        // skills.json on the characters' skins (each skin's build gets its character's skill), before anything reads them.
        if (!src.skills.empty()) {
            if (auto doc = ParseDocument(file("skills.json"), src.skills)) ParseSkills(file("skills.json"), *doc, content->skills_);
            ApplySkills(content->characters_, content->skills_, errors);
        }

        IndexById(file("perks.json"), content->perks_, content->perk_index_, "perk");
        IndexById(file("weapons.json"), content->weapons_, content->weapon_index_, "weapon");
        IndexById(file("weapons.json"), content->uniques_, content->unique_index_, "unique affix");
        IndexById(file("weapons.json"), content->named_, content->named_index_, "named gun");
        IndexById(file("characters.json"), content->characters_, content->character_index_, "character");
        IndexById(file("routes.json"), content->routes_, content->route_index_, "route");

        CrossCheck(*content, errors, warnings);

        if (errors.empty()) result.content = std::move(content);
        return result;
    }

private:
    static void CrossCheck(Content& c, std::vector<std::string>& errors, std::vector<std::string>& warnings) {
        const Diag perks_d{&errors, &warnings, "perks.json"};
        const Diag chars_d{&errors, &warnings, "characters.json"};
        const Diag routes_d{&errors, &warnings, "routes.json"};
        const Diag eco_d{&errors, &warnings, "economy.json"};
        const Diag weapons_d{&errors, &warnings, "weapons.json"};

        // The guns a gun type mission never asks for.
        for (const std::string& id : c.missions_.category_skip) {
            if (c.FindWeapon(id) == nullptr) Diag{&errors, &warnings, "missions.json"}.Error("category_skip references unknown weapon " + Q(id));
        }

        // Perk references; normalise exclusions to be symmetric.
        for (PerkDef& p : c.perks_) {
            const Diag d = perks_d.Sub(": perk " + Q(p.id));
            for (const std::string& ex : p.exclusive_with) {
                if (ex == p.id) {
                    d.Error("excludes itself, so it can never be picked");
                } else if (c.FindPerk(ex) == nullptr) {
                    d.Error("exclusive_with references unknown perk " + Q(ex));
                }
            }
            for (const std::string& ch : p.characters) {
                if (c.FindCharacter(ch) == nullptr) d.Error("characters references unknown character " + Q(ch));
            }
            // skin_effects: a supply perk's, for skins of its own characters.
            if (!p.skin_effects.empty() && p.category != PerkCategory::Supply) d.Error("skin_effects are for supply perks");
            for (const auto& [skin, effects] : p.skin_effects) {
                (void)effects;
                const bool known = std::any_of(p.characters.begin(), p.characters.end(), [&](const std::string& ch) {
                    const CharacterDef* def = c.FindCharacter(ch);
                    return def != nullptr && FindSkin(*def, skin) != nullptr;
                });
                if (!known) d.Error("skin_effects names " + Q(skin) + ", not a skin of the perk's characters");
            }
            if (p.build) {
                for (const std::string& id : p.build->never_offered.ids) {
                    if (c.FindWeapon(id) == nullptr) d.Error("build never_offered references unknown weapon " + Q(id));
                }
                if (p.category == PerkCategory::Curse || p.category == PerkCategory::Skin) {
                    d.Error("a build is for perks chosen in the menu (style, supply, support)");
                }
            }
        }
        // stops.json's perks and curses: run-only perks and curses that exist.
        {
            const Diag stops_d{&errors, &warnings, "stops.json"};
            const auto perkOk = [&](const Diag& d, const std::string& id, bool curse) {
                if (id.empty() || id == "random") return;
                const PerkDef* p = c.FindPerk(id);
                if (p == nullptr) d.Error("names unknown perk " + Q(id));
                else if (curse && !p->IsCurse()) d.Error(Q(id) + " is not a curse");
                else if (!curse && !p->run_only) d.Error(Q(id) + " is not a run-only perk (perks.json \"run_only\": true)");
            };
            for (const std::string& id : c.stops_.curses) perkOk(stops_d.Sub(": curses"), id, true);
            perkOk(stops_d.Sub(": crate"), c.stops_.crate.perk, false);
            if (c.stops_.crate.perk == "random") stops_d.Sub(": crate").Error("its perk must be named, not random");
            for (const auto& [id, count] : c.stops_.crate.items) {
                (void)count;
                const EquipmentDef* e = c.loadouts_.FindEquipment(id);
                if (e == nullptr) stops_d.Sub(": crate").Error("names unknown equipment " + Q(id));
                else if (!e->Offerable()) stops_d.Sub(": crate").Error(Q(id) + " is not an item the rewards can give (a price and a game item)");
            }
            for (const StopDef& s : c.stops_.stops) {
                if (s.map >= 0 && c.FindMapByStage(s.map) == nullptr) {
                    stops_d.Sub(": stop " + Q(s.id)).Error("its picture names unknown map (stage " + std::to_string(s.map) + ")");
                }
                for (std::size_t i = 0; i < s.choices.size(); ++i) {
                    const Diag d = stops_d.Sub(": stop " + Q(s.id) + ": choice " + std::to_string(i + 1));
                    // The solo outcomes and the online ones (a choice's "online": the same checks).
                    std::vector<const StopOutcome*> outcomes{&s.choices[i].win, &s.choices[i].lose, &s.choices[i].fight_win};
                    if (const auto& online = s.choices[i].online) {
                        for (const auto* o : {&online->win, &online->lose, &online->fight_win})
                            if (*o) outcomes.push_back(&**o);
                    }
                    for (const StopOutcome* o : outcomes) {
                        perkOk(d, o->perk, false);
                        if ((o->crate || o->next.crate) && !c.stops_.crate.Any()) d.Error("a crate needs stops.json's 'crate' (its pick)");
                        perkOk(d.Sub(".next.clear_perk"), o->next.clear_perk, false);
                        perkOk(d, o->curse, true);
                        if (o->curse == "random" && c.stops_.curses.empty()) d.Error("a random curse needs stops.json's 'curses'");
                        // A fight on a named map: a map of maps.json; a swarm's class in that map's own roster (it loads with
                        // the stage), or, on the stop's own map, in some map's.
                        const StopArenaMods& n = o->next;
                        const MapDef* on = n.map >= 0 ? c.FindMapByStage(n.map) : nullptr;
                        if (n.map >= 0 && on == nullptr) d.Error("names unknown map (stage " + std::to_string(n.map) + ")");
                        if (on != nullptr && on->boss) d.Error("names a boss's map (stage " + std::to_string(n.map) + "): a fight is never a boss arena");
                        if (n.fight == "swarm") {
                            const auto has = [&](const MapDef& m) {
                                return std::any_of(m.roster.begin(), m.roster.end(), [&](const MapEnemy& e) { return e.unit_class == n.swarm_class; });
                            };
                            if (on != nullptr ? !has(*on) : std::none_of(c.maps_.begin(), c.maps_.end(), has)) {
                                d.Error("swarm class " + Q(n.swarm_class) + " is in no roster of " + (on ? Q(on->name) : std::string("any map")));
                            }
                        }
                        // A champion fight on a named map: one with a heavyweight of economy champions (The Executioner's
                        // Promise: Public Assembly's Executioner).
                        if (n.fight == "champion" && on != nullptr && c.economy_.champions.For(*on) == nullptr) {
                            d.Error("names a map with no champion (" + Q(on->name) + " holds none of economy champions' classes)");
                        }
                        // A big one the stop names: one of economy break_ins' classes (they load with any stage).
                        const auto& bigOnes = c.economy_.break_ins.classes;
                        if (!n.break_in_class.empty() && std::find(bigOnes.begin(), bigOnes.end(), n.break_in_class) == bigOnes.end()) {
                            d.Error("break_in_class " + Q(n.break_in_class) + " is not one of economy break_ins' classes");
                        }
                    }
                }
            }
        }
        for (const EquipmentDef& e : c.loadouts_.equipment) {
            for (const std::string& id : e.for_weapons) {
                if (c.FindWeapon(id) == nullptr) {
                    Diag{&errors, &warnings, "loadouts.json"}.Sub(": equipment " + Q(e.id)).Error("for_weapons references unknown weapon " + Q(id));
                }
            }
        }
        for (PerkDef& p : c.perks_) {
            for (const std::string& ex : p.exclusive_with) {
                if (ex == p.id) continue;
                const auto it = c.perk_index_.find(ex);
                if (it == c.perk_index_.end()) continue;
                PerkDef& other = c.perks_[it->second];
                if (std::find(other.exclusive_with.begin(), other.exclusive_with.end(), p.id) ==
                    other.exclusive_with.end()) {
                    other.exclusive_with.push_back(p.id);
                }
            }
        }

        // Characters.
        bool any_free = false;
        for (const CharacterDef& base : c.characters_) {
          // The character itself and every skin's variant of it must be playable.
          std::vector<std::pair<std::string, CharacterDef>> variants;
          variants.emplace_back(std::string(), base);
          for (const SkinDef& s : base.skins) variants.emplace_back(" skin " + Q(s.id), ApplySkin(base, s));
          for (const auto& [suffix, ch] : variants) {
            const Diag d = chars_d.Sub(": character " + Q(base.id) + suffix);
            for (const std::string& w : ch.starting_weapons) {
                const WeaponBaseDef* def = c.FindWeapon(w);
                if (def == nullptr) {
                    d.Error("starting_weapons references unknown weapon " + Q(w));
                } else if (!def->enabled && ch.enabled) {
                    d.Error("starting weapon " + Q(w) + " is disabled");
                }
            }
            const PerkDef* passive = nullptr;
            if (!ch.starting_passive.empty()) {
                passive = c.FindPerk(ch.starting_passive);
                if (passive == nullptr) {
                    d.Error("starting_passive references unknown perk " + Q(ch.starting_passive));
                } else if (!CharacterMayUsePerk(*passive, ch)) {
                    d.Error("starting_passive " + Q(ch.starting_passive) + " is restricted to other characters");
                } else if (passive->IsCurse()) {
                    d.Error("starting_passive " + Q(ch.starting_passive) + " is a curse");
                }
            }
            for (const std::string& s : ch.skill_pool) {
                const PerkDef* p = c.FindPerk(s);
                if (p == nullptr) {
                    d.Error("skill_pool references unknown perk " + Q(s));
                } else if (passive != nullptr &&
                           std::find(passive->exclusive_with.begin(), passive->exclusive_with.end(), s) !=
                               passive->exclusive_with.end()) {
                    d.Error("skill_pool perk " + Q(s) + " is excluded by the starting passive " +
                            Q(passive->id) + ", so it can never be picked");
                }
            }
          }
          for (const SkinDef& s : base.skins) {
            const Diag d = chars_d.Sub(": character " + Q(base.id) + " skin " + Q(s.id) + ": build");
            const SkinBuild& b = s.build;
            for (const WeaponFilter* f : {&b.offered_weapons, &b.usable_weapons, &b.uncapped_upgrades, &b.never_offered, &b.infinite_ammo}) {
                for (const std::string& id : f->ids) {
                    if (c.FindWeapon(id) == nullptr) d.Error("references unknown weapon " + Q(id));
                }
            }
            for (const std::string& id : b.extra_weapons) {
                const WeaponBaseDef* w = c.FindWeapon(id);
                if (w == nullptr) {
                    d.Error("extra_weapons references unknown weapon " + Q(id));
                } else if (!w->build_only) {
                    d.Error("extra_weapons lists " + Q(id) + ", which is not build_only (every build is offered it)");
                }
            }
            if (!b.shop_weapon.empty()) {
                const WeaponBaseDef* w = c.FindWeapon(b.shop_weapon);
                if (w == nullptr) {
                    d.Error("shop_weapon references unknown weapon " + Q(b.shop_weapon));
                } else if (w->build_only && std::find(b.extra_weapons.begin(), b.extra_weapons.end(), w->id) == b.extra_weapons.end()) {
                    d.Error("shop_weapon " + Q(w->id) + " is build_only and not in the build's extra_weapons");
                }
            }
            if (b.drops_as >= 0) {
                const auto& eq = c.loadouts().equipment;
                if (std::none_of(eq.begin(), eq.end(), [&b](const EquipmentDef& e) { return e.game_item == b.drops_as; })) {
                    d.Error("drops_as names a game item no loadouts.json equipment hands out");
                }
            }
            if (b.kill_item >= 0) {
                const auto& eq = c.loadouts().equipment;
                // Or one a charm crafts (the grenade launcher's flame rounds, Classic Jill's Reloading Tool): those load
                // with every run too (Rockfort Island's flame round, 2026-11-30).
                const auto crafted = [&c](std::int64_t item) {
                    const auto crafts = [item](const std::vector<CharmDef>& charms) {
                        return std::any_of(charms.begin(), charms.end(), [item](const CharmDef& ch) {
                            return std::find(ch.craft_items.begin(), ch.craft_items.end(), item) != ch.craft_items.end();
                        });
                    };
                    for (const CharacterDef& other : c.characters()) {
                        for (const SkinDef& sk : other.skins) {
                            if (crafts(sk.build.charms)) return true;
                        }
                    }
                    for (const PerkDef& perk : c.perks()) {
                        if (perk.build && crafts(perk.build->charms)) return true;
                    }
                    return false;
                };
                if (std::none_of(eq.begin(), eq.end(), [&b](const EquipmentDef& e) { return e.game_item == b.kill_item; }) &&
                    !crafted(b.kill_item)) {
                    d.Error("kill_item names a game item no loadouts.json equipment or charm hands out");
                }
            }
            for (const auto& [from, to] : b.items_as) {
                (void)from;
                const auto& eq = c.loadouts().equipment;
                const std::int64_t item = to;
                if (std::none_of(eq.begin(), eq.end(), [item](const EquipmentDef& e) { return e.game_item == item; })) {
                    d.Error("items_as gives a game item no loadouts.json equipment hands out");
                }
            }
            // A special that acts in the fight needs a limit (a cooldown, every_arenas, or a counted charge: kills, a stock,
            // a streak, the damage taken); the tester's element screen (element_pick) is no move. A long charge is a clock.
            const auto unlimited = [](const SkinSpecial& sp) {
                return !sp.kind.empty() && sp.kind != "element_pick" && sp.cooldown_seconds <= 0.0 && sp.every_arenas <= 0 &&
                       !sp.charge.Counted();
            };
            const auto clockless = [](const SkinSpecial& sp) { return sp.charge.kind == "long" && sp.cooldown_seconds <= 0.0; };
            for (int slot = 0; slot < kSpecialSlots; ++slot) {
                const SkinSpecial& sp = b.Special(slot);
                const std::string which = slot == 0 ? "special" : "special_" + std::to_string(slot + 1);
                if (clockless(sp)) d.Error(which + ": a long charge needs its cooldown_seconds");
                if (unlimited(sp)) d.Error(which + " has neither a cooldown nor every_arenas (it could be used without limit)");
                if (!sp.Any()) continue;
                // A use takes at most what it can hold; a shared one spends another button's stock (or charges).
                const SkillCharge& ch = sp.charge;
                if (ch.kind == "shared") {
                    const SkinSpecial* from = ch.from >= 0 && ch.from < kSpecialSlots && ch.from != slot ? &b.Special(ch.from) : nullptr;
                    if (from == nullptr || !from->Any()) {
                        d.Error(which + ": its shared charge names no other special's button");
                    } else if (from->charge.kind != "stock" && from->charge.kind != "charges") {
                        d.Error(which + ": its shared charge's button holds no stock or charges");
                    } else if (ch.cost > from->charge.Most()) {
                        d.Error(which + ": its cost is more than its shared button holds");
                    }
                } else if (ch.Counted() && ch.cost > ch.Most()) {
                    d.Error(which + ": its cost is more than it holds");
                }
            }
            if (!b.starting_weapon.empty()) {
                const WeaponBaseDef* w = c.FindWeapon(b.starting_weapon);
                if (w == nullptr) {
                    d.Error("starting_weapon references unknown weapon " + Q(b.starting_weapon));
                } else if (!b.usable_weapons.Allows(w->id, WeaponCategoryName(w->category))) {
                    d.Error("starting_weapon " + Q(w->id) + " is not one of the build's usable weapons");
                }
            }
            for (const std::string& id : b.more_starting_weapons) {
                const WeaponBaseDef* w = c.FindWeapon(id);
                if (w == nullptr) {
                    d.Error("more_starting_weapons references unknown weapon " + Q(id));
                } else if (!b.usable_weapons.Allows(w->id, WeaponCategoryName(w->category))) {
                    d.Error("more_starting_weapons lists " + Q(w->id) + ", which is not one of the build's usable weapons");
                } else if (w->build_only && std::find(b.extra_weapons.begin(), b.extra_weapons.end(), w->id) == b.extra_weapons.end()) {
                    d.Error("more_starting_weapons lists " + Q(w->id) + ", which is build_only and not in the build's extra_weapons");
                }
            }
          }
          // A tester's character is not shown to players: it cannot be the one they start with.
          if (base.enabled && !base.tester_only && base.unlock_cost_credits == 0 && base.unlock.kind == ChallengeKind::None) any_free = true;
        }
        if (!c.characters_.empty() && !any_free) chars_d.Error("no enabled character is unlocked by default");
        if (c.characters_.empty()) chars_d.Error("at least one character is required");

        // Character-restricted perks that every allowed character's passive excludes are unpickable.
        for (const PerkDef& p : c.perks_) {
            if (!p.enabled || p.IsCurse() || p.characters.empty()) continue;
            bool pickable = false;
            bool any_character = false;
            for (const CharacterDef& ch : c.characters_) {
                if (!ch.enabled || !CharacterMayUsePerk(p, ch)) continue;
                any_character = true;
                const PerkDef* passive = c.FindPerk(ch.starting_passive);
                const bool excluded = passive != nullptr && passive->id != p.id &&
                                      std::find(passive->exclusive_with.begin(), passive->exclusive_with.end(),
                                                p.id) != passive->exclusive_with.end();
                if (!excluded) pickable = true;
            }
            if (any_character && !pickable) {
                perks_d.Sub(": perk " + Q(p.id))
                    .Error("every character allowed to take it starts with an excluding passive, so it can never be picked");
            } else if (!any_character) {
                perks_d.Sub(": perk " + Q(p.id)).Warn("restricted to characters that are all disabled");
            }
        }

        // Routes and economy references.
        std::set<int> tiers;
        for (const RouteDef& r : c.routes_) {
            if (r.enabled) tiers.insert(r.difficulty_tier);
        }
        if (tiers.size() < 2) {
            routes_d.Error("enabled routes must cover at least two difficulty tiers (route choice needs a safe and a harder option)");
        }
        if (!c.economy_.run.starting_route.empty()) {
            const RouteDef* start = c.FindRoute(c.economy_.run.starting_route);
            if (start == nullptr) {
                eco_d.Error("run.starting_route references unknown route " + Q(c.economy_.run.starting_route));
            } else if (!start->enabled) {
                eco_d.Error("run.starting_route " + Q(start->id) + " is disabled");
            }
        }
        // A guest travels as its home map's roster entry (ROADMAP M3.3).
        for (const auto& [unit_class, home] : c.economy_.run_rosters.guests) {
            const MapDef* m = c.FindMapByStage(home);
            const std::string what = "run_rosters.guests." + unit_class;
            if (m == nullptr) {
                eco_d.Error(what + " references unknown map " + std::to_string(home));
            } else if (std::none_of(m->roster.begin(), m->roster.end(), [&](const MapEnemy& e) { return e.unit_class == unit_class; })) {
                eco_d.Error(what + ": map " + std::to_string(home) + " (" + m->name + ") has no " + unit_class + " in its roster");
            }
        }
        // A champion's home is for one of the champions.
        for (const MapDef& m : c.maps_) {
            if (!m.home_of.empty() && c.economy_.champions.Home(m) == nullptr) {
                eco_d.Error("map " + Q(m.id) + " is the home of " + m.home_of + ", which champions.classes does not list");
            }
        }
        // A look's maps: each a regular arena of the game.
        for (const auto& look : c.economy_.map_looks.looks) {
            for (const int stage : look.maps) {
                const MapDef* m = c.FindMapByStage(stage);
                if (m == nullptr || m->boss) eco_d.Error("map_looks " + Q(look.id) + ": map " + std::to_string(stage) + " is no regular arena of maps.json");
            }
        }
        // A big one breaking in travels as a guest, named and sized by champions.
        for (const std::string& unit_class : c.economy_.break_ins.classes) {
            const std::string what = "break_ins.classes " + unit_class;
            const auto& champs = c.economy_.champions.classes;
            if (c.economy_.run_rosters.guests.count(unit_class) == 0) eco_d.Error(what + " must be one of run_rosters.guests");
            if (std::none_of(champs.begin(), champs.end(), [&](const auto& ch) { return ch.unit_class == unit_class; }))
                eco_d.Error(what + " must be one of champions.classes (its name and health)");
        }
        if (c.economy_.break_ins.enabled && c.economy_.break_ins.classes.empty()) eco_d.Error("enabled break_ins need at least one class");
        // A Nightmare's boss is some map's (or Project Bingo's El Gigante, whose arena the catalogue adds), its crew and escort travel
        // as guests, its hunter is a champion that does.
        if (const auto& nm = c.economy_.nightmare; nm.enabled) {
            const Diag nd = eco_d.Sub(": nightmare");
            const auto travels = [&](const std::string& what, const std::string& unit_class) {
                if (!unit_class.empty() && !GuestEntry(c, unit_class)) nd.Error(what + " " + unit_class + " must be one of run_rosters.guests");
            };
            const auto& pb = c.economy_.project_bingo;
            for (const auto& own : nm.own) {
                const bool giant = pb.giant.key >= 0 && pb.giant.unit_class == own.boss;  // unused while the catalogue is off
                const auto& nem = c.economy_.nemesis;  // Nemesis' arenas are added below
                const bool nemesis = nem.enabled && nem.boss.unit_class == own.boss;
                if (!giant && !nemesis && std::none_of(c.maps_.begin(), c.maps_.end(), [&](const MapDef& m) { return m.boss && m.boss->unit_class == own.boss; }))
                    nd.Error("own " + own.boss + " is no map's boss");
                travels("crew", own.crew_class);
            }
            travels("escort", nm.escort_class);
            travels("hunter", nm.hunter_class);
            const auto& champs = c.economy_.champions.classes;
            if (!nm.hunter_class.empty() && std::none_of(champs.begin(), champs.end(), [&](const auto& ch) { return ch.unit_class == nm.hunter_class; }))
                nd.Error("hunter " + nm.hunter_class + " must be one of champions.classes (its name and health)");
        }
        // A boss's adds (MapBoss phases) come from some map: a roster entry or another map's boss.
        for (const MapDef& m : c.maps_) {
            if (!m.boss) continue;
            for (const BossPhase& phase : m.boss->phases) {
                for (const BossAdd& add : phase.adds) {
                    const bool known = std::any_of(c.maps_.begin(), c.maps_.end(), [&](const MapDef& other) {
                        return (other.boss && other.boss->unit_class == add.unit_class) ||
                               std::any_of(other.roster.begin(), other.roster.end(), [&](const MapEnemy& e) { return e.unit_class == add.unit_class; });
                    });
                    if (!known) eco_d.Error("map " + std::to_string(m.stage) + " boss phases: add " + add.unit_class + " is in no map's roster and is no map's boss");
                }
            }
        }
        // Project Bingo: El Gigante's arena is a map's copy under a key of its own; its length, his points, the cult's friends.
        if (const auto& pb = c.economy_.project_bingo; pb.enabled) {
            const Diag bd = eco_d.Sub(": project_bingo");
            if (pb.giant.key >= 0) {
                const MapDef* on = c.FindMapByStage(pb.giant.map);
                if (c.FindMapByStage(pb.giant.key) != nullptr) bd.Error("giant.key " + std::to_string(pb.giant.key) + " is already a map's");
                else if (on == nullptr) bd.Error("giant.map references unknown map " + std::to_string(pb.giant.map));
                else if (on->boss) bd.Error("giant.map " + std::to_string(pb.giant.map) + " (" + on->name + ") has a boss of its own");
                else {
                    for (const auto& p : pb.giant.points) {
                        if (std::find(on->points.begin(), on->points.end(), p) == on->points.end()) {
                            bd.Error("giant.points: " + std::to_string(p[0]) + ", " + std::to_string(p[2]) + " is no point of " + on->name);
                        }
                    }
                    c.hidden_maps_.push_back(GiantMap(pb, *on));
                }
                if (c.economy_.ladder.Find(pb.giant.length) == nullptr) bd.Error("giant.length " + Q(pb.giant.length) + " is no ladder length");
            }
            for (const std::string& id : pb.cult.friends) {
                const auto* mod = c.economy_.FindEnemyMod(id);
                if (mod == nullptr || !mod->heavy) bd.Error("cult.friends " + Q(id) + " is no heavyweight of enemy_mods");
            }
        }
        // Nemesis as a boss: his arenas, copies of a map (and of a fan map when it plays here) under keys of their own.
        if (const auto& nem = c.economy_.nemesis; nem.enabled) {
            const Diag nd = eco_d.Sub(": nemesis");
            const auto* mod = c.economy_.FindEnemyMod(nem.mod);
            if (mod == nullptr) nd.Error("mod " + Q(nem.mod) + " is no enemy_mods id");
            else if (std::find(mod->bases.begin(), mod->bases.end(), nem.boss.unit_class) == mod->bases.end())
                nd.Error("boss.class " + nem.boss.unit_class + " is none of mod " + Q(nem.mod) + "'s bases");
            if (c.economy_.ladder.Find(nem.length) == nullptr) nd.Error("length " + Q(nem.length) + " is no ladder length");
            if (!nem.look.empty() && c.economy_.map_looks.Find(nem.look) == nullptr) nd.Error("look " + Q(nem.look) + " is no map_looks id");
            if (nem.boss.hp <= 0) nd.Error("boss.hp must be > 0");
            // His class's own roster entry (its home map's, run_rosters.guests: the Missile Area's Gatling Majini). A boss
            // holds the weapon its arena's roster gives its class (Director's BossEntry), and the Gatling Majini holds his
            // gatling only through that entry's arm (0x7015D); neither of his arenas has a Gatling Majini of its own, so he
            // came empty-handed (MrPatriot's report "Nemesis Has no Gatling", 2026-12-28: "uEm23 (arm FFFFFFFFFFFFFFFF, 0
            // fields)"). Joining the arena's roster, it also loads his gatling with the stage (the adapter loads every roster
            // entry's arms), on both PCs online.
            const std::optional<MapEnemy> own = GuestEntry(c, nem.boss.unit_class);
            if (!own) nd.Error("boss.class " + nem.boss.unit_class + " must be one of run_rosters.guests (his weapon is its home map's entry's)");
            const auto arena = [&](const MapDef& on, int key, const std::string& id) {
                MapDef map = on;
                map.id = id;
                map.loads = on.LoadedStage();
                map.stage = key;
                map.rotation = false;
                map.pack = 0;
                map.home_of.clear();
                map.boss = nem.boss;
                if (own && std::none_of(map.roster.begin(), map.roster.end(), [&](const MapEnemy& e) { return e.unit_class == own->unit_class; })) {
                    MapEnemy entry = *own;
                    entry.home = -1;  // the arena's own, no run guest
                    map.roster.push_back(std::move(entry));
                }
                return map;
            };
            const MapDef* on = c.FindMapByStage(nem.map);
            if (c.FindMapByStage(nem.key) != nullptr) nd.Error("key " + std::to_string(nem.key) + " is already a map's");
            else if (on == nullptr) nd.Error("map references unknown map " + std::to_string(nem.map));
            else if (on->boss || on->fan) nd.Error("map " + std::to_string(nem.map) + " (" + on->name + ") is a boss's or a fan map");
            else {
                MapDef map = arena(*on, nem.key, "nemesis_" + on->id);
                if (!nem.arena_name.empty()) map.name = nem.arena_name;
                map.look = nem.look;
                if (std::any_of(c.maps_.begin(), c.maps_.end(), [&](const MapDef& m) { return m.name == map.name; }))
                    nd.Error("arena_name " + Q(map.name) + " is another map's");
                c.hidden_maps_.push_back(std::move(map));
            }
            if (nem.fan_key >= 0) {
                // Only when the fan map is here (AddFanMaps' second load): without it his arena is the other one.
                const auto fan = std::find_if(c.maps_.begin(), c.maps_.end(), [&](const MapDef& m) { return m.id == nem.fan_map && m.fan; });
                if (c.FindMapByStage(nem.fan_key) != nullptr) nd.Error("fan_key " + std::to_string(nem.fan_key) + " is already a map's");
                else if (std::none_of(c.economy_.fan_maps.known.begin(), c.economy_.fan_maps.known.end(), [&](const auto& k) { return k.id == nem.fan_map; }))
                    nd.Error("fan_map " + Q(nem.fan_map) + " is no fan_maps.known id");
                else if (fan != c.maps_.end()) {
                    MapDef map = arena(*fan, nem.fan_key, "nemesis_" + fan->id);
                    map.fan_of = fan->stage;
                    c.hidden_maps_.push_back(std::move(map));
                }
            }
        }
        // The ladder's bosses are boss maps.
        if (c.economy_.ladder.enabled) {
            auto bossMap = [&](int key, const std::string& what) {
                if (key < 0) return;
                const MapDef* m = c.FindMapByStage(key);
                if (m == nullptr) eco_d.Error("ladder " + what + " references unknown map " + std::to_string(key));
                else if (!m->boss) eco_d.Error("ladder " + what + ": map " + std::to_string(key) + " (" + m->name + ") has no boss");
            };
            for (const auto& len : c.economy_.ladder.lengths) {
                bossMap(len.easy_boss, len.id + ".easy_boss");
                for (const int hard : len.hard_bosses) bossMap(hard, len.id + ".hard_boss");
            }
            bossMap(c.economy_.ladder.finale.boss, "finale.boss");
        }
        // Ascension's climbing lengths are ladder lengths (or the endless one).
        if (const auto& asc = c.economy_.ascension; asc.enabled) {
            for (const std::string& id : asc.climb_lengths) {
                if (c.economy_.ladder.Find(id) == nullptr && !c.economy_.ladder.endless.Is(id)) {
                    eco_d.Error("ascension.climb_lengths " + Q(id) + " is no ladder length");
                }
            }
            if (asc.levels > static_cast<int>(asc.debuffs.size())) {
                eco_d.Warn("ascension.levels " + std::to_string(asc.levels) + " is more than its " + std::to_string(asc.debuffs.size()) +
                           " debuffs: the levels stop at the last one");
            }
        }
        // The daily run draws ladder lengths and the game's own outfits (rm::PlanDaily).
        if (const auto& daily = c.economy_.daily; daily.enabled) {
            if (!c.economy_.ladder.enabled) eco_d.Warn("daily needs the ladder (its lengths): no daily run without it");
            if (daily.lengths.empty()) eco_d.Error("daily.lengths needs at least one ladder length");
            for (const auto& [id, weight] : daily.lengths) {
                if (c.economy_.ladder.Find(id) == nullptr) eco_d.Error("daily.lengths " + Q(id) + " is no ladder length (endless is not one)");
            }
            for (const std::string& id : daily.exclude) {
                const bool known = std::any_of(c.characters_.begin(), c.characters_.end(), [&](const CharacterDef& ch) {
                    return ch.id == id || std::any_of(ch.skins.begin(), ch.skins.end(), [&](const SkinDef& s) { return s.id == id; });
                });
                if (!known) eco_d.Warn("daily.exclude " + Q(id) + " is no character or skin");
            }
            const bool drawable = std::any_of(c.characters_.begin(), c.characters_.end(), [&](const CharacterDef& ch) {
                return ch.enabled && !ch.tester_only && daily.exclude.count(ch.id) == 0 &&
                       std::any_of(ch.skins.begin(), ch.skins.end(), [&](const SkinDef& s) { return !s.mod && daily.exclude.count(s.id) == 0; });
            });
            if (!drawable) eco_d.Error("daily has no character with one of the game's own outfits to draw");
        }
        for (const NamedWeaponDef& n : c.named_) {
            if (c.FindWeapon(n.base) == nullptr) weapons_d.Error("named gun " + Q(n.id) + ": unknown base " + Q(n.base));
            for (const std::string& u : n.uniques) {
                if (c.FindUnique(u) == nullptr) weapons_d.Error("named gun " + Q(n.id) + ": unknown unique affix " + Q(u));
            }
        }
        if (c.weapons_.empty()) weapons_d.Error("at least one weapon is required");
        if (c.affixes_.empty()) weapons_d.Warn("no regular affixes defined; weapons above common rarity will be plain");
        const int affix_kinds = static_cast<int>(c.affixes_.size());
        for (Rarity r : kAllRarities) {
            const auto& rule = c.economy_.weapon_rarity[RarityIndex(r)];
            if (rule.affix_count > affix_kinds) {
                eco_d.Warn("weapon_rarity." + std::string(RarityName(r)) + ".affix_count exceeds the " +
                           std::to_string(affix_kinds) + " affix kinds defined; extra slots stay empty");
            }
            if (rule.unique_count > static_cast<int>(c.uniques_.size())) {
                eco_d.Warn("weapon_rarity." + std::string(RarityName(r)) + ".unique_count exceeds defined unique affixes");
            }
        }
        if (std::none_of(c.perks_.begin(), c.perks_.end(), [](const PerkDef& p) { return p.enabled && !p.IsCurse(); })) {
            perks_d.Error("at least one enabled, non-curse perk is required");
        }
    }
};

ContentLoadResult Content::LoadFromStrings(const ContentSources& sources) {
    return ContentBuilder::Build(sources);
}

const std::vector<ContentFile>& ContentFiles() {
    static const std::vector<ContentFile> files = {
        {"perks.json", &ContentSources::perks, true},          {"weapons.json", &ContentSources::weapons, true},
        {"characters.json", &ContentSources::characters, true}, {"routes.json", &ContentSources::routes, true},
        {"economy.json", &ContentSources::economy, true},       {"loadouts.json", &ContentSources::loadouts, false},
        {"maps.json", &ContentSources::maps, false},            {"stops.json", &ContentSources::stops, false},
        {"missions.json", &ContentSources::missions, false},    {"skills.json", &ContentSources::skills, false},
    };
    return files;
}

ContentSources ReadContentSources(const std::filesystem::path& directory, std::vector<std::string>* errors) {
    ContentSources src;
    for (const ContentFile& f : ContentFiles()) {
        const std::filesystem::path p = directory / f.name;
        if (!f.required && !std::filesystem::exists(p)) continue;  // optional: defaults apply, or its feature is off
        if (!ReadFile(p, src.*f.field) && f.required && errors != nullptr) errors->push_back(std::string(f.name) + ": cannot read " + rm::PathText(p));
    }
    return src;
}

ContentLoadResult Content::LoadFromDirectory(const std::filesystem::path& directory) {
    std::vector<std::string> io_errors;
    const ContentSources src = ReadContentSources(directory, &io_errors);
    ContentLoadResult result = ContentBuilder::Build(src);
    if (!io_errors.empty()) {
        result.errors.insert(result.errors.begin(), io_errors.begin(), io_errors.end());
        result.content.reset();
    }
    return result;
}

const PerkDef* Content::FindPerk(std::string_view id) const {
    const auto it = perk_index_.find(id);
    return it == perk_index_.end() ? nullptr : &perks_[it->second];
}

const WeaponBaseDef* Content::FindWeapon(std::string_view id) const {
    const auto it = weapon_index_.find(id);
    return it == weapon_index_.end() ? nullptr : &weapons_[it->second];
}

const CharacterDef* Content::FindCharacter(std::string_view id) const {
    const auto it = character_index_.find(id);
    return it == character_index_.end() ? nullptr : &characters_[it->second];
}

const RouteDef* Content::FindRoute(std::string_view id) const {
    const auto it = route_index_.find(id);
    return it == route_index_.end() ? nullptr : &routes_[it->second];
}

const UniqueAffixDef* Content::FindUnique(std::string_view id) const {
    const auto it = unique_index_.find(id);
    return it == unique_index_.end() ? nullptr : &uniques_[it->second];
}

const NamedWeaponDef* Content::FindNamedWeapon(std::string_view id) const {
    const auto it = named_index_.find(id);
    return it == named_index_.end() ? nullptr : &named_[it->second];
}

int Content::MaxRouteTier() const {
    int tier = 0;
    for (const RouteDef& r : routes_) {
        if (r.enabled) tier = std::max(tier, r.difficulty_tier);
    }
    return tier;
}

}  // namespace rm
