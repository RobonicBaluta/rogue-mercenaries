// Each player's own storage online (2026-12-21, the "Online: the same run as solo" workshop's K1 "own": "Solo's run storage for
// each of you, guns included, with level and tier; you sell from it in ORGANIZE. The team box stays as it is, for sharing ammo,
// healing and grenades."): the host's session, what has no room anywhere it is given, the save, the messages, the screen.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../adapters/re5/src/online_chest_codec.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_restock.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "test_support.h"

#include <nlohmann/json.hpp>

using namespace rm;
using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
namespace im = rmre5::online_intermission;
namespace inv = rmre5::online_inventory;
namespace chest = rmre5::online_chest;
namespace nativemenu = rmre5::nativemenu;

namespace {
constexpr std::int64_t kHandgunRounds = 0x0201, kGreenHerb = 0x0301, kM92 = 0x0102;
constexpr std::uint32_t kLevels0 = 0x03020100u, kLevels1 = 0x00010200u;

void ClearFirst(HostSession& host) {
    const std::vector<rm::PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (double now = 2.0; now < 300.0 && host.remaining(); ++now) {
        for (const auto& spawn : host.Tick(now, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = spawn.unit_class;
            REQUIRE(host.Killed(spawn.ticket, static_cast<int>(spawn.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(301.0).ok());
}

std::shared_ptr<const Content> Shipped() {
    static const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}
std::unique_ptr<HostSession> Session() {
    auto host = std::make_unique<HostSession>(Shipped(), Profile{}, Capabilities::All());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host->SetOwnWallets(true).ok());
    return host;
}

// The shipped content, two players, their first arena won and both in the shop.
struct Shop {
    std::unique_ptr<HostSession> host = Session();
    std::array<std::uint32_t, 2> revision{};

    explicit Shop(std::uint64_t seed = 1234) {
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok());
        ClearFirst(*host);
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::ResultsReady).status.ok());
        for (int s = 0; s < 2; ++s) REQUIRE(Do(s, CommandKind::ChooseReward).status.ok());
        for (int s = 0; s < 2; ++s)
            if (const auto rewards = host->PendingGrantsForSeat(s)) REQUIRE(host->AcknowledgeGrants(s, rewards->revision));
        REQUIRE(host->phase() == Phase::Shop);
    }
    rmre5::online_run::CommandOutcome Do(int seat, CommandKind kind, std::size_t choice = 0) {
        return host->ApplyCommand({seat, ++revision[static_cast<std::size_t>(seat)], kind, choice});
    }
    template <typename F>
    void WithRun(int seat, F&& f) {
        auto& rc = const_cast<RunController&>(*host->controller());
        SeatScope scope(rc, seat);
        REQUIRE(scope.ok());
        f(rc);
    }
    std::int64_t Has(int seat) { return host->SeatSupplies(seat); }
    im::View View(int seat) {
        auto v = im::RunView(*host, seat, 302.0);
        REQUIRE(v);
        v->epoch = 10;
        v->revision = 1;
        return *v;
    }
    // A gun the seat's run holds, as its game item.
    std::int64_t Gun(int seat) {
        std::int64_t item = 0;
        WithRun(seat, [&](RunController& rc) {
            for (const auto& w : rc.state().weapons)
                if (const auto* base = Shipped()->FindWeapon(w.base_id); base && base->game_item > 0 && !item) item = base->game_item;
        });
        REQUIRE(item > 0);
        return item;
    }
    bool HoldsGun(int seat, std::int64_t item) {
        bool holds = false;
        WithRun(seat, [&](RunController& rc) {
            for (const auto& w : rc.state().weapons) {
                const auto* base = Shipped()->FindWeapon(w.base_id);
                holds |= base && base->game_item == item;
            }
        });
        return holds;
    }
};

// Guns of the content one by one that are no consumables, other than `but`.
std::vector<std::int64_t> OtherGuns(std::int64_t but) {
    std::vector<std::int64_t> guns;
    for (const auto& w : Shipped()->weapons())
        if (w.game_item >= 0x0100 && w.game_item <= 0x01FF && !inv::ShopConsumable(w.game_item) && w.game_item != but &&
            std::find(guns.begin(), guns.end(), w.game_item) == guns.end()) guns.push_back(w.game_item);
    return guns;
}

im::View Wired(const im::View& v) {
    const inv::Binding host{0, 1, 0x1111, 0x2222, v.epoch}, guest{1, 0, 0x2222, 0x1111, v.epoch};
    auto packets = std::make_unique<im::wire::ViewPackets>();
    REQUIRE(im::wire::ValidView(v));
    REQUIRE(im::wire::EncodeView(host, v, *packets));
    auto inbox = std::make_unique<im::wire::ViewInbox>();
    for (const auto& packet : *packets) REQUIRE(inbox->Accept(guest, packet));
    REQUIRE(inbox->Latest());
    return *inbox->Latest();
}
std::optional<im::Action> Sent(const im::Action& a) {
    const inv::Binding guest{1, 0, 0x2222, 0x1111, a.epoch}, host{0, 1, 0x1111, 0x2222, a.epoch};
    im::wire::Packet packet{};
    im::Action out;
    if (!im::wire::EncodeAction(guest, a, packet) || !im::wire::DecodeAction(host, packet, out)) return std::nullopt;
    return out;
}
im::View ShopView() {
    im::View view;
    view.epoch = 10;
    view.revision = 3;
    view.phase = im::Phase::Shop;
    return view;
}
}  // namespace

TEST_CASE("Each player's storage is their own: a kind of rounds is one entry, a gun keeps its rounds, levels and SHOP steps", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    const auto rounds = host.Keep(0, kHandgunRounds, 40);
    REQUIRE(rounds);
    CHECK(host.Keep(0, kHandgunRounds, 25) == rounds);
    REQUIRE(host.Kept(0).size() == 1);
    CHECK(host.Kept(0)[0].count == 65);
    CHECK(host.Kept(0)[0].levels0 == 0u);
    CHECK(host.Kept(1).empty());
    CHECK_FALSE(host.KeptEntry(1, *rounds));  // the partner's never
    CHECK_FALSE(host.TakeKept(1, *rounds, 10));
    CHECK_FALSE(host.SellKept(1, *rounds));
    // A gun: as its owner's record has it; one of each.
    const std::int64_t gun = shop.Gun(0);
    shop.WithRun(0, [&](RunController& rc) {
        for (const auto& w : rc.state().weapons)
            if (const auto* base = Shipped()->FindWeapon(w.base_id); base && base->game_item == gun) const_cast<WeaponInstance&>(w).level = 4;
    });
    const auto kept = host.Keep(0, gun, 3, kLevels0, kLevels1);
    REQUIRE(kept);
    CHECK(*kept != *rounds);
    const auto entry = host.KeptEntry(0, *kept);
    REQUIRE(entry);
    CHECK(entry->count == 3);
    CHECK(entry->levels0 == kLevels0);
    CHECK(entry->levels1 == kLevels1);
    CHECK(entry->steps == 3);
    CHECK(host.KeepsGun(0, gun));
    CHECK_FALSE(host.KeepsGun(1, gun));
    CHECK_FALSE(host.Keep(0, gun, 3));
    CHECK(shop.HoldsGun(0, gun));  // still the run's: its tier, level and upgrades go on
    // What it never takes: nothing, an item of no kind it knows, more than a stack counts.
    CHECK_FALSE(host.Keep(0, kGreenHerb, 0));
    CHECK_FALSE(host.Keep(0, 0x0401, 1));
    CHECK_FALSE(host.Keep(0, kHandgunRounds, inv::kMaxCount));
    CHECK(host.Kept(0)[0].count == 65);
    CHECK_FALSE(host.Keep(2, kGreenHerb, 1));
}

TEST_CASE("The storage holds eight guns and twenty-four entries; ids never repeat across it and the team box", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    const auto guns = OtherGuns(0);
    REQUIRE(guns.size() > HostSession::kKeptGuns);
    for (std::size_t i = 0; i < HostSession::kKeptGuns; ++i) REQUIRE(host.Keep(0, guns[i], 0));  // (an empty gun is a gun)
    CHECK_FALSE(host.Keep(0, guns[HostSession::kKeptGuns], 1));
    CHECK_FALSE(host.RoomToKeep(0, guns[HostSession::kKeptGuns], 1));
    CHECK(host.RoomToKeep(1, guns[0], 1));
    REQUIRE(host.StoreInBox(1, kGreenHerb, 1));
    for (int item = 0x0301; host.Kept(0).size() < HostSession::kKeptSlots; ++item) REQUIRE(host.Keep(0, item, 1));
    CHECK_FALSE(host.Keep(0, 0x02FF, 1));
    CHECK(host.Keep(0, 0x0301, 1));  // its kind's entry has room
    REQUIRE(host.Keep(1, kHandgunRounds, 5));
    std::vector<int> ids;
    for (const auto& k : host.Kept(0)) ids.push_back(k.id);
    for (const auto& k : host.Kept(1)) ids.push_back(k.id);
    for (const auto& b : host.TeamBox()) ids.push_back(b.id);
    std::sort(ids.begin(), ids.end());
    CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    CHECK(ids.front() > 0);
    // Nor after the count has gone round (255 of them).
    for (int i = 0; i < 300; ++i) {
        const auto id = host.Keep(1, kGreenHerb, 1);
        REQUIRE(id);
        REQUIRE(*id > 0);
        REQUIRE_FALSE(host.KeptEntry(0, *id));
        REQUIRE(*id != host.Kept(1).front().id);
        REQUIRE(*id != host.TeamBox().front().id);
        REQUIRE(host.SellKept(1, *id));
    }
    // The whole of it in its player's view, over the wire, and nothing of it in the partner's.
    const auto view = Wired(shop.View(0));
    CHECK(view.ownCount == im::kOwnSlots);
    CHECK(shop.View(1).ownCount == 1);
    CHECK(shop.View(1).own[0].item == kHandgunRounds);
}

TEST_CASE("Taking out of the storage: what fits goes, the rest stays, and nothing leaves it before it has arrived", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    const auto rounds = host.Keep(0, kHandgunRounds, 70);
    REQUIRE(rounds);
    CHECK_FALSE(host.TakeKept(0, *rounds, 0));
    CHECK_FALSE(host.TakeKept(0, *rounds, 71));
    auto batch = host.TakeKept(0, *rounds, 30);
    REQUIRE(batch);
    REQUIRE(batch->items.size() == 1);
    CHECK(batch->items[0].game_item == kHandgunRounds);
    CHECK(batch->items[0].count == 30);
    CHECK(host.KeptEntry(0, *rounds)->count == 70);
    CHECK_FALSE(host.TakeKept(0, *rounds, 5));  // one at a time
    CHECK_FALSE(host.SellKept(0, *rounds));     // nor sold while it is on its way
    // The delivery could not finish: as it was.
    CHECK_FALSE(host.DropKeptTake(0, batch->revision + 1));
    REQUIRE(host.DropKeptTake(0, batch->revision));
    CHECK(host.KeptEntry(0, *rounds)->count == 70);
    CHECK_FALSE(host.DropKeptTake(0, batch->revision));
    batch = host.TakeKept(0, *rounds, 30);
    REQUIRE(batch);
    REQUIRE(host.AcknowledgeGrants(0, batch->revision));
    REQUIRE(host.AcknowledgeGrants(0, batch->revision));  // (said again: once)
    CHECK(host.KeptEntry(0, *rounds)->count == 40);
    batch = host.TakeKept(0, *rounds, 40);
    REQUIRE(batch);
    REQUIRE(host.AcknowledgeGrants(0, batch->revision));
    CHECK(host.Kept(0).empty());
    // A gun: the gun.
    const auto gun = host.Keep(0, kM92, 7, kLevels0, kLevels1);
    REQUIRE(gun);
    CHECK_FALSE(host.TakeKept(0, *gun, 7));
    batch = host.TakeKept(0, *gun, 1);
    REQUIRE(batch);
    CHECK(batch->items[0].count == 1);
    REQUIRE(host.AcknowledgeGrants(0, batch->revision));
    CHECK_FALSE(host.KeepsGun(0, kM92));
    // Another delivery acknowledged after a take takes nothing out.
    REQUIRE(host.Keep(0, kHandgunRounds, 10));
    REQUIRE(host.QueueStopGrant(0, ItemGrant{kGreenHerb, 1, "stop"}));
    const auto stop = host.NextStopGrant(0);
    REQUIRE(stop);
    REQUIRE(host.AcknowledgeGrants(0, stop->revision));
    CHECK(host.Kept(0).at(0).count == 10);
}

TEST_CASE("Sold out of the storage: the same Naira as out of the bag, to its owner alone; a gun leaves the run", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    const std::int64_t gun = shop.Gun(1);
    std::int64_t worth = 0, roundsWorth = 0;
    shop.WithRun(1, [&](RunController& rc) {
        worth = rc.SaleValue(gun, 1);
        roundsWorth = rc.SaleValue(kHandgunRounds, 30);
    });
    REQUIRE(worth > 0);
    REQUIRE(roundsWorth > 0);
    const auto id = host.Keep(1, gun, 5);
    const auto rounds = host.Keep(1, kHandgunRounds, 30);
    REQUIRE(id);
    REQUIRE(rounds);
    const auto mine = shop.Has(0), theirs = shop.Has(1);
    CHECK(host.SellKept(1, *id) == worth);
    CHECK(shop.Has(1) == theirs + worth);
    CHECK(shop.Has(0) == mine);
    CHECK_FALSE(shop.HoldsGun(1, gun));
    CHECK_FALSE(host.KeepsGun(1, gun));
    CHECK_FALSE(host.SellKept(1, *id));
    CHECK(host.SellKept(1, *rounds) == roundsWorth);
    CHECK(host.Kept(1).empty());
    CHECK(shop.Has(1) == theirs + worth + roundsWorth);
}

TEST_CASE("What a stop gives with no room in the bag goes to the storage as in solo, else the team box, else Naira", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    const auto before = shop.Has(0);
    const auto drop = [&](std::int64_t item, int count) {
        REQUIRE(host.QueueStopGrant(0, ItemGrant{item, count, "stop"}));
        const auto batch = host.NextStopGrant(0);
        REQUIRE(batch);
        return host.DropStopGrant(0, batch->revision);
    };
    CHECK(drop(kHandgunRounds, 30) == "your storage");
    CHECK(drop(kM92, 1) == "your storage");
    REQUIRE(host.Kept(0).size() == 2);
    CHECK(host.Kept(0)[0].count == 30);
    CHECK(host.Kept(0)[1].count == HostSession::kFullGun);  // never made yet: its magazine full
    CHECK(host.TeamBox().empty());
    CHECK(host.Kept(1).empty());
    CHECK(shop.Has(0) == before);
    // The storage has no room for more of them: the team box, as before; a second gun of the kind is paid.
    REQUIRE(host.Keep(0, kHandgunRounds, inv::kMaxCount - 30));
    CHECK(drop(kHandgunRounds, 30) == "the team box");
    const auto paid = drop(kM92, 1);
    REQUIRE(paid);
    CHECK(paid->find("Naira") != std::string::npos);
    CHECK(shop.Has(0) > before);
    CHECK(host.Kept(0).size() == 2);
}

TEST_CASE("A reward with no room: its gun in the storage and still the run's; with that full, Naira", "[online][online_storage]") {
    bool gun = false, full = false;
    for (std::uint64_t seed = 1; seed < 60 && !(gun && full); ++seed) {
        auto host = Session();
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, seed, 0, 1).ok());
        ClearFirst(*host);
        for (int s = 0; s < 2; ++s) REQUIRE(host->ApplyCommand({s, 1, CommandKind::ResultsReady, 0}).status.ok());
        const auto offers = host->SnapshotForSeat(1, 302.0)->reward_offers;
        const auto offer = std::find_if(offers.begin(), offers.end(), [](const auto& o) { return o.kind == "weapon"; });
        if (offer == offers.end()) continue;
        REQUIRE(host->ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
        REQUIRE(host->ApplyCommand({1, 2, CommandKind::ChooseReward, static_cast<std::size_t>(offer - offers.begin())}).status.ok());
        const auto batch = host->PendingGrantsForSeat(1);
        REQUIRE(batch);
        std::vector<int> all;
        std::int64_t item = 0;
        for (const auto& i : batch->items) {
            all.push_back(i.count);
            if (im::GunItem(static_cast<std::uint16_t>(i.game_item))) item = i.game_item;
        }
        if (!item) continue;
        const bool noRoom = gun;  // the second one found: its storage has eight guns already
        if (noRoom) {
            const auto others = OtherGuns(item);
            for (std::size_t i = 0; i < HostSession::kKeptGuns; ++i) REQUIRE(host->Keep(1, others[i], 1));
        }
        const auto before = host->SeatSupplies(1);
        const auto partner = host->SeatSupplies(0);
        REQUIRE(host->SettleRewardGrants(1, batch->revision, all));
        const auto run = host->SnapshotForSeat(1, 302.0);
        const bool holds = std::any_of(run->weapons.begin(), run->weapons.end(), [&](const auto& w) {
            const auto* base = Shipped()->FindWeapon(w.base_id);
            return base && base->game_item == item;
        });
        CHECK(host->KeepsGun(1, item) == !noRoom);
        CHECK(holds == !noRoom);
        CHECK(host->SeatSupplies(0) == partner);
        CHECK(host->Kept(0).empty());
        if (noRoom) CHECK(host->SeatSupplies(1) > before);
        else CHECK(host->SeatSupplies(1) == before);
        const auto kept = host->Kept(1).size();
        CHECK(host->SettleRewardGrants(1, batch->revision, all));  // said again: once
        CHECK(host->Kept(1).size() == kept);
        (noRoom ? full : gun) = true;
    }
    REQUIRE(gun);
    REQUIRE(full);
}

TEST_CASE("A purchase with no room in the bag is paid and waits in the buyer's storage", "[online][online_storage]") {
    Shop shop;
    auto& host = *shop.host;
    shop.WithRun(1, [&](RunController& rc) { REQUIRE(rc.AdjustSupplies(50'000, "test").ok()); });
    const auto view = shop.View(1);
    std::optional<std::size_t> row;
    for (std::size_t i = 0; i < view.count && !row; ++i)
        if (view.rows[i].kind == im::Kind::Purchase && view.rows[i].enabled && inv::ShopConsumable(view.rows[i].gameItem)) row = i;
    REQUIRE(row);
    const auto& offer = view.rows[*row];
    REQUIRE(host.RoomToKeep(1, offer.gameItem, offer.quantity));
    const auto before = shop.Has(1);
    REQUIRE(shop.Do(1, CommandKind::Purchase, offer.choice).status.ok());
    const auto batch = host.PendingGrantsForSeat(1);
    REQUIRE(batch);
    CHECK_FALSE(host.KeepShopGrants(1, batch->revision + 1));
    CHECK_FALSE(host.KeepShopGrants(0, batch->revision));
    REQUIRE(host.KeepShopGrants(1, batch->revision));
    CHECK_FALSE(host.KeepShopGrants(1, batch->revision));
    CHECK(shop.Has(1) == before - static_cast<std::int64_t>(offer.price));
    REQUIRE(host.Kept(1).size() == 1);
    CHECK(host.Kept(1)[0].item == offer.gameItem);
    CHECK(host.Kept(1)[0].count == offer.quantity);
    CHECK_FALSE(host.PendingGrantsForSeat(1));
    CHECK(host.AcknowledgeGrants(1, batch->revision));
}

TEST_CASE("A chest's item with no room: in its opener's storage, said so on the wire", "[online][online_storage][chests]") {
    auto sources = test::EditFixture([](auto&, auto&, auto&, auto&, auto& economy) {
        economy["keys"] = {{"enabled", false}};
        economy["chests"] = {{"per_arena", 2}, {"supplies_base", 10}, {"supplies_per_arena", 0}, {"weapon_chance", 0.0}, {"item_chance", 1.0}};
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"chests":[[0,0,1],[2,0,0]],"roster":[{"class":"uEm10","weight":1}]}]})";
    sources.loadouts = R"({"schema_version":1,"budget":0,"equipment":[
        {"id":"ammo","name":"Ammo","cost":2,"max":1,"game_item":513,"price":24,"bundle":6}]})";
    HostSession host(test::Load(sources), {}, Capabilities::All());
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 22, 0, 1.0).ok());
    const int seat = GENERATE(0, 1);
    REQUIRE(host.ChestSites() == 3);
    const auto wallet = host.CombatHud(39)->supplies;
    auto loot = host.OpenChestSite(seat, 0, 40);
    REQUIRE(loot.count == 6);
    bool stored = false;
    REQUIRE(host.SettleChestItem(seat, 0, 2, &stored) == 0);
    CHECK(stored);
    CHECK_FALSE(host.ChestDeliveryPending(seat));
    REQUIRE(host.Kept(seat).size() == 1);
    CHECK(host.Kept(seat)[0].item == 513);
    CHECK(host.Kept(seat)[0].count == 4);
    CHECK(host.Kept(1 - seat).empty());
    CHECK(host.CombatHud(40)->supplies == wallet + loot.supplies);
    // All of it in the bag: nothing for the storage.
    loot = host.OpenChestSite(seat, 1, 41);
    REQUIRE(loot.count == 6);
    REQUIRE(host.SettleChestItem(seat, 1, 6, &stored) == 0);
    CHECK_FALSE(stored);
    CHECK(host.Kept(seat)[0].count == 4);

    // The guest is told: a chest's settled state alone may say it, and nothing changes it afterwards.
    const inv::Binding from{0, 1, 0x1111, 0x2222, 9}, to{1, 0, 0x2222, 0x1111, 9};
    chest::State state{9, 4, 3, 1, 2, chest::Outcome::Opened, 0, 0, 25, 0};
    state.stored = true;
    chest::Packet packet{};
    REQUIRE(chest::Encode(from, state, packet));
    chest::State got;
    REQUIRE(chest::Decode(to, packet, got));
    CHECK(got == state);
    CHECK(got.stored);
    packet[84] = 2;
    CHECK_FALSE(chest::Decode(to, packet, got));
    auto open = state;
    open.item = 513;
    open.count = 6;
    open.receipt = open.acknowledged;
    CHECK_FALSE(chest::Valid(open));  // its item is still to be delivered
    open.stored = false;
    CHECK(chest::Valid(open));
    auto locked = state;
    locked.outcome = chest::Outcome::Locked;
    locked.supplies = 0;
    CHECK_FALSE(chest::Valid(locked));
    chest::Exchange exchange;
    exchange.state = state;
    exchange.request = chest::Request{9, 2, 0, chest::Kind::Receipt, 1, 2};
    auto changed = state;
    changed.revision = 5;
    CHECK(exchange.Accept(changed));
    changed.revision = 6;
    changed.stored = false;
    CHECK_FALSE(exchange.Accept(changed));
}

TEST_CASE("The storages are saved with the run and come back, ids and all; an older save has none", "[online][online_storage][online_resume]") {
    std::optional<std::string> saved;
    std::int64_t gun = 0;
    int steps = -1;
    for (std::uint64_t seed = 1234; seed < 1260 && !saved; ++seed) {  // (a vote that leads to a stop has no save point yet)
        Shop shop(seed);
        auto& host = *shop.host;
        gun = shop.Gun(1);
        REQUIRE(host.Keep(0, kHandgunRounds, 65));
        REQUIRE(host.Keep(1, gun, 3, kLevels0, kLevels1));
        REQUIRE(host.Keep(1, kGreenHerb, 2));
        REQUIRE(host.StoreInBox(0, kGreenHerb, 1));
        steps = host.Kept(1)[0].steps;
        for (int s = 0; s < 2; ++s) REQUIRE(shop.Do(s, CommandKind::LeaveShop).status.ok());
        for (int s = 0; s < 2; ++s) REQUIRE(shop.Do(s, CommandKind::VoteRoute, 0).status.ok());
        saved = host.SaveResume();
    }
    REQUIRE(saved);
    auto again = Session();
    REQUIRE(again->Resume(*saved, 500.0).ok());
    REQUIRE(again->Kept(0).size() == 1);
    CHECK(again->Kept(0)[0].item == kHandgunRounds);
    CHECK(again->Kept(0)[0].count == 65);
    REQUIRE(again->Kept(1).size() == 2);
    const auto& back = again->Kept(1)[0];
    CHECK(back.item == gun);
    CHECK(back.count == 3);
    CHECK(back.levels0 == kLevels0);
    CHECK(back.levels1 == kLevels1);
    CHECK(back.steps == steps);
    CHECK(again->Kept(1)[1].count == 2);
    REQUIRE(again->TeamBox().size() == 1);
    std::vector<int> ids{again->TeamBox()[0].id, again->Kept(0)[0].id, again->Kept(1)[0].id, again->Kept(1)[1].id};
    std::sort(ids.begin(), ids.end());
    CHECK(ids.front() > 0);
    CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    // A save from before the storages: the same run, nothing stored; a broken entry is left out alone.
    auto old = nlohmann::json::parse(*saved);
    auto session = nlohmann::json::parse(old["session"].get<std::string>());
    REQUIRE(session.contains("kept"));
    auto broken = session;
    session.erase("kept");
    old["session"] = session.dump();
    auto before = Session();
    REQUIRE(before->Resume(old.dump(), 500.0).ok());
    CHECK(before->Kept(0).empty());
    CHECK(before->Kept(1).empty());
    CHECK(before->TeamBox().size() == 1);
    broken["kept"][0][0]["count"] = inv::kMaxCount + 1;
    broken["kept"][1][1] = "herb";
    old["session"] = broken.dump();
    auto part = Session();
    REQUIRE(part->Resume(old.dump(), 500.0).ok());
    CHECK(part->Kept(0).empty());
    CHECK(part->Kept(1).size() == 1);
}

TEST_CASE("The storage rides in its player's shop view, guns with their levels, and in no other phase", "[online][online_storage]") {
    auto view = ShopView();
    view.ownCount = 3;
    view.own[0] = {5, 0x0201, inv::kMaxCount};
    view.own[1] = {9, 0x0102, 0, kLevels0, kLevels1, 60};
    view.own[2] = {6, 0x0301, 1};
    view.boxCount = 1;
    view.box[0] = {7, 0x0201, 30};
    view.gunTierCount = 2;
    view.gunTiers[0] = {0x02, 4, true};
    view.gunTiers[1] = {0x03, 0, false};
    CHECK(Wired(view) == view);
    const auto bad = [&](auto&& change) {
        auto v = view;
        change(v);
        return !im::wire::ValidView(v);
    };
    CHECK(bad([](auto& v) { v.phase = im::Phase::Waiting; }));
    CHECK(bad([](auto& v) { v.own[0].id = 0; }));
    CHECK(bad([](auto& v) { v.own[0].id = 9; }));         // another entry's
    CHECK(bad([](auto& v) { v.own[0].id = 7; }));         // the team box's
    CHECK(bad([](auto& v) { v.own[2].item = 0x0201; }));  // a kind twice
    CHECK(bad([](auto& v) { v.own[0].count = 0; }));
    CHECK(bad([](auto& v) { v.own[0].count = inv::kMaxCount + 1; }));
    CHECK(bad([](auto& v) { v.own[0].levels0 = 1; }));
    CHECK(bad([](auto& v) { v.own[0].steps = 1; }));
    CHECK(bad([](auto& v) { v.own[0].item = 0x0401; }));
    CHECK(bad([](auto& v) { v.own[1].steps = 61; }));
    CHECK(bad([](auto& v) { v.own[4] = {8, 0x0302, 1}; }));  // past its count
    CHECK(bad([](auto& v) { v.ownCount = im::kOwnSlots + 1; }));
    CHECK(bad([](auto& v) {
        v.ownCount = im::kOwnGuns + 1;
        for (std::uint8_t i = 0; i < v.ownCount; ++i) v.own[i] = {static_cast<std::uint8_t>(i + 20), static_cast<std::uint16_t>(0x0110 + i), 1};
    }));
    // A full storage beside twenty rows of guns with traits: the traits give way, the storage never.
    auto crowded = view;
    crowded.ownCount = im::kOwnSlots;
    for (std::uint8_t i = 0; i < im::kOwnSlots; ++i) {
        const bool gun = i < im::kOwnGuns;
        crowded.own[i] = {static_cast<std::uint8_t>(i + 20), static_cast<std::uint16_t>(gun ? 0x0110 + i : 0x0301 + i), 1, gun ? kLevels0 : 0u};
    }
    crowded.count = im::kMaxRows;
    for (std::uint8_t i = 0; i < im::kMaxRows; ++i) {
        auto& row = crowded.rows[i];
        row = {im::Kind::Purchase, i, true, "Gun", "", "", 100, static_cast<std::uint16_t>(0x0120 + i), 1};
        row.gun.known = true;
        for (int a = 0; a < 4; ++a) row.gun.affixes.push_back({1, 0.5, 0.25});
    }
    CHECK_FALSE(im::wire::ValidView(crowded));
    im::wire::FitTraits(crowded);
    CHECK(crowded.rows[0].gun.known);
    CHECK_FALSE(crowded.rows[im::kMaxRows - 1].gun.known);
    CHECK(crowded.ownCount == im::kOwnSlots);
    CHECK(Wired(crowded) == crowded);
}

TEST_CASE("The storage's actions: Keep names a cell with what it takes, SellKept an entry, a Purchase without a grid is for it", "[online][online_storage]") {
    inv::Inventory grid{};
    grid[0] = {0x0102, 0, kLevels0, kLevels1, true};  // an empty gun in hand
    grid[1] = {0x0201, 30, 0, 0, false};
    grid[2] = {0x0106, 2, 0, 0, false};  // hand grenades
    const auto keep = [&](std::uint8_t cell) { return im::Action{10, 3, 5, im::Kind::Keep, cell, 5, grid}; };
    for (const std::uint8_t cell : std::array<std::uint8_t, 3>{0, 1, 2}) {
        const auto got = Sent(keep(cell));
        REQUIRE(got);
        CHECK(*got == keep(cell));
        CHECK(im::AllowsKeep(ShopView(), *got));
    }
    CHECK_FALSE(Sent(keep(3)));  // an empty cell
    CHECK_FALSE(Sent(keep(9)));
    CHECK_FALSE(im::AllowsKeep(ShopView(), keep(3)));
    CHECK_FALSE(im::AllowsKeep(ShopView(), {10, 3, 5, im::Kind::Store, 1, 5, grid}));
    auto vote = ShopView();
    vote.phase = im::Phase::Route;
    CHECK_FALSE(im::AllowsKeep(vote, keep(1)));
    auto answered = ShopView();
    answered.acknowledged = 5;
    answered.receipt = im::Receipt::Accepted;
    CHECK_FALSE(im::AllowsKeep(answered, keep(1)));
    CHECK_FALSE(im::wire::ValidAction({10, 3, 5, im::Kind::Keep, 1, 0}));  // without its grid
    const im::Action sell{10, 3, 5, im::Kind::SellKept, 9, 0};
    REQUIRE(Sent(sell));
    CHECK(*Sent(sell) == sell);
    CHECK(im::AllowsSellKept(ShopView(), sell));
    CHECK_FALSE(im::AllowsSellKept(vote, sell));
    CHECK_FALSE(im::AllowsSellKept(answered, sell));
    CHECK_FALSE(im::wire::ValidAction({10, 3, 5, im::Kind::SellKept, 0, 0}));
    const im::Action bag{10, 3, 5, im::Kind::Purchase, 2, 5, grid}, stored{10, 3, 5, im::Kind::Purchase, 2, 0};
    REQUIRE(Sent(bag));
    CHECK(*Sent(bag) == bag);
    REQUIRE(Sent(stored));
    CHECK(*Sent(stored) == stored);
    CHECK_FALSE(im::wire::ValidAction({10, 3, 5, im::Kind::Purchase, 2, 0, grid}));  // a grid nobody named
    CHECK_FALSE(im::wire::ValidAction({10, 3, 5, im::Kind::Sell, 1, 0, grid}));
    CHECK_FALSE(im::wire::ValidAction({10, 3, 5, im::Kind::Give, 0, 5}));
    // No row of a view offers them: ORGANIZE does.
    for (const auto kind : {im::Kind::Keep, im::Kind::SellKept}) {
        auto view = ShopView();
        view.count = 1;
        view.rows[0] = {kind, 1, true, "X", ""};
        CHECK_FALSE(im::wire::ValidView(view));
    }
}

TEST_CASE("A launcher kept in the storage is not put back into the bag at the next arena, on either PC", "[online][online_storage][online_guns]") {
    im::View view = ShopView();
    std::int64_t launcher = 0;
    for (const auto& w : Shipped()->weapons())
        if (w.restocks && w.game_item > 0) launcher = w.game_item;
    REQUIRE(launcher > 0);
    view.gunTierCount = 1;
    view.gunTiers[0] = {static_cast<std::uint8_t>(launcher & 0xFF), 0, false};
    CHECK(rmre5::online_restock::Guns(*Shipped(), view).size() == 1);
    view.gunTiers[0].kept = true;
    CHECK(rmre5::online_restock::Guns(*Shipped(), Wired(view)).empty());
    // The host's view says it for the seat that keeps one, in the shop and after it.
    Shop shop;
    const std::int64_t gun = shop.Gun(1);
    const auto kept = [&](int seat) {
        const auto v = shop.View(seat);
        for (std::size_t i = 0; i < v.gunTierCount; ++i)
            if (v.gunTiers[i].gun == (gun & 0xFF)) return v.gunTiers[i].kept;
        return false;
    };
    CHECK_FALSE(kept(1));
    REQUIRE(shop.host->Keep(1, gun, 1));
    CHECK(kept(1));
    CHECK_FALSE(kept(0));
    REQUIRE(shop.Do(1, CommandKind::LeaveShop).status.ok());
    CHECK(shop.View(1).phase != im::Phase::Shop);
    CHECK(shop.View(1).ownCount == 0);
    CHECK(kept(1));
}

TEST_CASE("ORGANIZE shows the player's storage as solo: moved in, picked, taken out into the cell pressed, sold by holding", "[online][online_storage][menu]") {
    rmre5::online_stage_ui::ShopOrganizer organizer;
    organizer.open = true;
    inv::Inventory grid{};
    grid[0] = {0x0102, 12, 0, 0, true};
    grid[1] = {0x0201, 30, 0, 0, false};
    std::array<std::string, inv::kCells> names{"M92F", "HANDGUN AMMO"};
    rmre5::online_stage_ui::OrganizerCellInfo info;
    info.prices[0] = 500;
    info.prices[1] = 300;
    REQUIRE(organizer.Update(grid, names, false, false, {}, info));
    auto view = ShopView();
    view.ownWallets = true;
    organizer.SetBox(view);
    auto screen = organizer.Build("P1");
    const auto at = [&](int i) -> const nativemenu::Item& { return screen.items.at(static_cast<std::size_t>(i)); };
    // Nothing stored: a sign for each, no choice.
    CHECK(at(organizer.OwnIndex()).key == "own:empty");
    CHECK(at(organizer.OwnIndex()).locked);
    CHECK(at(organizer.BoxIndex()).key == "box:empty");
    CHECK(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Denied);
    // The gun picked: SELL, MOVE TO STORAGE, no team box for it. The storage's empty row takes it too.
    REQUIRE(organizer.Decide(0).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    REQUIRE(organizer.KeepIndex() == organizer.SellIndex() + 1);
    CHECK(at(organizer.SellIndex()).key == "inventory:sell");
    CHECK(at(organizer.SellIndex()).hold > 0.0);
    CHECK(at(organizer.SellIndex()).clickChooses);  // the carried gun's SELL: the mouse's click sells it too
    CHECK(organizer.StoreIndex() < 0);
    CHECK(organizer.TakeIndex() < 0);
    CHECK(at(organizer.KeepIndex()).key == "inventory:keep");
    CHECK(at(organizer.KeepIndex()).help.find("hands") != std::string::npos);
    CHECK_FALSE(at(organizer.OwnIndex()).locked);
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.keepRequest);
    CHECK(*organizer.keepRequest == 0);
    CHECK(organizer.keeping);
    CHECK(organizer.Decide(1).outcome == nativemenu::Outcome::Denied);  // waiting for the host
    CHECK(organizer.Build("P1").header == "INTO YOUR STORAGE");
    organizer.keepRequest.reset();
    organizer.BoxSettled(false, true, "");
    CHECK_FALSE(organizer.Busy());
    CHECK(organizer.notice == "In your storage.");
    // Rounds have all three.
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    CHECK(organizer.StoreIndex() == organizer.KeepIndex() + 1);
    CHECK(at(organizer.StoreIndex()).key == "inventory:store");
    REQUIRE(organizer.Decide(-1).outcome == nativemenu::Outcome::Refresh);

    // Stored: an Epic gun at Lv 3 with its colour, and rounds; the box's row stays beside them.
    view.ownCount = 2;
    view.own[0] = {5, 0x0103, 4, kLevels0, 0, 2};
    view.own[1] = {6, 0x0201, 65};
    view.boxCount = 1;
    view.box[0] = {7, 0x0301, 1};
    view.gunTierCount = 1;
    view.gunTiers[0] = {0x03, static_cast<std::uint8_t>(RarityIndex(Rarity::Epic)), true};
    view.gunStepCount = 1;
    view.gunSteps[0] = {0x03, 2};
    organizer.SetBox(view);
    organizer.NameBox({{0x0103, {"Shotgun", "gun"}}, {0x0201, {"Handgun Ammo", "ammo"}}, {0x0301, {"Green Herb", "herb"}}});
    CHECK(organizer.PriceOwn({{5, 4000}, {6, 650}}));
    CHECK_FALSE(organizer.PriceOwn({{5, 4000}, {6, 650}}));
    screen = organizer.Build("P1");
    CHECK(at(organizer.OwnIndex()).label == "Shotgun");
    CHECK(at(organizer.OwnIndex()).detail == "STORED  EPIC  LV 3");
    CHECK(at(organizer.OwnIndex()).color == rmre5::intermission::RarityColour("epic"));
    CHECK(at(organizer.OwnIndex() + 1).detail == "STORED  x65");
    CHECK(at(organizer.BoxIndex()).label == "Green Herb");
    CHECK(organizer.BackIndex() == organizer.BoxIndex() + 1);
    CHECK(static_cast<int>(screen.items.size()) == organizer.BackIndex() + 1);
    // Picked: SELL at its own price and TAKE FROM STORAGE; the box waits; picked again, it stays there.
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    CHECK(screen.header == "TAKE IT OUT");
    REQUIRE(organizer.TakeIndex() == organizer.SellIndex() + 1);
    CHECK(at(organizer.TakeIndex()).key == "inventory:take");
    CHECK(at(organizer.SellIndex()).detail == NairaText(4000));
    CHECK(at(organizer.SellIndex()).hold > 0.0);
    CHECK(at(organizer.SellIndex()).clickChooses);  // the mouse's click sells it at once (the user, 2026-12-23)
    CHECK(at(organizer.OwnIndex()).detail.rfind("SELECTED", 0) == 0);
    CHECK(at(organizer.BoxIndex()).locked);
    CHECK(organizer.Decide(organizer.BoxIndex()).outcome == nativemenu::Outcome::Denied);
    CHECK(at(0).locked);        // a cell with an item is no place for a gun
    CHECK_FALSE(at(4).locked);  // an empty one is
    CHECK(at(4).help == "Put the stored item here.");
    CHECK(organizer.Decide(0).outcome == nativemenu::Outcome::Denied);
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    CHECK(organizer.keptPick == 0);
    // Into the fifth cell: the entry's id asked, then, once it is in the bag's first free cell, moved on to the one pressed.
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    (void)organizer.Build("P1");
    REQUIRE(organizer.Decide(4).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.takeRequest);
    CHECK(*organizer.takeRequest == 5);
    CHECK(organizer.Build("P1").header == "FROM YOUR STORAGE");
    organizer.takeRequest.reset();
    auto arrived = grid;
    arrived[2] = {0x0103, 8, 0, 0, false};
    REQUIRE(organizer.Update(arrived, names, false, false, {}, info));  // (seen before the host's answer)
    CHECK_FALSE(organizer.move);
    organizer.BoxSettled(true, true, "");
    CHECK(organizer.notice == "Taken from your storage.");
    REQUIRE(organizer.Update(arrived, names, false, false, {}, info));
    REQUIRE(organizer.move);
    CHECK(organizer.move->from == 2);
    CHECK(organizer.move->to == 4);
    CHECK(organizer.move->before == arrived);
    std::swap(arrived[2], arrived[4]);
    REQUIRE(organizer.Update(arrived, names, true, false, {}, info));
    CHECK_FALSE(organizer.move);
    CHECK_FALSE(organizer.landing);
    // Onto its own stack: no cell to move to. A refused take says why.
    REQUIRE(organizer.Decide(organizer.OwnIndex() + 1).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    CHECK(at(3).help == "It joins the stack you have.");
    CHECK(at(1).help == "Put them together.");
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.takeRequest);
    CHECK(*organizer.takeRequest == 6);
    CHECK_FALSE(organizer.landing);
    organizer.takeRequest.reset();
    organizer.BoxSettled(true, false, "There is no room for it in your inventory.");
    CHECK(organizer.notice == "There is no room for it in your inventory.");
    // Sold: the entry's id.
    REQUIRE(organizer.Decide(organizer.OwnIndex() + 1).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.Decide(organizer.SellIndex()).outcome == nativemenu::Outcome::Refresh);
    CHECK_FALSE(organizer.sellRequest);
    REQUIRE(organizer.sellKeptRequest);
    CHECK(*organizer.sellKeptRequest == 6);
    organizer.SaleSettled(true, "");
    CHECK(organizer.keptPick == 0);
    CHECK_FALSE(organizer.Busy());
    // One that left the storage meanwhile is not picked any more; a step back leaves the pick first, then the screen.
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    auto gone = view;
    gone.ownCount = 1;
    gone.own[0] = view.own[1];
    gone.own[1] = {};
    organizer.SetBox(gone);
    CHECK(organizer.keptPick == 0);
    REQUIRE(organizer.Decide(organizer.OwnIndex()).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.Decide(-1).outcome == nativemenu::Outcome::Refresh);
    CHECK(organizer.open);
    CHECK(organizer.keptPick == 0);
    REQUIRE(organizer.Decide(-1).outcome == nativemenu::Outcome::Refresh);
    CHECK_FALSE(organizer.open);
}
