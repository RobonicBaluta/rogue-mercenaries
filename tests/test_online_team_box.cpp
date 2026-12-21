// The online team box (M11b B5, 2026-11-29, the user's pick "one team storage"): one box both players share in ORGANIZE,
// for ammo, healing items and grenades: the box on the wire, its actions' rules, the host's session, the ORGANIZE screen.
#include <catch_amalgamated.hpp>

#include <algorithm>

#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_shop_organizer.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace im = rmre5::online_intermission;
namespace inv = rmre5::online_inventory;
namespace nativemenu = rmre5::nativemenu;

namespace {
im::Action Store(std::uint8_t cell, const inv::Inventory& grid, std::uint32_t request = 5) {
    return im::Action{10, 3, request, im::Kind::Store, cell, request, grid};
}
im::Action Take(std::uint8_t id, const inv::Inventory& grid, std::uint32_t request = 5) {
    return im::Action{10, 3, request, im::Kind::Take, id, request, grid};
}
im::View ShopView() {
    im::View view;
    view.epoch = 10;
    view.revision = 3;
    view.phase = im::Phase::Shop;
    return view;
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

// A session at its first shop with no reward grants still waiting (they would go first).
struct Shop {
    std::shared_ptr<const Content> content;
    std::unique_ptr<HostSession> host;
    Shop() {
        const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(loaded.ok());
        content = loaded.content;
        host = std::make_unique<HostSession>(content, Profile{}, Capabilities::All());
        REQUIRE(host->AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host->Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1).ok());
        ToShop(*host);
        for (int seat = 0; seat < 2; ++seat) {
            if (const auto rewards = host->PendingGrantsForSeat(seat)) REQUIRE(host->AcknowledgeGrants(seat, rewards->revision));
        }
    }
};
}  // namespace

TEST_CASE("The team box rides in the shop view: entries with ids, consumables only, nothing past its count", "[online][online_box]") {
    auto view = ShopView();
    view.boxCount = 2;
    view.box[0] = {7, 0x0201, 30};  // handgun rounds
    view.box[1] = {9, 0x0301, 1};   // a green herb
    REQUIRE(im::wire::ValidView(view));
    im::wire::Body body{};
    REQUIRE(im::wire::EncodeBody(view, body));
    CHECK(body[3] == im::wire::kViewFormat);
    CHECK(body[im::wire::kBoxOffset] == 2);
    im::View back;
    REQUIRE(im::wire::DecodeBody(body, view.epoch, view.revision, back));
    CHECK(back == view);
    // A format 6 view is refused, not misread.
    auto old = body;
    old[3] = 6;
    CHECK_FALSE(im::wire::DecodeBody(old, view.epoch, view.revision, back));
    // An entry past the count, a count past the slots: refused.
    auto beyond = body;
    beyond[im::wire::kBoxOffset + 1 + 2 * im::wire::kBoxEntrySize] = 3;
    CHECK_FALSE(im::wire::DecodeBody(beyond, view.epoch, view.revision, back));
    auto many = body;
    many[im::wire::kBoxOffset] = static_cast<std::uint8_t>(im::kBoxSlots + 1);
    CHECK_FALSE(im::wire::DecodeBody(many, view.epoch, view.revision, back));
    // A gun, no count, no id, two entries with one id: refused.
    auto bad = view;
    bad.box[0].item = 0x0102;
    CHECK_FALSE(im::wire::ValidView(bad));
    bad = view;
    bad.box[1].count = 0;
    CHECK_FALSE(im::wire::ValidView(bad));
    bad = view;
    bad.box[0].id = 0;
    CHECK_FALSE(im::wire::ValidView(bad));
    bad = view;
    bad.box[1].id = 7;
    CHECK_FALSE(im::wire::ValidView(bad));
    // No view row offers a Store or a Take (ORGANIZE does).
    bad = view;
    bad.count = 1;
    bad.rows[0] = im::Row{im::Kind::Take, 7, true, "TAKE", "", "", 0, 0, 0, false};
    CHECK_FALSE(im::wire::ValidView(bad));
    bad.rows[0].kind = im::Kind::Store;
    CHECK_FALSE(im::wire::ValidView(bad));
}

TEST_CASE("A Store names a cell holding ammo, a healing item or a grenade; a Take names an entry", "[online][online_box]") {
    inv::Inventory grid{};
    grid[0] = {0x0102, 12, 0, 0, true};  // a gun: stays with its owner's run
    grid[2] = {0x0201, 30, 0, 0, false};
    grid[3] = {0x0106, 2, 0, 0, false};  // hand grenades
    grid[5] = {0x0301, 1, 0, 0, false};
    CHECK(im::wire::ValidAction(Store(2, grid)));
    CHECK(im::wire::ValidAction(Store(3, grid)));
    CHECK(im::wire::ValidAction(Store(5, grid)));
    CHECK_FALSE(im::wire::ValidAction(Store(0, grid)));  // the gun
    CHECK_FALSE(im::wire::ValidAction(Store(4, grid)));  // an empty cell
    CHECK_FALSE(im::wire::ValidAction(Store(9, grid)));  // past the grid
    CHECK(im::wire::ValidAction(Take(7, grid)));
    CHECK_FALSE(im::wire::ValidAction(Take(0, grid)));
    auto noGrid = Take(7, grid);
    noGrid.inventoryRevision = 0;  // a Take carries the grid it is planned against
    CHECK_FALSE(im::wire::ValidAction(noGrid));
    // Both on the wire and back.
    inv::Binding b{1, 0, 11, 22, 10};
    inv::Binding peer{0, 1, 22, 11, 10};
    for (const auto& action : {Store(2, grid), Take(7, grid)}) {
        im::wire::Packet packet{};
        REQUIRE(im::wire::EncodeAction(b, action, packet));
        im::Action back;
        REQUIRE(im::wire::DecodeAction(peer, packet, back));
        CHECK(back == action);
    }

    // The owner's shop view, a request it has not answered, and (Store) a consumable in the cell.
    auto view = ShopView();
    view.acknowledged = 4;
    view.receipt = im::Receipt::Accepted;
    CHECK(im::AllowsStore(view, Store(2, grid, 5)));
    CHECK_FALSE(im::AllowsStore(view, Store(2, grid, 4)));  // already answered
    CHECK_FALSE(im::AllowsStore(view, Store(0, grid, 5)));  // the gun
    CHECK(im::AllowsTake(view, Take(7, grid, 5)));
    CHECK_FALSE(im::AllowsTake(view, Take(7, grid, 4)));
    view.phase = im::Phase::Route;
    CHECK_FALSE(im::AllowsStore(view, Store(2, grid, 5)));  // not shopping any more
    CHECK_FALSE(im::AllowsTake(view, Take(7, grid, 5)));
}

TEST_CASE("The host keeps what one player stores for either to take; a take is a delivery, back in the box if it fails", "[online][online_box]") {
    Shop shop;
    HostSession& host = *shop.host;
    // Only ammo, healing items and grenades; a count.
    CHECK_FALSE(host.StoreInBox(1, 0x0102, 1));
    CHECK_FALSE(host.StoreInBox(1, 0x0201, 0));
    const auto rounds = host.StoreInBox(1, 0x0201, 30);
    REQUIRE(rounds);
    const auto herb = host.StoreInBox(0, 0x0301, 1);
    REQUIRE(herb);
    CHECK(*rounds != *herb);
    REQUIRE(host.TeamBox().size() == 2);
    // Both seats' views show the same box.
    for (int seat = 0; seat < 2; ++seat) {
        const auto view = im::RunView(host, seat, 302.0);
        REQUIRE(view);
        REQUIRE(view->boxCount == 2);
        CHECK(view->box[0] == im::BoxEntry{*rounds, 0x0201, 30});
        CHECK(view->box[1] == im::BoxEntry{*herb, 0x0301, 1});
    }
    // The host's player takes the guest's rounds: a delivery like a purchase's, the entry gone for both.
    const auto batch = host.TakeFromBox(0, *rounds);
    REQUIRE(batch);
    REQUIRE(batch->items.size() == 1);
    CHECK(batch->items[0].game_item == 0x0201);
    CHECK(batch->items[0].count == 30);
    CHECK(batch->items[0].source == "team_box");
    CHECK(host.PendingGrantsForSeat(0)->revision == batch->revision);
    CHECK_FALSE(host.BoxEntry(*rounds));
    // The guest asked for the same entry too: it is gone.
    CHECK_FALSE(host.TakeFromBox(1, *rounds));
    // The host's own next take waits for the first to be delivered.
    CHECK_FALSE(host.TakeFromBox(0, *herb));
    // Not delivered: back in the box, an id of its own; the same return again changes nothing.
    REQUIRE(host.ReturnBoxGrants(0, batch->revision));
    REQUIRE(host.ReturnBoxGrants(0, batch->revision));
    CHECK_FALSE(host.PendingGrantsForSeat(0));
    REQUIRE(host.TeamBox().size() == 2);
    const auto back = std::find_if(host.TeamBox().begin(), host.TeamBox().end(), [](const auto& b) { return b.item == 0x0201; });
    REQUIRE(back != host.TeamBox().end());
    CHECK(back->count == 30);
    // A delivered take is acknowledged as a purchase is, and a returned batch is not a shop refund.
    const auto again = host.TakeFromBox(1, back->id);
    REQUIRE(again);
    CHECK_FALSE(host.RefundShopGrants(1, again->revision, 0));
    REQUIRE(host.AcknowledgeGrants(1, again->revision));
    CHECK_FALSE(host.ReturnBoxGrants(1, again->revision));
    REQUIRE(host.TeamBox().size() == 1);
    CHECK(host.TeamBox()[0].item == 0x0301);
}

TEST_CASE("The team box holds sixteen entries; one on its way out keeps its place; nothing is kept outside the shop", "[online][online_box]") {
    {
        const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
        REQUIRE(loaded.ok());
        HostSession host(loaded.content, {}, Capabilities::All());
        REQUIRE(host.AllowOnlyClasses({"uEm10"}).ok());
        REQUIRE(host.Start({"chris", "chris_bsaa"}, {"sheva", "sheva_bsaa"}, 108, 0, 1).ok());
        CHECK_FALSE(host.StoreInBox(0, 0x0201, 30));  // in the arena nobody shops
    }
    Shop shop;
    HostSession& host = *shop.host;
    for (std::size_t i = 0; i < HostSession::kBoxSlots; ++i) REQUIRE(host.StoreInBox(static_cast<int>(i % 2), 0x0201, 10));
    CHECK_FALSE(host.StoreInBox(0, 0x0201, 10));
    const auto first = host.TeamBox().front().id;
    const auto batch = host.TakeFromBox(1, first);
    REQUIRE(batch);
    CHECK(host.TeamBox().size() == HostSession::kBoxSlots - 1);
    CHECK_FALSE(host.StoreInBox(0, 0x0201, 10));  // its place is held: it may come back
    REQUIRE(host.ReturnBoxGrants(1, batch->revision));
    CHECK(host.TeamBox().size() == HostSession::kBoxSlots);
    // Every id is its own.
    std::vector<std::uint8_t> ids;
    for (const auto& b : host.TeamBox()) ids.push_back(b.id);
    std::sort(ids.begin(), ids.end());
    CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
    CHECK(std::find(ids.begin(), ids.end(), 0) == ids.end());
}

TEST_CASE("ORGANIZE offers PUT IN TEAM BOX for a picked consumable and lists the box for either player to take out", "[online][online_box][menu]") {
    rmre5::online_stage_ui::ShopOrganizer organizer;
    organizer.open = true;
    inv::Inventory grid{};
    grid[0] = {0x0102, 12, 0, 0, true};
    grid[1] = {0x0201, 30, 0, 0, false};
    std::array<std::string, inv::kCells> names{"M92F", "HANDGUN AMMO"};
    REQUIRE(organizer.Update(grid, names, false, false, {}));
    auto view = ShopView();
    view.boxCount = 1;
    view.box[0] = {7, 0x0301, 1};
    organizer.SetBox(view);
    organizer.NameBox({{0x0301, {"Green Herb", "herb"}}});
    auto screen = organizer.Build("P1");
    // Nothing picked: the grid, the player's own storage's sign, the box's entry, BACK.
    REQUIRE(screen.items.size() == grid.size() + 3);
    CHECK(screen.items[grid.size() + 1].label == "Green Herb");
    CHECK(screen.items[grid.size() + 1].gameItem == 0x0301);
    CHECK(screen.items[grid.size() + 1].detail == "TEAM BOX  x1");
    CHECK_FALSE(screen.items[grid.size() + 1].locked);
    // The gun picked: no PUT IN TEAM BOX, and the box's entries wait.
    REQUIRE(organizer.Decide(0).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    CHECK(organizer.StoreIndex() < 0);
    CHECK(std::none_of(screen.items.begin(), screen.items.end(), [](const auto& i) { return i.key == "inventory:store"; }));
    REQUIRE(organizer.Decide(0).outcome == nativemenu::Outcome::Refresh);  // put back
    // The rounds picked: PUT IN TEAM BOX after SELL and MOVE TO STORAGE.
    organizer.info.prices[1] = 300;
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);
    screen = organizer.Build("P1");
    const int store = organizer.StoreIndex();
    REQUIRE(store == organizer.SellIndex() + 2);
    CHECK(screen.items[static_cast<std::size_t>(store)].key == "inventory:store");
    CHECK(screen.items[static_cast<std::size_t>(organizer.BoxIndex())].locked);  // the box waits while one is picked
    REQUIRE(organizer.Decide(store).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.storeRequest);
    CHECK(*organizer.storeRequest == 1);
    CHECK(organizer.storing);
    CHECK(organizer.Decide(organizer.BackIndex()).outcome == nativemenu::Outcome::Denied);  // waiting for the host
    CHECK(organizer.Build("P1").header == "INTO THE TEAM BOX");
    organizer.storeRequest.reset();
    organizer.BoxSettled(false, true, "");
    CHECK_FALSE(organizer.storing);
    CHECK(organizer.pick == -1);
    // The box's entry taken out: its id.
    REQUIRE(organizer.Decide(organizer.BoxIndex()).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(organizer.takeRequest);
    CHECK(*organizer.takeRequest == 7);
    CHECK(organizer.taking);
    organizer.takeRequest.reset();
    organizer.BoxSettled(true, false, "Your partner took it first.");
    CHECK(organizer.notice == "Your partner took it first.");
    // An empty box is one sign, not a choice.
    organizer.SetBox(ShopView());
    screen = organizer.Build("P1");
    CHECK(screen.items[static_cast<std::size_t>(organizer.BoxIndex())].key == "box:empty");
    CHECK(screen.items[static_cast<std::size_t>(organizer.BoxIndex())].locked);
    CHECK(organizer.Decide(organizer.BoxIndex()).outcome == nativemenu::Outcome::Denied);
}

// The 9 Dec tester logs (lobby 243750444682252): the guest put its only Flash Rounds (020F x6) in the box, then its nine Takes
// of them were refused as "There is no room for it in your inventory." with cells free: the grid's item rule knew only what
// the grid held and loadouts.json's equipment, and the launcher's other rounds and the herbs are in its values.
TEST_CASE("What the team box takes from the run's content comes back out: the launcher's Flash Rounds too", "[online][online_box]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const LoadoutConfig& loadouts = loaded.content->loadouts();
    CHECK(im::TeamBoxGivesBack(loadouts, 0x020F));
    // Every consumable the content names, in its equipment or its values (the box takes each one).
    int named = 0;
    for (const auto& item : loadouts.equipment)
        if (inv::ShopConsumable(item.game_item)) {
            ++named;
            CHECK(im::TeamBoxGivesBack(loadouts, static_cast<std::uint16_t>(item.game_item)));
        }
    for (const auto& value : loadouts.values)
        if (inv::ShopConsumable(value.game_item)) {
            ++named;
            CHECK(im::TeamBoxGivesBack(loadouts, static_cast<std::uint16_t>(value.game_item)));
        }
    CHECK(named >= 20);
    for (const std::uint16_t id : std::initializer_list<std::uint16_t>{0x0207, 0x0208, 0x020E, 0x0210, 0x0301, 0x0302, 0x0307})
        CHECK(im::TeamBoxGivesBack(loadouts, id));
    // Nothing the box refuses: a gun stays with its owner's run, an egg is no consumable of the box's.
    CHECK_FALSE(im::TeamBoxGivesBack(loadouts, 0x0102));
    CHECK_FALSE(im::TeamBoxGivesBack(loadouts, 0x0136));

    // The Take as the guest's grid planned it: 0202 x90 back in cell 1, the herb moved to cell 2, cells 3 and 8 free. The
    // capacity is the rule's for an item the grid does not hold (a new slot's 12 rounds), 0 for an item it does not know.
    inv::Inventory grid{};
    grid[0] = {0x0109, 12, 0, 0, true};
    grid[1] = {0x0202, 90, 0, 0, false};
    grid[2] = {0x0119, 6, 0, 0, false};
    grid[4] = {0x0106, 2, 0, 0, false};
    grid[5] = {0x0304, 1, 0, 0, false};
    grid[6] = {0x0201, 30, 0, 0, false};
    grid[7] = {0x0305, 1, 0, 0, false};
    const auto capacity = [](void* context, std::uint16_t id) -> std::uint16_t {
        return im::TeamBoxGivesBack(*static_cast<const LoadoutConfig*>(context), id) ? std::uint16_t{12} : std::uint16_t{0};
    };
    const auto plan = rmre5::online_stage::PlanRewardGrid(grid, {{0x020F, 6, "team_box"}}, capacity,
                                                          const_cast<LoadoutConfig*>(&loadouts));
    REQUIRE(plan);
    CHECK(plan->target[3] == inv::Cell{0x020F, 6, 0, 0, false});
    CHECK(plan->overflowCounts == std::vector<int>{0});
}
