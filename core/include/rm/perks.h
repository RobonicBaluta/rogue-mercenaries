#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/capabilities.h"
#include "rm/characters.h"
#include "rm/common.h"
#include "rm/rarity.h"

namespace rm {

struct CharacterDef;

/// style = the character's way of playing, supply = what a run starts with, support = bad
/// situations, skin = the small tweak a skin grants (never listed), curse = route modifiers.
enum class PerkCategory { Style, Supply, Support, Skin, Curse };
std::string_view PerkCategoryName(PerkCategory c);
std::optional<PerkCategory> ParsePerkCategory(std::string_view name);

/// Supported effect kinds (perks.json "kind").
enum class EffectKind {
    OutgoingDamageMult,
    IncomingDamageMult,
    Crit,
    HealOnKill,
    SuppliesOnKill,
    SuppliesOnArenaClear,
    CheatDeath,
    ItemOnKill,        // puts `amount` of game item `game_item` in the inventory every `every_kills` kills
    ItemOnArenaClear,  // puts `amount` of `game_item` in the inventory when an arena is cleared
    ItemOnRunStart,    // puts `amount` of `game_item` in the inventory when the perk is granted (supply perks)
    // The "?" stops' run-only perks and curses (research/run-stops-design.md, 2026-12-02):
    SuppliesKillMult,  // kills pay `value` more Naira (an additive fraction: 0.6 = +60 %)
    MaxHealthMult,     // the player's max health changes by `value` (an additive fraction: -0.2 = a fifth less)
    // The two curses that charge for shooting (the Frailty Rework workshop, 2026-12-20), by the health the player's guns take
    // off enemies (RunController::GunDamageToll): a miss and the damage past a kill are free.
    HealthPerDamage,   // Frailty: every kTollDamage of it costs `fraction` of the player's max health (the adapter takes it)
    SuppliesPerDamage, // Empty Pockets: each point of it costs `value` Naira, down to none
    BreakInEachArena,  // a big one breaks into every arena (not a boss's or a champion's)
    NoCrits,           // no critical hits
    ShopDiscount,      // the shop's prices are `value` lower (0.25 = a quarter off)
    // Supply Line (the Ammo on Bosses workshop, 2026-12-10): supply crates drop in every arena, not only a boss's (the adapter's)
    SupplyCratesEverywhere,
    // Wesker's Approval (Wesker's Test, the Next Improvements workshop, 2026-12-10: "a melee kill reloads the gun in your hands"):
    // a melee kill fills the magazine of the gun in hand (KillOutcome::refill_fraction 1; free, not from the bag).
    ReloadOnMeleeKill,
    // MrPatriot's perks (Discord #suggestions; the Perk ideas workshop, 2026-12-14), run-only finds at the "?" stops:
    ChainSeconds,  // Lazy Killer: a kill keeps the score chain going `value` seconds (the longest held; else the economy's)
    SaleFraction,  // The Merchant: selling pays `value` of an item's price (the most held; else the half every sale pays)
};
/// HealthPerDamage's unit: `fraction` of the max health for this much health taken off enemies ("every 1,000 damage").
inline constexpr double kTollDamage = 1000.0;
std::string_view EffectKindName(EffectKind k);
std::optional<EffectKind> ParseEffectKind(std::string_view name);

/// Activation condition for damage multipliers (perks.json "condition.type").
/// target_class: the enemy hit is of one of the condition's "classes" (Dog Whisperer: the dogs, Bui Kichwa, Kipepeo);
/// target_boss: it is the arena's boss or champion (Unionized). Both multiply (x(1 + value), OutgoingBreakdown::target_mult),
/// and count for the player's thrown grenades and the flamethrower too.
enum class ConditionKind { Always, TargetHpBelow, KillStreak, PlayerHpBelow, AfterMelee, WeaponCategory, TargetClass, TargetBoss };
std::string_view ConditionKindName(ConditionKind k);
std::optional<ConditionKind> ParseConditionKind(std::string_view name);

/// Numeric effect parameters; JSON keys use the same names. Each kind reads a subset:
///   outgoing_damage_mult  value; condition target_hp_below/player_hp_below: fraction;
///                         kill_streak: window_seconds, per_kill, max_bonus (value unused);
///                         after_melee: window_seconds
///   incoming_damage_mult  value; condition player_hp_below: fraction
///   crit                  chance, multiplier
///   heal_on_kill          amount_fraction_of_max
///   supplies_on_kill      amount, chance
///   supplies_on_arena_clear amount (+ require_no_damage flag)
///   cheat_death           per_arena, leave_hp_fraction, fill_skill (1: the get-up fills the character's skill too)
///   item_on_kill          game_item, amount, every_kills (default 1), chance
///   item_on_arena_clear   game_item, amount
///   chain_seconds         value (seconds); sale_fraction value (a share of the price, 0.75)
/// Damage "value" is an additive fraction: 0.15 = +15 %, -0.10 = -10 %.
struct EffectParams {
    double game_item = -1.0;   // adapter item id (RE5: (category << 8) | index)
    double every_kills = 1.0;
    double value = 0.0;
    double fraction = 0.0;
    double window_seconds = 0.0;
    double per_kill = 0.0;
    double max_bonus = 0.0;
    double chance = 0.0;
    double multiplier = 0.0;
    double amount_fraction_of_max = 0.0;
    double amount = 0.0;
    double per_arena = 0.0;
    double leave_hp_fraction = 0.0;
    double fill_skill = 0.0;
};

/// Maps a JSON parameter name to its EffectParams field (nullopt for unknown names).
std::optional<double EffectParams::*> EffectParamField(std::string_view name);

struct EffectDef {
    EffectKind kind = EffectKind::OutgoingDamageMult;
    ConditionKind condition = ConditionKind::Always;
    EffectParams params;
    /// Added once per stack beyond the first ("per_stack" object in JSON; omitted keys don't scale).
    EffectParams per_stack;
    bool require_no_damage = false;
    bool melee_only = false;  // supplies_on_kill, item_on_kill: melee kills only (needs melee_detect)
    /// condition weapon_category: the gun category it applies to ("handgun", "shotgun", ...; perks.json "weapon_category").
    std::string weapon_category;
    /// condition target_class: the enemy classes it applies to (the game's names, "uEm30"; perks.json condition "classes").
    std::vector<std::string> target_classes;

    /// Parameters at the given stack count (stacks < 1 is treated as 1).
    [[nodiscard]] EffectParams AtStacks(int stacks) const;
};

/// Capabilities an effect needs to have any effect (derived from kind and condition).
std::vector<std::string> ImpliedCapabilities(const EffectDef& effect);

struct PerkDef {
    std::string id;
    std::string name;
    std::string description;
    PerkCategory category = PerkCategory::Style;
    Rarity rarity = Rarity::Common;
    std::vector<std::string> tags;
    int max_stacks = 1;
    /// Normalised to be symmetric by the content loader.
    std::vector<std::string> exclusive_with;
    /// Empty = available to every character (general pool).
    std::vector<std::string> characters;
    std::int64_t unlock_cost_credits = 0;
    /// Declared plus implied capabilities (sorted union).
    std::vector<std::string> requires_capabilities;
    std::vector<EffectDef> effects;
    /// A supply perk's start items for one skin in place of its own (perks.json "skin_effects": skin id -> item_on_start
    /// effects): a skin that cannot hold the perk's gun gets one it can (the Wesker Supply Perk workshop, 2026-12-09:
    /// S.T.A.R.S. and RE4 Wesker's Lightning Hawk for Hand Cannon's M500). rm/supply_gifts.h reads them.
    StringMap<std::vector<EffectDef>> skin_effects;
    /// The perk's changes to the run's build (perks.json "build", ApplyPerkBuild): category
    /// damage, melee damage, rarity shift add; health, heals, supplies, stacks multiply; the
    /// filters, conversions and flags join the skin's.
    std::optional<SkinBuild> build;
    bool enabled = true;
    /// Icon name (a-z, 0-9, '_'): the adapter shows icons/<icon>.png next to the perk; empty = none.
    std::string icon;
    /// A "?" stop's perk (perks.json "run_only"): only a stop grants it; never offered, sold or chosen at the start.
    bool run_only = false;
    /// A stop's own prize (perks.json "stop_prize", with run_only): only the stop that names it gives it, never a random
    /// run-only perk or a pick of them (Wesker's Approval, earned on Wesker's Test).
    bool stop_prize = false;
    /// Health given back when it is taken (perks.json "heal_on_take", a fraction of max health; 0 none): the Signal Flare's
    /// Field Medkit, "full health plus 25 max health for the run".
    double heal_on_take = 0.0;

    [[nodiscard]] bool IsCurse() const { return category == PerkCategory::Curse; }
};

/// Why a perk can or cannot be granted to the current run.
enum class PerkGate {
    Eligible,
    Disabled,
    CurseNotAllowed,
    NotCurse,
    WrongCharacter,
    MissingCapability,
    Locked,
    MaxStacks,
    Excluded,
    RunOnly,
};
std::string_view PerkGateName(PerkGate g);

enum class CursePolicy { Exclude, Only, Any };

struct PerkGateInput {
    const CharacterDef* character = nullptr;       // null: skip the character restriction
    const Capabilities* capabilities = nullptr;    // null: assume every capability
    const StringSet* unlocked_perks = nullptr;     // null: perks with a cost count as locked
    const StringMap<int>* owned = nullptr;         // perk id -> stacks held this run
    CursePolicy curses = CursePolicy::Exclude;
    bool ignore_unlock = false;                    // starting passives are granted by the character
    bool allow_run_only = false;                   // a "?" stop grants it (PerkDef::run_only)
};

/// A character may take a perk if the perk is general (no character list), names the
/// character, or appears in the character's skill_pool.
bool CharacterMayUsePerk(const PerkDef& perk, const CharacterDef& character);

PerkGate CheckPerk(const PerkDef& perk, const PerkGateInput& input);

// Maximum health in the PERKS and SHOP rows. The user's question (desk question-for-the-mod-creator, 2026-12-18): "midnight
// wesker has 0.7x max health, but his predator perk gives 0.85x max health. which value does the game use? its a multiple,
// or should be". It is: ApplyPerkBuild multiplies a worn perk's build into the skin's, so Midnight Wesker with Predator has
// x0.595. The menus say it in points (the Custom UI workshop, 2026-12-20: "Skins, perks, the shop and the "?" stops all show
// health the way question 2 decides", a number and a tag for what it is worth against the usual 1,000).

/// The build's health multiplier of a perk (perks.json "build" max_health_mult), 1 when it leaves health alone.
double PerkHealthMult(const PerkDef& perk);
/// Everyone's maximum health in the Mercenaries before the mod changes it.
inline constexpr int kUsualHealth = 1000;
/// One line of a menu's health: "Health" 700, "With Predator" 595.
struct HealthRow {
    std::string label;
    int points = 0;
    bool operator==(const HealthRow&) const = default;
};
/// What a perk makes of the maximum health a run starts with: "Without it" and "With it", in `skin` with the perks worn in the
/// other slots (`others`: null entries and `perk` itself are skipped). Empty when the perk leaves health alone.
std::vector<HealthRow> PerkHealthRows(const PerkDef& perk, const SkinDef& skin, const std::vector<const PerkDef*>& others);
/// A skin's own maximum health ("Health"), then with the worn perks that change it ("With Predator").
std::vector<HealthRow> SkinHealthRows(const SkinDef& skin, const std::vector<const PerkDef*>& worn);

}  // namespace rm
