// Selling in the online shop's ORGANIZE (M11b B5, 2026-11-29): the sale on the wire, its rules, and the host's payment.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_intermission_codec.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace im = rmre5::online_intermission;

namespace {
im::Action Sale(std::uint8_t cell, const rmre5::online_inventory::Inventory& grid, std::uint32_t request = 5) {
    return im::Action{10, 3, request, im::Kind::Sell, cell, request, grid};
}

// The session to its first shop: the arena cleared by the players, both results read, both rewards taken.
void ToShop(HostSession& host) {
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {100, 0, 0}}};
    for (double now = 2.0; now < 300.0 && host.remaining(); ++now) {
        for (const auto& request : host.Tick(now, players)) {
            REQUIRE(host.Spawned(request.ticket));
            KillEvent kill;
            kill.now = now + 0.1;
            kill.by_player = true;
            kill.enemy_class = request.unit_class;
            REQUIRE(host.Killed(request.ticket, static_cast<int>(request.ticket % 2), kill).counted);
        }
    }
    REQUIRE(host.remaining() == 0);
    REQUIRE(host.FinishArena(301.0).ok());
    REQUIRE(host.ApplyCommand({0, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 1, CommandKind::ResultsReady, 0}).status.ok());
    REQUIRE(host.ApplyCommand({0, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.ApplyCommand({1, 2, CommandKind::ChooseReward, 0}).status.ok());
    REQUIRE(host.phase() == Phase::Shop);
}

bool HoldsGun(HostSession& host, int seat, const char* base) {
    const auto snapshot = host.SnapshotForSeat(seat, 302.0);
    REQUIRE(snapshot);
    return std::any_of(snapshot->weapons.begin(), snapshot->weapons.end(), [&](const auto& w) { return w.base_id == base; });
}
}  // namespace

TEST_CASE("A sale on the wire names a cell of the seller's grid with an item; no view row offers one", "[online][online_sell]") {
    rmre5::online_inventory::Inventory grid{};
    grid[2] = {0x0201, 30, 0, 0, false};
    grid[4] = {0x0102, 0, 0, 0, true};  // an empty gun still sells
    CHECK(im::wire::ValidAction(Sale(2, grid)));
    CHECK(im::wire::ValidAction(Sale(4, grid)));
    CHECK_FALSE(im::wire::ValidAction(Sale(3, grid)));  // an empty cell
    CHECK_FALSE(im::wire::ValidAction(Sale(9, grid)));  // past the grid
    auto noRevision = Sale(2, grid);
    noRevision.inventoryRevision = 0;
    CHECK_FALSE(im::wire::ValidAction(noRevision));
    // A view never offers a sale as a row.
    im::View view;
    view.epoch = 10;
    view.revision = 3;
    view.phase = im::Phase::Shop;
    view.count = 1;
    view.rows[0] = im::Row{im::Kind::Sell, 0, true, "SELL", "", "", 0, 0, 0, false};
    CHECK_FALSE(im::wire::ValidView(view));
    // The seller's own shop view and a request it has not answered yet.
    view.count = 0;
    view.rows = {};
    view.acknowledged = 4;
    view.receipt = im::Receipt::Accepted;
    REQUIRE(im::wire::ValidView(view));
    CHECK(im::AllowsSell(view, Sale(2, grid, 5)));
    CHECK_FALSE(im::AllowsSell(view, Sale(2, grid, 4)));  // already answered
    CHECK_FALSE(im::AllowsSell(view, Sale(3, grid, 5)));  // nothing there
    view.phase = im::Phase::Route;
    CHECK_FALSE(im::AllowsSell(view, Sale(2, grid, 5)));  // not shopping any more
}

TEST_CASE("An online sale pays the seat's run value to the shared Naira; a sold gun leaves that seat's run", "[online][online_sell]") {
    const auto content = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(content.ok());
    HostSession host(content.content, {}, Capabilities::All());
    REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
    REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1).ok());
    CHECK_FALSE(host.Sell(1, 0x0201, 30));  // in the arena nobody shops
    ToShop(host);
    const std::int64_t before = host.controller()->state().supplies.balance();
    // Rounds: half their shop price (Handgun Ammo 600 for 30), to the shared Naira.
    const auto rounds = host.Sell(1, 0x0201, 30);
    REQUIRE(rounds);
    CHECK(*rounds == ItemSaleValue(*content.content, 0x0201, 30, Rarity::Common));
    CHECK(*rounds == 300);
    CHECK(host.controller()->state().supplies.balance() == before + *rounds);
    // The guest's M92F: paid, and gone from the guest's run only.
    REQUIRE(HoldsGun(host, 1, "m92f"));
    const bool hostHeld = HoldsGun(host, 0, "m92f");
    const auto gun = host.Sell(1, 0x0102, 0);
    REQUIRE(gun);
    CHECK(*gun > 0);
    CHECK(host.controller()->state().supplies.balance() == before + *rounds + *gun);
    CHECK_FALSE(HoldsGun(host, 1, "m92f"));
    CHECK(HoldsGun(host, 0, "m92f") == hostHeld);
    // What sells for nothing is refused, the Naira unchanged.
    CHECK_FALSE(host.Sell(0, 0x7FFF, 1));
    CHECK(host.controller()->state().supplies.balance() == before + *rounds + *gun);
}
