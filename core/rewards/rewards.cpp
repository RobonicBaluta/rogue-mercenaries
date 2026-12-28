#include "rm/rewards.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "rm/content.h"

namespace rm {
namespace {

std::int64_t SuppliesBundle(const EconomyConfig& eco, Rarity rarity, double reward_mult, int pad) {
    const double tier_scale = 1.0 + 0.5 * static_cast<double>(RarityIndex(rarity));
    const double pad_scale = 1.0 + 0.5 * static_cast<double>(pad);
    const double amount =
        static_cast<double>(eco.rewards.supplies_bundle) * reward_mult * tier_scale * pad_scale;
    return std::max<std::int64_t>(1, static_cast<std::int64_t>(std::llround(amount)));
}

}  // namespace

std::string_view RewardKindName(RewardKind k) {
    switch (k) {
        case RewardKind::Perk: return "perk";
        case RewardKind::Weapon: return "weapon";
        case RewardKind::Supplies: return "supplies";
        case RewardKind::Item: return "item";
        case RewardKind::Refine: return "refine";
    }
    return "supplies";
}

std::vector<const PerkDef*> OfferablePerks(const OfferContext& ctx) {
    std::vector<const PerkDef*> out;
    if (ctx.content == nullptr) return out;
    PerkGateInput gate;
    gate.character = ctx.character;
    gate.capabilities = ctx.capabilities;
    gate.unlocked_perks = ctx.unlocked_perks;
    gate.owned = ctx.owned_perks;
    gate.curses = CursePolicy::Exclude;
    for (const PerkDef& p : ctx.content->perks()) {
        if (CheckPerk(p, gate) == PerkGate::Eligible) out.push_back(&p);
    }
    return out;
}

bool UsableWeapon(const OfferContext& ctx, const WeaponBaseDef& w) {
    return ctx.character == nullptr || ctx.character->build.usable_weapons.Allows(w.id, WeaponCategoryName(w.category));
}

std::optional<std::int64_t> WeaponUpgradeCost(const OfferContext& ctx, const WeaponInstance& w) {
    if (ctx.content == nullptr) return std::nullopt;
    const WeaponBaseDef* base = ctx.content->FindWeapon(w.base_id);
    const bool uncapped = base != nullptr && ctx.character != nullptr &&
                          ctx.character->build.Uncapped(base->id, WeaponCategoryName(base->category));
    return UpgradeCost(ctx.content->economy(), w.level, uncapped);
}

bool OwnsBase(const OfferContext& ctx, std::string_view base_id) {
    if (ctx.owned_weapons == nullptr) return false;
    return std::any_of(ctx.owned_weapons->begin(), ctx.owned_weapons->end(),
                       [&](const WeaponInstance& o) { return o.base_id == base_id && (!ctx.beside || o.named_id.empty()); });
}

bool OwnsNamed(const OfferContext& ctx, std::string_view named_id) {
    if (ctx.owned_weapons == nullptr || named_id.empty()) return false;
    return std::any_of(ctx.owned_weapons->begin(), ctx.owned_weapons->end(), [&](const WeaponInstance& o) { return o.named_id == named_id; });
}

std::vector<const WeaponBaseDef*> OfferableWeapons(const OfferContext& ctx) {
    std::vector<const WeaponBaseDef*> out;
    if (ctx.content == nullptr) return out;
    // A weapon instance only changes outgoing damage; without that capability it is inert.
    if (ctx.capabilities != nullptr && !ctx.capabilities->Has(cap::kOutgoingDamage)) return out;
    for (const WeaponBaseDef& w : ctx.content->weapons()) {
        if (!w.enabled) continue;
        if (ctx.placeable_weapons != nullptr && ctx.placeable_weapons->find(w.id) == ctx.placeable_weapons->end()) continue;
        if (OwnsBase(ctx, w.id)) continue;
        if (w.unlock_cost_credits > 0 &&
            (ctx.unlocked_weapons == nullptr ||
             ctx.unlocked_weapons->find(w.id) == ctx.unlocked_weapons->end())) {
            continue;
        }
        if (ctx.character != nullptr && !ctx.character->build.offered_weapons.Allows(w.id, WeaponCategoryName(w.category))) {
            continue;
        }
        if (ctx.character != nullptr && !ctx.character->build.never_offered.Empty() &&
            ctx.character->build.never_offered.Allows(w.id, WeaponCategoryName(w.category))) {
            continue;
        }
        if (w.build_only &&
            (ctx.character == nullptr || std::find(ctx.character->build.extra_weapons.begin(),
                                                   ctx.character->build.extra_weapons.end(), w.id) == ctx.character->build.extra_weapons.end())) {
            continue;
        }
        out.push_back(&w);
    }
    return out;
}

const EquipmentDef* ItemAs(const OfferContext& ctx, const EquipmentDef* e) {
    if (e == nullptr || ctx.build == nullptr || ctx.content == nullptr) return e;
    for (const auto& [from, to] : ctx.build->items_as) {
        if (from != e->game_item) continue;
        for (const EquipmentDef& other : ctx.content->loadouts().equipment) {
            if (other.game_item == to) return &other;
        }
    }
    return e;
}

std::size_t PickItem(Rng& rng, const OfferContext& ctx, const std::vector<const EquipmentDef*>& items) {
    const auto favoured = std::find_if(items.begin(), items.end(), [&](const EquipmentDef* e) { return e->id == ctx.favoured_item; });
    if (ctx.favoured_item.empty() || ctx.favoured_weight == 1.0 || favoured == items.end()) return rng.Index(items.size());
    std::vector<double> weights(items.size(), 1.0);
    weights[static_cast<std::size_t>(favoured - items.begin())] = std::max(0.0, ctx.favoured_weight);
    return rng.WeightedIndex(weights);
}

std::vector<const EquipmentDef*> OfferableItems(const OfferContext& ctx) {
    std::vector<const EquipmentDef*> out;
    if (ctx.content == nullptr) return out;
    if (ctx.capabilities != nullptr && !ctx.capabilities->Has(cap::kInventory)) return out;
    for (const EquipmentDef& e : ctx.content->loadouts().equipment) {
        if (!e.Offerable()) continue;
        // A launcher's rounds only while the run holds the launcher.
        if (!e.for_weapons.empty() &&
            (ctx.owned_weapons == nullptr ||
             std::none_of(ctx.owned_weapons->begin(), ctx.owned_weapons->end(), [&e](const WeaponInstance& w) {
                 return std::find(e.for_weapons.begin(), e.for_weapons.end(), w.base_id) != e.for_weapons.end();
             }))) {
            continue;
        }
        // The build's own item in its place (Safari Chris: a bomb for a grenade), once.
        const EquipmentDef* given = ItemAs(ctx, &e);
        if (std::find(out.begin(), out.end(), given) == out.end()) out.push_back(given);
    }
    return out;
}

Rarity RollRarity(Rng& rng, const RarityWeights& weights) {
    const std::size_t i = rng.WeightedIndex(weights);
    return i < kRarityCount ? kAllRarities[i] : Rarity::Common;
}

const PerkDef* PickPerkNearRarity(Rng& rng, const std::vector<const PerkDef*>& pool, Rarity rarity,
                                  const StringSet& taken) {
    const int target = static_cast<int>(RarityIndex(rarity));
    const int count = static_cast<int>(kRarityCount);
    std::vector<const PerkDef*> candidates;
    for (int dist = 0; dist < count; ++dist) {
        for (const int sign : {-1, 1}) {
            if (dist == 0 && sign == 1) continue;
            const int r = target + sign * dist;
            if (r < 0 || r >= count) continue;
            candidates.clear();
            for (const PerkDef* p : pool) {
                if (static_cast<int>(RarityIndex(p->rarity)) == r && taken.find(p->id) == taken.end()) {
                    candidates.push_back(p);
                }
            }
            if (!candidates.empty()) return candidates[rng.Index(candidates.size())];
        }
    }
    return nullptr;
}

bool OfferAvoided(const OfferContext& ctx, std::string_view kind, std::string_view id) {
    if (ctx.avoid == nullptr) return false;
    std::string key(kind);
    key += ':';
    key += id;
    return ctx.avoid->count(key) != 0;
}

bool NamedWorksOnline(const Content& content, const NamedWeaponDef& named, int seat) {
    // Its rounds more, its kill's reload and never running out come online since 2026-12-22 (card E, "more named guns"): each
    // PC keeps its own player's record (the adapter's online_named_ammo.h), the host counts the kill's reload. Since 2026-12-28
    // (desk next-things-for-online, G): Bottomless' refill too (the host refills its own player's gun, the guest's PC reloads
    // its player's at the heartbeat's word), and Last Word's for the host's player (its PC reads the magazine of the gun that
    // fired; the guest's magazine is on the guest's PC only).
    for (const std::string& id : named.uniques) {
        const UniqueAffixDef* u = content.FindUnique(id);
        if (u == nullptr || (u->kind == AffixKind::UniqueLastWord && seat != 0)) return false;
    }
    return true;
}

bool NamedAvailable(const OfferContext& ctx, const NamedWeaponDef& named) {
    if (named.custom) return false;  // a player's own gun: not by chance yet (the tester hands it)
    if (ctx.online && ctx.content != nullptr && !NamedWorksOnline(*ctx.content, named, ctx.online_seat)) return false;
    // A pack unique only with its mod: online the seat's own PC's (OnlineSeatContext::installed_named, from the lobby; a partner
    // without the pack sees its base gun).
    return !named.needs_mod || (ctx.installed_named != nullptr && ctx.installed_named->count(named.id) != 0);
}

namespace {
// A named gun in the offer, by ctx.named_chance: one whose base the offer could hold (`weapons`), or with ctx.beside one whose
// base the run holds (it comes beside it), in place of the offer's weapon, else its last choice. Never one the run holds; a
// pack unique only with its mod (NamedAvailable).
void OfferNamed(Rng& rng, const OfferContext& ctx, const Capabilities& caps, const std::vector<const WeaponBaseDef*>& weapons,
                const InstanceIdSource& next_instance_id, std::vector<RewardChoice>& out) {
    if (ctx.named_chance <= 0.0 || out.empty() || !rng.Chance(ctx.named_chance)) return;
    std::vector<const NamedWeaponDef*> named;
    for (const NamedWeaponDef& n : ctx.content->named_weapons()) {
        if (!NamedAvailable(ctx, n) || OwnsNamed(ctx, n.id)) continue;
        const bool offered = std::any_of(weapons.begin(), weapons.end(), [&n](const WeaponBaseDef* w) { return w->id == n.base; });
        const bool beside = ctx.beside && ctx.owned_weapons != nullptr &&
                            std::any_of(ctx.owned_weapons->begin(), ctx.owned_weapons->end(),
                                        [&n](const WeaponInstance& o) { return o.base_id == n.base; });
        if (offered || beside) named.push_back(&n);
    }
    if (named.empty()) return;
    const NamedWeaponDef* n = named[rng.Index(named.size())];
    const WeaponBaseDef* base = ctx.content->FindWeapon(n->base);
    auto slot = std::find_if(out.begin(), out.end(), [](const RewardChoice& c) { return c.kind == RewardKind::Weapon; });
    if (slot == out.end()) slot = std::prev(out.end());
    RewardChoice choice;
    choice.kind = RewardKind::Weapon;
    choice.rarity = n->rarity;
    choice.weapon = MakeNamedWeapon(rng, *ctx.content, caps, *n, next_instance_id ? next_instance_id() : std::string("w"),
                                    ctx.character != nullptr ? BuildElementsFor(ctx.character->build.gun_elements,
                                                                                ctx.character->build.gun_elements_categories, base)
                                                             : std::vector<Element>{});
    *slot = std::move(choice);
}
}  // namespace

// The arena's rank on its offer (EconomyConfig::Rewards::Rank; ctx.rank_marks, -1 none): below legendary_from marks no
// Legendary (a gun or Naira down to Epic, a named gun back to its base), at S+ no Common gun or Naira, and its best gun,
// perk or Naira at least the rank's floor (Legendary in place of an Epic floor by floor_legendary): a gun lifted first,
// else Naira, else an item made Naira (a perk keeps its own rarity). A remade gun keeps its instance id.
namespace {
void ApplyRank(const Rng& reward_rng, const OfferContext& ctx, const Capabilities& caps, std::vector<RewardChoice>& out) {
    if (ctx.content == nullptr || ctx.rank_marks < 0) return;
    const EconomyConfig& eco = ctx.content->economy();
    const EconomyConfig::Rewards::Rank& rank = eco.rewards.rank;
    const bool ownFloor = RarityIndex(ctx.floor) > RarityIndex(Rarity::Common);
    if (!rank.enabled && !ownFloor) return;
    // The rank draws from a stream split off the reward stream without advancing it: the offers after this one (the other
    // seat's online, the next arena's) stay the ones they would be without the rank.
    Rng peek = reward_rng;
    Rng rng = Rng::Derive(peek.Next(), "reward_rank");
    const int marks = std::clamp(ctx.rank_marks, 0, 5);
    // Naira remade to a rarity: never the same sum as another Naira choice (one more, as the draw's own rule in
    // GenerateRewardOffer; the sim's 2-player runs, 2026-12-14: an item made Naira at the floor matched the offer's
    // other Naira of that rarity, two choices of 13,125).
    const auto unclash = [&out](RewardChoice& c) {
        for (bool clash = true; clash;) {
            clash = false;
            for (const RewardChoice& o : out) {
                if (&o != &c && o.kind == RewardKind::Supplies && o.supplies == c.supplies) {
                    ++c.supplies;
                    clash = true;
                }
            }
        }
    };
    const auto remake = [&](RewardChoice& c, Rarity r) {
        if (c.kind == RewardKind::Weapon) {
            const WeaponBaseDef* base = ctx.content->FindWeapon(c.weapon.base_id);
            if (base == nullptr) return;
            // A unique offered beside its base gun the run holds: never a plain one of that base (it would take the run's own
            // gun's place), Naira of the rarity instead.
            if (!c.weapon.named_id.empty() && OwnsBase(ctx, base->id)) {
                c = RewardChoice{};
                c.kind = RewardKind::Supplies;
                c.supplies = SuppliesBundle(eco, r, ctx.reward_mult, 0);
                c.rarity = r;
                unclash(c);
                return;
            }
            c.weapon = GenerateWeapon(rng, *ctx.content, caps, base->id, r, c.weapon.instance_id,
                                      ctx.character != nullptr ? BuildElementsFor(ctx.character->build.gun_elements,
                                                                                  ctx.character->build.gun_elements_categories, base)
                                                               : std::vector<Element>{});
            c.rarity = r;
        } else if (c.kind == RewardKind::Supplies) {
            c.supplies = SuppliesBundle(eco, r, ctx.reward_mult, 0);
            c.rarity = r;
            unclash(c);
        }
    };
    // A gun or Naira, online too since guns reach the players there (online_stage_reward_inventory.h; 2026-12-20, the "Online: the
    // same run as solo" workshop, desk next-online-work: "a good rank lifts a gun first", as solo).
    const auto liftable = [](const RewardChoice& c) {
        return c.kind == RewardKind::Supplies || c.kind == RewardKind::Weapon;
    };
    if (rank.enabled && marks < rank.legendary_from) {
        for (RewardChoice& c : out) {
            if (liftable(c) && RarityIndex(c.rarity) >= RarityIndex(Rarity::Legendary)) remake(c, Rarity::Epic);
        }
    }
    if (rank.enabled && marks >= 5 && rank.splus_no_common) {
        for (RewardChoice& c : out) {
            if (liftable(c) && c.rarity == Rarity::Common) remake(c, Rarity::Uncommon);
        }
    }
    Rarity floor = rank.enabled ? rank.floor[static_cast<std::size_t>(marks)] : Rarity::Common;
    if (RarityIndex(ctx.floor) > RarityIndex(floor)) floor = ctx.floor;  // a champion boss's (OfferContext::floor)
    if (floor == Rarity::Common) return;
    // Perks stay off the online reward screen (online_stage_reward_inventory.h): there a gun or Naira meets the floor.
    const auto counts = [&ctx, &liftable](const RewardChoice& c) {
        return liftable(c) || (!ctx.online && c.kind == RewardKind::Perk);
    };
    const RewardChoice* best = nullptr;
    for (const RewardChoice& c : out) {
        if (!counts(c)) continue;
        if (best == nullptr || RarityIndex(c.rarity) > RarityIndex(best->rarity)) best = &c;
    }
    if (best != nullptr && RarityIndex(best->rarity) >= RarityIndex(floor)) return;
    const Rarity target = rank.enabled && floor == Rarity::Epic && marks >= rank.legendary_from && rank.floor_legendary > 0.0 && rng.Chance(rank.floor_legendary)
                              ? Rarity::Legendary
                              : floor;
    const auto bestOf = [&out](RewardKind kind) {
        RewardChoice* found = nullptr;
        for (RewardChoice& c : out) {
            if (c.kind == kind && (found == nullptr || RarityIndex(c.rarity) > RarityIndex(found->rarity))) found = &c;
        }
        return found;
    };
    // A gun first, then Naira (online as offline).
    RewardChoice* lift = bestOf(RewardKind::Weapon);
    if (lift == nullptr) lift = bestOf(RewardKind::Supplies);
    // None of those: an item becomes Naira, else the lowest perk (a perk keeps its own rarity).
    RewardChoice* made = nullptr;
    for (auto it = out.rbegin(); made == nullptr && it != out.rend(); ++it) {
        if (it->kind == RewardKind::Item) made = &*it;
    }
    for (RewardChoice& c : out) {
        if (made == nullptr || made->kind == RewardKind::Perk) {
            if (c.kind == RewardKind::Perk && (made == nullptr || RarityIndex(c.rarity) < RarityIndex(made->rarity))) made = &c;
        }
    }
    if (lift == nullptr && made != nullptr) {
        *made = RewardChoice{};
        made->kind = RewardKind::Supplies;
        lift = made;
    }
    if (lift != nullptr) remake(*lift, target);
}
}  // namespace

std::vector<RewardChoice> GenerateRewardOffer(Rng& rng, const OfferContext& ctx,
                                              const InstanceIdSource& next_instance_id) {
    std::vector<RewardChoice> out;
    if (ctx.content == nullptr) return out;
    const EconomyConfig& eco = ctx.content->economy();
    const Capabilities all = Capabilities::All();
    const Capabilities& caps = ctx.capabilities != nullptr ? *ctx.capabilities : all;
    const RarityWeights weights = ShiftRarityWeights(eco.rewards.rarity_weights, ctx.rarity_shift);
    // The other players' offers are left out while anything else is left (M10).
    const std::vector<const PerkDef*> perks = WithoutAvoided(ctx, OfferablePerks(ctx), "perk", [](const PerkDef* p) { return p->id; });
    std::vector<const WeaponBaseDef*> weapons = OfferableWeapons(ctx);
    std::erase_if(weapons, [&ctx](const WeaponBaseDef* w) { return !UsableWeapon(ctx, *w); });  // rewards never offer a gun the build cannot use
    weapons = WithoutAvoided(ctx, std::move(weapons), "weapon", [](const WeaponBaseDef* w) { return w->id; });
    const std::vector<const EquipmentDef*> items = WithoutAvoided(ctx, OfferableItems(ctx), "item", [](const EquipmentDef* e) { return e->id; });

    StringSet taken;
    StringSet taken_items;
    bool has_weapon = false;
    bool has_supplies = false;
    int pad = 1;
    const auto wanted = static_cast<std::size_t>(std::max(1, ctx.choices > 0 ? ctx.choices : eco.rewards.choices));
    while (out.size() < wanted) {
        const bool perk_left = std::any_of(perks.begin(), perks.end(), [&taken](const PerkDef* p) {
            return taken.find(p->id) == taken.end();
        });
        const bool item_left = std::any_of(items.begin(), items.end(), [&taken_items](const EquipmentDef* e) {
            return taken_items.find(e->id) == taken_items.end();
        });
        const std::array<double, 4> kind_weights = {
            perk_left ? eco.rewards.perk_weight : 0.0,
            (!has_weapon && !weapons.empty()) ? eco.rewards.weapon_weight : 0.0,
            !has_supplies ? eco.rewards.supplies_weight : 0.0,
            item_left ? eco.rewards.item_weight : 0.0,
        };
        const std::size_t kind = rng.WeightedIndex(kind_weights);
        const Rarity rarity = RollRarity(rng, weights);
        RewardChoice choice;
        choice.rarity = rarity;
        if (kind == 0) {
            const PerkDef* p = PickPerkNearRarity(rng, perks, rarity, taken);
            if (p == nullptr) break;  // unreachable: perk_left guarantees a candidate
            choice.kind = RewardKind::Perk;
            choice.perk_id = p->id;
            choice.rarity = p->rarity;
            taken.insert(p->id);
        } else if (kind == 1) {
            const WeaponBaseDef* base = weapons[rng.Index(weapons.size())];
            choice.kind = RewardKind::Weapon;
            choice.weapon = GenerateWeapon(rng, *ctx.content, caps, base->id, rarity,
                                           next_instance_id ? next_instance_id() : std::string("w"),
                                           ctx.character != nullptr ? BuildElementsFor(ctx.character->build.gun_elements,
                                                                                       ctx.character->build.gun_elements_categories, base)
                                                                    : std::vector<Element>{});
            has_weapon = true;
        } else if (kind == 2) {
            choice.kind = RewardKind::Supplies;
            choice.supplies = SuppliesBundle(eco, rarity, ctx.reward_mult, 0);
            has_supplies = true;
        } else if (kind == 3) {
            std::vector<const EquipmentDef*> left;
            for (const EquipmentDef* e : items) {
                if (taken_items.find(e->id) == taken_items.end()) left.push_back(e);
            }
            const EquipmentDef* e = left[rng.Index(left.size())];
            choice.kind = RewardKind::Item;
            choice.rarity = Rarity::Common;
            choice.item_id = e->id;
            choice.item_count = e->bundle;
            taken_items.insert(e->id);
        } else {
            // Every pool is exhausted: pad with progressively larger, distinct bundles.
            choice.kind = RewardKind::Supplies;
            choice.supplies = SuppliesBundle(eco, rarity, ctx.reward_mult, pad++);
        }
        if (choice.kind == RewardKind::Supplies) {
            for (bool clash = true; clash;) {
                clash = false;
                for (const RewardChoice& c : out) {
                    if (c.kind == RewardKind::Supplies && c.supplies == choice.supplies) {
                        ++choice.supplies;
                        clash = true;
                    }
                }
            }
        }
        out.push_back(std::move(choice));
    }
    OfferNamed(rng, ctx, caps, weapons, next_instance_id, out);
    ApplyRank(rng, ctx, caps, out);
    return out;
}

std::vector<RewardChoice> GenerateBoxLoot(Rng& rng, const OfferContext& ctx, Rarity tier, int count, StringSet& taken,
                                          const InstanceIdSource& next_instance_id) {
    std::vector<RewardChoice> out;
    if (ctx.content == nullptr || count <= 0) return out;
    const EconomyConfig& eco = ctx.content->economy();
    const Capabilities all = Capabilities::All();
    const Capabilities& caps = ctx.capabilities != nullptr ? *ctx.capabilities : all;
    const auto key = [](std::string_view kind, std::string_view id) { return std::string(kind) + ":" + std::string(id); };
    std::vector<const PerkDef*> perks = OfferablePerks(ctx);
    std::vector<const WeaponBaseDef*> weapons = OfferableWeapons(ctx);
    std::erase_if(weapons, [&](const WeaponBaseDef* w) { return !UsableWeapon(ctx, *w) || taken.count(key("weapon", w->id)) != 0; });
    std::vector<const EquipmentDef*> items = OfferableItems(ctx);
    std::erase_if(items, [&](const EquipmentDef* e) { return taken.count(key("item", e->id)) != 0; });
    // Online (a stop's contract pick on the online reward screen, 2026-12-09, the Online: What's Next workshop, q-stops
    // "next"): only items and Naira reach the players there.
    if (ctx.online) {
        perks.clear();
        weapons.clear();
    }
    StringSet perks_taken;
    for (const PerkDef* p : perks) {
        if (taken.count(key("perk", p->id)) != 0) perks_taken.insert(p->id);
    }
    bool has_weapon = false;
    int pad = 0;
    while (static_cast<int>(out.size()) < count) {
        const bool perk_left = std::any_of(perks.begin(), perks.end(), [&](const PerkDef* p) { return perks_taken.count(p->id) == 0; });
        const std::array<double, 4> kind_weights = {
            perk_left ? eco.rewards.perk_weight : 0.0,
            (!has_weapon && !weapons.empty()) ? eco.rewards.weapon_weight : 0.0,
            eco.rewards.supplies_weight,
            !items.empty() ? eco.rewards.item_weight : 0.0,
        };
        const std::size_t kind = rng.WeightedIndex(kind_weights);
        RewardChoice choice;
        choice.rarity = tier;
        if (kind == 0) {
            const PerkDef* p = PickPerkNearRarity(rng, perks, tier, perks_taken);
            if (p == nullptr) break;  // unreachable: perk_left guarantees one
            choice.kind = RewardKind::Perk;
            choice.perk_id = p->id;
            choice.rarity = p->rarity;
            perks_taken.insert(p->id);
            taken.insert(key("perk", p->id));
        } else if (kind == 1) {
            const WeaponBaseDef* base = weapons[rng.Index(weapons.size())];
            choice.kind = RewardKind::Weapon;
            const std::vector<Element> elements =
                ctx.character != nullptr ? BuildElementsFor(ctx.character->build.gun_elements, ctx.character->build.gun_elements_categories, base)
                                         : std::vector<Element>{};
            // A gun of the best tier: a named one (weapons.json "named") of its base by ctx.named_chance.
            const NamedWeaponDef* named = nullptr;
            if (ctx.named_chance > 0.0 && RarityIndex(tier) >= RarityIndex(Rarity::Legendary) && rng.Chance(ctx.named_chance)) {
                std::vector<const NamedWeaponDef*> of;
                for (const NamedWeaponDef& n : ctx.content->named_weapons()) {
                    if (n.base == base->id && NamedAvailable(ctx, n) && !OwnsNamed(ctx, n.id)) of.push_back(&n);
                }
                if (!of.empty()) named = of[rng.Index(of.size())];
            }
            const std::string id = next_instance_id ? next_instance_id() : std::string("w");
            choice.weapon = named != nullptr ? MakeNamedWeapon(rng, *ctx.content, caps, *named, id, elements)
                                             : GenerateWeapon(rng, *ctx.content, caps, base->id, tier, id, elements);
            if (named != nullptr) choice.rarity = named->rarity;
            has_weapon = true;
            taken.insert(key("weapon", base->id));
            std::erase(weapons, base);
        } else if (kind == 3) {
            const EquipmentDef* e = items[rng.Index(items.size())];
            choice.kind = RewardKind::Item;
            choice.rarity = Rarity::Common;
            choice.item_id = e->id;
            choice.item_count = e->bundle;
            taken.insert(key("item", e->id));
            std::erase(items, e);
        } else {
            // Supplies (or every pool dry): a bundle of the tier, larger with each one in the box.
            choice.kind = RewardKind::Supplies;
            choice.supplies = SuppliesBundle(eco, tier, ctx.reward_mult, pad++);
        }
        out.push_back(std::move(choice));
    }
    return out;
}

}  // namespace rm
