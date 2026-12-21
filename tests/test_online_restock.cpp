// The guns of an online run (2026-12-21, the user after a whole online run as HUNK: "also no new weapons are offered in shop and
// HUNK lost the rocker launcher after using it once on first stage"): the shops and rewards offer guns to both seats, a
// bought one reaches its owner, and a one-use gun (weapons.json "restocks") is back in its owner's bag at every arena, whoever
// hosts; and the Uroboros comes at once ("make the uroboros spawn without me having to reach that point").
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_bosses.h"
#include "../adapters/re5/src/online_character_pick.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_maps.h"
#include "../adapters/re5/src/online_restock.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"
#include "../adapters/re5/src/online_start_items.h"
#include "rm/content.h"
#include "test_support.h"

namespace {

using rmre5::online_run::CommandKind;
using rmre5::online_run::HostSession;
namespace im = rmre5::online_intermission;
namespace inv = rmre5::online_inventory;
namespace si = rmre5::start_items;

constexpr std::uint16_t kRocket = 0x010D;

const std::shared_ptr<const rm::Content>& Shipped() {
    static const auto loaded = rm::Content::LoadFromDirectory(rm::test::ConfigDir());
    REQUIRE(loaded.ok());
    return loaded.content;
}

si::Facts AllLoaded() {
    si::Facts facts;
    facts.modelLoaded = [](std::uint32_t) { return true; };
    return facts;
}

// A seat as the adapter makes its context (OnlineStartupSeatContext): the owner's character and skin, its perks, every gun
// unlocked, and the guns that can be placed.
rm::OnlineSeatContext Seat(std::string_view character, std::string_view skin, std::array<std::string, 3> perks, bool guns) {
    rm::OnlineSeatContext context;
    rmre5::ClaimCharacter(*Shipped(), character, skin, context);
    for (const auto& id : perks)
        if (!id.empty()) context.unlocked_perks.insert(id);
    context.equipped = std::move(perks);
    for (const auto& w : Shipped()->weapons()) context.unlocked_weapons.insert(w.id);
    if (guns) context.placeable_weapons = si::PlaceableWeapons(*Shipped(), AllLoaded());
    return context;
}
const std::array<std::string, 3> kHunkPerks{"hunk_umbrella_cleaner", "hunk_rocket", "second_wind"};

// A SHORT online run with HUNK in seat `hunk` and Chris in the other.
std::unique_ptr<HostSession> HunkRun(int hunk, std::uint64_t seed, bool guns) {
    auto host = std::make_unique<HostSession>(Shipped(), rm::Profile{}, rm::Capabilities::All());
    REQUIRE(host->SetArenaPool(rmre5::online_maps::ArenaPool(*Shipped())).ok());
    REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host->SetSeatContext(hunk, Seat("hunk", "hunk_re2r", kHunkPerks, guns)).ok());
    REQUIRE(host->SetSeatContext(1 - hunk, Seat("chris", "chris_bsaa", {}, guns)).ok());
    const rmre5::online_run::Player a{"hunk", "hunk_re2r"}, b{"chris", "chris_bsaa"};
    const auto started = host->Start(hunk == 0 ? a : b, hunk == 0 ? b : a, seed, 0, 1.0, "short");
    INFO(started.message);
    REQUIRE(started.ok());
    for (int seat = 0; seat < 2; ++seat)
        if (const auto start = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, start->revision));
    return host;
}

void Command(HostSession& host, int seat, CommandKind kind, std::size_t choice = 0) {
    const auto revision = host.NextCommandRevision(seat);
    REQUIRE(revision);
    const auto done = host.ApplyCommand({seat, *revision, kind, choice});
    INFO(done.status.message);
    REQUIRE(done.status.ok());
}

const std::vector<rm::PlayerSpot> kPlayers{{0, {0, 0, 0}}, {1, {100, 0, 0}}};

void ClearArena(HostSession& host, double& now) {
    for (const double until = now + 400.0; now < until && host.remaining(); now += 1.0) {
        for (const auto& request : host.Tick(now, kPlayers)) {
            REQUIRE(host.Spawned(request.ticket));
            rm::KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(now).ok());
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::ResultsReady);
}

void TakeRewards(HostSession& host) {
    for (int seat = 0; seat < 2; ++seat) {
        Command(host, seat, CommandKind::ChooseReward);
        if (const auto grants = host.PendingGrantsForSeat(seat)) REQUIRE(host.AcknowledgeGrants(seat, grants->revision));
    }
}

void LeaveShops(HostSession& host) {
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::LeaveShop);
}

// Both vote for the first road to an arena (a "?" stop is not one). False: only stops lie ahead.
bool Travel(HostSession& host, double& now) {
    const auto& state = host.controller()->state();
    const auto& next = state.run_map.layers.at(static_cast<std::size_t>(state.map_layer + 1));
    const auto& roads = host.controller()->RouteChoices();
    const auto road = std::find_if(roads.begin(), roads.end(),
                                   [&](const auto& r) { return r.node < 0 || !next[static_cast<std::size_t>(r.node)].stop; });
    if (road == roads.end()) return false;
    const auto choice = static_cast<std::size_t>(road - roads.begin());
    for (int seat = 0; seat < 2; ++seat) Command(host, seat, CommandKind::VoteRoute, choice);
    REQUIRE(host.ResolvedRouteVote());
    now += 10.0;
    REQUIRE(host.BeginNextArena(host.controller()->PlannedMapKey(), now).ok());
    return true;
}

struct Offered {
    std::array<int, 2> shop{}, reward{};
};
// The guns the first `arenas` shops and rewards offer each seat, over a few runs.
Offered GunsOffered(bool guns, int runs, int arenas) {
    Offered out;
    for (int run = 0; run < runs; ++run) {
        auto host = HunkRun(run % 2, 100 + static_cast<std::uint64_t>(run), guns);
        double now = 2.0;
        for (int arena = 0; arena < arenas; ++arena) {
            ClearArena(*host, now);
            for (int seat = 0; seat < 2; ++seat) {
                const auto snapshot = host->SnapshotForSeat(seat, now);
                REQUIRE(snapshot);
                for (const auto& o : snapshot->reward_offers) out.reward[static_cast<std::size_t>(seat)] += o.kind == "weapon";
            }
            TakeRewards(*host);
            for (int seat = 0; seat < 2; ++seat) {
                const auto view = im::RunView(*host, seat, now);
                REQUIRE(view);
                REQUIRE(view->phase == im::Phase::Shop);
                for (std::size_t i = 0; i < view->count; ++i) {
                    if (view->rows[i].kind == im::Kind::Purchase && view->rows[i].gun.known) ++out.shop[static_cast<std::size_t>(seat)];
                }
            }
            LeaveShops(*host);
            if (arena + 1 < arenas && !Travel(*host, now)) break;
        }
    }
    return out;
}

}  // namespace

TEST_CASE("The guns an online run may offer: every gun of the content loaded in the match, none that is not", "[online][online_guns]") {
    const auto all = si::PlaceableWeapons(*Shipped(), AllLoaded());
    for (const auto& w : Shipped()->weapons()) {
        INFO(w.id);
        CHECK(all.count(w.id) == (w.game_item >= 0x0100 && w.game_item <= 0x01FF ? 1u : 0u));
    }
    CHECK(all.count("grenade_launcher") == 1);  // its item is its explosive rounds' (0x0125)
    si::Facts some = AllLoaded();
    some.modelLoaded = [](std::uint32_t id) { return id != kRocket; };
    const auto without = si::PlaceableWeapons(*Shipped(), some);
    CHECK(without.size() + 1 == all.size());
    CHECK(without.count("rocket_launcher") == 0);
    CHECK(si::PlaceableWeapons(*Shipped(), si::Facts{}).empty());  // no table read: nothing is safe to give
}

TEST_CASE("Online shops and rewards offer guns to both seats", "[online][online_guns]") {
    const Offered with = GunsOffered(true, 6, 3);
    for (std::size_t seat = 0; seat < 2; ++seat) {
        INFO(seat);
        CHECK(with.shop[seat] > 0);
        CHECK(with.reward[seat] > 0);
    }
    // The bug: no list, no gun anywhere.
    const Offered without = GunsOffered(false, 6, 3);
    CHECK(without.shop == std::array<int, 2>{0, 0});
    CHECK(without.reward == std::array<int, 2>{0, 0});
}

TEST_CASE("A gun bought in the online shop is its owner's to make, on either seat", "[online][online_guns]") {
    const int buyer = GENERATE(0, 1);
    bool bought = false;
    for (std::uint64_t seed = 200; seed < 240 && !bought; ++seed) {
        auto host = HunkRun(0, seed, true);
        double now = 2.0;
        ClearArena(*host, now);
        TakeRewards(*host);
        REQUIRE(const_cast<rm::RunController*>(host->controller())->AdjustSupplies(100000, "test").ok());
        const auto view = im::RunView(*host, buyer, now);
        REQUIRE(view);
        for (std::size_t i = 0; i < view->count && !bought; ++i) {
            const auto& row = view->rows[i];
            if (row.kind != im::Kind::Purchase || !row.gun.known) continue;
            REQUIRE(row.enabled);
            const auto preview = host->PreviewShopItem(buyer, row.choice);
            REQUIRE(preview);
            CHECK(preview->game_item == row.gameItem);
            Command(*host, buyer, CommandKind::Purchase, row.choice);
            const auto grants = host->PendingGrantsForSeat(buyer);
            REQUIRE(grants);
            REQUIRE(grants->items.size() == 1);
            CHECK(grants->items.front().game_item == preview->game_item);
            CHECK(grants->items.front().count == 1);
            CHECK_FALSE(host->PendingGrantsForSeat(1 - buyer));
            bought = true;
        }
    }
    CHECK(bought);
}

TEST_CASE("HUNK's rocket launcher is back in his bag at every arena, whether he hosts or joins", "[online][online_guns]") {
    const int hunk = GENERATE(0, 1);
    auto host = HunkRun(hunk, 7, true);
    double now = 2.0;
    const auto magazine = [](std::uint16_t item) { return item == kRocket ? 1 : 0; };
    for (int arena = 1; arena <= 3; ++arena) {
        INFO("arena " << arena);
        ClearArena(*host, now);
        TakeRewards(*host);
        for (int seat = 0; seat < 2; ++seat) {
            INFO("seat " << seat);
            // The guest's PC reads its seat's guns off the view; the host's asks its session: the same answer, in the shop and
            // on the vote. (The bag is filled as the PC leaves for the next arena: the guest by its Chosen view, the vote's own.)
            std::vector<std::uint16_t> session;
            for (const auto item : host->RestockWeaponItems(seat))
                session.push_back(static_cast<std::uint16_t>(si::RecordItemId(static_cast<std::uint32_t>(item))));
            const auto view = im::RunView(*host, seat, now);
            REQUIRE(view);
            const auto read = rmre5::online_restock::Guns(*Shipped(), *view);
            CHECK(read == session);
            CHECK(read == (seat == hunk ? std::vector<std::uint16_t>{kRocket} : std::vector<std::uint16_t>{}));
            // The bag he carries on, its rocket fired: the launcher in the first free cell with its rocket.
            inv::Inventory cells{};
            std::array<int, inv::kCells> maxima{};
            cells[0] = {0x0202, 90, 0, 0, false};
            cells[1] = {0x0113, 45, 0x0A000005u, 0x200u, true};
            maxima[0] = 150;
            maxima[1] = 45;
            const auto before = cells;
            const auto put = rmre5::online_restock::Restock(cells, maxima, read, magazine);
            if (seat != hunk) {
                CHECK(put.empty());
                CHECK(cells == before);
                continue;
            }
            REQUIRE(put.size() == 1);
            CHECK(put[0].cell == 2);
            CHECK_FALSE(put[0].reloaded);
            CHECK(cells[2] == inv::Cell{kRocket, 1, 0, 0, false});
            CHECK(maxima[2] == 1);
            CHECK(cells[0] == before[0]);
            CHECK(cells[1] == before[1]);
            CHECK(inv::ValidateInventoryShape(cells));
        }
        LeaveShops(*host);
        for (int seat = 0; seat < 2; ++seat) {
            const auto view = im::RunView(*host, seat, now);
            REQUIRE(view);
            CHECK(view->phase == im::Phase::Route);
            CHECK(rmre5::online_restock::Guns(*Shipped(), *view).size() == (seat == hunk ? 1u : 0u));
        }
        if (arena < 3) REQUIRE(Travel(*host, now));
    }
}

TEST_CASE("The launcher's further rockets: each a moment after the last has left the bag, as many as its levels give", "[online][online_guns]") {
    rmre5::online_restock::ExtraUses uses;
    CHECK_FALSE(uses.Due(false, 3, 1.0));  // none carried in: nothing to follow
    CHECK_FALSE(uses.Due(true, 3, 2.0));
    CHECK_FALSE(uses.Due(false, 3, 10.0));  // fired
    CHECK_FALSE(uses.Due(false, 3, 11.9));
    CHECK(uses.Due(false, 3, 12.0));        // the second
    CHECK_FALSE(uses.Due(false, 3, 12.5));  // on its way
    CHECK_FALSE(uses.Due(true, 3, 13.0));
    CHECK_FALSE(uses.Due(false, 3, 14.0));
    CHECK_FALSE(uses.Due(true, 3, 15.0));   // moved between the bag's cells, not fired
    CHECK_FALSE(uses.Due(false, 3, 20.0));
    CHECK(uses.Due(false, 3, 22.0));        // the third
    CHECK_FALSE(uses.Due(true, 3, 23.0));
    CHECK_FALSE(uses.Due(false, 3, 30.0));
    CHECK_FALSE(uses.Due(false, 3, 90.0));  // the arena's number is out
    rmre5::online_restock::ExtraUses one;   // no upgrade: the arena's own alone
    CHECK_FALSE(one.Due(true, 1, 1.0));
    CHECK_FALSE(one.Due(false, 1, 9.0));
    CHECK_FALSE(one.Due(false, 1, 99.0));
}

TEST_CASE("A START AT run's guns take the game's own levels in its first arena, the fired launcher's still counted", "[online][online_guns]") {
    const auto& content = *Shipped();
    const std::vector<std::uint32_t> held{0x0102, si::kKnife, kRocket, 0x0102, si::kGrenadeLauncher, 0x0304};
    const auto view = rmre5::online_restock::StartAtSteps(content, held, 5);
    REQUIRE(view.gunStepCount == 3);
    const std::set<int> guns{view.gunSteps[0].gun, view.gunSteps[1].gun, view.gunSteps[2].gun};
    const auto gunOf = [&](std::uint32_t record) { return static_cast<int>(si::WeaponFor(content, record)->game_item & 0xFF); };
    CHECK(guns == std::set<int>{gunOf(0x0102), gunOf(kRocket), gunOf(si::kGrenadeLauncher)});
    for (std::size_t i = 0; i < view.gunStepCount; ++i) CHECK(view.gunSteps[i].steps == 4);
    CHECK(rmre5::online_restock::StartAtSteps(content, held, 1).gunStepCount == 0);
    CHECK(rmre5::online_restock::StartAtSteps(content, {}, 5).gunStepCount == 0);
    // The bag's nine cells full of guns: as many as a view holds, never past it.
    std::vector<std::uint32_t> many;
    for (const auto& w : content.weapons())
        if (w.game_item >= 0x0100 && w.game_item <= 0x01FF) many.push_back(si::RecordItemId(static_cast<std::uint32_t>(w.game_item)));
    REQUIRE(many.size() > view.gunSteps.size());
    CHECK(rmre5::online_restock::StartAtSteps(content, many, 5).gunStepCount == view.gunSteps.size());
}

TEST_CASE("Every gun an online shop or reward may offer has a place in the bag, the Grenade Launcher too", "[online][online_guns]") {
    const auto& content = *Shipped();
    si::Facts facts = AllLoaded();
    facts.record = [](std::uint32_t make) -> std::optional<si::Record> {
        if (make == si::kGrenadeLauncher) return std::nullopt;  // the game makes it as its rounds' item, never as its record's
        return si::Record{(make >> 8) == 1, 6};
    };
    facts.newSlot = [](std::uint32_t) { return 0; };
    inv::Inventory bag{};
    std::array<int, inv::kCells> maxima{};
    bag[0] = {0x0202, 90, 0, 0, false};
    maxima[0] = 150;
    int guns = 0;
    for (const auto& id : si::PlaceableWeapons(content, facts)) {
        INFO(id);
        const auto* base = content.FindWeapon(id);
        REQUIRE(base);
        const std::uint16_t record = si::DeliveredRecord(base->game_item);
        REQUIRE(record != 0);
        CHECK(si::RecordItemId(record) == record);
        si::LayoutRules rules{&content, &facts, &bag, &maxima, 0, 0};
        const auto plan = rmre5::online_stage::PlanRewardGrid(bag, {{record, 1, "shop"}}, si::LayoutCapacity, &rules);
        REQUIRE(plan);
        CHECK(plan->overflowCounts == std::vector<int>{0});
        CHECK(plan->target[1] == inv::Cell{record, 6, 0, 0, false});
        ++guns;
    }
    CHECK(guns > 20);
    CHECK(si::DeliveredRecord(0x0125) == si::kGrenadeLauncher);
    CHECK(si::DeliveredRecord(kRocket) == kRocket);
    CHECK(si::DeliveredRecord(0x0304) == 0x0304);
    for (const std::int64_t none : {std::int64_t{0}, std::int64_t{-1}, std::int64_t{0x10000}}) CHECK(si::DeliveredRecord(none) == 0);
}

// 2026-12-21, the user on Jill online: "the door behind should be open so you can take supplies or the supplies should not
// leave the main arena, they can't be grabbed as they are". The passage round the Monarch Room is behind the story's shut door.
TEST_CASE("Jill's arena: every supply and every spawn is in the hall, none behind its shut door", "[online][online_bosses]") {
    const rm::MapDef* map = Shipped()->FindMapByStage(309);
    REQUIRE(map != nullptr);
    CHECK(map->chests.size() == 8);
    CHECK(map->points.size() >= 100);
    const auto inHall = [](const std::array<double, 3>& p) {
        return std::abs(p[0]) <= 1150.0 && p[2] >= -2100.0 && p[2] <= 1450.0 && p[1] < 1000.0;
    };
    for (const auto& p : map->chests) {
        INFO(p[0] << " " << p[1] << " " << p[2]);
        CHECK(inHall(p));
    }
    for (const auto& p : map->points) {
        INFO(p[0] << " " << p[1] << " " << p[2]);
        CHECK(inHall(p));
    }
    CHECK_FALSE(inHall({1345.0, 400.4, -1286.6}));  // the crate in their log
    CHECK_FALSE(inHall({267.2, 400.4, -2590.0}));
}

TEST_CASE("A sold rocket launcher stays gone", "[online][online_guns]") {
    const int hunk = GENERATE(0, 1);
    auto host = HunkRun(hunk, 7, true);
    double now = 2.0;
    ClearArena(*host, now);
    TakeRewards(*host);
    REQUIRE(host->RestockWeaponItems(hunk).size() == 1);
    REQUIRE(host->Sell(hunk, kRocket, 1));
    CHECK(host->RestockWeaponItems(hunk).empty());
    const auto view = im::RunView(*host, hunk, now);
    REQUIRE(view);
    CHECK(rmre5::online_restock::Guns(*Shipped(), *view).empty());
}

TEST_CASE("Putting a one-use gun back: one held is left alone, one carried empty is loaded, a full bag has no room", "[online][online_guns]") {
    using rmre5::online_restock::Restock;
    const auto magazine = [](std::uint16_t) { return 1; };
    inv::Inventory cells{};
    std::array<int, inv::kCells> maxima{};
    cells[4] = {kRocket, 1, 0, 0, true};
    maxima[4] = 1;
    auto before = cells;
    CHECK(Restock(cells, maxima, {kRocket}, magazine).empty());  // not fired: never a second one
    CHECK(cells == before);
    cells[4].count = 0;  // fired as the arena ended
    auto put = Restock(cells, maxima, {kRocket}, magazine);
    REQUIRE(put.size() == 1);
    CHECK(put[0].reloaded);
    CHECK(put[0].cell == 4);
    CHECK(cells == before);  // loaded where it is, in the hands still
    // A full bag: said, nothing moved.
    for (std::size_t i = 0; i < cells.size(); ++i) cells[i] = {0x0304, 1, 0, 0, false};
    before = cells;
    put = Restock(cells, maxima, {kRocket}, magazine);
    REQUIRE(put.size() == 1);
    CHECK(put[0].cell == -1);
    CHECK(cells == before);
    // No guns that come back, or no table to make one by: nothing.
    cells = {};
    CHECK(Restock(cells, maxima, {}, magazine).empty());
    CHECK(Restock(cells, maxima, {kRocket}, {}).empty());
    CHECK(Restock(cells, maxima, {kRocket}, [](std::uint16_t) { return 0; }).empty());
    CHECK(cells == inv::Inventory{});
}

TEST_CASE("The Uroboros comes at the fight's start wherever the players are, at its own spot", "[online][online_bosses]") {
    const rm::MapDef* map = Shipped()->FindMapByStage(103);
    REQUIRE(map != nullptr);
    REQUIRE(map->boss);
    REQUIRE(map->boss->spawn);
    CHECK(map->boss->trigger == 0.0);
    CHECK_FALSE(map->boss->trigger_box);
    rm::Director director(*map, 1, 3, 9);
    REQUIRE(map->start);
    const auto first = director.Tick(0.0, *map->start);
    REQUIRE(first.size() == 1);
    CHECK_FALSE(director.WaitingForPlayer());
    CHECK(first[0].boss);
    CHECK(first[0].pos == *map->boss->spawn);
    // Online, both players at the start: at once too.
    HostSession host(Shipped(), rm::Profile{}, rm::Capabilities::All());
    REQUIRE(host.SetArenaPool(rmre5::online_maps::ArenaPool(*Shipped())).ok());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.SetChampions(true).ok());
    REQUIRE(host.SetBosses(rmre5::online_bosses::SupportedStages()).ok());
    REQUIRE(host.SetStartAt(4, 103).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 103, 1.0, "short").ok());
    REQUIRE(host.Boss() != nullptr);
    const auto online = host.Tick(1.5, {{0, *map->start}, {1, *map->start}});
    REQUIRE(online.size() == 1);
    CHECK(online[0].boss);
    CHECK(online[0].unit_class == "uEm40");
    // The one boss that still waits for a player says so meanwhile, so online never takes the wait for a boss that could not
    // be made (its 30 s stop): Uroboros Mkono in its lair.
    std::set<int> waits;
    for (const auto& m : Shipped()->maps())
        if (m.boss && (m.boss->trigger > 0.0 || m.boss->trigger_box)) waits.insert(m.stage);
    CHECK(waits == std::set<int>{308});
    const rm::MapDef* lair = Shipped()->FindMapByStage(308);
    rm::Director mkono(*lair, 1, 3, 9);
    CHECK(mkono.Tick(0.0, std::array<double, 3>{0, 0, 0}).empty());
    CHECK(mkono.WaitingForPlayer());
    CHECK(mkono.Tick(45.0, std::array<double, 3>{0, 0, 0}).empty());
    CHECK(mkono.WaitingForPlayer());
}
