// Local co-op (ROADMAP M10, F1): a run with a seat per player. Each seat has its own character,
// build, loadout, perks, weapons, rewards and shop; the seed, run map, route and supplies are the
// players' together.
#include <algorithm>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <catch_amalgamated.hpp>

#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;

namespace {

// Both seats choose their first reward and leave their shop, then the first route is taken and the
// next arena begins at `t`.
void NextArenaTogether(RunController& rc, double t) {
    REQUIRE(rc.ContinueToRewards().ok());
    for (int seat = 0; seat < rc.SeatCount(); ++seat) {
        SeatScope s(rc, seat);
        REQUIRE(s.ok());
        if (!rc.state().reward_offer.empty()) REQUIRE(rc.ChooseReward(0).ok());
    }
    if (rc.state().phase != Phase::Shop) return;  // the run ended on its last arena
    for (int seat = 0; seat < rc.SeatCount(); ++seat) {
        SeatScope s(rc, seat);
        REQUIRE(rc.LeaveShop().ok());
    }
    REQUIRE(rc.state().phase == Phase::RouteSelection);
    REQUIRE(rc.ChooseRoute(0).ok());
    REQUIRE(rc.BeginArena(t).ok());
}

}  // namespace

TEST_CASE("co-op: each seat has its own character, weapons and perks", "[run]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.SeatCount() == 1);
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    CHECK(h.rc.SeatCount() == 2);
    CHECK(h.rc.ActiveSeat() == 0);
    CHECK(h.rc.state().character_id == "alpha");
    const std::size_t alpha_weapons = h.rc.state().weapons.size();
    std::set<std::string> ids;
    for (const WeaponInstance& w : h.rc.state().weapons) ids.insert(w.instance_id);
    {
        SeatScope seat(h.rc, 1);
        REQUIRE(seat.ok());
        CHECK(h.rc.ActiveSeat() == 1);
        CHECK(h.rc.state().character_id == "beta");
        CHECK(h.rc.state().perks.count("beta_passive") == 1);  // beta's own trait
        CHECK_FALSE(h.rc.state().weapons.empty());
        for (const WeaponInstance& w : h.rc.state().weapons) CHECK(ids.insert(w.instance_id).second);  // ids never shared
        const RunSnapshot snap = h.rc.Snapshot(0.0);
        CHECK(snap.seat == 1);
        CHECK(snap.seat_count == 2);
        CHECK(snap.character_id == "beta");
    }
    CHECK(h.rc.ActiveSeat() == 0);
    CHECK(h.rc.state().character_id == "alpha");
    CHECK(h.rc.state().perks.count("beta_passive") == 0);
    CHECK(h.rc.state().weapons.size() == alpha_weapons);
    CHECK(h.sink.Count(EventType::PlayerJoined) == 1);
    bool seated = false;
    for (const Event& e : h.sink.events) {
        if (e.type != EventType::PlayerJoined) continue;
        const FieldValue* seat = e.Find("seat");
        seated = seat != nullptr && std::get<std::int64_t>(*seat) == 1;
    }
    CHECK(seated);
    CHECK(h.rc.ActivateSeat(2).code == ErrorCode::InvalidIndex);
}

TEST_CASE("co-op: a player joins before the first arena, gated like StartRun, up to the limit", "[run]") {
    test::Harness none;
    CHECK(none.rc.AddSeat("alpha", "").code == ErrorCode::NoActiveRun);

    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.AddSeat("gamma", "").code == ErrorCode::Locked);
    CHECK(h.rc.AddSeat("delta", "").code == ErrorCode::Disabled);
    CHECK(h.rc.AddSeat("nobody", "").code == ErrorCode::UnknownId);
    REQUIRE(h.rc.AddSeat("alpha", "").ok());  // the same character twice is the game's to allow
    CHECK(h.rc.AddSeat("beta", "").code == ErrorCode::NotEligible);  // two players: the limit

    test::Harness late;
    REQUIRE(late.rc.StartRun("alpha", 7).ok());
    test::ClearArena(late.rc, 0.0);
    CHECK(late.rc.AddSeat("beta", "").code == ErrorCode::WrongPhase);
}

TEST_CASE("co-op: the shop opens once every player chose, the route once every player left it", "[run]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 8).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    CHECK(h.rc.state().phase == Phase::RewardSelection);  // beta has not chosen yet
    CHECK(h.rc.ChooseReward(0).code == ErrorCode::AlreadyChosen);
    {
        SeatScope beta(h.rc, 1);
        CHECK_FALSE(h.rc.state().reward_offer.empty());
        CHECK_FALSE(h.rc.state().reward_chosen);
        REQUIRE(h.rc.ChooseReward(0).ok());
    }
    REQUIRE(h.rc.state().phase == Phase::Shop);
    CHECK_FALSE(h.rc.ShopOffers().empty());
    {
        SeatScope beta(h.rc, 1);
        CHECK_FALSE(h.rc.ShopOffers().empty());  // beta's own shop
    }
    REQUIRE(h.rc.LeaveShop().ok());
    CHECK(h.rc.state().phase == Phase::Shop);  // beta is still shopping
    CHECK(h.rc.Snapshot(0.0).shop_done);
    CHECK(h.rc.Purchase(0).code == ErrorCode::WrongPhase);  // alpha left
    {
        SeatScope beta(h.rc, 1);
        CHECK_FALSE(h.rc.Snapshot(0.0).shop_done);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    CHECK(h.rc.state().phase == Phase::RouteSelection);

    // The run map's way back (2026-12-22): one player back in their shop, the other still on the map; the route once both
    // left again.
    {
        SeatScope beta(h.rc, 1);
        REQUIRE(h.rc.ReturnToShop().ok());
        CHECK(h.rc.CanShop());
        CHECK_FALSE(h.rc.Snapshot(0.0).shop_done);
    }
    CHECK(h.rc.state().phase == Phase::Shop);
    CHECK_FALSE(h.rc.CanShop());  // alpha stays out of it
    CHECK(h.rc.Snapshot(0.0).shop_done);
    CHECK(h.rc.ChooseRoute(0).code == ErrorCode::WrongPhase);
    {
        SeatScope beta(h.rc, 1);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    CHECK(h.rc.state().phase == Phase::RouteSelection);
    REQUIRE(h.rc.ChooseRoute(0).ok());
}

TEST_CASE("co-op: the players' shops and rewards hold different things", "[run]") {
    // 2026-11-22, the user: "stores and rewards should be separated for each player, I saw we get the same
    // things in the store". Every seat has its own offer, and what one is offered the other is not (the
    // shop's heal, reroll and a held gun's upgrade aside), with the shipped content, over a few seeds.
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    int compared = 0;
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        test::Harness h(r.content);
        REQUIRE(h.rc.StartRun("chris", seed).ok());
        REQUIRE(h.rc.AddSeat("sheva", "").ok());
        test::ClearArena(h.rc, 1.0);
        const auto keys = [&](int seat, bool rewards) {
            SeatScope sc(h.rc, seat);
            std::set<std::string> out;
            if (rewards) {
                for (const RewardChoice& c : h.rc.state().reward_offer) {
                    if (c.kind == RewardKind::Weapon) out.insert("weapon:" + c.weapon.base_id);
                    if (c.kind == RewardKind::Perk) out.insert("perk:" + c.perk_id);
                    if (c.kind == RewardKind::Item) out.insert("item:" + c.item_id);
                }
            } else {
                for (const ShopOffer& o : h.rc.state().shop_offers) {
                    if (o.kind == ShopOfferKind::Weapon) out.insert("weapon:" + o.weapon.base_id);
                    if (o.kind == ShopOfferKind::Perk) out.insert("perk:" + o.perk_id);
                    if (o.kind == ShopOfferKind::Item) out.insert("item:" + o.item_id);
                }
            }
            return out;
        };
        INFO("seed " << seed);
        const auto rewardsA = keys(0, true), rewardsB = keys(1, true);
        for (const std::string& k : rewardsA) CHECK(rewardsB.count(k) == 0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (int seat = 0; seat < 2; ++seat) {
            SeatScope sc(h.rc, seat);
            if (!h.rc.state().reward_offer.empty()) REQUIRE(h.rc.ChooseReward(0).ok());
        }
        if (h.rc.state().phase != Phase::Shop) continue;
        const auto shopA = keys(0, false), shopB = keys(1, false);
        for (const std::string& k : shopA) CHECK(shopB.count(k) == 0);
        compared += !shopA.empty() && !shopB.empty() ? 1 : 0;
    }
    CHECK(compared > 0);
}

TEST_CASE("co-op: a perk pays each player who has it", "[run]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 8).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    REQUIRE(h.rc.DevGrantPerk("stocker").ok());
    {
        SeatScope beta(h.rc, 1);
        REQUIRE(h.rc.DevGrantPerk("stocker").ok());
    }
    const std::size_t before = h.sink.events.size();
    test::ClearArena(h.rc, 0.0);
    int paid = 0;
    for (std::size_t i = before; i < h.sink.events.size(); ++i) {
        const Event& e = h.sink.events[i];
        const FieldValue* reason = e.Find("reason");
        if (e.type == EventType::CurrencyChanged && reason != nullptr && std::get<std::string>(*reason) == "stocker") ++paid;
    }
    CHECK(paid == 2);
}

TEST_CASE("co-op: a player down comes back next arena; the run fails when both are down", "[run]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 9).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    {
        SeatScope beta(h.rc, 1);
        REQUIRE(h.rc.OnPlayerDied(5.0).ok());
        CHECK(h.rc.Snapshot(5.0).seat_down);
    }
    CHECK(h.rc.SeatDown(1));
    CHECK_FALSE(h.rc.SeatDown(0));
    CHECK(h.rc.state().phase == Phase::ArenaActive);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 6.0);
    REQUIRE(h.rc.CompleteArena(30.0).ok());
    NextArenaTogether(h.rc, 40.0);
    CHECK_FALSE(h.rc.SeatDown(1));
    CHECK(h.rc.ConsumeRevivedSeats() == std::vector<int>{1});
    CHECK(h.rc.ConsumeRevivedSeats().empty());
    {
        SeatScope beta(h.rc, 1);
        REQUIRE(h.rc.OnPlayerDied(45.0).ok());
    }
    CHECK(h.rc.state().phase == Phase::ArenaActive);
    REQUIRE(h.rc.OnPlayerDied(46.0).ok());  // alpha too
    CHECK(h.rc.state().phase == Phase::RunFailed);
    REQUIRE(h.rc.EndRun().ok());
    CHECK(h.rc.SeatCount() == 0);
    CHECK(h.rc.ActiveSeat() == 0);
}

TEST_CASE("co-op: more enemies an arena", "[run]") {
    test::Harness solo;
    REQUIRE(solo.rc.StartRun("alpha", 9).ok());
    REQUIRE(solo.rc.BeginArena(0.0).ok());
    const int solo_budget = solo.rc.state().arenas.back().budget;

    test::Harness duo;
    REQUIRE(duo.rc.StartRun("alpha", 9).ok());
    REQUIRE(duo.rc.AddSeat("beta", "").ok());
    REQUIRE(duo.rc.BeginArena(0.0).ok());
    CHECK(duo.rc.state().arenas.back().budget ==
          static_cast<int>(std::lround(solo_budget * duo.rc.content().economy().coop.enemy_mult)));
    CHECK(duo.rc.state().arenas.back().budget > solo_budget);
}

// The Fewer Enemies Online workshop (2026-12-20; the user, 19 Dec: "lower the amount of enemies in online by a bit"): both
// numbers a fifth lower, x2.0 an arena and x1.5 at once, split screen and online alike (one co-op number). Their 19 Dec online
// run's arena 1 had 50 and up to 11 at once; now 40 and 9 (solo: 20 and 6).
TEST_CASE("co-op's shipped numbers: twice a solo arena's enemies and 1.5 times as many at once", "[run][coop]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    CHECK(loaded.content->economy().coop.enemy_mult == 2.0);
    CHECK(loaded.content->economy().coop.alive_mult == 1.5);

    const auto first = [&](bool two) {
        test::Harness h(loaded.content);
        h.rc.SetMapStage(0);  // Public Assembly: 12 at once on its own
        REQUIRE(h.rc.StartRun("chris", 9).ok());
        if (two) REQUIRE(h.rc.AddSeat("sheva", "").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.director() != nullptr);
        return std::pair<int, int>{h.rc.state().arenas.back().budget, h.rc.director()->alive_cap()};
    };
    const auto [soloBudget, soloCap] = first(false);
    const auto [duoBudget, duoCap] = first(true);
    CHECK(soloBudget == 20);  // the Patrol
    CHECK(soloCap == 6);      // threat level 1's cap, under the map's 12
    CHECK(duoBudget == 40);
    CHECK(duoCap == 9);       // 6 x 1.5, under the map's 18
}

// Three and four players online (the 4 player online workshop, answered 2026-12-29): three x2.5 an arena and x1.75 at once,
// four x3.0 and x2.0; a pair keeps x2.0 and x1.5.
TEST_CASE("co-op: three and four players take their group's numbers", "[run][coop]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    for (const std::string& e : loaded.errors) UNSCOPED_INFO(e);
    REQUIRE(loaded.ok());
    const EconomyConfig::Coop& coop = loaded.content->economy().coop;
    CHECK(coop.max_players == 4);
    CHECK(coop.For(2).enemy_mult == 2.0);
    CHECK(coop.For(2).alive_mult == 1.5);
    CHECK(coop.For(2).boss_hp_mult == 1.6);
    CHECK(coop.For(3).enemy_mult == 2.5);
    CHECK(coop.For(3).alive_mult == 1.75);
    CHECK(coop.For(3).boss_hp_mult == 2.1);
    CHECK(coop.For(4).enemy_mult == 3.0);
    CHECK(coop.For(4).alive_mult == 2.0);
    CHECK(coop.For(4).boss_hp_mult == 2.6);
    CHECK(coop.For(1).enemy_mult == 2.0);  // a pair's below two (callers apply them to two or more only)

    const auto first = [&](int players) {
        test::Harness h(loaded.content);
        h.rc.SetMapStage(0);  // Public Assembly: 12 at once on its own
        REQUIRE(h.rc.StartRun("chris", 9).ok());
        const char* more[] = {"sheva", "chris", "sheva"};
        for (int i = 1; i < players; ++i) REQUIRE(h.rc.AddSeat(more[i - 1], "").ok());
        REQUIRE(h.rc.SeatCount() == players);
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.director() != nullptr);
        return std::pair<int, int>{h.rc.state().arenas.back().budget, h.rc.director()->alive_cap()};
    };
    const auto [duoBudget, duoCap] = first(2);
    const auto [trioBudget, trioCap] = first(3);
    const auto [fourBudget, fourCap] = first(4);
    CHECK(duoBudget == 40);
    CHECK(duoCap == 9);
    CHECK(trioBudget == 50);   // the Patrol's 20 x 2.5
    CHECK(trioCap == 11);      // threat level 1's 6 x 1.75, rounded
    CHECK(fourBudget == 60);   // 20 x 3.0
    CHECK(fourCap == 12);      // 6 x 2.0
}

TEST_CASE("co-op: a fifth player is refused, four join", "[run][coop]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    test::Harness h(loaded.content);
    REQUIRE(h.rc.StartRun("chris", 7).ok());
    REQUIRE(h.rc.AddSeat("sheva", "").ok());
    REQUIRE(h.rc.AddSeat("chris", "").ok());
    REQUIRE(h.rc.AddSeat("sheva", "").ok());
    CHECK(h.rc.SeatCount() == 4);
    CHECK(h.rc.AddSeat("chris", "").code == ErrorCode::NotEligible);
}

TEST_CASE("co-op: each group size's starting Naira is split between its players", "[run][coop]") {
    ContentLoadResult loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const std::int64_t start = loaded.content->economy().run.starting_supplies;
    REQUIRE(start > 0);
    const auto purse = [&](int players) {
        RunControllerOptions options;
        options.capabilities = Capabilities::All();
        options.own_wallets = true;
        options.wallet_players = players;
        RunController rc(loaded.content, Profile{}, options);
        REQUIRE(rc.StartRun("chris", 7).ok());
        const std::int64_t loadout = std::max<std::int64_t>(rc.state().loadout.budget - rc.state().loadout.spent, 0) +
                                     std::max<std::int64_t>(rc.state().character.build.starting_supplies, 0);
        return rc.state().supplies.balance() - loadout;
    };
    CHECK(purse(2) == start / 2);
    CHECK(purse(3) == (start + 2) / 3);
    CHECK(purse(4) == start / 4);
}

TEST_CASE("co-op: the groups' numbers are checked when loaded", "[content][coop]") {
    const auto errors = [](const std::function<void(nlohmann::json&)>& edit) {
        std::vector<std::string> read;
        ContentSources src = ReadContentSources(test::ConfigDir(), &read);
        REQUIRE(read.empty());
        nlohmann::json eco = nlohmann::json::parse(src.economy);
        edit(eco["coop"]);
        src.economy = eco.dump();
        const ContentLoadResult r = Content::LoadFromStrings(src);
        std::string all;
        for (const std::string& e : r.errors) all += e + "\n";
        return all;
    };
    CHECK(errors([](nlohmann::json&) {}).empty());
    CHECK(errors([](nlohmann::json& c) { c["groups"][0]["players"] = 5; }).find("players") != std::string::npos);
    CHECK(errors([](nlohmann::json& c) { c["groups"][1]["players"] = 3; }).find("listed twice") != std::string::npos);
    CHECK(errors([](nlohmann::json& c) { c["max_players"] = 3; }).find("more than max_players") != std::string::npos);
    CHECK(errors([](nlohmann::json& c) { c["max_players"] = 5; }).find("max_players") != std::string::npos);
    CHECK(errors([](nlohmann::json& c) { c["groups"][0].erase("enemy_mult"); }).find("enemy_mult") != std::string::npos);
    CHECK(errors([](nlohmann::json& c) { c["groups"] = 3; }).find("groups") != std::string::npos);
}

TEST_CASE("co-op: the route vote goes to the most votes, a tie drawn among the tied", "[run][coop]") {
    const auto drawn = [](std::vector<int> picks) {
        std::set<int> seen;
        for (int i = 0; i < 200; ++i) seen.insert(ResolveRouteVote(picks));
        return seen;
    };
    CHECK(drawn({2, 2}) == std::set<int>{2});
    CHECK(drawn({0, 1}) == std::set<int>{0, 1});           // a pair that disagrees: drawn, as before
    CHECK(drawn({1, 1, 0}) == std::set<int>{1});           // three: two against one
    CHECK(drawn({0, 1, 2}) == std::set<int>{0, 1, 2});     // three ways: drawn among all three
    CHECK(drawn({2, 0, 2, 1}) == std::set<int>{2});        // four: two against one each
    CHECK(drawn({0, 1, 1, 0}) == std::set<int>{0, 1});     // two against two: drawn between them
    CHECK(drawn({0, 0, 0, 1}) == std::set<int>{0});
    CHECK(ResolveRouteVote(std::vector<int>{1, -1, 1}) == -1);  // a vote missing: not settled
    CHECK(ResolveRouteVote(std::vector<int>{}) == -1);
}

TEST_CASE("co-op: a finished run counts for both players' characters", "[run]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 10).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    double t = 0.0;
    REQUIRE(h.rc.BeginArena(t).ok());
    for (int guard = 0; guard < 20 && h.rc.state().phase == Phase::ArenaActive; ++guard) {
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 1.0);
        REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
        t += 100.0;
        NextArenaTogether(h.rc, t);
    }
    REQUIRE(h.rc.state().phase == Phase::RunComplete);
    REQUIRE(h.rc.EndRun().ok());
    const auto& as = h.rc.profile().stats.runs_completed_as;
    CHECK(as.count("alpha") == 1);
    CHECK(as.count("beta") == 1);
    CHECK(as.at("alpha") == 1);
    CHECK(as.at("beta") == 1);
}

// Two outfits of one game costume slot: the later player wears their own look beside the slot's (rm/costume_looks.h;
// 2026-12-07, the user: "the one that selected barry see 2 barry's and the one that selected Piers sees 2 Piers's"; before,
// one machine refused the pair and online each showed both players in its own player's look).
TEST_CASE("co-op: two outfits of one game costume slot are worn together", "[run]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    h.rc.SetInstalledModSkins({"ada_agent"});
    REQUIRE(h.rc.StartRun("sheva", 7, "sheva_bsaa").ok());
    const Status added = h.rc.AddSeat("ada", "ada_agent");  // Sheva BSAA's slot, Ada's mod file
    INFO(added.message);
    CHECK(added.ok());
    CHECK(h.rc.SeatCount() == 2);
}

// Piers (a mod in S.T.A.R.S. Barry's slot 16) with Barry, on one machine and online (2026-12-07: online the pair once
// stopped the arena at its start).
TEST_CASE("co-op: a run takes two outfits of one game costume slot, online or not", "[run][online]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    for (const bool online : {false, true}) {
        INFO("online " << online);
        RunControllerOptions options;
        options.online = online;
        RunController rc(r.content, open, options);
        rc.SetInstalledModSkins({"piers_retro"});
        REQUIRE(rc.StartRun("piers", 7, "piers_retro").ok());
        const Status added = rc.AddSeat("barry", "barry_stars");
        INFO(added.message);
        CHECK(added.ok());
    }
}

TEST_CASE("co-op: a suspended run goes on with both players, the fallen one back at the next arena", "[run][persistence]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 12).ok());
    REQUIRE(h.rc.AddSeat("beta", "").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    {
        SeatScope s(h.rc, 1);  // player 2 falls; player 1 clears the arena
        REQUIRE(h.rc.OnPlayerDied(5.0).ok());
    }
    test::KillN(h.rc, h.rc.RemainingEnemies(), 6.0);
    REQUIRE(h.rc.CompleteArena(7.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        if (!h.rc.state().reward_offer.empty()) REQUIRE(h.rc.ChooseReward(0).ok());
    }
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        REQUIRE(h.rc.LeaveShop().ok());
    }
    REQUIRE(h.rc.ChooseRoute(0).ok());
    // Saved with player 2's turn active: the top level is still player 1's.
    std::string ids[2], weapons[2];
    StringMap<int> perks[2];
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        ids[seat] = h.rc.state().character_id;
        weapons[seat] = h.rc.state().weapons.empty() ? "" : h.rc.state().weapons.front().instance_id;
        perks[seat] = h.rc.state().perks;
    }
    {
        SeatScope s(h.rc, 1);
        REQUIRE(h.rc.SaveResumePoint(R"({"seat2":{}})").ok());
    }
    CHECK(h.rc.SeatDown(1));
    const int before = h.rc.state().arena_index;
    REQUIRE(h.rc.BeginArena(10.0).ok());
    REQUIRE(h.rc.SuspendRun(11.0).ok());
    REQUIRE(h.rc.CanResumeRun());
    Result<std::string> adapter = h.rc.ResumeRun();
    INFO(adapter.status().message);
    REQUIRE(adapter.ok());
    CHECK(*adapter == R"({"seat2":{}})");
    CHECK(h.rc.SeatCount() == 2);
    CHECK(h.rc.ActiveSeat() == 0);
    CHECK(h.rc.state().arena_index == before);
    CHECK(h.rc.SeatDown(1));
    CHECK_FALSE(h.rc.SeatDown(0));
    for (int seat = 0; seat < 2; ++seat) {
        SeatScope s(h.rc, seat);
        CHECK(h.rc.state().character_id == ids[seat]);
        CHECK(h.rc.state().character.id == ids[seat]);
        CHECK((h.rc.state().weapons.empty() ? "" : h.rc.state().weapons.front().instance_id) == weapons[seat]);
        CHECK(h.rc.state().perks == perks[seat]);
    }
    CHECK(ids[0] != ids[1]);
    // The next arena: player 2 is back (the adapter sets their health).
    REQUIRE(h.rc.BeginArena(20.0).ok());
    CHECK(h.rc.state().arena_index == before + 1);
    CHECK_FALSE(h.rc.SeatDown(1));
    CHECK(h.rc.ConsumeRevivedSeats() == std::vector<int>{1});
}

TEST_CASE("co-op: more enemies at once", "[run]") {
    ContentSources src = test::FixtureSources();
    src.maps = R"({"schema_version": 1, "maps": [
      {"id": "alive_map", "name": "Alive Map", "stage": 4, "max_alive": 8, "min_player_distance": 500,
       "points": [[0, 0, 0], [1000, 0, 0], [0, 0, 1000], [2000, 0, 2000]],
       "roster": [{"class": "uEm10", "weight": 1}, {"class": "uEm30", "weight": 1, "max_alive": 2}]}]})";
    const auto content = test::Load(src);

    test::Harness solo(content);
    solo.rc.SetMapStage(4);
    REQUIRE(solo.rc.StartRun("alpha", 9).ok());
    REQUIRE(solo.rc.BeginArena(0.0).ok());
    REQUIRE(solo.rc.director() != nullptr);
    CHECK(solo.rc.director()->map().max_alive == 8);

    test::Harness duo(content);
    duo.rc.SetMapStage(4);
    REQUIRE(duo.rc.StartRun("alpha", 9).ok());
    REQUIRE(duo.rc.AddSeat("beta", "").ok());
    REQUIRE(duo.rc.BeginArena(0.0).ok());
    REQUIRE(duo.rc.director() != nullptr);
    const double mult = duo.rc.content().economy().coop.alive_mult;
    CHECK(duo.rc.director()->map().max_alive == std::clamp(static_cast<int>(std::lround(8 * mult)), 1, 40));
    CHECK(duo.rc.director()->map().max_alive > 8);
    // A roster entry's own cap (the dogs') stays as it is with two players.
    for (const MapEnemy& e : duo.rc.director()->map().roster) {
        if (e.unit_class == "uEm30") CHECK(e.max_alive == 2);
    }
}
