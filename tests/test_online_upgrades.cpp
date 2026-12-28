// M11b B5, first step (2026-11-29): weapon upgrades and refines in the online shop, a refined gun's element choice, and
// the guns' upgrade steps each shop view carries to their owner.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string_view>

#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
#include "../adapters/re5/src/online_stage_reward_inventory.h"
#include "../adapters/re5/src/online_stage_ui.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5::online_run;
namespace im = rmre5::online_intermission;
namespace wire = rmre5::online_intermission::wire;
namespace nativemenu = rmre5::nativemenu;

namespace {

im::View UpgradeShop() {
    im::View v;
    v.epoch = 7; v.revision = 3; v.phase = im::Phase::Shop; v.supplies = 900;
    v.count = 2;
    v.rows[0] = {im::Kind::Upgrade, 4, true, "Upgrade M92F to Lv 3", "Damage from its level +8% now, +16% after"};
    v.rows[0].price = 600;
    v.rows[0].gameItem = 0x0101;
    v.rows[1] = {im::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Ready to vote for the next route."};
    v.gunStepCount = 2;
    v.gunSteps[0] = {0x01, 2};
    v.gunSteps[1] = {0x10, 1};
    return v;
}

im::View ElementChoiceView() {
    im::View v;
    v.epoch = 9; v.revision = 2; v.phase = im::Phase::Shop; v.count = 3;
    v.status = "Choose the element for M92F.";
    v.rows[0] = {im::Kind::ChooseElement, 0, true, "Incendiary", "hits set enemies on fire"};
    v.rows[0].quantity = im::ElementCode(static_cast<int>(Element::Incendiary), false);
    v.rows[1] = {im::Kind::ChooseElement, 1, true, "Storm", "a hit may stun the enemy and arc"};
    v.rows[1].quantity = im::ElementCode(static_cast<int>(Element::Shock), true);
    v.rows[2] = {im::Kind::ChooseElement, im::kRandomElement, true, "RANDOM ELEMENT", "Any element, each as likely."};
    for (std::size_t i = 0; i < v.count; ++i) v.rows[i].gameItem = 0x0101;
    return v;
}

bool RoundTrips(const im::View& v) {
    wire::Body body{};
    im::View back;
    return wire::EncodeBody(v, body) && wire::DecodeBody(body, v.epoch, v.revision, back) && back == v;
}

std::optional<im::Row> UpgradeRow(const im::View& v, std::string_view prefix) {
    for (std::size_t i = 0; i < v.count; ++i)
        if (v.rows[i].kind == im::Kind::Upgrade && v.rows[i].title.rfind(prefix, 0) == 0) return v.rows[i];
    return std::nullopt;
}

}  // namespace

TEST_CASE("online shop views carry upgrade rows and the guns' upgrade steps", "[online][online_intermission][online_upgrades]") {
    const auto shop = UpgradeShop();
    CHECK(RoundTrips(shop));
    wire::Body body{};
    REQUIRE(wire::EncodeBody(shop, body));
    CHECK(body[3] == 20);  // 20: a stop's loan (2026-12-28); 19: the Nightmare traits (2026-12-23); 18: the next arena's new enemies (2026-12-23); 17: the run map's way back to the shop (2026-12-22); format 14: the run end's seats (2026-12-21, L); 13: the run map and the run's end (2026-12-21); 12 the rows' tiers and guns (2026-12-20); 11 a "?" stop's block, 10 the maps as wire codes, 9 each seat's voted map, 8 the vote, 7 the box
    CHECK(body[wire::kGunStepsOffset] == 2);
    CHECK(body[wire::kGunStepsOffset + 1] == 0x01);
    CHECK(body[wire::kGunStepsOffset + 2] == 2);
    im::View back;
    auto old = body; old[3] = 4;  // a format 4 build's view is refused, not misread
    CHECK_FALSE(wire::DecodeBody(old, shop.epoch, shop.revision, back));
    auto none = body; none[wire::kGunStepsOffset + 2] = 0;  // a listed gun with no step
    CHECK_FALSE(wire::DecodeBody(none, shop.epoch, shop.revision, back));
    auto beyond = body; beyond[wire::kGunStepsOffset + 1 + 2 * 2] = 0x05;  // a gun past the count
    CHECK_FALSE(wire::DecodeBody(beyond, shop.epoch, shop.revision, back));
    auto many = body; many[wire::kGunStepsOffset] = im::kMaxGunSteps + 1;
    CHECK_FALSE(wire::DecodeBody(many, shop.epoch, shop.revision, back));

    // An upgrade is for a gun (or none), never counted, catalogued, sold twice or offered outside the shop.
    auto bad = shop; bad.rows[0].quantity = 1;
    CHECK_FALSE(wire::ValidView(bad));
    bad = shop; bad.rows[0].gameItem = 0x0201;
    CHECK_FALSE(wire::ValidView(bad));
    bad = shop; bad.rows[0].catalogId = "m92f";
    CHECK_FALSE(wire::ValidView(bad));
    bad = shop; bad.rows[0].purchased = true;
    CHECK_FALSE(wire::ValidView(bad));
    bad.rows[0].enabled = false;
    CHECK(wire::ValidView(bad));
    bad = shop; bad.phase = im::Phase::Route;
    CHECK_FALSE(wire::ValidView(bad));
    bad = shop; bad.gunSteps[1].steps = 61;
    CHECK_FALSE(wire::ValidView(bad));
    bad = shop; bad.gunSteps[1].gun = 0;
    CHECK_FALSE(wire::ValidView(bad));

    // Its action carries no inventory: nothing is delivered.
    im::Action buy{7, 3, 1, im::Kind::Upgrade, 4, 0};
    CHECK(wire::ValidAction(buy));
    buy.inventoryRevision = 1;
    CHECK_FALSE(wire::ValidAction(buy));
    CHECK(im::CommandFor(im::Kind::Upgrade) == CommandKind::Purchase);
    CHECK(im::CommandFor(im::Kind::ChooseElement) == CommandKind::ChooseElement);
}

TEST_CASE("an online element choice names the two offered and a random one", "[online][online_intermission][online_upgrades]") {
    const auto v = ElementChoiceView();
    CHECK(RoundTrips(v));
    CHECK(im::ElementOf(v.rows[1].quantity) == static_cast<int>(Element::Shock));
    CHECK(im::EvolvedElement(v.rows[1].quantity));
    CHECK_FALSE(im::EvolvedElement(v.rows[0].quantity));
    auto bad = v; bad.rows[2].quantity = im::ElementCode(0, false);  // the random one names none
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.rows[0].quantity = 0;  // an offered one names its element
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.rows[0].quantity = im::ElementCode(5, false);  // there is no sixth
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.rows[0].quantity |= 0x200;
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.rows[0].choice = 3;
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.rows[0].price = 10;
    CHECK_FALSE(wire::ValidView(bad));
    bad = v; bad.phase = im::Phase::Waiting;
    CHECK_FALSE(wire::ValidView(bad));
}

namespace {

// The fixture with game items on its guns, three elements, plenty of Naira, a sure refine in the shop; a host session
// past its first arena with both seats shopping.
std::unique_ptr<HostSession> HostAtShop() {
    auto sources = test::EditFixture([](auto&, auto& weapons, auto&, auto&, auto& economy) {
        weapons["weapons"][0]["game_item"] = 0x0101;  // the pistol
        weapons["weapons"][1]["game_item"] = 0x0110;  // the shotgun
        weapons["elements"] = nlohmann::json::array({
            {{"element", "incendiary"}, {"name", "Incendiary"}, {"description", "hits set enemies on fire"}, {"weight", 1},
             {"seconds", 3}, {"dps_fraction", 0.25}},
            {{"element", "shock"}, {"name", "Shock"}, {"description", "a hit may stun the enemy"}, {"weight", 1},
             {"chance", 0.3}, {"damage_fraction", 0.75}, {"radius", 650}, {"targets", 2}},
            {{"element", "cryo"}, {"name", "Cryo"}, {"description", "a hit may freeze the enemy"}, {"weight", 1},
             {"chance", 0.3}, {"seconds", 2}}});
        economy["run"]["starting_supplies"] = 5000;
        economy["supplies"]["per_kill"] = 0;
        economy["supplies"]["per_arena_clear"] = 0;
        economy["rewards"]["kind_weights"] = {{"perk", 1}, {"weapon", 0}, {"supplies", 0}};
        economy["weapon_rarity"]["uncommon"]["element_count"] = 1;
        economy["refine"] = {{"shop_chance", 1.0},
                             {"price", {{"common", 0}, {"uncommon", 400}, {"rare", 650}, {"epic", 1100}, {"legendary", 1600}}}};
    });
    sources.maps = R"({"schema_version":1,"maps":[{"id":"arena","name":"Arena","stage":0,
        "points":[[1000,0,0],[0,0,1000]],"roster":[{"class":"uEm10","weight":1}]}]})";
    auto session = std::make_unique<HostSession>(test::Load(sources), Profile{}, Capabilities::All());
    HostSession& host = *session;
    REQUIRE(host.Start({"alpha", ""}, {"beta", ""}, 42, 0, 1.0).ok());
    const std::vector<PlayerSpot> players{{0, {0, 0, 0}}, {1, {0, 0, 0}}};
    for (int t = 2; t < 200 && host.remaining(); ++t) {
        for (const auto& spawn : host.Tick(t, players)) {
            REQUIRE(host.Spawned(spawn.ticket));
            KillEvent kill; kill.now = t + 0.1; kill.enemy_class = spawn.unit_class; kill.by_player = true;
            REQUIRE(host.Killed(spawn.ticket, 0, kill).counted);
        }
    }
    REQUIRE(host.FinishArena(201).ok());
    for (int s : {0, 1}) {
        REQUIRE(host.ApplyCommand({s, 1, CommandKind::ResultsReady}).status.ok());
        REQUIRE(host.ApplyCommand({s, 2, CommandKind::ChooseReward, 0}).status.ok());
        if (const auto reward = host.PendingGrantsForSeat(s)) REQUIRE(host.AcknowledgeGrants(s, reward->revision));
    }
    return session;
}

}  // namespace

TEST_CASE("online upgrades and refines are bought in the host's run and reach their owner's view",
          "[online][online_intermission][online_upgrades]") {
    const auto session = HostAtShop();
    HostSession& host = *session;
    const int seat = GENERATE(0, 1);
    auto shop = im::RunView(host, seat, 203);
    REQUIRE(shop);
    REQUIRE(shop->phase == im::Phase::Shop);
    CHECK(shop->gunStepCount == 0);  // every gun at its first level
    const auto upgrade = UpgradeRow(*shop, "Upgrade ");
    REQUIRE(upgrade);
    REQUIRE(UpgradeRow(*shop, "Refine "));
    CHECK(upgrade->enabled);
    CHECK(upgrade->price > 0);
    CHECK((upgrade->gameItem == 0x0101 || upgrade->gameItem == 0x0110));
    const auto before = host.SnapshotForSeat(seat, 203)->supplies;

    std::uint32_t revision = 3;
    REQUIRE(host.ApplyCommand({seat, revision++, im::CommandFor(im::Kind::Upgrade), upgrade->choice}).status.ok());
    CHECK(host.SnapshotForSeat(seat, 204)->supplies == before - static_cast<std::int64_t>(upgrade->price));
    shop = im::RunView(host, seat, 204);
    REQUIRE(shop);
    // The upgraded gun's step for its owner, and its row bought.
    REQUIRE(shop->gunStepCount == 1);
    CHECK(shop->gunSteps[0].gun == (upgrade->gameItem & 0xFF));
    CHECK(shop->gunSteps[0].steps == 1);
    const auto bought = UpgradeRow(*shop, "Upgrade ");
    REQUIRE(bought);
    CHECK(bought->purchased);
    CHECK_FALSE(bought->enabled);
    CHECK(im::RunView(host, 1 - seat, 204)->gunStepCount == 0);  // the other player's guns are their own

    // A refine to Uncommon brings an element, chosen before anything else is sold.
    const auto refine = UpgradeRow(*shop, "Refine ");
    REQUIRE(refine);
    REQUIRE(host.ApplyCommand({seat, revision++, im::CommandFor(im::Kind::Upgrade), refine->choice}).status.ok());
    auto element = im::RunView(host, seat, 205);
    REQUIRE(element);
    REQUIRE(element->phase == im::Phase::Shop);
    REQUIRE(element->count == 3);
    for (std::size_t i = 0; i < element->count; ++i) CHECK(element->rows[i].kind == im::Kind::ChooseElement);
    CHECK(element->rows[2].choice == im::kRandomElement);
    CHECK(element->rows[2].quantity == 0);
    const int offered = im::ElementOf(element->rows[0].quantity);
    CHECK(offered >= 0);
    CHECK(offered < 3);
    CHECK(element->gunStepCount == 1);  // the steps ride along whatever the rows
    element->epoch = 1;
    element->revision = 1;
    CHECK(wire::ValidView(*element));
    // A choice out of range is refused before it takes a revision.
    CHECK_FALSE(host.ApplyCommand({seat, revision, CommandKind::ChooseElement, kRandomElementChoice + 1}).status.ok());
    const auto waiting = host.PendingElementChoice(seat);
    REQUIRE(waiting);
    CHECK_FALSE(host.PendingElementChoice(1 - seat));
    REQUIRE(host.ApplyCommand({seat, revision++, im::CommandFor(im::Kind::ChooseElement), 0}).status.ok());
    const auto gun = host.SeatWeapon(seat, waiting->instance_id);
    REQUIRE(gun);
    REQUIRE(gun->elements.size() == 1);
    CHECK(static_cast<int>(gun->elements[0]) == offered);
    CHECK_FALSE(host.PendingElementChoice(seat));
    shop = im::RunView(host, seat, 206);
    REQUIRE(shop);
    CHECK(shop->rows[0].kind != im::Kind::ChooseElement);
    CHECK(UpgradeRow(*shop, "Refine ")->purchased);
    // With no gun waiting, an element choice is refused.
    CHECK_FALSE(host.ApplyCommand({seat, revision++, CommandKind::ChooseElement, 0}).status.ok());
}

TEST_CASE("the online shop shows upgrades as solo does and a refined gun's element first",
          "[online][online_stage_ui][online_upgrades]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    rmre5::online_stage_ui::Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    ui.SetArenaContext(loaded.content, "P2 - Sheva", 1, "");
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchResults, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices> offers{{{"supplies", "supplies", "50 SUPPLIES", "", ""}}};
    REQUIRE(ui.SetOffers(10, 1, 30, offers, 1));
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchRewards, 0).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));

    auto view = UpgradeShop();
    view.epoch = 10;
    REQUIRE(ui.ShowIntermission(10, 1, view));
    auto screen = ui.Build(nativemenu::ScreenId::MatchShop);
    REQUIRE(screen.items.size() == 3);  // the upgrade, ORGANIZE, LEAVE SHOP
    CHECK(screen.items[0].label == "UPGRADE M92F");
    CHECK(screen.items[0].level == "LV 2 > 3");
    CHECK(screen.items[0].category == "UPGRADES");
    CHECK(screen.items[0].icon == "star");
    CHECK(screen.items[0].price == 600);
    CHECK_FALSE(screen.items[0].locked);
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 0).outcome == nativemenu::Outcome::Refresh);
    const auto pending = ui.PendingIntermissionAction();
    REQUIRE(pending);
    CHECK(pending->kind == im::Kind::Upgrade);
    CHECK(pending->choice == 4);

    auto choice = ElementChoiceView();
    choice.epoch = 10;
    choice.revision = view.revision + 1;
    choice.acknowledged = pending->request;
    choice.receipt = im::Receipt::Accepted;
    REQUIRE(ui.ShowIntermission(10, 1, choice));
    CHECK_FALSE(ui.PendingIntermissionAction());
    screen = ui.Build(nativemenu::ScreenId::MatchShop);
    CHECK(screen.header == "CHOOSE AN ELEMENT");
    REQUIRE(screen.items.size() == 3);  // no ORGANIZE until it is chosen
    CHECK(screen.items[0].label == "INCENDIARY   INFERNO AT LEGENDARY");
    CHECK(screen.items[0].help == "Hits set enemies on fire.");
    CHECK(screen.items[0].color == rmre5::intermission::ElementColour(Element::Incendiary));
    CHECK(screen.items[1].label == "STORM");  // already Legendary: the evolved one
    CHECK(screen.items[2].label == "RANDOM ELEMENT");
    REQUIRE(ui.Decide(nativemenu::ScreenId::MatchShop, 2).outcome == nativemenu::Outcome::Refresh);
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == im::Kind::ChooseElement);
    CHECK(ui.PendingIntermissionAction()->choice == im::kRandomElement);
}

// M11b B5, second step: guns in the online shop and as rewards.
TEST_CASE("a gun is delivered online as one new record with its full magazine", "[online][online_reward_grid][online_upgrades]") {
    using namespace rmre5::online_stage;
    using rmre5::online_inventory::Inventory;
    const auto capacity = [](void*, std::uint16_t item) -> std::uint16_t {
        return item == 0x0110 ? 8 : item == 0x0102 ? 15 : item == 0x0201 ? 50 : item == 0x0106 ? 5 : 0;
    };
    Inventory before{};
    before[0] = {0x0102, 12, 0x05000000, 0, true};
    before[1] = {0x0201, 30, 0, 0, false};
    before[2] = {0x0106, 2, 0, 0, false};
    // A gun not held: a free cell, its magazine full, the grant (one gun) placed.
    const auto plan = PlanRewardGrid(before, {{0x0110, 1, "shop"}}, capacity);
    REQUIRE(plan);
    CHECK(plan->target[3] == rmre5::online_inventory::Cell{0x0110, 8, 0, 0, false});
    CHECK(plan->overflowCounts == std::vector<int>{0});
    for (std::size_t i = 0; i < 3; ++i) CHECK(plan->target[i] == before[i]);
    // The owner's rebase of that addition makes the same gun.
    const auto additions = RewardAdditions(before, plan->target);
    REQUIRE(additions);
    REQUIRE(additions->size() == 1);
    CHECK((*additions)[0].item == 0x0110);
    CHECK((*additions)[0].count == 8);
    const auto rebased = PlanRewardGrid(before, {{0x0110, (*additions)[0].count, "shop"}}, capacity);
    REQUIRE(rebased);
    CHECK(rebased->target == plan->target);
    CHECK(rebased->overflowCounts == std::vector<int>{0});
    // A gun already held is never a second copy, nor its rounds; a full grid takes none.
    const auto held = PlanRewardGrid(before, {{0x0102, 1, "reward"}}, capacity);
    REQUIRE(held);
    CHECK(held->target == before);
    CHECK(held->overflowCounts == std::vector<int>{1});
    auto full = before;
    for (std::size_t i = 3; i < full.size(); ++i) full[i] = {static_cast<std::uint16_t>(0x0300 + i), 1, 0, 0, false};
    const auto none = PlanRewardGrid(full, {{0x0110, 1, "shop"}}, capacity);
    REQUIRE(none);
    CHECK(none->target == full);
    CHECK(none->overflowCounts == std::vector<int>{1});
    // A grenade (the weapon group's, a consumable) still stacks as before.
    const auto grenades = PlanRewardGrid(before, {{0x0106, 2, "shop"}}, capacity);
    REQUIRE(grenades);
    CHECK(grenades->target[2].count == 4);
}

TEST_CASE("the online shop sells a gun the seat lacks as one of its item", "[online][online_intermission][online_upgrades]") {
    const auto session = HostAtShop();
    HostSession& host = *session;
    // Beta starts with the pistol only: the shotgun is for sale, as a purchase of one of its item.
    auto shop = im::RunView(host, 1, 203);
    REQUIRE(shop);
    std::optional<im::Row> gun;
    for (std::size_t i = 0; i < shop->count; ++i)
        if (shop->rows[i].kind == im::Kind::Purchase && shop->rows[i].gameItem == 0x0110) gun = shop->rows[i];
    REQUIRE(gun);
    CHECK(gun->quantity == 1);
    CHECK(gun->catalogId == "shotgun");
    CHECK(gun->enabled);
    shop->epoch = 1;
    shop->revision = 1;
    CHECK(wire::ValidView(*shop));
    const auto preview = host.PreviewShopItem(1, gun->choice);
    REQUIRE(preview);
    CHECK(preview->game_item == 0x0110);
    CHECK(preview->count == 1);
    REQUIRE(host.ApplyCommand({1, 3, im::CommandFor(im::Kind::Purchase), gun->choice}).status.ok());
    const auto batch = host.PendingGrantsForSeat(1);
    REQUIRE(batch);
    REQUIRE(batch->items.size() == 1);
    CHECK(batch->items[0].game_item == 0x0110);
    CHECK(batch->items[0].count == 1);
    CHECK(batch->items[0].source == "shop");
    const auto run = host.SnapshotForSeat(1, 204);
    REQUIRE(run);
    CHECK(std::any_of(run->weapons.begin(), run->weapons.end(), [](const auto& w) { return w.base_id == "shotgun"; }));
    if (GENERATE(false, true)) {
        // Its delivery could not finish: the price back, and the gun out of the run (it never reached the grid).
        REQUIRE(host.RefundShopGrants(1, batch->revision, static_cast<std::int64_t>(gun->price)));
        const auto refunded = host.SnapshotForSeat(1, 205);
        REQUIRE(refunded);
        CHECK(refunded->supplies == run->supplies + static_cast<std::int64_t>(gun->price));
        CHECK_FALSE(std::any_of(refunded->weapons.begin(), refunded->weapons.end(), [](const auto& w) { return w.base_id == "shotgun"; }));
        return;
    }
    REQUIRE(host.AcknowledgeGrants(1, batch->revision));
    // Bought: the row stays, not for sale again.
    shop = im::RunView(host, 1, 204);
    REQUIRE(shop);
    bool sold = false;
    for (std::size_t i = 0; i < shop->count; ++i)
        if (shop->rows[i].gameItem == 0x0110) sold = shop->rows[i].purchased && !shop->rows[i].enabled;
    CHECK(sold);
}

// 2026-11-29, the user: "can't combine ammo with weapons in organize like in real game organize".
TEST_CASE("the online shop's organizer says rounds load the gun that takes them", "[online][online_stage_ui][online_upgrades]") {
    rmre5::online_stage_ui::ShopOrganizer organizer;
    organizer.open = true;
    rmre5::online_inventory::Inventory grid{};
    grid[0] = {0x0102, 12, 0, 0, true};   // a handgun
    grid[1] = {0x0201, 30, 0, 0, false};  // its rounds
    grid[2] = {0x0203, 10, 0, 0, false};  // shells: not its rounds
    std::array<std::string, rmre5::online_inventory::kCells> names{"M92F", "HANDGUN AMMO", "SHOTGUN SHELLS"};
    rmre5::online_stage_ui::OrganizerCellInfo info;
    info.ammo = {0x0201};
    REQUIRE(organizer.Update(grid, names, false, false, {}, info));
    REQUIRE(organizer.Build("P1").items.size() == grid.size() + 3);  // shown before it can be picked (the grid, YOUR STORAGE, TEAM BOX, BACK)
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);  // the rounds picked
    auto screen = organizer.Build("P1");
    CHECK(screen.items[0].help == "Load the gun with the rounds.");
    CHECK(screen.items[2].help == "Swap the two items.");
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);  // put back
    organizer.Build("P1");
    REQUIRE(organizer.Decide(0).outcome == nativemenu::Outcome::Refresh);  // the gun picked
    screen = organizer.Build("P1");
    CHECK(screen.items[1].help == "Load the gun with the rounds.");
    CHECK(screen.items[2].help == "Swap the two items.");
    REQUIRE(organizer.Decide(1).outcome == nativemenu::Outcome::Refresh);  // the move goes to the owner's machine
    REQUIRE(organizer.move);
    CHECK(organizer.move->from == 0);
    CHECK(organizer.move->to == 1);
}
