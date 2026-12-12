// A "?" stop's contract (The Bounty Board) told to the player (bug report 2026-12-11, MrPatriot, "Betting Event has no follow
// up": "after the match is over, I should know If I got the extra money or failed ... a little challenge text just to know it's
// on"): the run keeps the contract's result on the arena's (met, paid, the deposit), an arena cut short meets no no-hit
// contract, the save keeps it; the HUD's card (contract_card.h) and the stage's end line. Solo and split screen: The Bounty
// Board is left out of online runs (test_online_stops.cpp).
#include <cstdint>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/contract_card.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;

namespace {

// One stop, "board", with the shipped Bounty Board's two contracts (smaller numbers) and a way out.
constexpr const char* kBoard = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "board", "kind": "CONTRACT", "title": "The Board", "scene": "Notes.",
     "choices": [
       {"label": "2 melee kills - 50 deposit", "cost_naira": 50,
        "win": {"next": {"contract": "melee", "contract_target": 2, "contract_naira": 700, "contract_reward": "epic"}, "text": "Two."}},
       {"label": "No hit - 50 deposit", "cost_naira": 50,
        "win": {"next": {"contract": "no_hit", "contract_naira": 900, "contract_reward": "legendary"}, "text": "Clean."}},
       {"label": "Decline", "win": {"text": "No."}}]}
  ]})";

ContentSources BoardSources() {
    ContentSources src = test::EditFixture([](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "curse_test"}, {"name", "Shaky"}, {"category", "curse"}, {"rarity", "common"},
                                  {"effects", {{{"kind", "no_crits"}}}}});
        eco["run"]["arena_count"] = 6;
    });
    src.stops = kBoard;
    return src;
}

// Clears the first arena, through its reward and shop, takes the "?" node and its choice `choice`, then begins the arena after.
void TakeContract(test::Harness& h, std::size_t choice, double& t) {
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    test::ClearArena(h.rc, t);
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    const auto& next = h.rc.state().run_map.layers[static_cast<std::size_t>(h.rc.state().map_layer + 1)];
    const auto& routes = h.rc.RouteChoices();
    int stop = -1;
    for (std::size_t i = 0; i < routes.size(); ++i)
        if (routes[i].node >= 0 && next[static_cast<std::size_t>(routes[i].node)].stop) stop = static_cast<int>(i);
    REQUIRE(stop >= 0);
    REQUIRE(h.rc.ChooseRoute(static_cast<std::size_t>(stop), t).ok());
    REQUIRE(h.rc.state().supplies.balance() >= 50);
    const std::int64_t before = h.rc.state().supplies.balance();
    REQUIRE(h.rc.ChooseStop(choice, false, t).ok());
    CHECK(h.rc.state().supplies.balance() == before - 50);  // the deposit
    CHECK(h.rc.state().stop_next.contract_deposit == 50);
    REQUIRE(h.rc.ChooseRoute(0, t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
}

KillEvent Melee(double now) {
    KillEvent k;
    k.by_player = true;
    k.was_melee = true;
    k.now = now;
    return k;
}

void Hit(RunController& rc, double now) {
    DamageEvent hit;
    hit.now = now;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    rc.OnPlayerDamaged(hit);
}

}  // namespace

TEST_CASE("a met contract's result is on its arena's: met, its Naira and pick, the deposit; the save keeps it", "[contract]") {
    test::Harness h(test::Load(BoardSources()));
    double t = 0.0;
    TakeContract(h, 0, t);
    // What the HUD reads while it runs: its terms, then the team's melee kills.
    const contract::Terms terms = contract::From(*h.rc.ArenaStopMods());
    CHECK(terms.Any());
    CHECK(terms.target == 2);
    CHECK(terms.deposit == 50);
    h.rc.OnEnemyKilled(Melee(t + 1.0));
    CHECK(contract::Now(terms, h.rc.state().arenas.back().melee_kills, h.rc.state().arenas.back().hits) == contract::State::Open);
    h.rc.OnEnemyKilled(Melee(t + 2.0));
    CHECK(contract::Now(terms, h.rc.state().arenas.back().melee_kills, h.rc.state().arenas.back().hits) == contract::State::Met);
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 3.0);
    const std::int64_t before = h.rc.state().supplies.balance();
    const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0);
    REQUIRE(r.ok());
    // The caller's copy and the run's own say the same.
    for (const ArenaResult* a : {&r.value(), &h.rc.state().results.back()}) {
        CHECK(a->contract == "melee");
        CHECK(a->contract_target == 2);
        CHECK(a->contract_done);
        CHECK(a->contract_naira == 700);
        CHECK(a->contract_reward == "epic");
        CHECK(a->contract_deposit == 50);
    }
    CHECK(h.rc.state().supplies.balance() >= before + 700);

    // A save at the results keeps it (the stage's end after a resume).
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    const ArenaResult& kept = back.results.back();
    CHECK(kept.contract == "melee");
    CHECK(kept.contract_target == 2);
    CHECK(kept.contract_done);
    CHECK(kept.contract_naira == 700);
    CHECK(kept.contract_reward == "epic");
    CHECK(kept.contract_deposit == 50);
}

TEST_CASE("a no-hit contract fails on a hit, and on an arena cut short even untouched (a melee one met still pays); the save keeps the deposit", "[contract]") {
    {
        test::Harness h(test::Load(BoardSources()));
        double t = 0.0;
        TakeContract(h, 1, t);
        const contract::Terms terms = contract::From(*h.rc.ArenaStopMods());
        CHECK(contract::Now(terms, 0, h.rc.state().arenas.back().hits) == contract::State::Open);
        Hit(h.rc, t + 1.0);
        CHECK(contract::Now(terms, 0, h.rc.state().arenas.back().hits) == contract::State::Broken);
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
        const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0);
        REQUIRE(r.ok());
        CHECK(r->contract == "no_hit");
        CHECK_FALSE(r->contract_done);
        CHECK(r->contract_naira == 0);
        CHECK(r->contract_reward.empty());
        CHECK(r->contract_deposit == 50);
        CHECK(r->hits == 1);
    }
    {
        // Untouched, but ended by END THIS ARENA: no pay (a minute of hiding was a clean arena before).
        test::Harness h(test::Load(BoardSources()));
        double t = 0.0;
        TakeContract(h, 1, t);
        const std::int64_t before = h.rc.state().supplies.balance();
        const Result<ArenaResult> r = h.rc.CompleteArena(t + 70.0, ArenaEnd::Cut);
        REQUIRE(r.ok());
        CHECK(r->cut);
        CHECK(r->contract == "no_hit");
        CHECK_FALSE(r->contract_done);
        CHECK(h.rc.state().supplies.balance() < before + 900);
    }
    {
        // A melee contract met, then END THIS ARENA: its kills counted, it pays.
        test::Harness h(test::Load(BoardSources()));
        double t = 0.0;
        TakeContract(h, 0, t);
        h.rc.OnEnemyKilled(Melee(t + 1.0));
        h.rc.OnEnemyKilled(Melee(t + 2.0));
        const std::int64_t before = h.rc.state().supplies.balance();
        const Result<ArenaResult> r = h.rc.CompleteArena(t + 70.0, ArenaEnd::Cut);
        REQUIRE(r.ok());
        CHECK(r->cut);
        CHECK(r->contract_done);
        CHECK(r->contract_naira == 700);
        CHECK(h.rc.state().supplies.balance() >= before + 700);
    }
    {
        // Untouched and cleared: paid.
        test::Harness h(test::Load(BoardSources()));
        double t = 0.0;
        TakeContract(h, 1, t);
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
        const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0);
        REQUIRE(r.ok());
        CHECK(r->contract_done);
        CHECK(r->contract_naira == 900);
        CHECK(r->contract_reward == "legendary");
    }
    {
        // Taken, then saved before its arena: the deposit comes back with the contract.
        test::Harness h(test::Load(BoardSources()));
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        RunState copy = h.rc.state();
        copy.stop_next.contract = "no_hit";
        copy.stop_next.contract_naira = 900;
        copy.stop_next.contract_deposit = 100;
        RunState back;
        REQUIRE(ParseRunResume(SerializeRunResume(copy), back).ok());
        CHECK(back.stop_next.contract == "no_hit");
        CHECK(back.stop_next.contract_deposit == 100);
    }
}

TEST_CASE("the contract's card: what it asks and pays, how far it is, met or broken", "[contract]") {
    const contract::Terms melee{"melee", 12, 8000, "epic", 2000};
    const contract::Terms clean{"no_hit", 0, 12000, "legendary", 2000};
    CHECK_FALSE(contract::Terms{}.Any());
    CHECK_FALSE(contract::Terms{"other", 1, 1, "", 0}.Any());

    contract::Card c = contract::Live(melee, 5, 3);  // a melee contract's hits do not matter
    CHECK(c.goal == "12 MELEE KILLS");
    CHECK(c.pay == "+" + rm::NairaText(8000) + "  EPIC PICK");
    CHECK(c.status == "5 OF 12");
    CHECK(c.progress == 5);
    CHECK(c.target == 12);
    CHECK(c.state == contract::State::Open);
    c = contract::Live(melee, 14, 0);
    CHECK(c.state == contract::State::Met);
    CHECK(c.progress == 12);
    CHECK(c.status == "DONE  PAID AT THE END");
    CHECK(contract::Goal(contract::Terms{"melee", 1, 0, "", 0}) == "1 MELEE KILL");

    c = contract::Live(clean, 0, 0);
    CHECK(c.goal == "NO HITS");
    CHECK(c.pay == "+" + rm::NairaText(12000) + "  LEGENDARY PICK");
    CHECK(c.status == "UNTOUCHED SO FAR");
    CHECK(c.target == 0);  // no bar
    CHECK(c.state == contract::State::Open);
    c = contract::Live(clean, 0, 1);
    CHECK(c.state == contract::State::Broken);
    CHECK(c.status == "BROKEN  YOU WERE HIT");
    // Naira alone, or a pick alone.
    CHECK(contract::Pay(contract::Terms{"no_hit", 0, 500, "", 0}) == "+" + rm::NairaText(500));
    CHECK(contract::Pay(contract::Terms{"no_hit", 0, 0, "rare", 0}) == "RARE PICK");
}

TEST_CASE("the contract on the stage's end: done with its Naira and pick, failed with the deposit lost", "[contract]") {
    const contract::Terms melee{"melee", 12, 8000, "epic", 2000};
    const contract::Terms clean{"no_hit", 0, 12000, "legendary", 2000};

    contract::End e = contract::Settle(melee, true, 14, 2, false, true);
    CHECK(e.label == "CONTRACT DONE");
    CHECK(e.sub == "Melee kills: 14 of 12. Next, an Epic pick.");
    CHECK(e.toast == "Contract done: +" + rm::NairaText(8000) + " and an Epic pick");
    CHECK(e.naira == 8000);
    nativemenu::StageClear::Line line = contract::ClearLine(e);
    CHECK(line.label == "CONTRACT DONE");
    CHECK(line.number == 8000);  // counting up as Naira
    CHECK(line.naira);
    CHECK(line.prefix == "+");

    // The run's last arena: no pick follows.
    e = contract::Settle(clean, true, 0, 0, false, false);
    CHECK(e.sub == "Not hit once.");
    CHECK(e.toast == "Contract done: +" + rm::NairaText(12000));

    e = contract::Settle(melee, false, 7, 0, false, true);
    CHECK(e.label == "CONTRACT FAILED");
    CHECK(e.sub == "Melee kills: 7 of 12. The " + rm::NairaText(2000) + " deposit is lost.");
    CHECK(e.toast == "Contract failed: the " + rm::NairaText(2000) + " deposit is lost");
    CHECK(e.naira == 0);
    line = contract::ClearLine(e);
    CHECK(line.value == "FAILED");
    CHECK(line.number == -1);

    CHECK(contract::Settle(clean, false, 0, 3, false, true).sub == "Hit 3 times. The " + rm::NairaText(2000) + " deposit is lost.");
    CHECK(contract::Settle(clean, false, 0, 1, false, true).sub == "Hit once. The " + rm::NairaText(2000) + " deposit is lost.");
    CHECK(contract::Settle(clean, false, 0, -1, false, true).sub == "You were hit. The " + rm::NairaText(2000) + " deposit is lost.");
    CHECK(contract::Settle(clean, false, 0, 0, true, true).sub == "The arena was ended early. The " + rm::NairaText(2000) + " deposit is lost.");
    // A melee one cut short says its kills (they counted).
    CHECK(contract::Settle(melee, false, 7, 0, true, true).sub == "Melee kills: 7 of 12. The " + rm::NairaText(2000) + " deposit is lost.");
    CHECK(contract::Settle(melee, true, 12, 0, true, true).label == "CONTRACT DONE");
    // Done with no Naira: DONE.
    CHECK(contract::ClearLine(contract::Settle(contract::Terms{"no_hit", 0, 0, "rare", 0}, true, 0, 0, false, true)).value == "DONE");
}
