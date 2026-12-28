#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "rm/capabilities.h"
#include "rm/common.h"
#include "rm/rarity.h"
#include "rm/rng.h"
#include "rm/weapons.h"

namespace rm {

class Content;
struct CharacterDef;
struct PerkDef;

enum class RewardKind { Perk, Weapon, Supplies, Item, Refine };
std::string_view RewardKindName(RewardKind k);

struct RewardChoice {
    RewardKind kind = RewardKind::Supplies;
    Rarity rarity = Rarity::Common;
    std::string perk_id;        // kind == Perk
    WeaponInstance weapon;      // kind == Weapon (fully rolled; what you see is what you get)
    std::int64_t supplies = 0;  // kind == Supplies
    std::string item_id;        // kind == Item: loadouts.json equipment id
    int item_count = 0;         // kind == Item
    // kind == Refine: `weapon` is the held gun `target_instance_id` one tier up (rm::RefineWeapon,
    // rolled when offered: what you see is what you get); `rarity` the tier it reaches.
    std::string target_instance_id;
};

struct EquipmentDef;

/// Run/profile facts used by reward and shop generation.
struct SkinBuild;

struct OfferContext {
    const Content* content = nullptr;
    const CharacterDef* character = nullptr;
    const Capabilities* capabilities = nullptr;
    const StringSet* unlocked_perks = nullptr;
    const StringSet* unlocked_weapons = nullptr;
    const StringMap<int>* owned_perks = nullptr;
    double rarity_shift = 0.0;  // route rarity_bonus (+ rating bonus for post-arena rewards)
    double reward_mult = 1.0;   // route reward_mult (scales supplies bundles)
    /// Weapon base ids the adapter can put in the game right now (null = no restriction).
    const StringSet* placeable_weapons = nullptr;
    /// Weapons the run already holds: never offered again (rewards, shop, chests).
    const std::vector<WeaponInstance>* owned_weapons = nullptr;
    /// M10: what the other players were offered ("weapon:<id>", "perk:<id>", "item:<id>"; 2026-11-22, the
    /// user: "stores and rewards should be separated for each player"): skipped while anything else is left.
    const StringSet* avoid = nullptr;
    /// The run's build: its items_as turn the items offered into the ones given (null = none).
    const SkinBuild* build = nullptr;
    /// A reward screen still follows a later arena, where a reroll token is spent. The shop before the run's last
    /// arena sells none (2026-11-29, the user: "on last encounter of the run it doesn't make sense that you can buy
    /// the reroll").
    bool rewards_ahead = true;
    /// The chance a named gun (weapons.json "named") takes the weapon's place in the offer (EconomyConfig::Rewards::named);
    /// one the build can be offered and the run does not hold. 0: none, and no draw for it.
    double named_chance = 0.0;
    /// The named guns whose weapon mod's files the adapter found (RunController::SetInstalledModWeapons): a pack unique
    /// (NamedWeaponDef::needs_mod) is offered only when listed here. Null: none found.
    const StringSet* installed_named = nullptr;
    /// The shop sells guns (its random one, a build's own): a STYLE RUN's never does, its guns come from its boxes (the
    /// user, 2026-12-01: "You shouldn't get weapons inside the shop, only upgrades, weapons come from the loot boxes").
    bool shop_weapons = true;
    /// A reward offer's arena rank (marks passed: 0 none, 1 C .. 4 S, 5 S+) for its floor (EconomyConfig::Rewards::Rank);
    /// -1: none (the shop, a chest, a box).
    int rank_marks = -1;
    /// An online seat's offer: only its items and Naira reach the player (online_stage_reward_inventory.h).
    bool online = false;
    /// The online seat the offer is for (0 the host's player, 1 the guest's; -1 not known): a named gun whose trait only the
    /// host's PC can play for its own player (NamedWorksOnline) comes to seat 0 only.
    int online_seat = -1;
    /// The run keeps a unique beside its base gun (RunController::GunsBesideBase): a gun's base counts as held only by a
    /// plain gun of it, and a unique is offered while the run holds its base, not while it holds that unique.
    bool beside = false;
    /// A reward offer's choices in place of EconomyConfig::Rewards::choices (Ascension's Slim pickings; 0: the config's).
    int choices = 0;
    /// A reward offer's (rank_marks >= 0) own floor over the rank's (a champion boss's epic, EconomyConfig::Champions::Boss):
    /// its best gun, perk or Naira at least this.
    Rarity floor = Rarity::Common;
    /// An item the shop and the chests draw more often (EconomyConfig::FlashGrenades, pq-flash: flash grenades from threat 3,
    /// "since a flash kills an exposed plaga outright"): its loadouts.json id and its weight against the others' 1. Empty: none.
    std::string favoured_item;
    double favoured_weight = 1.0;
};

/// One of `items` for the shop or a chest: uniform, or by weight when ctx.favoured_item is among them (PickItem's draw is
/// then the rng's WeightedIndex). `items` must not be empty.
std::size_t PickItem(Rng& rng, const OfferContext& ctx, const std::vector<const EquipmentDef*>& items);

/// The run holds a gun of `base_id` that counts against offering another of it: any of that base, or with ctx.beside only a
/// plain one (no unique).
bool OwnsBase(const OfferContext& ctx, std::string_view base_id);
/// The run holds the unique `named_id`.
bool OwnsNamed(const OfferContext& ctx, std::string_view named_id);

/// A named gun can be offered here: not a pack unique whose mod was not found (online: the seat's own PC's packs, the desk's
/// next-things-for-online G, 2026-12-28, "by each player's own packs"), and online (ctx.online) one whose traits all work there
/// for its seat (NamedWorksOnline).
bool NamedAvailable(const OfferContext& ctx, const NamedWeaponDef& named);

/// Every trait of `named` works in an online run (2026-12-11, the Online: Next Moves workshop: "Named guns online come as
/// solo's"): the host plays each hit's trait for both players (its pierce, knock-down, headshot kill, bomblets, its uniques
/// and damage); a trait that changes its owner's own gun record (rounds more in the magazine, rounds back on a kill, never
/// running out, Bottomless' refill, Last Word's) is its owner's run alone, and online neither machine runs one: those named
/// guns stayed solo until 2026-12-22 (card E): since then each PC keeps its own player's gun record (rounds more in the
/// magazine, never running out: the adapter's online_named_ammo.h) and the host counts the kill's reload, so the Striker and
/// the Chicago Typewriter come online too. Since 2026-12-28 (desk next-things-for-online, G) Bottomless' refill comes online for
/// both seats (the host's own gun on its PC, the guest's by the heartbeat's reload), and Last Word's for the host's player only
/// (`seat` 0: only the host's PC reads the magazine of the gun that fired); `seat` -1 (not known) as the guest's.
bool NamedWorksOnline(const Content& content, const NamedWeaponDef& named, int seat = -1);

/// The equipment the build hands out for `e` (its items_as), else `e`.
const EquipmentDef* ItemAs(const OfferContext& ctx, const EquipmentDef* e);

/// True when `kind`:`id` is one of ctx.avoid's.
bool OfferAvoided(const OfferContext& ctx, std::string_view kind, std::string_view id);

/// `pool` without what ctx.avoid names (`key` gives an entry's kind and id), unless that leaves nothing.
template <class T, class KeyFn>
std::vector<T> WithoutAvoided(const OfferContext& ctx, std::vector<T> pool, std::string_view kind, KeyFn&& key) {
    if (ctx.avoid == nullptr || ctx.avoid->empty()) return pool;
    std::vector<T> kept;
    for (const T& entry : pool) {
        if (!OfferAvoided(ctx, kind, key(entry))) kept.push_back(entry);
    }
    return kept.empty() ? pool : kept;
}

using InstanceIdSource = std::function<std::string()>;

/// Perks that can be offered now: enabled, not a curse, allowed for the character, required
/// capabilities present, unlocked, below max stacks and not excluded by an owned perk.
std::vector<const PerkDef*> OfferablePerks(const OfferContext& ctx);

/// Enabled weapon bases that are free or unlocked in the profile and among the skin build's
/// offered weapons.
std::vector<const WeaponBaseDef*> OfferableWeapons(const OfferContext& ctx);

/// False for a gun the skin's build cannot use (the shop shows it, rewards and chests skip it).
bool UsableWeapon(const OfferContext& ctx, const WeaponBaseDef& w);

/// The next upgrade's price for a held weapon (nullopt at its maximum; a build's uncapped
/// weapons have none).
std::optional<std::int64_t> WeaponUpgradeCost(const OfferContext& ctx, const WeaponInstance& w);

/// Equipment the shop and the rewards may hand out: priced, backed by a game item, and only
/// when the adapter can write the inventory.
std::vector<const EquipmentDef*> OfferableItems(const OfferContext& ctx);

Rarity RollRarity(Rng& rng, const RarityWeights& weights);

/// Picks a perk of `rarity` from `pool` (skipping ids in `taken`); if none exists, searches
/// the nearest rarity, lower tiers first. Returns nullptr when nothing is left.
const PerkDef* PickPerkNearRarity(Rng& rng, const std::vector<const PerkDef*>& pool,
                                  Rarity rarity, const StringSet& taken);

/// Post-arena offer of economy rewards.choices distinct choices: unique perk ids, at most
/// one weapon and one supplies bundle (further slots fall back to larger supplies bundles
/// if the pools run dry, so the offer is never short). Deterministic for a given rng state.
std::vector<RewardChoice> GenerateRewardOffer(Rng& rng, const OfferContext& ctx,
                                              const InstanceIdSource& next_instance_id);

/// A style box's loot (rm/style.h; the user, 2026-12-01: "boxes containing x amount of loot"): `count` rewards rolled at
/// `tier` (a perk nearest it, a gun of it, an item, a supplies bundle of it, by the rewards' kind weights), at most one gun,
/// none that `taken` holds ("perk:<id>", "weapon:<base>", "item:<id>"; what it draws is added, so the boxes of a stage
/// hold no two of a thing). A gun of Legendary or better is a named one of its base by ctx.named_chance. Deterministic
/// for a given rng state.
std::vector<RewardChoice> GenerateBoxLoot(Rng& rng, const OfferContext& ctx, Rarity tier, int count, StringSet& taken,
                                          const InstanceIdSource& next_instance_id);

}  // namespace rm
