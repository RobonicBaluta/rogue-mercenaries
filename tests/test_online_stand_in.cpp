// The online stand-in (adapters/re5/src/online_stand_in.h; 2026-12-21, the "Online: the next steps" workshop's T1 "guest"):
// a machine with dev "online_stand_in" answers the screens between arenas by itself.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/online_stage_ui.h"

namespace oi = rmre5::online_intermission;
namespace si = rmre5::stand_in;
using rmre5::online_stage_ui::ActionKind;
using rmre5::online_stage_ui::Model;
using rmre5::online_stage_ui::Phase;

namespace {
oi::View Shop(std::uint32_t revision) {
    oi::View view;
    view.epoch = 10; view.revision = revision; view.phase = oi::Phase::Shop; view.supplies = 900;
    view.count = 3; view.owner = "P2 - Sheva";
    view.rows[0] = {oi::Kind::Purchase, 7, true, "AMMO", "Goes straight into your inventory", "handgun_ammo", 40, 0x0201, 30};
    view.rows[1] = {oi::Kind::Reroll, 0, true, "NEW STOCK", "Replaces your current offers.", "", 100};
    view.rows[2] = {oi::Kind::LeaveShop, 0, true, "LEAVE SHOP", "Ready to vote for the next route."};
    return view;
}
oi::View Route(std::uint32_t revision, int partnerVote) {
    oi::View view;
    view.epoch = 10; view.revision = revision; view.phase = oi::Phase::Route; view.owner = "P2 - Sheva";
    view.count = 3;
    view.rows[0] = {oi::Kind::VoteRoute, 0, true, "Public Assembly", "Choose this arena"};
    view.rows[1] = {oi::Kind::VoteRoute, 1, false, "Village", "Outside the online test map pool."};
    view.rows[2] = {oi::Kind::VoteRoute, 2, true, "Prison", "Choose this arena"};
    view.partnerVote = partnerVote;
    return view;
}
oi::View Stop(int partnerVotePlusOne, bool mineIn) {
    oi::View view;
    view.epoch = 10; view.revision = 5; view.phase = oi::Phase::Stop; view.owner = "P2 - Sheva";
    view.count = 3;
    view.rows[0] = {oi::Kind::VoteStop, 0, !mineIn, "Leave", ""};
    view.rows[1] = {oi::Kind::VoteStop, 1, false, "Buy the map", "costs 5000 Naira"};  // this seat can't pay for it
    view.rows[2] = {oi::Kind::VoteStop, 2, !mineIn, "Fight for it", "50%"};
    view.stop.index = 3;
    view.stop.votes = {static_cast<std::uint8_t>(partnerVotePlusOne), static_cast<std::uint8_t>(mineIn ? 1 : 0)};  // P1 the partner
    return view;
}
std::array<rmre5::online_reward::Offer, rmre5::online_reward::kMaxChoices> Offers() {
    return {{{"item", "ammo", "AMMO X30", "Handgun ammunition", "Common"},
             {"perk", "speed", "SPEED", "Move faster", "Rare"},
             {"supplies", "supplies", "50 SUPPLIES", "", ""}}};
}
}  // namespace

TEST_CASE("The online stand-in answers each screen between arenas as a press would", "[online][stand_in]") {
    // The shop: leave it; a refined gun's element first.
    CHECK(si::Row(Shop(1), 1, 0) == 2);
    CHECK(si::Said(Shop(1), 1, 2) == "left the shop");
    auto element = Shop(1);
    element.count = 3;
    element.rows[0] = {oi::Kind::ChooseElement, 0, true, "FIRE", ""};
    element.rows[1] = {oi::Kind::ChooseElement, 1, true, "ICE", ""};
    element.rows[2] = {oi::Kind::ChooseElement, oi::kRandomElement, true, "RANDOM ELEMENT", ""};
    CHECK(si::Row(element, 1, 0) == 0);
    // A pick: its first open choice.
    oi::View pick;
    pick.phase = oi::Phase::Pick;
    pick.count = 2;
    pick.rows[0] = {oi::Kind::PickStop, 0, false, "SIG 556", ""};
    pick.rows[1] = {oi::Kind::PickStop, 1, true, "FIRST AID SPRAY", ""};
    CHECK(si::Row(pick, 0, 0) == 1);
    CHECK(si::Said(pick, 0, 1) == "took the stop's first pick: FIRST AID SPRAY");
    // The route: the partner's vote; none yet: wait, then after a minute the first open one; the partner's closed here: the first open.
    CHECK(si::Row(Route(2, 2), 1, 0) == 2);
    CHECK(si::Said(Route(2, 2), 1, 2) == "voted for the route Prison (the partner's vote)");
    CHECK(si::Row(Route(2, -1), 1, 5) == -1);
    CHECK(si::Row(Route(2, -1), 1, si::kPartnerWait) == 0);
    CHECK(si::Said(Route(2, -1), 1, 0) == "voted for the route Public Assembly (the first open one: no partner's vote after a minute)");
    CHECK(si::Row(Route(2, 1), 1, 0) == 0);  // Village is closed to this machine
    CHECK(si::Said(Route(2, 1), 1, 0) == "voted for the route Public Assembly (the first open one: the partner's pick can't be taken here)");
    // A "?" stop: the partner's vote from the stop's block (P1's, this machine being P2); its own vote in: nothing more.
    CHECK(si::Row(Stop(3, false), 1, 0) == 2);
    CHECK(si::Row(Stop(2, false), 1, 0) == 0);  // the partner bought the map this seat can't pay for
    CHECK(si::Row(Stop(0, false), 1, 0) == -1);
    CHECK(si::Row(Stop(0, false), 1, 61) == 0);
    CHECK(si::Row(Stop(3, true), 1, 0) == -1);
    // On the host's machine (P1) the partner's stop vote is P2's.
    auto host = Stop(0, false);
    host.owner = "P1 - Chris";
    host.stop.votes = {0, 3};
    CHECK(si::Row(host, 0, 0) == 2);
    host.stop.votes = {3, 0};  // its own vote's slot: not the partner's
    CHECK(si::Row(host, 0, 0) == -1);
    // A choice that failed twice is passed over.
    si::Tries tries;
    tries.Fail(oi::Kind::VoteStop, 2);
    CHECK(si::Row(Stop(3, false), 1, 0, tries) == 2);
    tries.Fail(oi::Kind::VoteStop, 2);
    CHECK(si::Row(Stop(3, false), 1, 0, tries) == 0);
    tries.Fail(oi::Kind::VoteStop, 0);
    tries.Fail(oi::Kind::VoteStop, 0);
    CHECK(si::Row(Stop(3, false), 1, 0, tries) == -1);
    CHECK(si::Row(Shop(1), 1, 0, tries) == 2);  // another kind's choice 0 is not the stop's
    // Nothing to answer: waiting, the next arena chosen, the run's end.
    for (const auto phase : {oi::Phase::Waiting, oi::Phase::Chosen, oi::Phase::Finished, oi::Phase::Unavailable, oi::Phase::BossLimit}) {
        auto view = Route(2, 2);
        view.phase = phase;
        CHECK(si::Row(view, 1, 100) == -1);
    }
}

TEST_CASE("The online stand-in takes a guest from the stage clear to the vote, each screen shown first", "[online][stand_in]") {
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    // The stage clear: shown for kDelay first, then it goes on.
    CHECK(ui.StandInTurn(100.0, true).empty());
    CHECK(ui.StandInTurn(101.0, true).empty());
    CHECK(ui.StandInTurn(101.6, true) == "went on from the stage clear");
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::ResultsReady);
    CHECK(ui.StandInTurn(110.0, true).empty());  // sent once: waits for the host
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    // The reward: the first one.
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    CHECK(ui.StandInTurn(111.0, true).empty());
    CHECK(ui.StandInTurn(112.6, true) == "took the first of 3 rewards: AMMO X30");
    REQUIRE(ui.PendingAction());
    CHECK(ui.PendingAction()->kind == ActionKind::ChooseReward);
    CHECK(ui.PendingAction()->choice == 0);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    // The shop: left.
    REQUIRE(ui.ShowIntermission(10, 1, Shop(1)));
    CHECK(ui.StandInTurn(113.0, true).empty());
    CHECK(ui.StandInTurn(114.6, true) == "left the shop");
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::LeaveShop);
    CHECK(ui.PendingIntermissionAction()->viewRevision == 1);
    const auto request = ui.PendingIntermissionAction()->request;
    // The route, before the partner's vote: nothing; once it comes, the same.
    auto route = Route(2, -1);
    route.acknowledged = request;
    route.receipt = oi::Receipt::Accepted;
    REQUIRE(ui.ShowIntermission(10, 1, route));
    CHECK_FALSE(ui.PendingIntermissionAction());
    CHECK(ui.StandInTurn(115.0, true).empty());
    CHECK(ui.StandInTurn(120.0, true).empty());
    auto voted = Route(3, 2);
    voted.acknowledged = request;
    voted.receipt = oi::Receipt::Accepted;
    REQUIRE(ui.ShowIntermission(10, 1, voted));
    CHECK(ui.StandInTurn(120.5, true).empty());  // the new revision shows for kDelay first
    CHECK(ui.StandInTurn(122.1, true) == "voted for the route Prison (the partner's vote)");
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::VoteRoute);
    CHECK(ui.PendingIntermissionAction()->choice == 2);
    CHECK(ui.StandInTurn(130.0, true).empty());  // in flight: nothing more
}

TEST_CASE("The online stand-in votes alone when the partner's vote never comes", "[online][stand_in]") {
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchResults, 0).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchRewards, 1).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 1, true));
    REQUIRE(ui.ShowIntermission(10, 1, Route(2, -1)));
    CHECK(ui.StandInTurn(0.0, true).empty());
    CHECK(ui.StandInTurn(30.0, true).empty());
    // A new revision of the same vote keeps its wait (the partner's shop moves on, the vote doesn't).
    REQUIRE(ui.ShowIntermission(10, 1, Route(3, -1)));
    CHECK(ui.StandInTurn(45.0, true).empty());
    CHECK(ui.StandInTurn(59.0, true).empty());
    CHECK(ui.StandInTurn(60.5, true) == "voted for the route Public Assembly (the first open one: no partner's vote after a minute)");
}

TEST_CASE("The online stand-in waits for its screen to be open before counting", "[online][stand_in]") {
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    // The clear pose holds the menu closed: nothing, however long.
    CHECK(ui.StandInTurn(100.0, false).empty());
    CHECK(ui.StandInTurn(104.0, false).empty());
    CHECK(ui.StandInTurn(105.0, true).empty());  // open from here
    CHECK(ui.StandInTurn(106.0, true).empty());
    CHECK(ui.StandInTurn(106.6, true) == "went on from the stage clear");
}

namespace {
// A guest at the vote of a "?" stop whose partner (P1) voted for choice 1, a choice that hands over an item.
void AtStop(Model& ui) {
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchResults, 0).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchRewards, 0).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    auto stop = Stop(2, false);
    stop.rows[1].enabled = true;  // "Give him a First Aid Spray": open whether or not this seat holds one
    stop.rows[1].title = "Give him a First Aid Spray";
    REQUIRE(ui.ShowIntermission(10, 1, stop));
}
}  // namespace

TEST_CASE("The online stand-in passes over a stop choice its machine holds back, instead of sending it forever", "[online][stand_in]") {
    Model ui;
    AtStop(ui);
    CHECK(ui.StandInTurn(0.0, true).empty());
    CHECK(ui.StandInTurn(1.6, true) == "voted for the stop's choice Give him a First Aid Spray (the partner's vote)");
    REQUIRE(ui.PendingIntermissionAction());
    // This machine holds no First Aid Spray: the game thread withdraws it (TickGuest's DeclineUnsentStop).
    REQUIRE(ui.DeclineUnsentStop(ui.PendingIntermissionAction()->request));
    CHECK(ui.StandInTurn(1.7, true) == "the last answer did not go through (held back on this machine); trying it again");
    CHECK(ui.StandInTurn(2.0, true).empty());  // kDelay again first
    CHECK(ui.StandInTurn(3.3, true) == "voted for the stop's choice Give him a First Aid Spray (the partner's vote)");
    REQUIRE(ui.DeclineUnsentStop(ui.PendingIntermissionAction()->request));
    CHECK(ui.StandInTurn(3.4, true) == "the last answer did not go through (held back on this machine); passing that choice over");
    CHECK(ui.StandInTurn(5.0, true) == "voted for the stop's choice Leave (the first open one: the partner's pick can't be taken here)");
    REQUIRE(ui.PendingIntermissionAction());
    CHECK(ui.PendingIntermissionAction()->kind == oi::Kind::VoteStop);
    CHECK(ui.PendingIntermissionAction()->choice == 0);
}

TEST_CASE("The online stand-in tries a refused vote again, then takes its next view", "[online][stand_in]") {
    Model ui;
    REQUIRE(ui.BeginResults(10, 1, 20, "CLEAR"));
    REQUIRE(ui.EnableIntermission(10, 1));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchResults, 0).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ConfirmResultsReady(10, 1, 20));
    REQUIRE(ui.SetOffers(10, 1, 30, Offers(), 3));
    REQUIRE(ui.Decide(rmre5::nativemenu::ScreenId::MatchRewards, 0).outcome == rmre5::nativemenu::Outcome::Refresh);
    REQUIRE(ui.ResolveReward(10, 1, 30, 0, true));
    REQUIRE(ui.ShowIntermission(10, 1, Route(2, 2)));
    CHECK(ui.StandInTurn(0.0, true).empty());
    CHECK(ui.StandInTurn(1.6, true) == "voted for the route Prison (the partner's vote)");
    const auto request = ui.PendingIntermissionAction()->request;
    // The host refuses it (a stale view): the next view says so and still offers the route.
    auto refused = Route(3, 2);
    refused.acknowledged = request;
    refused.receipt = oi::Receipt::Refused;
    REQUIRE(ui.ShowIntermission(10, 1, refused));
    CHECK_FALSE(ui.PendingIntermissionAction());
    CHECK(ui.StandInTurn(2.0, true).empty());
    CHECK(ui.StandInTurn(3.6, true) == "the last answer did not go through (the host refused it); trying it again");
    CHECK(ui.StandInTurn(5.2, true) == "voted for the route Prison (the partner's vote)");
    // Taken: the seat's view moves on, and nothing more is sent.
    auto waiting = Route(4, 2);
    waiting.phase = oi::Phase::Waiting;
    waiting.count = 0;
    waiting.rows = {};
    waiting.acknowledged = ui.PendingIntermissionAction()->request;
    waiting.receipt = oi::Receipt::Accepted;
    REQUIRE(ui.ShowIntermission(10, 1, waiting));
    CHECK(ui.StandInTurn(8.0, true).empty());
    CHECK(ui.StandInTurn(20.0, true).empty());
}
