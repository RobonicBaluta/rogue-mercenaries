#include "rm/shop.h"

#include <algorithm>
#include <cmath>

#include "rm/content.h"

namespace rm {

std::string_view ShopOfferKindName(ShopOfferKind k) {
    switch (k) {
        case ShopOfferKind::Heal: return "heal";
        case ShopOfferKind::RerollToken: return "reroll";
        case ShopOfferKind::WeaponUpgrade: return "upgrade";
        case ShopOfferKind::Weapon: return "weapon";
        case ShopOfferKind::Perk: return "perk";
        case ShopOfferKind::Item: return "item";
        case ShopOfferKind::Refine: return "refine";
        case ShopOfferKind::SkillUpgrade: return "skill";
    }
    return "heal";
}

std::int64_t WeaponPrice(const EconomyConfig& eco, const WeaponBaseDef* base, Rarity rarity) {
    const std::int64_t table = eco.shop.weapon_price[RarityIndex(rarity)];
    const auto reference = static_cast<double>(eco.shop.weapon_reference_price);
    if (base == nullptr || base->game_price <= 0 || reference <= 0.0) return table;
    double own = static_cast<double>(base->game_price);
    const auto ease = static_cast<double>(eco.shop.weapon_ease_above);
    if (ease > 0.0 && own > ease) own = ease * std::sqrt(own / ease);
    const double price = static_cast<double>(table) * own / reference;
    return std::max<std::int64_t>(50, static_cast<std::int64_t>(std::llround(price / 50.0)) * 50);
}

std::int64_t SalePart(double full, double share) {
    if (!(full > 0.0) || !(share > 0.0)) return 0;
    return static_cast<std::int64_t>(std::floor(full * std::min(share, 1.0) + 1e-9));
}

std::int64_t ItemSaleValue(const Content& content, std::int64_t game_item, std::int64_t count, Rarity rarity, double share) {
    if (game_item < 0 || count < 0) return 0;
    const EconomyConfig& eco = content.economy();
    for (const WeaponBaseDef& base : content.weapons()) {
        // A gun is one, whatever its rounds.
        if (base.game_item == game_item) return SalePart(static_cast<double>(WeaponPrice(eco, &base, rarity)), share);
    }
    for (const EquipmentDef& e : content.loadouts().equipment) {
        if (e.game_item != game_item || e.price <= 0) continue;
        return SalePart(static_cast<double>(e.price * count) / static_cast<double>(std::max<std::int64_t>(1, e.bundle)), share);
    }
    // One the shop never sells (an egg, the G+G mix; the user, 2026-12-07: "the rotten egg is 0"): its worth's half a unit.
    if (const ItemValueDef* v = content.loadouts().FindValue(game_item)) return SalePart(static_cast<double>(v->price * count), share);
    // A recovery item neither lists: economy shop.unlisted_sale a unit (the half of a worth twice that; The Merchant's
    // share of the same worth).
    if ((game_item >> 8) == 3) return SalePart(2.0 * static_cast<double>(eco.shop.unlisted_sale * count), share);
    return 0;
}

void AddFundedAmmo(std::vector<ShopOffer>& out, const Content& content, const WeaponInstance& gun) {
    const auto* base = content.FindWeapon(gun.base_id);
    if (!base || base->id == "rocket_launcher") return;
    ShopOffer o;
    o.kind = ShopOfferKind::Item;
    o.target_instance_id = gun.instance_id;
    switch (base->category) {
        case WeaponCategory::Handgun: o.item_id = "handgun_ammo"; break;
        case WeaponCategory::Shotgun: o.item_id = "shotgun_shells"; break;
        case WeaponCategory::Rifle: o.item_id = "rifle_ammo"; break;
        case WeaponCategory::Smg:
        case WeaponCategory::MachineGun: o.item_id = "machine_gun_ammo"; break;
        case WeaponCategory::Magnum: o.item_id = "magnum_ammo"; break;
        case WeaponCategory::Launcher: o.item_id = "explosive_rounds"; break;
        default: return;
    }
    if (content.loadouts().FindEquipment(o.item_id)) out.push_back(std::move(o));
}

std::vector<ShopOffer> GenerateShopOffers(Rng& rng, const OfferContext& ctx,
                                          const std::vector<WeaponInstance>& owned_weapons,
                                          int reroll_tokens,
                                          const InstanceIdSource& next_instance_id) {
    std::vector<ShopOffer> out;
    if (ctx.content == nullptr) return out;
    const EconomyConfig& eco = ctx.content->economy();
    const Capabilities all = Capabilities::All();
    const Capabilities& caps = ctx.capabilities != nullptr ? *ctx.capabilities : all;

    const bool funded = ctx.build && ctx.build->funded_ammo;
    if (!funded && caps.Has(cap::kHeal)) {
        ShopOffer o;
        o.kind = ShopOfferKind::Heal;
        o.price = eco.shop.heal_price;
        o.heal_fraction = eco.shop.heal_fraction;
        out.push_back(std::move(o));
    }
    if (ctx.rewards_ahead && reroll_tokens < eco.run.max_reroll_tokens) {
        ShopOffer o;
        o.kind = ShopOfferKind::RerollToken;
        o.price = eco.shop.reroll_price;
        out.push_back(std::move(o));
    }
    if (caps.Has(cap::kOutgoingDamage)) {
        std::vector<const WeaponInstance*> upgradeable;
        for (const WeaponInstance& w : owned_weapons) {
            if (WeaponUpgradeCost(ctx, w).has_value()) upgradeable.push_back(&w);
        }
        if (!upgradeable.empty()) {
            const WeaponInstance* w = upgradeable[rng.Index(upgradeable.size())];
            ShopOffer o;
            o.kind = ShopOfferKind::WeaponUpgrade;
            o.price = *WeaponUpgradeCost(ctx, *w);
            o.target_instance_id = w->instance_id;
            o.target_level = w->level;
            o.rarity = w->rarity;
            o.weapon = *w;  // its name, whatever happens to the run's list
            out.push_back(std::move(o));
        }
    }

    const RarityWeights weights = ShiftRarityWeights(eco.rewards.rarity_weights, ctx.rarity_shift);
    // A gun's element is never one its build gives every gun already.
    // (on the build's gun_elements_categories only: Hound Wolf Sheva's and Winter Rebecca's others roll any).
    const auto build_elements = [&ctx](const WeaponBaseDef* base) {
        return ctx.character != nullptr
                   ? BuildElementsFor(ctx.character->build.gun_elements, ctx.character->build.gun_elements_categories, base)
                   : std::vector<Element>{};
    };
    // With a unique beside its base gun (ctx.beside) only a plain gun of a base holds it: the base sells beside its unique.
    const auto owned = [&owned_weapons, &ctx](std::string_view id) {
        return std::any_of(owned_weapons.begin(), owned_weapons.end(),
                           [id, &ctx](const WeaponInstance& w) { return w.base_id == id && (!ctx.beside || w.named_id.empty()); });
    };
    // A build's own gun (Heavy Metal's Gatling) is in every shop, with no unlock, until bought:
    // without it the build is the weakest there is (user playtest 2026-11-04).
    const std::string shop_weapon = ctx.shop_weapons && ctx.character != nullptr ? ctx.character->build.shop_weapon : std::string();
    if (caps.Has(cap::kOutgoingDamage) && !shop_weapon.empty() && !owned(shop_weapon)) {
        if (const WeaponBaseDef* base = ctx.content->FindWeapon(shop_weapon); base != nullptr && base->enabled) {
            ShopOffer o;
            o.kind = ShopOfferKind::Weapon;
            o.rarity = Rarity::Common;
            const std::int64_t price = ctx.character->build.shop_weapon_price;
            o.price = price > 0 ? price : WeaponPrice(eco, base, Rarity::Common);
            o.weapon = GenerateWeapon(rng, *ctx.content, caps, base->id, Rarity::Common,
                                      next_instance_id ? next_instance_id() : std::string("w"), build_elements(base));
            o.restricted = !UsableWeapon(ctx, *base);
            out.push_back(std::move(o));
        }
    }
    // Never sell a gun the player already carries.
    std::vector<const WeaponBaseDef*> bases = ctx.shop_weapons ? OfferableWeapons(ctx) : std::vector<const WeaponBaseDef*>{};
    std::erase_if(bases, [&owned, &shop_weapon](const WeaponBaseDef* b) { return owned(b->id) || b->id == shop_weapon; });
    // The other players' offers are left out while anything else is left (M10).
    bases = WithoutAvoided(ctx, std::move(bases), "weapon", [](const WeaponBaseDef* b) { return b->id; });
    if (!bases.empty()) {
        const Rarity rarity = RollRarity(rng, weights);
        const WeaponBaseDef* base = bases[rng.Index(bases.size())];
        ShopOffer o;
        o.kind = ShopOfferKind::Weapon;
        o.rarity = rarity;
        o.price = WeaponPrice(eco, base, rarity);
        o.weapon = GenerateWeapon(rng, *ctx.content, caps, base->id, rarity,
                                  next_instance_id ? next_instance_id() : std::string("w"), build_elements(base));
        o.restricted = !UsableWeapon(ctx, *base);  // shown, not for sale to this build
        out.push_back(std::move(o));
    }

    const std::vector<const PerkDef*> pool = WithoutAvoided(ctx, OfferablePerks(ctx), "perk", [](const PerkDef* p) { return p->id; });
    StringSet taken;
    for (int i = 0; i < eco.shop.perk_offers; ++i) {
        const Rarity rarity = RollRarity(rng, weights);
        const PerkDef* p = PickPerkNearRarity(rng, pool, rarity, taken);
        if (p == nullptr) break;
        taken.insert(p->id);
        ShopOffer o;
        o.kind = ShopOfferKind::Perk;
        o.perk_id = p->id;
        o.rarity = p->rarity;
        o.price = eco.shop.perk_price[RarityIndex(p->rarity)];
        out.push_back(std::move(o));
    }

    std::vector<const EquipmentDef*> items;
    std::vector<const EquipmentDef*> shared;
    if (funded && caps.Has(cap::kInventory)) {
        for (const auto& gun : owned_weapons) AddFundedAmmo(out, *ctx.content, gun);
    }
    for (const EquipmentDef* item : OfferableItems(ctx)) {
        if (funded && ((item->game_item >> 8) == 2 || (item->game_item >> 8) == 3)) continue;
        (OfferAvoided(ctx, "item", item->id) ? shared : items).push_back(item);
    }
    for (int i = 0; i < eco.shop.item_offers; ++i) {
        if (items.empty()) items.swap(shared);
        if (items.empty()) break;
        const std::size_t pick = PickItem(rng, ctx, items);
        const EquipmentDef* e = items[pick];
        items.erase(items.begin() + static_cast<std::ptrdiff_t>(pick));
        ShopOffer o;
        o.kind = ShopOfferKind::Item;
        o.item_id = e->id;
        o.price = e->price;
        out.push_back(std::move(o));
    }
    // The build's prices (Krauser's Soldier of Fortune).
    if (ctx.build != nullptr && ctx.build->shop_price_mult != 1.0) {
        for (ShopOffer& o : out) {
            if (o.price > 0) o.price = std::max<std::int64_t>(1, std::llround(static_cast<double>(o.price) * ctx.build->shop_price_mult));
        }
    }
    return out;
}

}  // namespace rm
