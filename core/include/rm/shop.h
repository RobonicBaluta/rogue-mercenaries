#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "rm/rarity.h"
#include "rm/rewards.h"
#include "rm/rng.h"
#include "rm/weapons.h"

namespace rm {

struct EconomyConfig;

// SkillUpgrade (the Character Skills workshop's R7, 2026-12-10): the character's skill one level up (target_level: its
// level before), added by the run controller (not GenerateShopOffers) while the skill has a level to go.
enum class ShopOfferKind { Heal, RerollToken, WeaponUpgrade, Weapon, Perk, Item, Refine, SkillUpgrade };
std::string_view ShopOfferKindName(ShopOfferKind k);

struct ShopOffer {
    ShopOfferKind kind = ShopOfferKind::Heal;
    std::int64_t price = 0;  // supplies
    bool purchased = false;
    Rarity rarity = Rarity::Common;
    double heal_fraction = 0.0;      // Heal: fraction of max hp queued as a heal request
    std::string perk_id;             // Perk
    std::string item_id;             // Item: loadouts.json equipment id (one bundle)
    std::string target_instance_id;  // WeaponUpgrade, Refine
    int target_level = 0;            // WeaponUpgrade, SkillUpgrade: level before the upgrade
    int target_slot = -1;            // SkillUpgrade: the move's button (-1: the skill's, an offer saved before 2026-12-27)
    WeaponInstance weapon;           // Weapon; Refine: the target one tier up (rm::RefineWeapon)
    bool restricted = false;         // Weapon: the skin's build cannot use it (not for sale)
    std::uint64_t purchases = 0;     // consumable bundles stay in stock until restocked
};

/// A gun's price at `rarity`: economy shop.weapon_price[rarity], scaled by the game's own price for it (game_price
/// against weapon_reference_price; past weapon_ease_above by its square root), to 50. A gun without a game price, or an
/// economy without a reference, is weapon_price[rarity].
std::int64_t WeaponPrice(const EconomyConfig& eco, const WeaponBaseDef* base, Rarity rarity);
/// What `count` of an item sells for (ORGANIZE, solo and online): half its shop price; a gun half its price at `rarity`,
/// whatever its rounds; an item the shop never sells half its worth (loadouts.json values); a recovery item neither lists
/// economy shop.unlisted_sale a unit; 0: it does not sell. `share`: the part of the price it pays instead of the half
/// (The Merchant's 0.75; an unlisted recovery item's unlisted_sale scaled as from the half), rounded down.
std::int64_t ItemSaleValue(const Content& content, std::int64_t game_item, std::int64_t count, Rarity rarity,
                           double share = 0.5);
/// `share` of a price of `full`, rounded down (0.5: the half every sale pays, `full / 2`).
std::int64_t SalePart(double full, double share);

/// One free bundle per gun. Its instance ID survives a restock, even for guns sharing a caliber.
void AddFundedAmmo(std::vector<ShopOffer>& out, const Content& content, const WeaponInstance& gun);

/// Shop stock drawn from the "shop" stream: heal (only with the "heal" capability), a reroll
/// token (if below the cap), one upgrade for a random upgradeable instance, one weapon and
/// economy shop.perk_offers distinct perks. Prices come from economy.json.
std::vector<ShopOffer> GenerateShopOffers(Rng& rng, const OfferContext& ctx,
                                          const std::vector<WeaponInstance>& owned_weapons,
                                          int reroll_tokens,
                                          const InstanceIdSource& next_instance_id);

}  // namespace rm
