// M11b B5, first step (2026-11-29): weapon upgrades and refines in the online shop, a refined gun's element choice, and
// the guns' upgrade steps each shop view carries to their owner.
#include <catch_amalgamated.hpp>

#include <algorithm>
#include <optional>
#include <string_view>

#include "../adapters/re5/src/online_intermission_codec.h"
#include "../adapters/re5/src/online_intermission_run.h"
#include "../adapters/re5/src/online_run_session.h"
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
    CHECK(body[3] == 5);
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

TEST_CASE("online upgrades and refines are bought in the host's run and reach their owner's view",
          "[online][online_intermission][online_upgrades]") {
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
    HostSession host(test::Load(sources), {}, Capabilities::All());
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
    CHECK_FALSE(host.ApplyCommand({seat, revision, CommandKind::ChooseElement, 3}).status.ok());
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
    std::array<rmre5::online_reward::Offer, 3> offers{{{"supplies", "supplies", "50 SUPPLIES", "", ""}}};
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
