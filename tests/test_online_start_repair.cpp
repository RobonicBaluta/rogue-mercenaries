// The online start's repair (the Online: The Next Level workshop, N4 "repair", 2026-12-10): "The host's copy of each bag
// wins: a difference sets the guest's bag to the agreed one (or the agreed copy to what's really there), arena 1 starts, and
// a small line says what changed", and "a test that starts every character and skin offline through the same check, so a
// new kind of item can't stop a tester's start again". On 9 Dec any difference stopped arena 1 two seconds in, 5 of the
// testers' 8 runs: split ammo stacks (0202 at 150+90 and 60+150, 0201 at 50+50) and Krauser's longbow taking its 35 arrows
// during the check (lobby 243748783644814).
//
// Here both machines' starts run through the real planner (online_start_items.h), the real apply (online_inventory_apply.h),
// the real repair (online_start_repair.h) and two real startup bridges joined by the real codecs, on a fake inventory that
// makes, merges and clears records as the game does, its item table the game's as build/dump read it.
#include <catch_amalgamated.hpp>

#include <map>
#include <set>
#include <sstream>

#include "../adapters/re5/src/build_stacks.h"
#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_character_pick.h"
#include "../adapters/re5/src/online_check.h"
#include "../adapters/re5/src/online_inventory_apply.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_stage_startup.h"
#include "../adapters/re5/src/online_start_items.h"
#include "../adapters/re5/src/online_start_repair.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"
#include "online_startup_port.h"
#include "test_support.h"

using namespace rmre5;
using online_inventory::Cell;
using online_inventory::Inventory;
using online_inventory::kCells;
using online_start_repair::Kind;

namespace {

constexpr std::uint32_t kBudget = 40;  // the first arena's co-op budget (FirstCoopBudget, test_online_stage_startup.cpp)
constexpr std::uint64_t kEpoch = 55;

// The game's item records as the memory dump holds them (build/dump/re5dx9_mem.exe, the table at 0x010EACF0): dword 2 (+8,
// a gun's magazine or an item's pickup amount), +0xC (a new slot's size for ammo and recovery items), +0x20 (the mod's own
// stack size) and +0x30 (kind 3: a weapon), for every item the configs name and the native grids hold, the skins' charms
// (0x0419 and 0x0422..0x0424, named as "0x...." strings in characters.json) among them.
struct TableItem { std::uint16_t id; int plus8, plusC, plus20, kind; };
constexpr TableItem kTable[] = {
    {0x0100, 0, 0, -1, 0},    {0x0101, 1, 0, -1, 0},    {0x0102, 10, 0, -1, 3},   {0x0103, 50, 0, -1, 3},
    {0x0104, 5, 0, -1, 3},    {0x0105, 6, 0, -1, 3},    {0x0106, 1, 1, 5, 2},     {0x0107, 1, 1, 5, 2},
    {0x0108, 1, 1, 5, 2},     {0x0109, 40, 0, -1, 3},   {0x010A, 1, 1, 5, 2},     {0x010B, 6, 0, -1, 3},
    {0x010C, 12, 0, -1, 3},   {0x010D, 1, 0, -1, 3},    {0x010F, 1, 0, -1, 3},    {0x0110, 9, 0, -1, 3},
    {0x0111, 8, 0, -1, 3},    {0x0113, 45, 0, -1, 3},   {0x0115, 1, 0, -1, 3},    {0x0116, 4, 0, -1, 3},
    {0x0117, 5, 0, -1, 3},    {0x0119, 4, 0, -1, 3},    {0x011A, 5, 0, -1, 3},    {0x011B, 5, 0, -1, 3},
    {0x011C, 5, 0, -1, 3},    {0x011D, 30, 0, -1, 3},   {0x011E, 10, 0, -1, 3},   {0x011F, 30, 0, -1, 3},
    {0x0120, 7, 0, -1, 3},    {0x0121, 100, 0, -1, 0},  {0x0122, 1, 0, -1, 3},    {0x0123, 1, 0, -1, 0},
    {0x0125, 12, 0, -1, 3},   {0x0129, 30, 0, -1, 3},   {0x0136, 1, 1, 1, 2},     {0x013C, 1, 1, 1, 2},
    {0x013D, 1, 1, 1, 2},     {0x013E, 1, 1, 1, 2},     {0x0201, 10, 50, 30, 2},  {0x0202, 30, 150, 100, 2},
    {0x0203, 5, 30, 10, 2},   {0x0204, 5, 30, 10, 2},   {0x0206, 12, 12, 6, 2},   {0x0207, 12, 12, 6, 2},
    {0x0208, 12, 12, 6, 2},   {0x0209, 6, 12, 6, 2},    {0x020E, 12, 12, 6, 2},   {0x020F, 12, 12, 6, 2},
    {0x0210, 12, 12, 6, 2},   {0x0301, 1, 1, 1, 2},     {0x0302, 1, 1, 1, 2},     {0x0304, 1, 1, 1, 2},
    {0x0305, 1, 1, 1, 2},     {0x0306, 1, 1, 1, 2},     {0x0307, 1, 1, 1, 2},     {0x0309, 1, 1, 1, 2},
    {0x0419, 1500, 1500, -1, 0},  {0x0422, 1500, 1500, -1, 0},  {0x0423, 1500, 1500, -1, 0},  {0x0424, 1500, 1500, -1, 0},
};
const TableItem* FindTable(std::uint32_t make) {
    for (const auto& item : kTable)
        if (item.id == make) return &item;
    return nullptr;
}
// mod.cpp's IsWeaponRecord: kind 3, or a category-1 item with no stack size and a magazine; never the knife or the hands.
bool TableWeapon(const TableItem& t) {
    if (t.id == start_items::kUnarmed || t.id == start_items::kKnife) return false;
    return t.kind == 3 || ((t.id >> 8) == 1 && t.plus20 == -1 && t.plus8 > 1);
}

// One machine's game: its item table (a new slot's size may differ from the dump's, as another machine's table could) and its
// player's records, the nine cells and the hidden ones (the knife's and the hands' cells, 9 and 10 here).
struct FakeRecord {
    bool valid = false;
    int cell = -1;
    std::uint16_t item = 0;
    int count = 0;
    int max = 0;
    std::uint32_t levels0 = 0, levels1 = 0;
    bool equipped = false;
};
struct FakeView {
    Inventory cells{};
    std::array<std::uintptr_t, kCells> records{};
    std::array<int, kCells> maxima{};
    std::array<std::uintptr_t, 24> allRecords{};
    std::array<std::uint32_t, 24> allIds{};
};
struct FakeGame {
    std::array<FakeRecord, 24> records{};
    std::map<std::uint32_t, int> slotOverride;  // a new slot's size where this game's table differs from the dump's
    bool clear = true;
    int creates = 0;

    start_items::Facts Facts() const {
        start_items::Facts facts;
        facts.record = [](std::uint32_t make) -> std::optional<start_items::Record> {
            const auto* t = FindTable(make);
            if (!t) return std::nullopt;
            return start_items::Record{TableWeapon(*t), t->plus8};
        };
        facts.newSlot = [this](std::uint32_t make) { return NewSlot(make); };
        facts.modelLoaded = [](std::uint32_t) { return true; };
        return facts;
    }
    int NewSlot(std::uint32_t make) const {
        const auto* t = FindTable(make);
        if (!t || TableWeapon(*t)) return 0;
        if (const auto it = slotOverride.find(make); it != slotOverride.end()) return it->second;
        return buildstacks::NewSlotSize(make, t->plusC, t->plus20);
    }
    static std::uintptr_t Address(std::size_t i) { return 0x1000 + i * 0x48; }
    FakeRecord* At(std::uintptr_t address) {
        if (address < 0x1000 || (address - 0x1000) % 0x48) return nullptr;
        const auto i = (address - 0x1000) / 0x48;
        return i < records.size() && records[i].valid ? &records[i] : nullptr;
    }
    // A record as the game made it: a gun's size its magazine, any other item's a new slot's size.
    void Put(int cell, Cell c, int max = 0) {
        for (auto& r : records) {
            if (r.valid) continue;
            const auto* t = FindTable(start_items::MakeItemId(c.item));
            r = {true, cell, c.item, c.count, max ? max : (t && TableWeapon(*t) ? t->plus8 : NewSlot(c.item)), c.levels0, c.levels1, c.equipped};
            return;
        }
    }
    bool Read(FakeView& out) const {
        FakeView next;
        for (std::size_t i = 0; i < records.size(); ++i) {
            const auto& r = records[i];
            if (!r.valid) continue;
            const auto id = start_items::RecordItemId(r.item);
            next.allRecords[i] = Address(i);
            next.allIds[i] = id;
            if (r.cell < 0 || r.cell >= static_cast<int>(kCells)) continue;
            const auto cell = static_cast<std::size_t>(r.cell);
            if (next.records[cell]) return false;
            next.cells[cell] = {static_cast<std::uint16_t>(id), static_cast<std::uint16_t>(r.count), r.levels0, r.levels1, r.equipped};
            next.records[cell] = Address(i);
            next.maxima[cell] = r.max;
        }
        if (!online_inventory::ValidateInventoryShape(next.cells)) return false;
        out = next;
        return true;
    }
    Inventory Cells() const {
        FakeView view;
        REQUIRE(Read(view));
        return view.cells;
    }
    // The game's create: onto a record of the item with room (hidden ones too), else a new record of a new slot's size.
    std::uintptr_t Create(std::uint32_t make, int count) {
        ++creates;
        const auto* t = FindTable(make);
        if (!t) return 0;
        const bool weapon = TableWeapon(*t);
        for (std::size_t i = 0; i < records.size() && !weapon; ++i) {
            auto& r = records[i];
            if (r.valid && start_items::RecordItemId(r.item) == start_items::RecordItemId(make) && r.count < r.max) {
                r.count = std::min(r.max, r.count + count);
                return Address(i);
            }
        }
        for (std::size_t i = 0; i < records.size(); ++i) {
            if (records[i].valid) continue;
            records[i] = {true, -1, static_cast<std::uint16_t>(start_items::RecordItemId(make)), count, weapon ? t->plus8 : NewSlot(make)};
            return Address(i);
        }
        return 0;
    }
    std::vector<std::uint16_t> Hidden(const FakeView& view) const {
        std::vector<std::uint16_t> items;
        for (std::size_t i = 0; i < view.allRecords.size(); ++i) {
            const auto record = view.allRecords[i];
            if (!record || std::find(view.records.begin(), view.records.end(), record) != view.records.end()) continue;
            items.push_back(static_cast<std::uint16_t>(view.allIds[i]));
        }
        return items;
    }
};

// The apply's port to the fake game (online_inventory_game.inc's OnlineInventoryGamePort is the game's).
struct FakePort {
    using View = FakeView;
    FakeGame* game = nullptr;
    const rm::Content* content = nullptr;
    const start_items::Facts* facts = nullptr;
    bool Valid() const { return true; }
    bool Recent() const { return true; }
    bool Read(View& view) const { return game->Read(view); }
    bool CachesDisjoint() const { return true; }
    std::uint32_t Canonical(std::uint32_t item) const { return start_items::RecordItemId(item); }
    std::optional<online_inventory::ItemRule> Rule(const View& view, std::uint16_t id) const {
        return start_items::Rule(*content, *facts, view.cells, view.maxima, id);
    }
    std::vector<std::uint16_t> Hidden(const View& view) const { return game->Hidden(view); }
    bool ClearAvailable() const { return game->clear; }
    bool Owns(std::uintptr_t record) const { return game->At(record) != nullptr; }
    bool ForgetBackGun(std::uintptr_t) const { return true; }
    bool Clear(std::uintptr_t record) const {
        auto* r = game->At(record);
        if (!r || !game->clear) return false;
        *r = {};
        return true;
    }
    bool CreateCount(std::uint16_t item, int& count) const {
        const auto* t = FindTable(start_items::MakeItemId(item));
        if (!t || !TableWeapon(*t)) return true;
        count = t->plus8;
        return count > 0;
    }
    std::uintptr_t Create(std::uint16_t item, int count) const { return game->Create(start_items::MakeItemId(item), count); }
    std::uint32_t RecordItem(std::uintptr_t record) const {
        const auto* r = game->At(record);
        return r ? start_items::RecordItemId(r->item) : 0;
    }
    std::int32_t RecordEquipped(std::uintptr_t record) const {
        const auto* r = game->At(record);
        return r && r->equipped ? 1 : 0;
    }
    int RecordMax(std::uintptr_t record) const {
        const auto* r = game->At(record);
        return r ? r->max : -1;
    }
    bool SetCell(std::uintptr_t record, int cell) const {
        auto* r = game->At(record);
        return r && (r->cell = cell, true);
    }
    bool SetCount(std::uintptr_t record, int count) const {
        auto* r = game->At(record);
        return r && (r->count = count, true);
    }
    void MergeRisk(const online_inventory::CreateMergeRisk&, const online_inventory::InventoryPlan&) const {}
    void CreateBlocked(const online_inventory::Operation&, std::size_t, std::uintptr_t,
                       const std::optional<online_inventory::CreateMergeRisk>&, const online_inventory::InventoryPlan&) const {}
    void MergedOntoHeld(const online_inventory::Operation&, std::uintptr_t) const {}
    void CapacityShort(const online_inventory::Operation&, std::uintptr_t, int) const {}
};

// One machine: its game, its rules, its journal, and the start's callbacks bound to them as the adapter binds the game's.
struct Machine {
    const rm::Content* content = nullptr;
    FakeGame game;
    start_items::Facts facts;
    online_inventory::Journal journal;
    std::vector<std::string> applyReasons;

    std::optional<Inventory> ReadOwn() const {
        FakeView view;
        if (!game.Read(view)) return std::nullopt;
        return view.cells;
    }
    online_startup::Apply ApplyOwn(const Inventory& target, std::uint64_t epoch, std::uint32_t revision) {
        FakePort port{&game, content, &facts};
        const auto result = online_inventory::ApplyInventory(port, target, epoch, revision, true, journal);
        applyReasons.push_back(std::to_string(revision) + ": " + result.reason);
        switch (result.status) {
            case online_inventory::ApplyStatus::Applied: return online_startup::Apply::Applied;
            case online_inventory::ApplyStatus::AlreadyApplied: return online_startup::Apply::AlreadyApplied;
            case online_inventory::ApplyStatus::PartialOrInterrupted: return online_startup::Apply::Partial;
            default: return online_startup::Apply::Refused;
        }
    }
    std::optional<Inventory> Settle(const Inventory& held, const Inventory& wanted) {
        FakeView view;
        if (!game.Read(view) || view.cells != held) return std::nullopt;
        struct Ctx { const Machine* self; const FakeView* view; } ctx{this, &view};
        const auto lookup = [](void* opaque, std::uint16_t id) {
            const auto* c = static_cast<const Ctx*>(opaque);
            return start_items::Rule(*c->self->content, c->self->facts, c->view->cells, c->view->maxima, id);
        };
        return online_start_repair::SettleBag(view.cells, wanted, lookup, &ctx, view.maxima, game.Hidden(view), game.clear);
    }
};

// The host's preliminary view of the guest's grid (ProvisionalOnlineGuestView): each cell's size by the host's own table.
FakeView ProvisionalView(const Inventory& grid, const FakeGame& hostGame) {
    FakeView view;
    view.cells = grid;
    for (std::size_t i = 0; i < kCells; ++i) {
        if (!grid[i].item) continue;
        const auto make = start_items::MakeItemId(grid[i].item);
        const auto* t = FindTable(make);
        const int limit = t && TableWeapon(*t) ? t->plus8 : hostGame.NewSlot(make);
        view.maxima[i] = std::max<int>(grid[i].count, std::max(0, limit));
    }
    return view;
}

online_selection::Selection Sel(const std::string& character, const std::string& skin, const std::string& supply = {}) {
    online_selection::Selection s;
    s.character = character;
    s.skin = skin;
    s.equipped[1] = supply;  // style, supply, support
    s.catalogDigest[0] = 1;
    s.capabilities = online_selection::kKnownCapabilityBits;
    s.perkCount = 1;
    s.unlockedPerks[0] = 1;
    return s;
}
rm::OnlineSeatContext SeatContext(const rm::Content& content, const online_selection::Selection& s) {
    rm::OnlineSeatContext context;
    ClaimCharacter(content, s.character, s.skin, context);
    for (std::size_t i = 0; i < s.equipped.size(); ++i) {
        if (s.equipped[i].empty()) continue;
        context.unlocked_perks.insert(s.equipped[i]);
        context.equipped[i] = s.equipped[i];
    }
    return context;
}

// What a seat's outfit and perks say of its starting hands, as the adapter's OnlineStartHandsOf makes it: from a run of its own.
start_items::StartHands HandsOf(const std::shared_ptr<const rm::Content>& content, const online_selection::Selection& s) {
    start_items::StartHands hands;
    const auto run = [content, s] {
        rm::RunControllerOptions options;
        options.capabilities = rm::Capabilities::All();
        auto made = std::make_unique<rm::RunController>(content, rm::Profile{}, options);
        if (!made->SetOnlineSeatContext(0, SeatContext(*content, s)).ok() || !made->StartRun(s.character, 1, s.skin).ok()) made.reset();
        return made;
    };
    const auto sandbox = run();
    REQUIRE(sandbox);
    const rm::SkinBuild& build = sandbox->state().character.build;
    hands.runGun = sandbox->state().loadout.weapon_id;
    hands.pistolInHand = build.pistol_in_hand;
    hands.onlyBuild = build.only_build_weapons;
    hands.buildGuns = build.more_starting_weapons;
    if (!build.starting_weapon.empty()) hands.buildGuns.insert(hands.buildGuns.begin(), build.starting_weapon);
    hands.replacedBy = [run](const std::string& gun) {
        const auto probe = run();
        return probe && probe->SwapStartingWeapon(gun).ok() ? probe->StartingGunReplacedBy() : std::string();
    };
    return hands;
}

// The adapter's OnlineStartingWeapon on the fake game: the planned gun made where the grid has none, then in the hands.
void TakeStartingHands(FakeGame& game, const rm::Content& content, const start_items::StartHands& hands) {
    const auto cells = game.Cells();
    const bool room = std::any_of(cells.begin(), cells.end(), [](const Cell& c) { return c.item == 0; });
    const auto plan = start_items::PlanStartingHands(content, hands, cells, [room](std::uint32_t) { return room; });
    if (plan.Keep()) return;
    int cell = plan.cell;
    if (plan.make) {
        for (int i = 0; i < static_cast<int>(kCells) && cell < 0; ++i)
            if (!cells[static_cast<std::size_t>(i)].item) cell = i;
        const auto* t = FindTable(start_items::MakeItemId(plan.make));
        REQUIRE(t);
        auto* made = game.At(game.Create(start_items::MakeItemId(plan.make), t->plus8));
        REQUIRE(made);
        made->cell = cell;
    }
    for (auto& r : game.records)
        if (r.valid) r.equipped = r.cell == cell;
}

// Solo's starting bag (mod.cpp StripToPistol, the grants, DriveOnlyBuildWeapons), item by item, from the same Mercenaries
// grid: the guns, each ammo's count and the rest, without the knife and the hands.
std::map<std::uint16_t, int> SoloBag(const std::shared_ptr<const rm::Content>& content, const online_selection::Selection& s,
                                     const Inventory& native) {
    rm::RunControllerOptions options;
    options.capabilities = rm::Capabilities::All();
    rm::RunController run(content, rm::Profile{}, options);
    REQUIRE(run.SetOnlineSeatContext(0, SeatContext(*content, s)).ok());
    REQUIRE(run.StartRun(s.character, 1, s.skin).ok());
    const rm::SkinBuild build = run.state().character.build;
    const auto recordOf = [&](const std::string& id) {
        const auto* w = content->FindWeapon(id);
        return w && w->game_item >= 0 ? start_items::RecordItemId(static_cast<std::uint32_t>(w->game_item)) : 0u;
    };
    const auto isHandgun = [&](std::uint32_t id) {
        const auto* w = start_items::WeaponFor(*content, id);
        return w && w->category == rm::WeaponCategory::Handgun;
    };
    std::vector<std::string> buildGuns = build.more_starting_weapons;
    if (!build.starting_weapon.empty()) buildGuns.insert(buildGuns.begin(), build.starting_weapon);
    std::uint32_t held = 0, pistol = recordOf(run.state().loadout.weapon_id);
    for (const auto& c : native)
        if (c.equipped) held = c.item;
    const auto isBuild = [&](std::uint32_t id) {
        const auto* w = start_items::WeaponFor(*content, id);
        return w && std::find(buildGuns.begin(), buildGuns.end(), w->id) != buildGuns.end();
    };
    if (RunGunTakesTheHands(held, pistol, isHandgun(held), isBuild(held), build.pistol_in_hand, !build.starting_weapon.empty(), build.only_build_weapons)) {
        // The run's gun where the costume has it, or made when it is a handgun; else a handgun of the costume's; else the gun
        // in hand stays (Josh's SIG 556 in a costume that is not his).
        const auto has = [&](const auto& test) {
            const auto it = std::find_if(native.begin(), native.end(), [&](const Cell& c) { return c.item && test(c.item); });
            return it == native.end() ? 0u : static_cast<std::uint32_t>(it->item);
        };
        const auto own = has([&](std::uint32_t id) { return id == pistol; });
        const auto costume = has(isHandgun);
        if (own || isHandgun(pistol)) held = pistol;
        else if (costume) held = costume;
    }
    const auto* start = start_items::WeaponFor(*content, held);
    REQUIRE(start);
    REQUIRE(run.SwapStartingWeapon(start->id).ok());
    const std::uint32_t replaced = recordOf(run.StartingGunReplacedBy());
    std::vector<std::uint32_t> buildItems;
    for (const auto& [item, count] : build.starting_items) buildItems.push_back(static_cast<std::uint32_t>(item));
    const auto ammo = start_items::AmmoFor(start->category);
    std::map<std::uint16_t, int> bag;
    bag[static_cast<std::uint16_t>(held)] = 1;
    if (StartKeepsCostumeRounds(ammo, build.only_build_weapons, buildItems))
        for (const auto& c : native)
            if (c.item == ammo && ammo) bag[c.item] += c.count;
    for (const auto& item : run.state().loadout.items)
        if (item.game_item >= 0) bag[static_cast<std::uint16_t>(start_items::RecordItemId(static_cast<std::uint32_t>(item.game_item)))] += item.count;
    bool granted = false;  // the gun in hand is a perk's too (Close Support's VZ61 in a costume that holds one): it stays
    for (const auto& grant : run.ConsumeItemGrants()) {
        const auto record = start_items::RecordItemId(static_cast<std::uint32_t>(grant.game_item));
        granted = granted || record == held;
        if (start_items::WeaponFor(*content, record)) bag[static_cast<std::uint16_t>(record)] = 1;
        else bag[static_cast<std::uint16_t>(record)] += static_cast<int>(grant.count);
    }
    if (replaced && !build.only_build_weapons) bag.erase(static_cast<std::uint16_t>(held));  // SettleStartingGunSwaps
    if (build.only_build_weapons && !buildGuns.empty() && !isBuild(held) && !granted) bag.erase(static_cast<std::uint16_t>(held));
    return bag;
}
std::map<std::uint16_t, int> BagOf(const rm::Content& content, const Inventory& cells) {
    std::map<std::uint16_t, int> bag;
    for (const auto& c : cells) {
        if (!c.item || start_items::IsKnife(c.item) || c.item == start_items::kUnarmed) continue;
        if (start_items::WeaponFor(content, c.item)) bag[c.item] += 1;
        else bag[c.item] += c.count;
    }
    return bag;
}
std::string BagText(const std::map<std::uint16_t, int>& bag) {
    std::ostringstream text;
    for (const auto& [item, count] : bag) text << " " << std::hex << item << std::dec << "x" << count;
    return text.str();
}

// A borrowed costume's loadout: its long gun in hand (the M3 and shells, or the VZ61 and its rounds), an M92F and its rounds
// beside it where `pistol`, grenades and a herb the start clears.
void CostumeGrid(FakeGame& game, bool shotgun, bool pistol) {
    game.Put(0, shotgun ? Cell{0x0105, 6, 0, 0, true} : Cell{0x0103, 50, 0, 0, true});
    game.Put(1, shotgun ? Cell{0x0203, 20} : Cell{0x0202, 100});
    if (pistol) {
        game.Put(2, {0x0102, 10});
        game.Put(3, {0x0201, 30});
    }
    game.Put(4, {0x0106, 3});
    game.Put(5, {0x0301, 1});
    game.Put(9, {start_items::kKnife, 1});
    game.Put(10, {start_items::kUnarmed, 0});
}

// A native Mercenaries grid as the online start finds it: the run's starting gun in hand with its magazine, its ammo at a
// new slot's size, a hand grenade and a herb the start clears, and the knife and the hands in their own cells.
void NativeGrid(FakeGame& game, const rm::Content& content, const std::string& weaponId) {
    const auto* weapon = content.FindWeapon(weaponId);
    REQUIRE(weapon);
    const auto record = start_items::RecordItemId(static_cast<std::uint32_t>(weapon->game_item));
    const auto* t = FindTable(start_items::MakeItemId(record));
    REQUIRE(t);
    game.Put(0, {static_cast<std::uint16_t>(record), static_cast<std::uint16_t>(t->plus8), 0, 0, true});
    if (const auto ammo = start_items::AmmoFor(weapon->category))
        game.Put(1, {static_cast<std::uint16_t>(ammo), static_cast<std::uint16_t>(game.NewSlot(ammo))});
    game.Put(2, {0x0106, 3});
    game.Put(3, {0x0301, 1});
    game.Put(9, {start_items::kKnife, 1});
    game.Put(10, {start_items::kUnarmed, 0});
}

std::string ItemName(const rm::Content& content, std::uint16_t id) {
    if (const auto* w = start_items::WeaponFor(content, id)) return w->name;
    for (const auto& e : content.loadouts().equipment)
        if (e.game_item == static_cast<std::int64_t>(id)) return e.name;
    char text[8];
    std::snprintf(text, sizeof(text), "%04X", static_cast<unsigned>(id));
    return text;
}

// The whole start of arena 1 on two machines, as the adapter runs it, with a hook between ticks (a game writing the grid).
struct TwoMachines {
    const rm::Content* content;
    std::shared_ptr<const rm::Content> shared;
    Machine host, guest;
    online_selection::Selection hostSel, guestSel;
    test::PairedStartupPort hostWire{true, kBudget}, guestWire{false, kBudget};
    std::optional<online_startup::Bridge<test::PairedStartupPort>> hostBridge, guestBridge;
    start_items::SeatPlan plans[2];
    std::vector<online_start_repair::Repair> hostRepairs, guestRepairs;
    std::function<void(TwoMachines&)> betweenTicks;

    TwoMachines(std::shared_ptr<const rm::Content> c, online_selection::Selection h, online_selection::Selection g)
        : content(c.get()), shared(std::move(c)), hostSel(std::move(h)), guestSel(std::move(g)) {
        host.content = guest.content = content;
        hostWire.peer = &guestWire;
        guestWire.peer = &hostWire;
    }
    // The run's starting guns, from a session made as the host's bridge makes it (same seed, map and players).
    std::optional<std::array<std::string, 2>> StartingGuns(std::string& why) const {
        online_run::HostSession probe(shared, {}, rm::Capabilities::All());
        if (!probe.SetSeatContext(0, SeatContext(*content, hostSel)).ok() || !probe.SetSeatContext(1, SeatContext(*content, guestSel)).ok() ||
            !probe.AllowOnlyClasses({"uEm10"}).ok()) { why = "seat context"; return std::nullopt; }
        const auto started = probe.Start({hostSel.character, hostSel.skin}, {guestSel.character, guestSel.skin}, kEpoch, 0, 0.0);
        if (!started.ok()) { why = started.message; return std::nullopt; }
        const auto a = probe.LoadoutForSeat(0), b = probe.LoadoutForSeat(1);
        if (!a || !b) { why = "no loadout"; return std::nullopt; }
        return std::array<std::string, 2>{a->weapon_id, b->weapon_id};
    }
    online_startup::Callbacks MakeCallbacks(Machine& own, bool isHost) {
        online_startup::Callbacks c;
        c.validateSelection = [](const auto&, bool, const auto&) { return true; };
        c.makeSandboxProfile = [this](const auto& h, const auto& g, const auto&) -> std::optional<online_startup::SandboxSetup> {
            online_startup::SandboxSetup setup;
            setup.host = SeatContext(*content, h);
            setup.guest = SeatContext(*content, g);
            return setup;
        };
        c.readOwnGrid = [&own] { return own.ReadOwn(); };
        c.applyOwn = [&own](const Inventory& target, std::uint64_t epoch, std::uint32_t revision) { return own.ApplyOwn(target, epoch, revision); };
        c.settleOwn = [&own](const Inventory& held, const Inventory& wanted) { return own.Settle(held, wanted); };
        if (isHost) {
            // The adapter's makeTargets (online_startup_grid_callbacks.inc): each seat planned, its own grid where it cannot be.
            c.makeTargets = [this](online_run::HostSession& session, const Inventory&, const Inventory& guestGrid,
                                   const std::optional<online_run::GrantBatch>& hostGrants,
                                   const std::optional<online_run::GrantBatch>& guestGrants) -> std::optional<online_startup::Targets> {
                FakeView local;
                if (!host.game.Read(local)) return std::nullopt;
                const auto provisional = ProvisionalView(guestGrid, host.game);
                const auto held = [this](std::uint16_t item) {
                    return std::any_of(host.game.records.begin(), host.game.records.end(),
                                       [item](const FakeRecord& r) { return r.valid && start_items::RecordItemId(r.item) == item; });
                };
                plans[0] = start_items::PlanStartingSeat(*content, host.facts, session, 0, local.cells, hostGrants, local.cells, local.maxima, held);
                plans[1] = start_items::PlanStartingSeat(*content, host.facts, session, 1, guestGrid, guestGrants, provisional.cells, provisional.maxima);
                return online_startup::Targets{plans[0].grid.value_or(local.cells), plans[1].grid.value_or(guestGrid)};
            };
        }
        return c;
    }
    // Arena 1's start until the host is prepared and the guest has seen Active, or either stops.
    bool Run() {
        host.facts = host.game.Facts();
        guest.facts = guest.game.Facts();
        hostBridge.emplace(hostWire, MakeCallbacks(host, true));
        guestBridge.emplace(guestWire, MakeCallbacks(guest, false));
        if (!hostBridge->Begin(shared, rm::Capabilities::All(), hostSel, kEpoch, kBudget, 0, 0, false) ||
            !guestBridge->Begin(shared, rm::Capabilities::All(), guestSel, kEpoch, kBudget, 0, 0, false)) return false;
        double now = 0;
        for (int step = 0; step < 300 && hostBridge->phase() != online_startup::Phase::HostPrepared; ++step) {
            now = step * 0.1;
            hostBridge->Tick(now);
            guestBridge->Tick(now);
            Collect();
            if (hostBridge->phase() == online_startup::Phase::Aborted || guestBridge->phase() == online_startup::Phase::Aborted) return false;
            if (betweenTicks) betweenTicks(*this);
        }
        if (hostBridge->phase() != online_startup::Phase::HostPrepared) return false;
        // The host's last check before Active, then the guest's as it sees Active.
        const bool hostKept = hostBridge->VerifyPreparedInventory();
        hostWire.arena.snapshot.phase = guestWire.arena.snapshot.phase = netprobe::ArenaPhase::Active;
        const auto guestCells = guest.ReadOwn();
        const bool guestKept = guestCells && guestBridge->KeepGuestBagAtActivation(*guestCells);
        hostBridge->Tick(now + 0.1);
        Collect();
        return hostKept && guestKept && hostBridge->CanSpawn() && guestBridge->phase() == online_startup::Phase::GuestWaiting;
    }
    void Collect() {
        for (auto& r : hostBridge->TakeRepairs()) hostRepairs.push_back(std::move(r));
        for (auto& r : guestBridge->TakeRepairs()) guestRepairs.push_back(std::move(r));
    }
    std::string Why() const {
        std::ostringstream text;
        text << "host phase " << static_cast<int>(hostBridge ? hostBridge->phase() : online_startup::Phase::Idle) << " ("
             << (hostBridge ? hostBridge->error() : "") << "), guest phase "
             << static_cast<int>(guestBridge ? guestBridge->phase() : online_startup::Phase::Idle) << " ("
             << (guestBridge ? guestBridge->error() : "") << "); plans: [" << plans[0].log << "] [" << plans[1].log << "]; host applies:";
        for (const auto& r : host.applyReasons) text << " {" << r << "}";
        text << "; guest applies:";
        for (const auto& r : guest.applyReasons) text << " {" << r << "}";
        for (const auto& r : hostRepairs) text << "; host " << online_start_repair::LogText(r);
        for (const auto& r : guestRepairs) text << "; guest " << online_start_repair::LogText(r);
        return text.str();
    }
};

// Every repair of a player's own bag comes with a line naming what changed; the partner's are the log's.
void CheckNamed(const rm::Content& content, const std::vector<online_start_repair::Repair>& repairs, bool host) {
    for (const auto& repair : repairs) {
        INFO(online_start_repair::LogText(repair));
        CHECK_FALSE(repair.changes.empty());
        const auto line = online_start_repair::PlayerLine(repair, host, [&](std::uint16_t id) { return ItemName(content, id); });
        CHECK(line.empty() == online_start_repair::Partner(repair.kind));
    }
}

std::vector<std::string> SupplyPerksFor(const rm::Content& content, const std::string& character) {
    std::vector<std::string> perks{""};
    for (const auto& perk : content.perks()) {
        if (perk.category != rm::PerkCategory::Supply || !perk.enabled || perk.run_only) continue;
        if (!perk.characters.empty() && std::find(perk.characters.begin(), perk.characters.end(), character) == perk.characters.end()) continue;
        perks.push_back(perk.id);
    }
    return perks;
}

}  // namespace

// Night and fog (rm/map_looks.h): the Preparing heartbeats name the arena's look from the moment its run is made, so both PCs
// dress the stage behind their loading cards.
TEST_CASE("the host knows the arena's look while it is still being prepared", "[online][map_looks]") {
    auto sources = rm::ReadContentSources(rm::test::ConfigDir());
    auto economy = nlohmann::json::parse(sources.economy);
    economy["map_looks"]["chance"] = 1.0;  // the first arena's map (0) takes both
    sources.economy = economy.dump();
    const auto content = rm::test::Load(sources);
    TwoMachines start(content, Sel("chris", "chris_bsaa"), Sel("sheva", "sheva_bsaa"));
    std::string why;
    const auto guns = start.StartingGuns(why);
    INFO("the run: " << why);
    REQUIRE(guns);
    NativeGrid(start.host.game, *content, (*guns)[0]);
    NativeGrid(start.guest.game, *content, (*guns)[1]);
    int early = 0;
    start.betweenTicks = [&](TwoMachines& m) {
        if (m.hostBridge->Session() == nullptr && m.hostBridge->PreparedLook() != 0) ++early;
        CHECK(m.guestBridge->PreparedLook() == 0);  // the guest's comes with the heartbeat
    };
    const bool started = start.Run();
    INFO(start.Why());
    REQUIRE(started);
    CHECK(early > 0);
    REQUIRE(start.hostBridge->Session() != nullptr);
    CHECK(start.hostBridge->Session()->ArenaLook() != 0);
    CHECK(start.hostBridge->PreparedLook() == start.hostBridge->Session()->ArenaLook());
}

TEST_CASE("every character, skin and supply perk starts online through the same plan, apply and check", "[online][online_start_repair]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    int starts = 0, repaired = 0;
    std::set<std::string> skins, fallbacks, mended;
    for (const auto& character : content.characters()) {
        // The Tester (tester_only) is never online: an online session's runs never take SetTesterCharacters.
        if (character.tester_only || !character.enabled) continue;
        const auto partner = character.id == "chris" ? Sel("sheva", "sheva_bsaa") : Sel("chris", "chris_bsaa");
        for (const auto& skin : character.skins) {
            skins.insert(skin.id);
            for (const auto& supply : SupplyPerksFor(content, character.id)) {
                for (const int seat : {0, 1}) {
                    const auto own = Sel(character.id, skin.id, supply);
                    TwoMachines start(loaded.content, seat == 0 ? own : partner, seat == 0 ? partner : own);
                    INFO(character.id << "/" << skin.id << " with " << (supply.empty() ? "no supply perk" : supply) << " in seat " << seat);
                    std::string why;
                    const auto guns = start.StartingGuns(why);
                    INFO("the run: " << why);
                    REQUIRE(guns);
                    NativeGrid(start.host.game, content, (*guns)[0]);
                    NativeGrid(start.guest.game, content, (*guns)[1]);
                    TakeStartingHands(start.host.game, content, HandsOf(loaded.content, start.hostSel));
                    TakeStartingHands(start.guest.game, content, HandsOf(loaded.content, start.guestSel));
                    const bool started = start.Run();
                    INFO(start.Why());
                    REQUIRE(started);
                    // A seat that cannot be laid out starts with its own Mercenaries grid, and says why; only the known ones.
                    const auto& plan = start.plans[seat];
                    if (!plan.grid) {
                        CHECK_FALSE(plan.why.empty());
                        fallbacks.insert(skin.id + " + " + supply + ": " + plan.why);
                    }
                    CHECK(start.plans[1 - seat].grid.has_value());  // the partner's Chris or Sheva BSAA
                    // The guest's bag is its agreed copy (the host's was checked before Active, in Run).
                    CHECK(start.guestBridge->MatchesGuestInventoryAtActivation(start.guest.game.Cells()));
                    CheckNamed(content, start.hostRepairs, true);
                    CheckNamed(content, start.guestRepairs, false);
                    ++starts;
                    if (!start.hostRepairs.empty() || !start.guestRepairs.empty()) {
                        ++repaired;
                        mended.insert(skin.id + " + " + supply + " in seat " + std::to_string(seat) + ": " + start.Why());
                    }
                }
            }
        }
    }
    INFO(repaired << " of " << starts << " starts were repaired");
    CHECK(skins.size() >= 48);
    CHECK(starts >= 2 * 48);
    // Until 2026-12-20 a supply perk's gun of the starting gun's kind (Leon's Matilda) needed the gun in hand swapped and its
    // seat started with its own Mercenaries grid: now the hands hold it before the start is planned (PlanStartingHands).
    INFO("fallbacks: " << [&] { std::string all; for (const auto& f : fallbacks) all += f + "; "; return all; }());
    CHECK(fallbacks.empty());
    // With both machines' item tables the game's own, every start is the planned one: nothing to repair.
    INFO("repaired: " << [&] { std::string all; for (const auto& m : mended) all += m + "; "; return all; }());
    CHECK(repaired == 0);
}

// 2026-12-09, three of the five stops: a split ammo stack the apply refused ("A hidden or retained item would merge with the
// new item."). The logged starts, as the planner laid them out: each applies as it is now.
TEST_CASE("the 9 Dec split stacks apply as the host planned them", "[online][online_start_repair]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto apply = [&](FakeGame& game, const Inventory& target) {
        Machine machine;
        machine.content = loaded.content.get();
        machine.game = game;
        machine.facts = machine.game.Facts();
        const auto result = machine.ApplyOwn(target, kEpoch, 1);
        INFO(machine.applyReasons.back());
        CHECK(result == online_startup::Apply::Applied);
        CHECK(machine.game.Cells() == target);
        game = machine.game;
    };
    SECTION("0202 at 150 + 90 (VCCD/NYD4/W3SM/YAK6 seat 0: C0:0202x150 C1:0113x45 C2:0202x90 C3:0109x65 C4:010Dx1)") {
        FakeGame game;
        game.Put(0, {0x0202, 100});              // the native stack, a slot of 150
        game.Put(1, {0x0113, 45, 0, 0, true});   // the MP5 in hand
        game.Put(2, {0x0106, 3});
        game.Put(3, {0x0109, 65}, 65);           // a native SIG 556, its magazine raised
        game.Put(9, {start_items::kKnife, 1});
        Inventory target{};
        target[0] = {0x0202, 150};
        target[1] = {0x0113, 45, 0, 0, true};
        target[2] = {0x0202, 90};
        target[3] = {0x0109, 65};
        target[4] = {0x010D, 1};
        apply(game, target);
    }
    SECTION("0202 at 60 + 150 (Sheva BSAA with Close Support, seat 1: C0:0202x60 C2:0202x150 C5:0103x260)") {
        FakeGame game;
        game.Put(0, {0x0106, 3});
        game.Put(2, {0x0202, 150});              // the native stack, kept full
        game.Put(5, {0x0103, 260, 0, 0, true}, 260);
        game.Put(10, {start_items::kUnarmed, 0});
        Inventory target{};
        target[0] = {0x0202, 60};
        target[2] = {0x0202, 150};
        target[5] = {0x0103, 260, 0, 0, true};
        apply(game, target);
    }
    SECTION("0201 at 50 + 50 (Wesker Midnight, seat 1: C0:0201x50 C1:0201x50 C2:011Bx5 C3:0110x21 C4:0209x6 C5:0422x1)") {
        FakeGame game;
        game.Put(0, {0x0201, 50});
        game.Put(1, {0x0106, 5});
        game.Put(2, {0x0209, 6});
        game.Put(3, {0x0110, 21, 0, 0, true}, 21);
        game.Put(4, {0x011B, 6}, 6);
        game.Put(5, {0x010A, 5});
        game.Put(9, {0x0123, 1});
        game.Put(10, {start_items::kUnarmed, 0});
        Inventory target{};
        target[0] = {0x0201, 50};
        target[1] = {0x0201, 50};
        target[2] = {0x011B, 5};
        target[3] = {0x0110, 21, 0, 0, true};
        target[4] = {0x0209, 6};
        target[5] = {0x0422, 1};
        apply(game, target);
    }
}

// The guest's game takes fewer machine-gun rounds in a slot than the host's table says (another table, or a raise the host's
// game has): the host's copy cannot be written, so the guest writes the closest it takes, the host's copy follows, and the
// guest is told. Before N4 this stopped the start: "Guest inventory refused or partially applied."
TEST_CASE("a guest whose game cannot take the host's copy starts with the closest it takes, and says so", "[online][online_start_repair]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    TwoMachines start(loaded.content, Sel("chris", "chris_bsaa"), Sel("sheva", "sheva_bsaa", "sheva_smg"));
    std::string why;
    const auto guns = start.StartingGuns(why);
    INFO(why);
    REQUIRE(guns);
    start.guest.game.slotOverride[0x0202] = 50;  // its new slot of machine-gun rounds takes 50, not 150
    NativeGrid(start.host.game, content, (*guns)[0]);
    NativeGrid(start.guest.game, content, (*guns)[1]);
    const bool started = start.Run();
    INFO(start.Why());
    REQUIRE(started);
    // The host planned the guest's VZ61 rounds by its own table: 60 rounds, a stack over the guest's slot of 50.
    REQUIRE(start.plans[1].grid);
    CHECK(std::any_of(start.plans[1].grid->begin(), start.plans[1].grid->end(),
                      [](const Cell& c) { return c.item == 0x0202 && c.count > 50; }));
    REQUIRE(start.guest.applyReasons.size() >= 2);
    CHECK(start.guest.applyReasons[0] != "1: Local inventory applied and verified.");  // the host's copy was refused
    // The guest kept what its game took; the host's copy of the guest's bag follows it, in both logs.
    REQUIRE_FALSE(start.guestRepairs.empty());
    CHECK(start.guestRepairs[0].kind == Kind::Kept);
    const auto line = online_start_repair::PlayerLine(start.guestRepairs[0], false, [&](std::uint16_t id) { return ItemName(content, id); });
    CHECK_FALSE(line.empty());
    CHECK(line.find("as your game took") != std::string::npos);
    REQUIRE(std::any_of(start.hostRepairs.begin(), start.hostRepairs.end(), [](const auto& r) { return r.kind == Kind::PartnerKept; }));
    CHECK(start.guestBridge->MatchesGuestInventoryAtActivation(start.guest.game.Cells()));
    // No 0202 record went over the guest's own slot size.
    for (const auto& r : start.guest.game.records)
        if (r.valid && r.item == 0x0202) CHECK(r.count <= 50);
}

// 2026-12-09, lobby 243748783644814: the guest's Krauser took his kit (the longbow 010F x1), then his bow took its 35 arrows
// while the start still compared his grid, and the start stopped: "Acknowledged starting inventory changed or could not be
// verified." Now the guest sets it back to the host's copy, says so, and its readback tells the host what it found.
TEST_CASE("Krauser's bow filling during the check is set back to the host's copy on both logs", "[online][online_start_repair]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    TwoMachines start(loaded.content, Sel("chris", "chris_bsaa"), Sel("krauser", "krauser_face_paint", "krauser_quiver"));
    std::string why;
    const auto guns = start.StartingGuns(why);
    INFO(why);
    REQUIRE(guns);
    NativeGrid(start.host.game, content, (*guns)[0]);
    NativeGrid(start.guest.game, content, (*guns)[1]);
    int bowCell = -1;
    start.betweenTicks = [&bowCell](TwoMachines& s) {
        if (bowCell >= 0 || s.guestBridge->phase() != online_startup::Phase::GuestWaiting) return;
        for (auto& r : s.guest.game.records) {
            if (!r.valid || r.item != 0x010F || r.cell < 0 || r.cell >= 9) continue;
            bowCell = r.cell;
            r.count = r.max = 35;  // DriveArrows: the bow's 35 arrows
        }
    };
    const bool started = start.Run();
    INFO(start.Why());
    REQUIRE(started);
    REQUIRE(bowCell >= 0);
    REQUIRE(start.guestRepairs.size() == 1);
    CHECK(start.guestRepairs[0].kind == Kind::SetBack);
    CHECK(online_start_repair::PlayerLine(start.guestRepairs[0], false, [&](std::uint16_t id) { return ItemName(content, id); }) ==
          "Your Longbow: 35 -> 1, as the host has it.");
    CHECK(start.guest.game.Cells()[static_cast<std::size_t>(bowCell)].count == 1);
    const auto partner = std::find_if(start.hostRepairs.begin(), start.hostRepairs.end(),
                                      [](const auto& r) { return r.kind == Kind::PartnerSetBack; });
    REQUIRE(partner != start.hostRepairs.end());
    char expected[96];
    std::snprintf(expected, sizeof(expected), "the guest set it back: cell %d 010F: agreed x1, bag x35", bowCell + 1);
    CHECK(online_start_repair::LogText(*partner).find(expected) != std::string::npos);
    CHECK(std::none_of(start.hostRepairs.begin(), start.hostRepairs.end(), [](const auto& r) { return r.kind == Kind::PartnerKept; }));
}

TEST_CASE("the closest bag a game takes keeps the gun in hand, each slot's size and no merging create", "[online][online_start_repair]") {
    // Rules as this game's: an item's size by the table below (its machine-gun rounds a slot of 100, as its record says).
    static const std::map<std::uint16_t, int> sizes{{0x0102, 10}, {0x0103, 50}, {0x0201, 50}, {0x0202, 100}, {0x0106, 5}, {0x0301, 1}};
    const auto lookup = [](void*, std::uint16_t id) -> std::optional<online_inventory::ItemRule> {
        const auto it = sizes.find(id);
        if (it == sizes.end()) return std::nullopt;
        online_inventory::ItemRule rule;
        rule.id = id;
        rule.allowed = rule.modelAvailable = true;
        rule.maxCount = static_cast<std::uint16_t>(it->second);
        rule.allowEmptyCount = (id >> 8) == 1;
        return rule;
    };
    Inventory current{};
    current[0] = {0x0102, 10, 0, 0, true};
    current[1] = {0x0202, 40};
    std::array<int, kCells> maxima{};
    maxima[0] = 10;
    maxima[1] = 100;  // this game's slot takes 100
    SECTION("a kept stack over its record's size: topped to it, the rest a cell of its own") {
        Inventory wanted = current;
        wanted[1].count = 150;
        const auto settled = online_start_repair::SettleBag(current, wanted, lookup, nullptr, maxima, {}, true);
        CHECK(settled[0] == current[0]);
        CHECK(settled[1] == Cell{0x0202, 100});
        const auto rest = std::find_if(settled.begin() + 2, settled.end(), [](const Cell& c) { return c.item == 0x0202; });
        REQUIRE(rest != settled.end());
        CHECK(rest->count == 50);
    }
    SECTION("the gun in hand stays as it is") {
        Inventory wanted = current;
        wanted[0] = {0x0103, 50, 0, 0, true};
        wanted[4] = {0x0102, 3};
        const auto settled = online_start_repair::SettleBag(current, wanted, lookup, nullptr, maxima, {}, true);
        CHECK(settled[0] == current[0]);
        CHECK(online_inventory::PlanInventory(current, settled, true, true, lookup, nullptr).ok());
    }
    SECTION("a create a hidden record would take is left out") {
        Inventory wanted = current;
        wanted[3] = {0x0106, 2};
        const auto settled = online_start_repair::SettleBag(current, wanted, lookup, nullptr, maxima, {0x0106}, true);
        CHECK(online_inventory::Empty(settled[3]));
        CHECK(settled[1] == current[1]);
    }
    SECTION("a create beside a stack with room goes onto that stack") {
        Inventory wanted = current;
        wanted[5] = {0x0202, 30};
        const auto settled = online_start_repair::SettleBag(current, wanted, lookup, nullptr, maxima, {}, true);
        CHECK(settled[1] == Cell{0x0202, 70});
        CHECK(online_inventory::Empty(settled[5]));
        const auto plan = online_inventory::PlanInventory(current, settled, true, true, lookup, nullptr);
        REQUIRE(plan.ok());
        CHECK_FALSE(online_inventory::FindCreateMergeRisk(plan, current, maxima, {}));
    }
    SECTION("an item this game has no rule for is left out; without the native clear the old records stay") {
        Inventory wanted{};
        wanted[0] = current[0];
        wanted[2] = {0x0199, 1};
        const auto settled = online_start_repair::SettleBag(current, wanted, lookup, nullptr, maxima, {}, false);
        CHECK(settled[1] == current[1]);
        CHECK(online_inventory::Empty(settled[2]));
    }
}

// 2026-12-10, the merge of the team box's give-back (9fd3076) with the item rules' move here: Flash Rounds the guest put in
// the team box, with none left in its grid, still have a rule, so the Take comes back out (the 9 Dec "no room" ten times).
TEST_CASE("the team box's Flash Rounds still have an item rule with none held", "[online][online_start_repair]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    FakeGame game;
    const auto facts = game.Facts();
    const Inventory empty{};
    const std::array<int, kCells> maxima{};
    const auto rule = start_items::Rule(*loaded.content, facts, empty, maxima, 0x020F);
    REQUIRE(rule.has_value());
    CHECK(rule->allowed);
    CHECK(rule->maxCount >= 1);
}

// B1 "solo" (the Online: what broke workshop, 2026-12-20): online starts with the same bag as solo, for every outfit and supply
// perk, in a borrowed costume that holds a long gun, with and without an M92F of its own, in either seat.
TEST_CASE("every outfit and supply perk starts online with solo's bag", "[online][online_start_repair][online_bag]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& content = *loaded.content;
    int starts = 0;
    for (const auto& character : content.characters()) {
        if (character.tester_only || !character.enabled) continue;
        const auto partner = character.id == "chris" ? Sel("sheva", "sheva_bsaa") : Sel("chris", "chris_bsaa");
        for (const auto& skin : character.skins) {
            for (const auto& supply : SupplyPerksFor(content, character.id)) {
                for (int kind = 0; kind < 4; ++kind) {
                    const int seat = kind & 1;
                    const bool shotgun = (kind & 2) != 0, pistol = kind != 3;
                    const auto own = Sel(character.id, skin.id, supply);
                    TwoMachines start(loaded.content, seat == 0 ? own : partner, seat == 0 ? partner : own);
                    INFO(character.id << "/" << skin.id << " with " << (supply.empty() ? "no supply perk" : supply) << " in seat " << seat
                                      << ", the costume's " << (shotgun ? "M3" : "VZ61") << (pistol ? " and M92F" : ""));
                    CostumeGrid((seat == 0 ? start.host : start.guest).game, shotgun, pistol);
                    NativeGrid((seat == 0 ? start.guest : start.host).game, content, "m92f");
                    const auto want = SoloBag(loaded.content, own, (seat == 0 ? start.host : start.guest).game.Cells());
                    TakeStartingHands(start.host.game, content, HandsOf(loaded.content, start.hostSel));
                    TakeStartingHands(start.guest.game, content, HandsOf(loaded.content, start.guestSel));
                    std::uint32_t inHand = 0;  // what solo's start leaves in hand (the ONLINE CHECK card's start gun)
                    for (const auto& c : (seat == 0 ? start.host : start.guest).game.Cells())
                        if (c.equipped) inHand = c.item;
                    const bool started = start.Run();
                    INFO(start.Why());
                    REQUIRE(started);
                    REQUIRE(start.plans[seat].grid.has_value());
                    const auto got = BagOf(content, (seat == 0 ? start.host : start.guest).game.Cells());
                    INFO("solo:" << BagText(want) << "; online:" << BagText(got));
                    CHECK(got == want);
                    // The ONLINE CHECK card has nothing to say on a right start, and names a gun that is gone.
                    const auto solo = online_check::WantOf(loaded.content, SeatContext(content, own), rm::Capabilities::All(), character.id,
                                                           skin.id, inHand);
                    REQUIRE(solo);
                    online_check::Have have;
                    have.guns.emplace();
                    for (const auto& [item, count] : got) have.guns->push_back(item);
                    const auto off = online_check::Differences(content, *solo, have);
                    INFO("the check: " << online_check::Line(off));
                    CHECK(off.empty());
                    REQUIRE_FALSE(solo->guns.empty());
                    std::erase(*have.guns, solo->guns.front());
                    const auto gone = online_check::Differences(content, *solo, have);
                    REQUIRE(gone.size() == 1);
                    CHECK(gone.front().bad.ends_with(" missing"));
                    ++starts;
                }
            }
        }
    }
    CHECK(starts >= 4 * 48);
}

// START AT's rocket launcher (the user, 2026-12-21: "at least 1 rocket launcher each") in the bag the start lays out: a fresh
// one with its rocket; a bag with no cell left starts without it instead of refusing the seat, and any other item still refuses.
TEST_CASE("START AT's launcher is in both bags, and a full bag starts without it", "[online][online_start_repair][online_start_at]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    const int seat = GENERATE(0, 1);
    online_run::HostSession session(loaded.content, {}, rm::Capabilities::All());
    REQUIRE(session.SetArenaPool(online_maps::ArenaPool(content)).ok());
    REQUIRE(session.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(session.SetChampions(true).ok());
    REQUIRE(session.SetBosses(online_bosses::SupportedStages()).ok());
    REQUIRE(session.SetStartAt(4, 304).ok());
    REQUIRE(session.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, kEpoch, 304, 0.0, "short").ok());
    FakeGame game;
    NativeGrid(game, content, "m92f");
    const auto facts = game.Facts();
    FakeView view;
    REQUIRE(game.Read(view));
    auto grants = session.PendingGrantsForSeat(seat);
    REQUIRE(grants);
    const auto plan = [&] { return start_items::PlanStartingSeat(content, facts, session, seat, view.cells, grants, view.cells, view.maxima); };
    const auto launchers = [](const Inventory& cells) {
        return std::count_if(cells.begin(), cells.end(), [](const Cell& c) { return c.item == 0x010D && c.count == 1 && !c.equipped; });
    };
    const auto free = [](const Inventory& cells) { return std::count_if(cells.begin(), cells.end(), [](const Cell& c) { return c.item == 0; }); };
    auto start = plan();
    INFO(start.log);
    REQUIRE(start.grid);
    CHECK(launchers(*start.grid) == 1);
    const auto leftOut = [](const start_items::SeatPlan& p) {
        return std::count_if(p.lines.begin(), p.lines.end(), [](const std::string& line) { return line.find("no room for START AT's 010D") != std::string::npos; });
    };
    CHECK(leftOut(start) == 0);
    // More of the start's own items, until the launcher's cell is the one missing.
    const std::vector<std::int64_t> more{0x0106, 0x0107, 0x0108, 0x010A, 0x0304, 0x0305, 0x0306, 0x0307, 0x0309};
    std::size_t added = 0;
    for (; added < more.size() && launchers(*start.grid) == 1; ++added) {
        grants->items.insert(grants->items.begin(), rm::ItemGrant{more[added], 1, "test"});
        start = plan();
        INFO(start.log);
        REQUIRE(start.grid);
    }
    CHECK(added < more.size());
    CHECK(launchers(*start.grid) == 0);
    CHECK(free(*start.grid) == 0);
    CHECK(leftOut(start) == 1);
    for (std::size_t i = 0; i < added; ++i)
        CHECK(std::any_of(start.grid->begin(), start.grid->end(), [&](const Cell& c) { return c.item == more[i]; }));
    // One more than the bag holds even without it: that is no launcher's fault, and refused as ever.
    grants->items.insert(grants->items.begin(), rm::ItemGrant{more[added], 1, "test"});
    CHECK_FALSE(plan().grid);
    // As many items as a start takes, laid out in fewer cells (rounds join one stack): the launcher is the one left out.
    grants = session.PendingGrantsForSeat(seat);
    REQUIRE(grants);
    const auto loadout = session.LoadoutForSeat(seat);
    REQUIRE(loadout);
    const auto others = std::count_if(loadout->items.begin(), loadout->items.end(), [](const auto& item) { return item.game_item >= 0; }) +
                        static_cast<std::ptrdiff_t>(grants->items.size()) - 1;
    REQUIRE(others < static_cast<std::ptrdiff_t>(kCells));
    grants->items.insert(grants->items.begin(), kCells - static_cast<std::size_t>(others), rm::ItemGrant{0x0201, 1, "test"});
    start = plan();
    INFO(start.log);
    REQUIRE(start.grid);
    CHECK(launchers(*start.grid) == 0);
    CHECK(leftOut(start) == 1);
}

// Which gun an outfit's hands take (PlanStartingHands), by hand: the cases testers met.
TEST_CASE("the hands an online start leaves: the outfit's own gun, not the borrowed costume's", "[online][online_start_repair][online_bag]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    const rm::Content& content = *loaded.content;
    constexpr std::uint16_t kM92F = 0x0102, kVz61 = 0x0103, kP8 = 0x0110;
    const auto always = [](std::uint32_t) { return true; };
    const auto never = [](std::uint32_t) { return false; };
    Inventory grid{};
    grid[0] = Cell{kVz61, 30, 0, 0, true};
    grid[1] = Cell{0x0202, 50, 0, 0, false};
    const auto ada = HandsOf(loaded.content, Sel("ada", "ada_agent"));
    CHECK(start_items::PlanStartingHands(content, ada, grid, always).make == content.FindWeapon("px4")->game_item);
    grid[2] = Cell{kP8, 9, 0, 0, false};
    const auto full = start_items::PlanStartingHands(content, ada, grid, never);  // no room: the costume's own handgun, as offline
    CHECK(full.cell == 2);
    CHECK(full.make == 0);
    // HUNK's Fourth Survivor: his own guns only.
    const auto hunk = HandsOf(loaded.content, Sel("hunk", "hunk_re2r"));
    CHECK(start_items::PlanStartingHands(content, hunk, grid, always).make ==
          static_cast<std::uint32_t>(content.FindWeapon("h_and_k_mp5")->game_item));
    grid[3] = Cell{static_cast<std::uint16_t>(content.FindWeapon("h_and_k_mp5")->game_item), 30, 0, 0, false};
    CHECK(start_items::PlanStartingHands(content, hunk, grid, always).cell == 3);
    // An outfit without a gun of its own keeps its costume's; a handgun in hand stays.
    const auto sheva = HandsOf(loaded.content, Sel("sheva", "sheva_bsaa"));
    CHECK(start_items::PlanStartingHands(content, sheva, grid, always).Keep());
    grid[0].equipped = false;
    grid[2].equipped = true;
    CHECK(start_items::PlanStartingHands(content, ada, grid, always).Keep());
    // Nothing in hand (a knife's costume): the run's pistol.
    grid[2].equipped = false;
    grid[4] = Cell{kM92F, 10, 0, 0, false};
    CHECK(start_items::PlanStartingHands(content, sheva, grid, always).cell == 4);
}

// 2026-12-22 (MrPatriot's 0.3.9l logs, the guest, "Stored Items Don't KNOW THEIR DAMN PLACE"): with a green herb in cell 5 a
// second one bought went to storage ("online shop: guest request 4 has no room in the bag (no free cell or stack takes all of
// it)") and never came back out ("guest request 5 not sent (That stack is full. no free cell or stack takes any of it)"),
// three cells free; the same with a first aid spray. The online shop, storage, team box, rewards and chests plan through
// PlanRewardGrid, which made no cell beside a held stack. Here its plan goes through the real apply on the fake game, which
// adds a create to a record of its item with room as the game does: a second herb is a second cell, as solo's.
TEST_CASE("a herb or spray held: the next one takes a free cell of its own online, as solo", "[online][online_reward_grid]") {
    const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    // The guest's own planning as the adapter's MakeTarget runs it: sizes by its records (LayoutCapacity), and no new record
    // where one of the item sits outside the nine cells (CanCreateOnlineRewardItem).
    struct Rules {
        start_items::LayoutRules layout;
        std::vector<std::uint16_t> hidden;
    };
    const auto capacity = [](void* opaque, std::uint16_t item) {
        return start_items::LayoutCapacity(&static_cast<Rules*>(opaque)->layout, item);
    };
    const auto canCreate = [](void* opaque, std::uint16_t item) {
        const auto& hidden = static_cast<Rules*>(opaque)->hidden;
        return std::find(hidden.begin(), hidden.end(), item) == hidden.end();
    };
    // A new record's size (OnlineNewRecordCapacity): this game's new slot.
    const auto fresh = [](void* opaque, std::uint16_t item) {
        return static_cast<std::uint16_t>(static_cast<Rules*>(opaque)->layout.facts->newSlot(start_items::MakeItemId(item)));
    };
    // MrPatriot's bag at 23:17:21: three guns, the herb, the Hydra in hand, the spray; cells 4, 7 and 9 (counted from 1) free.
    FakeGame game;
    game.Put(0, {0x0106, 1});
    game.Put(1, {0x0108, 1});
    game.Put(2, {0x010A, 1});
    game.Put(4, {0x0305, 1});
    game.Put(5, {0x0119, 5, 0x00010100, 0, true}, 6);  // its magazine raised
    game.Put(7, {0x0304, 1});
    game.Put(9, {start_items::kKnife, 1});
    const auto giveAll = [&](const std::vector<rm::ItemGrant>& grants) {
        Machine machine;
        machine.content = loaded.content.get();
        machine.game = game;
        machine.facts = machine.game.Facts();
        FakeView view;
        REQUIRE(machine.game.Read(view));
        Rules rules{{loaded.content.get(), &machine.facts, &view.cells, &view.maxima, 0, 0}, machine.game.Hidden(view)};
        const auto plan = online_stage::PlanRewardGrid(view.cells, grants, capacity, &rules, canCreate, fresh);
        REQUIRE(plan);
        struct Ctx { const Machine* self; const FakeView* view; } ctx{&machine, &view};
        const auto lookup = [](void* opaque, std::uint16_t id) {
            const auto* c = static_cast<const Ctx*>(opaque);
            return start_items::Rule(*c->self->content, c->self->facts, c->view->cells, c->view->maxima, id);
        };
        const auto steps = online_inventory::PlanInventory(view.cells, plan->target, true, true, lookup, &ctx);
        REQUIRE(steps.ok());
        CHECK_FALSE(online_inventory::FindCreateMergeRisk(steps, view.cells, view.maxima, machine.game.Hidden(view)));
        if (plan->target != view.cells) {
            const auto applied = machine.ApplyOwn(plan->target, kEpoch, 3);
            INFO(machine.applyReasons.back());
            CHECK(applied == online_startup::Apply::Applied);
            CHECK(machine.game.Cells() == plan->target);
        }
        game = machine.game;
        return plan->overflowCounts;
    };
    const auto give = [&](std::uint16_t item, int count) { return giveAll({{item, count, "shop"}}).front(); };
    const auto count = [&](std::uint16_t item) {
        const auto cells = game.Cells();
        return std::count_if(cells.begin(), cells.end(), [&](const Cell& c) { return c.item == item; });
    };
    SECTION("a second green herb: the first free cell, the first herb as it was") {
        CHECK(give(0x0305, 1) == 0);
        CHECK(game.Cells()[3] == Cell{0x0305, 1});
        CHECK(game.Cells()[4] == Cell{0x0305, 1});
        CHECK(count(0x0305) == 2);
        SECTION("and a third, then no room left") {
            CHECK(give(0x0305, 1) == 0);
            CHECK(game.Cells()[6] == Cell{0x0305, 1});
            CHECK(give(0x0305, 1) == 0);
            CHECK(count(0x0305) == 4);
            CHECK(give(0x0305, 1) == 1);  // a full bag: the storage keeps it
            CHECK(count(0x0305) == 4);
        }
    }
    SECTION("a second first aid spray, and two at once take two cells") {
        CHECK(give(0x0304, 2) == 0);
        CHECK(count(0x0304) == 3);
        CHECK(game.Cells()[7] == Cell{0x0304, 1});
    }
    SECTION("rounds onto their stack first, the rest a cell of its own") {
        const int size = game.NewSlot(0x0203);
        REQUIRE(size > 5);
        game.Put(3, {0x0203, static_cast<std::uint16_t>(size - 5)});
        CHECK(give(0x0203, size) == 0);
        CHECK(game.Cells()[3] == Cell{0x0203, static_cast<std::uint16_t>(size)});
        CHECK(game.Cells()[6] == Cell{0x0203, static_cast<std::uint16_t>(size - 5)});
    }
    SECTION("rounds whose held slot is bigger than a new one: the new cell a new slot's size, the rest stays out") {
        const int size = game.NewSlot(0x0203);
        REQUIRE(size >= 1);
        game.Put(3, {0x0203, static_cast<std::uint16_t>(size + 10)}, size + 10);  // its slot raised, full
        CHECK(give(0x0203, size + 10) == 10);
        CHECK(game.Cells()[3] == Cell{0x0203, static_cast<std::uint16_t>(size + 10)});
        CHECK(game.Cells()[6] == Cell{0x0203, static_cast<std::uint16_t>(size)});
    }
    SECTION("rounds whose held slot is bigger, two grants: the new cell is never topped past a new record's size") {
        const int size = game.NewSlot(0x0203);
        game.Put(3, {0x0203, static_cast<std::uint16_t>(size + 10)}, size + 10);
        CHECK(giveAll({{0x0203, size, "reward"}, {0x0203, 5, "perk"}}) == std::vector<int>{0, 5});
        CHECK(game.Cells()[6] == Cell{0x0203, static_cast<std::uint16_t>(size)});
    }
    SECTION("rounds whose held slot is smaller than a new one: one new cell, none the game would add to it") {
        const int size = game.NewSlot(0x0203);
        REQUIRE(size > 5);
        game.Put(3, {0x0203, 5}, 5);  // a slot of 5, full
        CHECK(give(0x0203, 12) == 7);
        CHECK(game.Cells()[6] == Cell{0x0203, 5});
        CHECK(online_inventory::Empty(game.Cells()[8]));
    }
    SECTION("a herb outside the nine cells: no cell is made beside it") {
        game.Put(10, {0x0305, 1});
        CHECK(give(0x0305, 1) == 1);
        CHECK(count(0x0305) == 1);
    }
}
