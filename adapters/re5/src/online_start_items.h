#pragma once

// The online start's item rules without the game: the item ids the game files a record under, the rule the owner's apply
// checks each cell against (OnlineInventoryLocalRule) and the starting grid each seat gets (PlanOnlineStartingSeat). The
// adapter binds them to the game's item table (Facts); the tests bind them to the table as the game's dump holds it, so
// every character and skin can start offline through the same code (the Online: The Next Level workshop, N4 "repair",
// 2026-12-10: "a test that starts every character and skin offline through the same check, so a new kind of item can't
// stop a tester's start again"). Nothing here reads or writes the game.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "rm/content.h"
#include "build_weapons.h"
#include "launcher_record.h"
#include "online_intermission_run.h"
#include "online_inventory_plan.h"
#include "online_run_session.h"
#include "online_starting_layout.h"

namespace rmre5::start_items {

constexpr std::uint32_t kUnarmed = 0x0100;
constexpr std::uint32_t kKnife = 0x0101;
// The grenade launcher is one item per round type loaded (0x0125 explosive, 0x0126, 0x0127, 0x0139..0x013B; the Organize
// table), and the game files the gun as a 0x010C record: records are compared by their record id and the gun is made
// again as 0x0125 (mod.cpp's RecordItemId and MakeItemId are these; the rules themselves are launcher_record.h's).
constexpr std::uint32_t kGrenadeLauncher = launcher_record::kRecord;
constexpr std::uint32_t kLauncherExplosive = launcher_record::kExplosive;
inline bool IsLauncherRounds(std::uint32_t id) { return launcher_record::IsRounds(id); }
// The id an inventory record of this item carries.
inline std::uint32_t RecordItemId(std::uint32_t id) { return launcher_record::RecordItemId(id); }
// The item to create for a record id.
inline std::uint32_t MakeItemId(std::uint32_t id) { return launcher_record::MakeItemId(id); }
// Every character's knife: 0x0101, Excella's 0x010E, Wesker's 0x0123, the others' 0x0124.
inline bool IsKnife(std::uint32_t id) { return id == kKnife || id == 0x010E || id == 0x0123 || id == 0x0124; }

// The record a grant's item is delivered as in the shop, a reward or a "?" stop: the item itself, and the grenade launcher's
// record for the explosive rounds it is made with, as the run's start lays it out (PlanStartingSeat). 0: out of range, or a
// launcher that cannot be made back (other rounds loaded). Until 2026-12-21 both deliveries refused the launcher, which no
// online shop could offer.
inline std::uint16_t DeliveredRecord(std::int64_t item) {
    if (item <= 0 || item > 0xFFFF) return 0;
    const auto raw = static_cast<std::uint32_t>(item);
    const std::uint32_t id = RecordItemId(raw);
    return id == raw || MakeItemId(id) == raw ? static_cast<std::uint16_t>(id) : std::uint16_t{0};
}

// Ammo item for a weapon category (dev itemnames: 0x0201 handgun, 0x0202 machine gun and SMG, 0x0203 shells, 0x0204 rifle,
// 0x0209 magnum).
inline std::uint32_t AmmoFor(rm::WeaponCategory category) {
    switch (category) {
        case rm::WeaponCategory::Shotgun: return 0x0203;
        case rm::WeaponCategory::Smg:
        case rm::WeaponCategory::MachineGun: return 0x0202;
        case rm::WeaponCategory::Rifle: return 0x0204;
        case rm::WeaponCategory::Magnum: return 0x0209;
        case rm::WeaponCategory::Launcher: return 0x0206;  // the grenade launcher's explosive rounds
        case rm::WeaponCategory::Bow:  // no ammo item (the game's item table: WP0F BOW +0x1C 0x0200)
        case rm::WeaponCategory::Melee:
        case rm::WeaponCategory::Flamethrower: return 0;  // none
        default: return 0x0201;
    }
}

// What a run's start keeps of the game's own Mercenaries grid: the gun in hand, the hands and the knife, the gun's ammo and
// the gun the run starts with.
inline bool KeepStarting(std::uint32_t item, bool equipped, std::uint32_t weapon, std::uint32_t ammo) {
    return equipped || item == kUnarmed || IsKnife(item) || item == ammo || item == weapon;
}

// The weapon (weapons.json) an item or inventory record is: by record id, so the grenade launcher's 0x010C record is the
// "grenade_launcher" of game item 0x0125.
inline const rm::WeaponBaseDef* WeaponFor(const rm::Content& content, std::uint32_t id) {
    for (const rm::WeaponBaseDef& w : content.weapons()) {
        if (w.game_item >= 0 && RecordItemId(static_cast<std::uint32_t>(w.game_item)) == RecordItemId(id)) return &w;
    }
    return nullptr;
}

// The gun a seat has in hand before its start is planned, as offline's StripToPistol leaves it (mod.cpp; build_weapons.h
// RunGunTakesTheHands). Until 2026-12-20 an online start took whatever the costume's Mercenaries loadout held: an outfit with
// a gun of its own started with the borrowed costume's instead (Agent Ada with BSAA Sheva's VZ61 for her Px4, HUNK's Fourth
// Survivor with the S.T.A.R.S. costume's SIG 556 beside his MP5; the Online: what broke workshop, B1 "solo": online starts
// with the same bag as solo). Each player's own PC does it on its own grid (OnlineStartingWeapon), before the host plans.
struct StartHands {
    std::string runGun;                 // the run's starting gun (its loadout's: the pistol); "" not known: the hands keep theirs
    bool pistolInHand = false;          // SkinBuild::pistol_in_hand
    bool onlyBuild = false;             // SkinBuild::only_build_weapons
    std::vector<std::string> buildGuns;  // the outfit's own, its starting one first
    // The supply perk's gun that takes `gun`'s place as the starting gun (RunController::StartingGunReplacedBy), "" none.
    std::function<std::string(const std::string& gun)> replacedBy;
};
struct HandsPlan {
    int cell = -1;           // the cell whose gun the hands take; the one in hand already: nothing to do
    std::uint32_t make = 0;  // the record to make first (then its cell)
    const char* why = "";
    bool Keep() const { return cell < 0 && make == 0; }
};
// `canMake`: whether a gun of this record can be made in the grid now (a free cell, its model loaded).
inline HandsPlan PlanStartingHands(const rm::Content& content, const StartHands& hands, const online_inventory::Inventory& cells,
                                   const std::function<bool(std::uint32_t)>& canMake) {
    const auto recordOf = [&](const std::string& id) -> std::uint32_t {
        const rm::WeaponBaseDef* w = id.empty() ? nullptr : content.FindWeapon(id);
        return w && w->game_item >= 0 ? RecordItemId(static_cast<std::uint32_t>(w->game_item)) : 0;
    };
    const rm::WeaponBaseDef* held = nullptr;
    int heldCell = -1, handgunCell = -1;
    for (std::size_t i = 0; i < cells.size(); ++i) {
        const rm::WeaponBaseDef* w = cells[i].item && !IsKnife(cells[i].item) ? WeaponFor(content, cells[i].item) : nullptr;
        if (!w) continue;
        if (cells[i].equipped) {
            held = w;
            heldCell = static_cast<int>(i);
        } else if (handgunCell < 0 && w->category == rm::WeaponCategory::Handgun) {
            handgunCell = static_cast<int>(i);
        }
    }
    const auto take = [&](std::uint32_t record, const char* why) {
        HandsPlan plan;
        if (!record) return plan;
        plan.why = why;
        for (std::size_t i = 0; i < cells.size(); ++i) {
            if (cells[i].item != record || (plan.cell >= 0 && !cells[i].equipped)) continue;
            plan.cell = static_cast<int>(i);
        }
        if (plan.cell < 0 && canMake && canMake(record)) plan.make = record;
        return plan;
    };
    const auto settled = [&](HandsPlan plan) { return plan.cell >= 0 && plan.cell == heldCell ? HandsPlan{} : plan; };
    if (hands.onlyBuild && !hands.buildGuns.empty()) return settled(take(recordOf(hands.buildGuns.front()), "the outfit starts with its own guns only"));
    const auto isHandgun = [](const rm::WeaponBaseDef* w) { return w != nullptr && w->category == rm::WeaponCategory::Handgun; };
    const rm::WeaponBaseDef* run = hands.runGun.empty() ? nullptr : content.FindWeapon(hands.runGun);
    const rm::WeaponBaseDef* gun = held;
    HandsPlan plan;
    const bool buildGun = held && std::find(hands.buildGuns.begin(), hands.buildGuns.end(), held->id) != hands.buildGuns.end();
    if (run && (!held || RunGunTakesTheHands(recordOf(held->id), recordOf(run->id), isHandgun(held), buildGun, hands.pistolInHand,
                                             !hands.buildGuns.empty(), false))) {
        plan = take(recordOf(run->id), !held ? "no gun in hand" : hands.pistolInHand ? "the outfit starts with a pistol" : "the outfit has a gun of its own");
        gun = run;
        if (plan.make && !isHandgun(run)) plan = {};
        if (plan.Keep() && handgunCell >= 0) {  // no room for it: a handgun of the costume's, as offline
            plan.cell = handgunCell;
            plan.why = "the run's own gun could not be made: the costume's handgun";
            gun = WeaponFor(content, cells[static_cast<std::size_t>(handgunCell)].item);
        }
        if (plan.Keep()) gun = held;
    }
    const std::string better = gun && hands.replacedBy ? hands.replacedBy(gun->id) : std::string();
    if (!better.empty() && better != gun->id) {
        if (const auto swap = take(recordOf(better), "a supply perk's gun of its kind takes its place"); !swap.Keep()) return settled(swap);
    }
    return settled(plan);
}

// One item record of the game's table, as the start reads it: a gun's (IsWeaponRecord) and its word at +8 (a gun's
// magazine, an item's pickup amount).
struct Record {
    bool weapon = false;
    int magazine = 0;
};
// The rounds a gun's record holds as the game makes it now: its item table's magazine (+8) as far as its capacity at level 0
// (the game's level table, 0x011C06A0), which is the new record's max. The two differ for the Px4: 30 in the item table, 25
// at level 0, so a Px4 reward planned with 30 was refused by its own new record (2026-12-21, DAILY FOR TWO: "Inventory count
// exceeds the actual slot capacity", the run stopped at the first shop). `levelZero` 0: no level table (the magazine stays).
inline int NewGunMagazine(int magazine, int levelZero) {
    return magazine > 0 && levelZero > 0 && levelZero < magazine ? levelZero : magazine;
}
// The game's item table as this machine holds it. `record` takes the id to make (MakeItemId) and is empty where the game
// has no record; `newSlot` is how many a slot the game makes now holds (NewSlotStackMax); `modelLoaded` whether a gun's
// model is loaded in this match (WeaponModelLoaded).
struct Facts {
    std::function<std::optional<Record>(std::uint32_t make)> record;
    std::function<int(std::uint32_t make)> newSlot;
    std::function<bool(std::uint32_t id)> modelLoaded;
};

// The guns an online run's shops and rewards may offer a seat (OnlineSeatContext::placeable_weapons), as solo's
// RefreshPlaceableWeapons lists them: the content's guns whose model is loaded in this match (both PCs load every gun of
// weapons.json with each online arena), delivered as a gun (a grenade or mine is an item of the shop's). Until 2026-12-21
// nothing filled the list online, and an empty one offers none (the user: "no new weapons are offered in shop"): no online
// shop or reward had a gun to give since 2026-11-26.
inline rm::StringSet PlaceableWeapons(const rm::Content& content, const Facts& facts) {
    rm::StringSet out;
    for (const rm::WeaponBaseDef& w : content.weapons()) {
        if (w.game_item < 0x0100 || w.game_item > 0x01FF || online_inventory::ShopConsumable(w.game_item)) continue;
        if (facts.modelLoaded && facts.modelLoaded(static_cast<std::uint32_t>(w.game_item))) out.insert(w.id);
    }
    return out;
}

// The rule the owner's apply checks a cell of `id` against, by the grid it holds now (`cells`, each cell's record maximum in
// `maxima`): the items the content knows (its guns, the knives and the hands, the shop's equipment, the builds' charms) or
// one the grid holds already, never more than a slot takes (the grid's own record's size, else a new slot's or a gun's
// magazine). Existing levels may be kept exactly; this initial adapter does not accept remote requests to upgrade a gun or
// enable infinite ammunition.
inline std::optional<online_inventory::ItemRule> Rule(const rm::Content& content, const Facts& facts,
                                                     const online_inventory::Inventory& cells,
                                                     const std::array<int, online_inventory::kCells>& maxima, std::uint16_t id) {
    const auto make = MakeItemId(id);
    const auto table = facts.record ? facts.record(make) : std::nullopt;
    if (!table) return std::nullopt;
    bool owned = false;
    int maximum = 0;
    online_inventory::Cell existing{};
    for (std::size_t i = 0; i < online_inventory::kCells; ++i) {
        if (cells[i].item != id) continue;
        owned = true;
        existing = cells[i];
        maximum = std::max(maximum, maxima[i]);
    }
    bool known = owned || WeaponFor(content, id) != nullptr || IsKnife(id) || id == kUnarmed;
    for (const auto& item : content.loadouts().equipment)
        if (item.game_item >= 0 && RecordItemId(static_cast<std::uint32_t>(item.game_item)) == id) known = true;
    // The team box's consumables come back out even when none is held (the 9 Dec tester logs: Flash Rounds refused as "no room").
    if (online_intermission::TeamBoxGivesBack(content.loadouts(), id)) known = true;
    for (const auto& character : content.characters()) {
        for (const auto& skin : character.skins) {
            for (const auto& charm : skin.build.charms)
                if (charm.game_item >= 0 && static_cast<std::uint64_t>(charm.game_item) == id) known = true;
            // A build can grant a consumable that has a resale value but no shop entry (gold eggs).
            for (const auto& item : skin.build.starting_items)
                if (item.first == id && item.second > 0) known = true;
        }
    }
    for (const auto& perk : content.perks()) {
        if (!perk.build) continue;
        for (const auto& charm : perk.build->charms)
            if (charm.game_item >= 0 && static_cast<std::uint64_t>(charm.game_item) == id) known = true;
    }
    const bool weapon = table->weapon;
    if (!owned) maximum = weapon ? table->magazine : (facts.newSlot ? facts.newSlot(make) : 0);
    if (!known || maximum < 1 || maximum > online_inventory::kMaxCount) return std::nullopt;
    online_inventory::ItemRule rule;
    rule.id = id;
    rule.allowed = true;
    rule.maxCount = static_cast<std::uint16_t>(maximum);
    rule.modelAvailable = !weapon || owned || (facts.modelLoaded && facts.modelLoaded(id));
    rule.allowEmptyCount = weapon;
    if (weapon && owned) {
        for (std::size_t i = 0; i < 8; ++i) {
            auto value = static_cast<std::uint8_t>((i < 4 ? existing.levels0 : existing.levels1) >> (8 * (i % 4)));
            if (i == 3 && (value & 0x80u)) { rule.allowInfinite = true; value &= 0x7Fu; }
            rule.maxLevels[i] = value;
        }
    }
    return rule;
}

// A seat's starting grid (PlanOnlineStartingSeat's own part): the gun in hand adopted as the run's starting gun, the grid cut
// down to it, its ammo, the hands and the knife, then the loadout's items and the seat's item grants laid out on it
// (MakeStartingLayout), a supply perk's gun a fresh one with its full magazine. `grid` is empty when the seat cannot start
// so; `log` then says why as the adapter's log line does after "online startup: ", and `lines` what it logs on the way.
struct SeatPlan {
    std::optional<online_inventory::Inventory> grid;
    std::string log;
    std::string why;  // the reason alone, for the player's line
    std::vector<std::string> lines;
};

// The rules a starting or reward layout is made by (MakeStartingLayout's and PlanRewardGrid's callbacks): what the start
// keeps of the grid, and how many of an item a new cell takes (a gun its full magazine; any other item its rule's size by
// the grid it is laid on).
struct LayoutRules {
    const rm::Content* content = nullptr;
    const Facts* facts = nullptr;
    const online_inventory::Inventory* cells = nullptr;
    const std::array<int, online_inventory::kCells>* maxima = nullptr;
    std::uint32_t weapon = 0;
    std::uint32_t ammo = 0;
};
inline bool LayoutKeeps(void* opaque, const online_inventory::Cell& cell) {
    const auto* rules = static_cast<const LayoutRules*>(opaque);
    return rules && KeepStarting(cell.item, cell.equipped, rules->weapon, rules->ammo);
}
inline std::uint16_t LayoutCapacity(void* opaque, std::uint16_t item) {
    const auto* rules = static_cast<const LayoutRules*>(opaque);
    if (!rules || !rules->content || !rules->cells || !rules->maxima || !rules->facts || !item || RecordItemId(item) != item) return 0;
    const auto make = MakeItemId(item);
    const auto table = rules->facts->record ? rules->facts->record(make) : std::nullopt;
    if (!table) return 0;
    if (table->weapon) {
        // A supply perk's gun (2026-11-29): a new record with its full magazine, not held, so no weapon switch.
        const int magazine = WeaponFor(*rules->content, item) ? table->magazine : 0;
        return magazine >= 1 && magazine <= online_inventory::kMaxCount ? static_cast<std::uint16_t>(magazine) : 0;
    }
    const auto rule = Rule(*rules->content, *rules->facts, *rules->cells, *rules->maxima, item);
    return rule && rule->allowed ? rule->maxCount : 0;
}

namespace detail {
inline std::string Hex(unsigned item) {
    char text[8];
    std::snprintf(text, sizeof(text), "%04X", item);
    return text;
}
}  // namespace detail

// `cells`/`maxima`: the grid the seat's stacks are sized by (the host's own grid as it reads it; the guest's the host's
// provisional view of it). `heldHasRecord`, when given, is the host's own check that its gun in hand has a record.
inline SeatPlan PlanStartingSeat(const rm::Content& content, const Facts& facts, online_run::HostSession& session, int seat,
                                 const online_inventory::Inventory& current, const std::optional<online_run::GrantBatch>& grants,
                                 const online_inventory::Inventory& cells, const std::array<int, online_inventory::kCells>& maxima,
                                 const std::function<bool(std::uint16_t)>& heldHasRecord = {}) {
    SeatPlan plan;
    const std::string seatName = "seat " + std::to_string(seat);
    // Every refusal says why (2026-11-29: a supply perk's gun refused the Deck's start without a word).
    const auto refuse = [&](const std::string& why, unsigned item = 0) {
        plan.why = why;
        plan.log = seatName + "'s starting inventory refused: " + why + (item ? " (" + detail::Hex(item) + ")" : std::string());
        return plan;
    };
    if (!online_inventory::ValidateInventoryShape(current)) return refuse("its grid is not a valid shape");
    const auto held = std::find_if(current.begin(), current.end(), [](const auto& cell) { return cell.equipped; });
    const auto* weapon = held == current.end() ? nullptr : WeaponFor(content, held->item);
    if (!weapon) {
        plan.why = "no supported starting weapon in hand";
        plan.log = seatName + " has no supported starting weapon in hand";
        return plan;
    }
    // Remote actor inventories can lag. The guest checks its own equipped slot before applying the target and sends a
    // readback before combat can start.
    if (heldHasRecord && !heldHasRecord(held->item)) return refuse("the host's gun in hand has no record", held->item);
    const auto chosen = session.SetObservedStartingWeapon(seat, weapon->id);
    if (!chosen.ok()) {
        plan.why = "its gun in hand could not be the run's";
        plan.log = seatName + " could not adopt " + weapon->id + " (" + chosen.message + ")";
        return plan;
    }
    const auto loadout = session.LoadoutForSeat(seat);
    const auto snapshot = session.SnapshotForSeat(seat, 0.0);
    if (!loadout || !snapshot || loadout->weapon_id != weapon->id) {
        plan.why = "it needs another starting weapon";
        plan.log = seatName + " needs a starting weapon replacement";
        return plan;
    }
    // The costume's own stack of the starting gun's rounds stays, unless the outfit hands over its own count of them or has its
    // own guns only (build_weapons.h StartKeepsCostumeRounds, as offline; 2026-12-20).
    auto ammo = AmmoFor(weapon->category);
    session.WithSeatRun(seat, [&](const rm::RunController& run) {
        const rm::SkinBuild& build = run.state().character.build;
        std::vector<std::uint32_t> buildItems;
        for (const auto& [item, count] : build.starting_items) buildItems.push_back(static_cast<std::uint32_t>(item));
        if (!StartKeepsCostumeRounds(ammo, build.only_build_weapons, buildItems)) ammo = 0;
    });
    // The run's other guns: a supply perk's (Hand Cannon's M500, Chris's Ithaca, ...) comes among its item grants and is
    // made a fresh gun below, as offline. Any other one (a perk that changed the starting gun itself) needs the unverified
    // equip/swap path: refused, and said.
    for (const auto& item : snapshot->weapons) {
        if (item.base_id == loadout->weapon_id) continue;
        const rm::WeaponBaseDef* def = content.FindWeapon(item.base_id);
        const bool granted = def && def->game_item >= 0 && grants &&
                             std::any_of(grants->items.begin(), grants->items.end(),
                                         [def](const auto& grant) { return grant.game_item == def->game_item; });
        if (!granted) return refuse("the run holds " + item.base_id + " besides its starting gun " + loadout->weapon_id);
    }
    std::vector<online_inventory::StartingItem> additions;
    std::optional<std::size_t> spare;  // START AT's launcher among them: left out when the bag has no cell for it
    std::string addWhy;
    unsigned addItem = 0;
    const auto fail = [&](const char* reason) {
        addWhy = reason;
        return false;
    };
    auto add = [&](std::int64_t item, int count) {
        addItem = static_cast<unsigned>(item);
        if (item < 0 || item > 0xFFFF || count <= 0 || count > online_inventory::kMaxCount) return fail("a starting item's count is out of range");
        const auto raw = static_cast<std::uint32_t>(item);
        // Laid out by the id its record carries and made again from it (2026-12-10, the start's every-skin test: Claire's
        // Grenade Launcher perk grants 0x0125, filed as a 0x010C record, and was refused here as an item with no record, so
        // her online start stopped). A launcher item that cannot be made back (other rounds loaded) is still refused.
        const auto id = RecordItemId(raw);
        const auto make = MakeItemId(id);
        const auto table = facts.record ? facts.record(make) : std::nullopt;
        if ((id != raw && make != raw) || !table) return fail("a starting item the game has no record for");
        if (table->weapon) {
            // A supply perk's gun: one fresh gun with a full magazine (the grant's count is the number of guns: one).
            const int magazine = WeaponFor(content, raw) ? table->magazine : 0;
            if (magazine < 1 || magazine > online_inventory::kMaxCount) return fail("a starting gun the mod does not know");
            additions.push_back({static_cast<std::uint16_t>(id), static_cast<std::uint16_t>(magazine), true});
            plan.lines.push_back(seatName + " starts with " + detail::Hex(raw) + " too (a fresh gun, " + std::to_string(magazine) + " rounds)");
        } else {
            additions.push_back({static_cast<std::uint16_t>(id), static_cast<std::uint16_t>(count)});
        }
        if (additions.size() > online_inventory::kCells) return fail("more starting items than cells");
        return true;
    };
    for (const auto& item : loadout->items) {
        if (item.game_item >= 0 && !add(item.game_item, item.count)) return refuse(addWhy, addItem);
    }
    if (grants) {
        if (!grants->revision) return refuse("its item grants have no revision");
        for (const auto& item : grants->items) {
            const bool startAt = item.source == rm::kStartAtSource;
            if (startAt && additions.size() >= online_inventory::kCells) {
                plan.lines.push_back(seatName + " has no room for START AT's " + detail::Hex(static_cast<unsigned>(item.game_item)) + " (its other items)");
                continue;
            }
            if (!add(item.game_item, item.count)) return refuse(addWhy, addItem);
            if (startAt) spare = additions.size() - 1;
        }
    }
    LayoutRules rules{&content, &facts, &cells, &maxima, held->item, ammo};
    const char* why = nullptr;
    std::uint16_t whyItem = 0;
    auto layout = online_inventory::MakeStartingLayout(current, additions, LayoutKeeps, LayoutCapacity, &rules, &why, &whyItem);
    if (!layout && spare) {
        // A full bag: START AT's launcher stays out (it comes with the next arena's restock when there is room), the rest as ever.
        plan.lines.push_back(seatName + " has no room for START AT's " + detail::Hex(additions[*spare].item) + " (" + (why ? why : "no layout") + ")");
        additions.erase(additions.begin() + static_cast<std::ptrdiff_t>(*spare));
        layout = online_inventory::MakeStartingLayout(current, additions, LayoutKeeps, LayoutCapacity, &rules, &why, &whyItem);
    }
    if (!layout) return refuse(why ? why : "no layout", whyItem);
    plan.grid = layout;
    return plan;
}

}  // namespace rmre5::start_items
