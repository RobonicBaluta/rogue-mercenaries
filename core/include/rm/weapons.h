#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/capabilities.h"
#include "rm/mod_files.h"
#include "rm/rarity.h"
#include "rm/rng.h"

namespace rm {

class Content;

/// Launcher: the grenade and rocket launchers; melee: the stun rod.
enum class WeaponCategory { Handgun, Shotgun, Smg, Rifle, MachineGun, Magnum, Bow, Launcher, Melee, Flamethrower };
std::string_view WeaponCategoryName(WeaponCategory c);
std::optional<WeaponCategory> ParseWeaponCategory(std::string_view name);

/// An existing game weapon; the physical weapon stays the game's own.
/// What each level above 1 adds to a gun besides its damage (weapons.json "per_level"; 2026-11-22, the
/// user's picks for the guns the game gives no levels: the flamethrower, the launchers, the Gatling, the
/// longbow, the stun rod, the Px4 and the Samurai Edge). Every amount is a level's, times the levels
/// above 1. The core applies crit_pct and supplies_per_kill; the adapter the rest.
struct WeaponLevelPerks {
    double fuel_pct = 0.0;    // the flamethrower: +percent of its fuel's maximum
    double refill_pct = 0.0;  // +percent of its refill a second
    double reach_m = 0.0;     // + metres of its flame's reach
    int extra_every_levels = 0;     // a one-use gun (the rocket launcher): one more an arena every this many levels
    double blast_m = 0.0;           // a launcher: those within this many metres of the hit take blast_fraction of it
    double blast_fraction = 0.0;    // (not by level)
    double free_round_pct = 0.0;    // a shot keeps its round, percent
    double status_pct = 0.0;        // a hit burns or poisons (in turn), percent
    int magazine = 0;               // rounds more in its magazine (the adapter tops it up after a reload)
    double ramp_pct = 0.0;          // the Gatling: up to this percent more damage...
    double ramp_seconds = 0.0;      // ...reached after this long firing (not by level)
    double stagger_pct = 0.0;       // a hit staggers, percent
    double crit_pct = 0.0;          // crit chance, percent
    double pierce_pct = 0.0;        // the bow: the one behind the target takes this percent of the hit
    int explode_every = 0;          // the bow: every this many hits at level 2 one explodes (one fewer a level, at least 2)
    double explode_radius_m = 0.0;  // (not by level)
    double explode_fraction = 0.0;  // of the hit's damage, to those around (not by level)
    int chain_targets = 0;          // the stun rod: its stun jumps to this many more...
    double chain_m = 0.0;           // ...within this many metres (not by level)
    double stun_s = 0.0;            // its stun lasts this much longer
    double stunned_damage_pct = 0.0;  // stunned enemies take this percent more from everything
    double supplies_per_kill = 0.0;   // supplies a kill with it (fractions add up)
    double headshot_refund_pct = 0.0; // a headshot gives its round back, percent
    [[nodiscard]] bool Any() const {
        return fuel_pct > 0.0 || refill_pct > 0.0 || reach_m > 0.0 || extra_every_levels > 0 || blast_m > 0.0 || free_round_pct > 0.0 ||
               status_pct > 0.0 || magazine > 0 || ramp_pct > 0.0 || stagger_pct > 0.0 || crit_pct > 0.0 || pierce_pct > 0.0 ||
               explode_every > 0 || chain_targets > 0 || stun_s > 0.0 || stunned_damage_pct > 0.0 || supplies_per_kill > 0.0 ||
               headshot_refund_pct > 0.0;
    }
};

struct WeaponBaseDef {
    std::string id;  // stable id the adapter reports in HitContext/KillEvent ("m92f", ...)
    std::string name;
    WeaponCategory category = WeaponCategory::Handgun;
    double base_damage_mult = 1.0;
    std::int64_t unlock_cost_credits = 0;
    bool enabled = true;
    /// RE5 inventory item id of this weapon (-1 = unknown; the adapter then only applies the damage class).
    std::int64_t game_item = -1;
    /// The game's own price for it in gold (its shop table, 0x0112C4E8; 0 = none): the shop prices it from this
    /// (rm::WeaponPrice).
    std::int64_t game_price = 0;
    /// Offered only to a skin build that lists it in extra_weapons (the Gatling, the longbow).
    bool build_only = false;
    /// A one-use gun (the rocket launcher, discarded once fired): once the run owns it, one comes
    /// back at the start of every arena (the user, 2026-11-10). Selling it gives it up.
    bool restocks = false;
    /// Its elements' per-hit chances (Shock, Cryo) times this: a slow gun's few hits (the longbow, a magnum,
    /// a bolt rifle) proc about as often in a fight as a fast one's (the user, 2026-11-23, on Sheva's bow:
    /// "the normal electric idk, sometimes does something").
    double proc_chance_mult = 1.0;
    WeaponLevelPerks per_level;
};

/// The kinds are stored by number in a run's resume point: new kinds go at the end.
enum class AffixKind {
    DamagePct,               // +value % damage
    CritChance,              // +value crit chance (fraction)
    CritMultPct,             // +value % crit multiplier
    LowHpTargetDamagePct,    // +value % damage vs targets below `threshold` hp fraction
    SuppliesOnKill,          // +value supplies per kill with this weapon
    UniqueLowHpTargetBonus,  // legendary: +value (fraction) damage vs targets below `threshold`
    UniqueKillStreakExtend,  // legendary: kills extend kill-streak windows by value seconds
    // Legendary effects of the rarity remake (2026-11-08); their numbers are the content's
    // (UniqueAffixDef, looked up by the affix's unique_id).
    UniqueExecute,           // a non-boss below `threshold` health dies; a boss takes +value
    UniqueDragonsBreath,     // a hit sets every enemy within `radius` of the target burning
    UniqueChainLightning,    // every `every`-th hit arcs to `targets` enemies within `radius` (value: of the hit)
    UniqueBottomless,        // a kill refills the magazine
    UniqueOverkill,          // damage past a kill (times value) goes to the nearest enemy within `radius`
    UniqueLastWord,          // the magazine's last round kills a non-boss; a boss takes +value
    UniqueBloodthirst,       // a kill heals value of the player's maximum health
};
std::string_view AffixKindName(AffixKind k);
std::optional<AffixKind> ParseAffixKind(std::string_view name);         // regular affixes
std::optional<AffixKind> ParseUniqueEffect(std::string_view name);      // legendary effects
bool IsUniqueAffix(AffixKind k);

/// Elements (weapons.json "elements"). A gun has one (2026-11-11, the user: the best tiers carried
/// too many): a gun found or bought at Epic or above rolls it by weight; a gun refined to Epic
/// offers two (by weight) and a random one (any, as likely) to choose from (WeaponInstance::
/// element_offer); at Legendary it evolves (its "evolved" numbers). Their statuses and reactions are
/// the adapter's to play (WeaponProc); a boss takes ElementDef::boss_bonus more damage instead.
enum class Element { Incendiary, Shock, Cryo, Explosive, Toxic };
inline constexpr std::array<Element, 5> kAllElements = {Element::Incendiary, Element::Shock, Element::Cryo,
                                                        Element::Explosive, Element::Toxic};
std::string_view ElementName(Element e);
std::optional<Element> ParseElement(std::string_view name);
/// The known ones of `names` (a build's gun_elements), in order.
std::vector<Element> ParseElements(const std::vector<std::string>& names);
/// A build's elements (`names`) a gun of `base` carries: all of them when `categories` is empty, else only on a gun
/// of one of those categories (none for an unknown gun).
std::vector<Element> BuildElementsFor(const std::vector<std::string>& names, const std::vector<std::string>& categories,
                                      const WeaponBaseDef* base);

struct ElementDef {
    Element element = Element::Incendiary;
    std::string name;         // "Incendiary"
    std::string description;  // one line for the menus
    double chance = 1.0;      // per hit (Shock, Cryo); 1: every hit (Incendiary, Toxic)
    double seconds = 0.0;     // burn, poison or freeze time
    double dps_fraction = 0.0;     // burn or poison damage per second, as a fraction of the hit's damage
    double damage_fraction = 0.0;  // Shock: an arc's damage, of the hit's; Explosive, Cryo (a shatter): of the victim's max health
    double damage_cap = 0.0;       // Explosive, Cryo: the most a blast deals (0: no cap)
    double radius = 0.0;           // engine units (centimetres) around the target or the victim
    int targets = 0;               // Shock: enemies an arc reaches
    double taken_mult = 1.0;       // Cryo: damage a frozen target takes; Toxic: a poisoned one
    double boss_bonus = 0.0;       // against a boss: this much more damage, no status
    double weight = 1.0;           // how often it is offered or rolled (the better ones less often)
    // The evolved ones' own (0: not this element's evolution).
    double spread_radius = 0.0;          // Incendiary: every burn also sets those this near burning
    double shatter_freeze_seconds = 0.0; // Cryo: a shatter freezes those it hits this long
    double cloud_dps_fraction = 0.0;     // Toxic: a poisoned enemy's death poisons those within radius (of its max health a second)
    int chain = 0;                       // Explosive: a blast's kills blow up too, this many times over
    // Cryo: a kill with the gun freezes each enemy within kill_freeze_radius by this chance, for `seconds`
    // (the user, 2026-11-23: "make cryo get a chance to freeze enemies when killing with it (per enemy around)").
    double kill_freeze_chance = 0.0;
    double kill_freeze_radius = 0.0;
    // The flamethrower's stream (an enemy in its flame, the adapter): Cryo freezes it after this many
    // seconds in it, Shock arcs from it every this many seconds; Incendiary and Toxic hold their status.
    double stream_seconds = 0.0;
    // The flamethrower's own (the user, 2026-11-22: "make flame and toxic element deal dot flame fast dot
    // until X (based on the flamethrower base damage) toxic way lower % of base damage and slower but it
    // doesn't go away and can be stacked (1 sec cooldown)"), of the flame's damage a second on that enemy:
    // Incendiary burns at stream_dps_fraction a second until stream_total_fraction is dealt; Toxic adds a
    // stack of stream_dps_fraction a second at most every stream_stack_seconds, up to stream_max_stacks,
    // ticking once a second until the enemy dies. 0: the hit's burn or poison as for any gun.
    double stream_dps_fraction = 0.0;
    double stream_total_fraction = 0.0;
    double stream_stack_seconds = 0.0;
    int stream_max_stacks = 0;
};

/// Roll range for a regular affix (weapons.json "affixes"); scaled by rarity magnitude_mult.
struct AffixDef {
    AffixKind kind = AffixKind::DamagePct;
    double min = 0.0;
    double max = 0.0;
    double threshold = 0.0;  // LowHpTargetDamagePct only
    std::vector<std::string> requires_capabilities;  // declared plus implied
};

/// Fixed legendary effect (weapons.json "unique_affixes").
struct UniqueAffixDef {
    std::string id;
    std::string name;
    std::string description;
    AffixKind kind = AffixKind::UniqueLowHpTargetBonus;
    double value = 0.0;
    double threshold = 0.0;
    double radius = 0.0;  // engine units (Dragon's Breath, Chain Lightning, Overkill)
    int every = 0;        // Chain Lightning: every N-th hit
    int targets = 0;      // Chain Lightning: enemies an arc reaches
    std::vector<std::string> requires_capabilities;
};

/// Rolled affix on an instance. Units: *_pct are percent, crit chance is a fraction,
/// supplies are whole units, unique low-HP bonus is a fraction (1.0 = +100 %),
/// kill-streak extension is seconds.
struct Affix {
    AffixKind kind = AffixKind::DamagePct;
    double value = 0.0;
    double threshold = 0.0;
    std::string unique_id;  // set for legendary effects
};

/// A run-scoped upgradeable copy of a base weapon.
///
/// Application rule (enforced by RunController):
///  * capability "weapon_id" present: an instance's modifiers apply only to hits/kills whose
///    weapon_id equals its base_id; the run holds at most one instance per base id (a new
///    instance of the same base replaces the old one).
///  * capability "weapon_id" missing: the run has a single "sidearm" slot holding one
///    instance whose modifiers apply to every player hit/kill; a new weapon replaces it.
///  * hits/kills flagged is_melee/was_melee == true never receive weapon modifiers.
struct WeaponInstance {
    std::string instance_id;
    std::string base_id;
    int level = 1;  // 1..max_level (economy.json upgrades.max_level)
    Rarity rarity = Rarity::Common;
    std::vector<Affix> affixes;
    std::vector<Element> elements;  // distinct; one since 2026-11-11 (older guns may hold two)
    bool element_evolved = false;   // its elements play their evolved numbers (Legendary and Exotic)
    /// Refined to Epic without an element: the two it offers (RunController::ChooseElement).
    std::vector<Element> element_offer;
    /// A named gun's id (NamedWeaponDef; weapons.json "named"); empty for any other gun.
    std::string named_id;
};

/// A named gun (the user's round-1 pick on the Content Roadmap, 2026-11-30: "Named legendaries ... each with a trait (a
/// shotgun that staggers everything, a rifle that pierces...)"): a gun of `base` at `rarity` with its own name and a trait
/// of its own, rarely among the rewards, mostly after a boss or a champion (EconomyConfig::Rewards::named); never in the
/// shop. The core plays `uniques`, `damage_pct` and `reload_on_kill`; the adapter the rest.
struct NamedWeaponDef {
    std::string id;
    std::string name;
    std::string base;         // weapons.json gun id
    std::string description;  // its trait, one line
    Rarity rarity = Rarity::Legendary;
    std::vector<std::string> uniques;  // unique_affixes it always carries (Blacktail's Bloodthirst)
    double damage_pct = 0.0;           // its own damage, percent (Chicago Typewriter's -25)
    double pierce_pct = 0.0;           // those behind the target take this percent of the hit...
    int pierce_count = 0;              // ...this many of them (0 with pierce_pct: one)
    bool knockdown = false;            // every hit knocks a regular enemy down
    int magazine = 0;                  // rounds more in its magazine
    int reload_on_kill = 0;            // a kill with it loads this many rounds back
    bool headshot_kill = false;        // a headshot kills a regular enemy
    bool infinite_ammo = false;        // it never runs out
    int bomblets = 0;                  // each blast lets out this many bomblets...
    double bomblet_fraction = 0.0;     // ...each this share of the blast's biggest hit...
    double bomblet_radius_m = 0.0;     // ...to those within this many metres of where it lands
    /// Stats of its own (the user, 2026-12-01: "make uniques with their stats"): regular affixes it always carries, in
    /// place of any of the same kind its roll gave (the SG-09 R's crit chance, the High Roller's Naira a kill).
    std::vector<Affix> affixes;
    /// Its look from a weapon mod (the user, 2026-12-01: "I don't want to overwrite the weapons ... new weapon as a pack"):
    /// the mod's archives of its base gun, read from RogueMercenaries\mods while a run holds it, the game's own gun left as
    /// it is. Without the mod's files it looks like its base gun.
    std::optional<SkinMod> mod;
    /// A pack unique: only with its mod ("if they don't have the mods, they can't have them, the mod shouldn't break without
    /// them either"): never offered while its mod's files are not found (RunController::SetInstalledModWeapons).
    bool needs_mod = false;
    /// Its own item picture while its mod's files are found (the user, 2026-12-01: "the mod guns need to have their own
    /// icons ... get the model on blender and make an icon out of it, in the same manner as the base game"): the base gun's
    /// cut of the mod's own item picture sheet when the mod brings one (mod->portrait: an archive's texture entry, read from
    /// the player's copy), else this picture in configs\guns\<picture>, 102x102: the mod's render of the mod's model (in the
    /// pose and tone of the base gun's own picture: scripts/gun_pictures), or for a sheet gun its cut of its pack's sheet
    /// (scripts/pack_sheet_pictures.py: Rogue Launcher hands out a pack's gun archives without the sheet). Without its mod
    /// it shows its base gun's.
    std::string picture;
    /// A player's own gun (the Next Plan's Part 2, step 1: RogueMercenaries\mods\Custom\<folder>\gun.json, its archive
    /// beside it, matched by name): added to the content when the game starts (mod.cpp), never offered by chance yet (where
    /// it drops is step 5's); the tester's TEST WEAPON hands it (RunController::TesterSetWeapon).
    bool custom = false;
};

inline constexpr std::string_view kSidearmSlot = "sidearm";

/// Level-1 common instance with no affixes (starting gear).
WeaponInstance MakeStartingWeapon(std::string_view base_id, std::string instance_id);
/// What a gun's per_level adds at `steps` levels above 1, for the shop's upgrade line and the tester's
/// level screen: "fuel +20%, refill +25%, reach +1.25 m" (empty without any).
std::string DescribeLevelPerks(const WeaponLevelPerks& pl, int steps);

/// Rolls a new instance: affix_count distinct regular affixes, an element (rolled by weight, none
/// of `exclude`: the build's own) when the tier has one, and unique_count legendary effects for the
/// rarity (economy.json weapon_rarity), skipping affixes whose capabilities are missing. Values are
/// rounded to 2 decimals so they print and persist stably.
WeaponInstance GenerateWeapon(Rng& rng, const Content& content, const Capabilities& caps,
                              std::string_view base_id, Rarity rarity, std::string instance_id,
                              const std::vector<Element>& exclude = {});

/// The gun one tier up (a refine): its affixes scaled to the new tier's magnitude, then what
/// the tier adds (affixes, effects) drawn as GenerateWeapon would; its id, level, elements and
/// effects stay. A first element is not drawn but offered: two by weight, none of `exclude`
/// (element_offer). At Exotic it is returned as it is.
WeaponInstance RefineWeapon(Rng& rng, const Content& content, const Capabilities& caps, const WeaponInstance& w,
                            const std::vector<Element>& exclude = {});

/// One element by weight (none of `exclude`; none left: nullopt), or `count` distinct ones.
std::optional<Element> RollElement(Rng& rng, const Content& content, const std::vector<Element>& exclude);
std::vector<Element> OfferElements(Rng& rng, const Content& content, const std::vector<Element>& exclude, int count);

/// The named gun `named` (its base at its rarity as GenerateWeapon rolls it, then its own uniques and damage).
WeaponInstance MakeNamedWeapon(Rng& rng, const Content& content, const Capabilities& caps, const NamedWeaponDef& named,
                               std::string instance_id, const std::vector<Element>& exclude = {});
/// The named gun `w` is (nullptr for any other gun or an id the content no longer has).
const NamedWeaponDef* NamedOf(const Content& content, const WeaponInstance& w);
/// A gun's name as menus write it: a named gun's own, else its base's.
std::string WeaponDisplayName(const Content& content, const WeaponInstance& w);

/// Human-readable affix line ("+12% damage", "Executioner Rounds: ...").
std::string DescribeAffix(const Affix& affix, const Content* content = nullptr);

/// "Incendiary: hits set enemies on fire" (the content's name and description; `evolved`: the
/// evolved one's, "Inferno: ...").
std::string DescribeElement(Element e, const Content* content = nullptr, bool evolved = false);

}  // namespace rm
