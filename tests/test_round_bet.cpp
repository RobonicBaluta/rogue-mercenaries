// The Quartermaster's Bet (configs/stops.json "quartermaster"; the Next Improvements workshop, 2026-12-10: "No ammo drops next
// arena. Every round you keep pays 40." and "Double or nothing: No ammo and no herbs. Every round pays 100."): its choices put
// the drops off and the pay on the next arena, the arena takes them, the clear pays the rounds the adapter counted (never an
// arena cut short), the save keeps the bet and its result; what a round is and which ground items it leaves out, the HUD's
// card and the stage's end line (round_bet.h). Online since 2026-12-22 (test_online_stop_fights.cpp, online_round_bet.h).
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/round_bet.h"
#include "rm/run_resume.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rm;
using namespace rmre5;

namespace {

// One stop, "bet", with the shipped bet's choices (smaller numbers) and a way out.
constexpr const char* kBet = R"({"schema_version": 1, "enabled": true, "layer_chance": 1.0, "min_gap": 2,
  "curses": ["curse_test"],
  "stops": [
    {"id": "bet", "kind": "BET", "title": "The Bet", "scene": "A crate of rounds.",
     "choices": [
       {"label": "Take the bet", "win": {"next": {"no_drops": ["ammo"], "round_pay": 40}, "text": "No ammo."}},
       {"label": "Double or nothing", "win": {"next": {"no_drops": ["ammo", "herbs"], "round_pay": 100}, "text": "No ammo, no herbs."}},
       {"label": "Not today", "win": {"text": "No."}}]}
  ]})";

// `chests`: every chest holds an item (the fixture's grenade or spray), never a gun.
ContentSources BetSources(const char* stops = kBet, bool chests = false) {
    ContentSources src = test::EditFixture([chests](nlohmann::json& perks, nlohmann::json&, nlohmann::json&, nlohmann::json&,
                                                    nlohmann::json& eco) {
        perks["perks"].push_back({{"id", "curse_test"}, {"name", "Shaky"}, {"category", "curse"}, {"rarity", "common"},
                                  {"effects", {{{"kind", "no_crits"}}}}});
        eco["run"]["arena_count"] = 6;
        if (chests) eco["chests"] = {{"supplies_base", 10}, {"supplies_per_arena", 5}, {"item_chance", 1.0}, {"weapon_chance", 0.0}};
    });
    src.stops = stops;
    return src;
}

// Clears the first arena, through its reward and shop, takes the "?" node and its choice `choice`.
void TakeStop(test::Harness& h, std::size_t choice, double& t) {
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
    REQUIRE(h.rc.ChooseStop(choice, false, t).ok());
}

// ... then begins the arena after it.
void TakeBet(test::Harness& h, std::size_t choice, double& t) {
    TakeStop(h, choice, t);
    REQUIRE(h.rc.ChooseRoute(0, t).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    REQUIRE(h.rc.ArenaStopMods() != nullptr);
}

// The bet's arena cleared with `rounds` counted at the clear (-1: never counted): the run's balance after it.
std::int64_t BalanceAfter(int rounds, ArenaEnd end = ArenaEnd::Cleared, ArenaResult* out = nullptr) {
    test::Harness h(test::Load(BetSources()));
    double t = 0.0;
    TakeBet(h, 0, t);
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
    if (rounds >= 0) h.rc.NoteRoundsKept(rounds);
    const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0, end);
    REQUIRE(r.ok());
    if (out != nullptr) *out = *r;
    return h.rc.state().supplies.balance();
}

struct BetInventory final : InventoryPort {
    std::vector<std::pair<std::int64_t, int>> placed;
    int Give(std::int64_t game_item, int count, std::string_view) override {
        placed.emplace_back(game_item, count);
        return count;
    }
};

}  // namespace

TEST_CASE("the bet's choices: no ammo drops and 40 a round, no ammo or herbs and 100, or nothing", "[bet]") {
    {
        test::Harness h(test::Load(BetSources()));
        double t = 0.0;
        TakeStop(h, 0, t);
        CHECK(h.rc.state().stop_next.no_ammo_drops);
        CHECK_FALSE(h.rc.state().stop_next.no_herb_drops);
        CHECK(h.rc.state().stop_next.round_pay == 40);
        CHECK(h.rc.state().stop_next.Any());
        // Its arena takes it: on the arena's own changes, gone from the next one's.
        REQUIRE(h.rc.ChooseRoute(0, t).ok());
        REQUIRE(h.rc.BeginArena(t).ok());
        const StopArenaMods* on = h.rc.ArenaStopMods();
        REQUIRE(on != nullptr);
        CHECK(on->no_ammo_drops);
        CHECK(on->round_pay == 40);
        CHECK(h.rc.state().stop_next.round_pay == 0);
        CHECK_FALSE(h.rc.state().stop_next.no_ammo_drops);
        CHECK(h.rc.state().arenas.back().rounds_kept == -1);  // not counted yet
    }
    {
        test::Harness h(test::Load(BetSources()));
        double t = 0.0;
        TakeStop(h, 1, t);
        CHECK(h.rc.state().stop_next.no_ammo_drops);
        CHECK(h.rc.state().stop_next.no_herb_drops);
        CHECK(h.rc.state().stop_next.round_pay == 100);
    }
    {
        test::Harness h(test::Load(BetSources()));
        double t = 0.0;
        TakeStop(h, 2, t);
        CHECK_FALSE(h.rc.state().stop_next.Any());
        // No bet on the arena: a count goes nowhere, the clear pays nothing for rounds.
        REQUIRE(h.rc.ChooseRoute(0, t).ok());
        REQUIRE(h.rc.BeginArena(t).ok());
        h.rc.NoteRoundsKept(50);
        CHECK(h.rc.state().arenas.back().rounds_kept == -1);
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
        const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0);
        REQUIRE(r.ok());
        CHECK(r->round_pay == 0);
        CHECK(r->rounds_naira == 0);
    }
}

TEST_CASE("the bet's clear pays every round kept; an arena cut short or with none left pays nothing; the save keeps it", "[bet]") {
    // The same run twice, 64 rounds kept or none: the difference is the bet's pay, 64 x 40.
    ArenaResult kept;
    const std::int64_t with = BalanceAfter(64, ArenaEnd::Cleared, &kept);
    const std::int64_t without = BalanceAfter(0);
    CHECK(with - without == 64 * 40);
    CHECK(kept.round_pay == 40);
    CHECK(kept.rounds_kept == 64);
    CHECK(kept.rounds_naira == 2560);
    CHECK_FALSE(kept.no_herb_drops);
    // Never counted pays as none.
    CHECK(BalanceAfter(-1) == without);
    // Ended by END THIS ARENA: the rounds are told, nothing is paid.
    ArenaResult cut;
    const std::int64_t cutWith = BalanceAfter(64, ArenaEnd::Cut, &cut);
    const std::int64_t cutWithout = BalanceAfter(0, ArenaEnd::Cut);
    CHECK(cutWith == cutWithout);
    CHECK(cut.cut);
    CHECK(cut.rounds_kept == 64);
    CHECK(cut.rounds_naira == 0);

    // The run's result keeps it, and a save at the results too (the stage's end after a resume).
    test::Harness h(test::Load(BetSources()));
    double t = 0.0;
    TakeBet(h, 1, t);
    h.rc.NoteRoundsKept(30);
    h.rc.NoteRoundsKept(12);  // the last count is the one paid
    test::KillN(h.rc, h.rc.RemainingEnemies(), t + 2.0);
    const Result<ArenaResult> r = h.rc.CompleteArena(t + 30.0);
    REQUIRE(r.ok());
    for (const ArenaResult* a : {&r.value(), &h.rc.state().results.back()}) {
        CHECK(a->round_pay == 100);
        CHECK(a->rounds_kept == 12);
        CHECK(a->rounds_naira == 1200);
        CHECK(a->no_herb_drops);
    }
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.results.back().round_pay == 100);
    CHECK(back.results.back().rounds_kept == 12);
    CHECK(back.results.back().rounds_naira == 1200);
    CHECK(back.results.back().no_herb_drops);
    // Taken, then saved before its arena: the bet comes back.
    RunState copy = h.rc.state();
    copy.stop_next.no_ammo_drops = true;
    copy.stop_next.no_herb_drops = true;
    copy.stop_next.round_pay = 100;
    RunState again;
    REQUIRE(ParseRunResume(SerializeRunResume(copy), again).ok());
    CHECK(again.stop_next.no_ammo_drops);
    CHECK(again.stop_next.no_herb_drops);
    CHECK(again.stop_next.round_pay == 100);
}

TEST_CASE("the loader checks the bet's fields", "[bet]") {
    const auto with = [](const std::string& next) {
        const std::string stops = R"({"schema_version": 1, "enabled": true, "curses": [], "stops": [
          {"id": "b", "kind": "BET", "title": "B", "scene": "S.",
           "choices": [{"label": "Go", "win": {"next": )" + next + R"(, "text": "Go."}, "fight_win": {"naira": 1, "text": "Won."}}]}]})";
        ContentSources src = BetSources();
        src.stops = stops;
        return Content::LoadFromStrings(src).ok();
    };
    CHECK(with(R"({"fight": "ambush", "time_limit": 30})"));  // the fixture itself loads
    CHECK(with(R"({"no_drops": ["ammo"], "round_pay": 40})"));
    CHECK(with(R"({"no_drops": ["herbs"]})"));
    CHECK_FALSE(with(R"({"no_drops": ["grenades"]})"));
    CHECK_FALSE(with(R"({"no_drops": "ammo"})"));
    CHECK_FALSE(with(R"({"round_pay": -1})"));
    CHECK_FALSE(with(R"({"round_pay": 5000})"));
    CHECK_FALSE(with(R"({"fight": "ambush", "time_limit": 30, "no_drops": ["ammo"]})"));
}

TEST_CASE("the bet keeps the run's own ammo and herbs out of its arena; a count not read leaves the last one", "[bet]") {
    // The workshop: "In the next arena, nothing drops ammo: not kills, not crates. On Double or nothing, nothing drops herbs
    // either." The run's own items go by the same rule as the ground's (a chest's item, a kill's, a chain's, a craft).
    for (const std::size_t choice : {std::size_t{0}, std::size_t{1}}) {
        INFO("choice " << choice);
        test::Harness h(test::Load(BetSources(kBet, true)));
        BetInventory inv;
        h.rc.SetInventory(&inv);
        double t = 0.0;
        CHECK_FALSE(h.rc.StopKeepsItemOut(0x0201));  // no run
        TakeBet(h, choice, t);
        CHECK(h.rc.StopKeepsItemOut(0x0201));
        CHECK(h.rc.StopKeepsItemOut(0x0211));
        CHECK(h.rc.StopKeepsItemOut(0x0304) == (choice == 1));
        CHECK(h.rc.StopKeepsItemOut(0x0301) == (choice == 1));
        CHECK_FALSE(h.rc.StopKeepsItemOut(0x0106));  // a grenade
        CHECK_FALSE(h.rc.StopKeepsItemOut(0x0102));  // a gun
        CHECK_FALSE(h.rc.StopKeepsItemOut(-1));
        // Its chests: the fixture's two items, the grenade (0x0106) and the spray (0x0304); never the spray on Double.
        inv.placed.clear();
        int sprays = 0, grenades = 0;
        for (int i = 0; i < 24; ++i) {
            const auto chest = h.rc.OpenChest(t + 1.0 + i);
            REQUIRE(chest.ok());
            if (chest->item_id == "spray") ++sprays;
            if (chest->item_id == "grenade") ++grenades;
        }
        CHECK(grenades > 0);
        CHECK((choice == 1 ? sprays == 0 : sprays > 0));
        CHECK(std::none_of(inv.placed.begin(), inv.placed.end(), [&](const auto& p) { return choice == 1 && p.first == 0x0304; }));
        // A count the adapter could not read (-1) leaves the last one to be paid.
        h.rc.NoteRoundsKept(30);
        h.rc.NoteRoundsKept(-1);
        CHECK(h.rc.state().arenas.back().rounds_kept == 30);
        h.rc.NoteRoundsKept(0);  // none left is a count
        CHECK(h.rc.state().arenas.back().rounds_kept == 0);
        test::KillN(h.rc, h.rc.RemainingEnemies(), t + 40.0);
        REQUIRE(h.rc.CompleteArena(t + 60.0).ok());
        CHECK_FALSE(h.rc.StopKeepsItemOut(0x0201));  // the arena is over
    }
}

TEST_CASE("the bet is met only where its drops can be kept off and its rounds counted", "[bet]") {
    const auto content = test::Load(BetSources());
    const StopDef* bet = content->stops().Find("bet");
    REQUIRE(bet != nullptr);
    CHECK(StopTurnsDropsOff(*bet));
    StopDef plain = *bet;
    plain.id = "plain";
    plain.choices.erase(plain.choices.begin(), plain.choices.begin() + 2);  // "Not today" alone
    CHECK_FALSE(StopTurnsDropsOff(plain));
    {
        test::Harness h(content);
        CHECK(h.rc.StopAvailable(*bet));
        h.rc.SetStopDropsWork(false);  // the adapter has no item maker's hook
        CHECK_FALSE(h.rc.StopAvailable(*bet));
        CHECK(h.rc.StopAvailable(plain));
    }
    {
        Capabilities caps = Capabilities::All();
        caps.Remove(cap::kInventory);  // nothing to count the rounds with
        test::Harness h(content, Profile{}, caps);
        CHECK_FALSE(h.rc.StopAvailable(*bet));
        CHECK(h.rc.StopAvailable(plain));
    }
    // The draw leaves out what the run does not allow, whichever stop its stream would have drawn.
    StopsConfig two = content->stops();
    two.stops.push_back(plain);
    for (int layer = 1; layer < 20; ++layer) {
        const StopDef* s = DrawStop(two, 7, layer, {}, 0, 1 << 30, [](const StopDef& d) { return d.id != "bet"; });
        REQUIRE(s != nullptr);
        CHECK(s->id == "plain");
    }
    CHECK(DrawStop(content->stops(), 7, 3, {}, 0, 1 << 30, [](const StopDef&) { return false; }) == nullptr);
    // In a run: the "?" whose only stop is the bet, with no drop control, is no stop.
    test::Harness h(content);
    h.rc.SetStopDropsWork(false);
    double t = 0.0;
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
    CHECK(h.rc.phase() != Phase::Stop);
    CHECK(h.rc.CurrentStop() == nullptr);
}

TEST_CASE("the shipped bet: its numbers are the workshop's", "[bet]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const StopDef* bet = shipped.content->stops().Find("quartermaster");
    REQUIRE(bet != nullptr);
    CHECK(bet->title == "The Quartermaster's Bet");
    REQUIRE(bet->choices.size() == 3);
    const StopArenaMods& take = bet->choices[0].win.next;
    CHECK(take.no_ammo_drops);
    CHECK_FALSE(take.no_herb_drops);
    CHECK(take.round_pay == 40);
    const StopArenaMods& doubled = bet->choices[1].win.next;
    CHECK(doubled.no_ammo_drops);
    CHECK(doubled.no_herb_drops);
    CHECK(doubled.round_pay == 100);
    CHECK_FALSE(bet->choices[2].win.next.Any());
    for (const StopChoice& c : bet->choices) {
        CHECK(c.chance == 1.0);  // a sure thing: the risk is the arena
        CHECK(c.cost_naira == 0);
    }
}

TEST_CASE("a round: the bag's ammo and the rounds loaded in guns that take ammo; the drops the bet leaves out", "[bet]") {
    // A run's grid: a handgun with 12 loaded, 50 handgun rounds, a shotgun with 5, 20 shells, two grenades, a spray, the knife,
    // the rocket launcher's rocket (takes none).
    const std::vector<roundbet::Held> grid = {
        {0x0102, 12, 0x0201}, {0x0201, 50, 0}, {0x0104, 5, 0x0203}, {0x0203, 20, 0}, {0x0106, 2, 0}, {0x0304, 1, 0},
        {0x0101, 1, 0}, {0x010D, 1, 0}};
    CHECK(roundbet::Rounds(grid) == 12 + 50 + 5 + 20);
    CHECK(roundbet::Rounds({}) == 0);
    CHECK(roundbet::Rounds({{0x0201, -3, 0}, {0x0102, 0, 0x0201}}) == 0);
    // A gun that never runs out (a unique's, the build's infinite ammo): neither its rounds nor the bag's of its
    // ammo count, even beside another gun of that ammo; other ammo still does.
    CHECK(roundbet::Rounds({{0x0102, 12, 0x0201, true}, {0x0201, 50, 0}}) == 0);
    CHECK(roundbet::Rounds({{0x0102, 12, 0x0201, true}, {0x0103, 8, 0x0201}, {0x0201, 50, 0}, {0x0104, 5, 0x0203},
                            {0x0203, 20, 0}}) == 8 + 5 + 20);

    // Which drops are off: the arena's own stop while it runs, the next arena's between arenas, none outside a run.
    StopArenaMods betArena;
    betArena.no_ammo_drops = true;
    betArena.round_pay = 40;
    StopArenaMods doubled;
    doubled.no_ammo_drops = doubled.no_herb_drops = true;
    const StopArenaMods none;
    auto b = roundbet::BlockNow(true, &betArena, true, none);
    CHECK((b.ammo && !b.healing));
    b = roundbet::BlockNow(true, &none, true, doubled);  // an arena without the bet, the next one's bet waiting
    CHECK((!b.ammo && !b.healing));
    b = roundbet::BlockNow(true, nullptr, false, doubled);  // between arenas: the next arena's stage loads with it off
    CHECK((b.ammo && b.healing));
    b = roundbet::BlockNow(true, nullptr, true, doubled);  // an arena with no changes read
    CHECK((!b.ammo && !b.healing));
    b = roundbet::BlockNow(false, &betArena, true, doubled);  // no run, online or the mod disabled
    CHECK((!b.ammo && !b.healing));

    // Ammo off: ammo items (0x02xx) are left out, nothing else. Herbs too: healing items (0x03xx).
    CHECK(roundbet::Blocks(true, false, 0x0201));
    CHECK(roundbet::Blocks(true, false, 0x0211));
    CHECK_FALSE(roundbet::Blocks(true, false, 0x0301));
    CHECK_FALSE(roundbet::Blocks(true, false, 0x0106));  // a grenade
    CHECK_FALSE(roundbet::Blocks(true, false, 0x0608));  // Bonus Time
    CHECK_FALSE(roundbet::Blocks(true, false, 0x0102));  // a gun
    CHECK(roundbet::Blocks(true, true, 0x0301));
    CHECK(roundbet::Blocks(true, true, 0x0304));
    CHECK(roundbet::Blocks(true, true, 0x0203));
    CHECK_FALSE(roundbet::Blocks(false, false, 0x0201));
    CHECK_FALSE(roundbet::Blocks(true, true, 0xFFFF));
}

TEST_CASE("the bet's card and its stage's end line", "[bet]") {
    const roundbet::Terms take{40, true, false};
    const roundbet::Terms doubled{100, true, true};
    CHECK_FALSE(roundbet::Terms{}.Any());
    CHECK(take.Any());
    StopArenaMods m;
    m.no_ammo_drops = true;
    m.round_pay = 40;
    CHECK(roundbet::From(m).pay == 40);
    CHECK(roundbet::From(m).noAmmo);
    CHECK_FALSE(roundbet::From(m).noHealing);

    // The workshop's "Rounds kept 64 = 2,560 Naira".
    roundbet::Card c = roundbet::Live(take, 64);
    CHECK(c.title == "THE BET");
    CHECK(c.pay == "40 A ROUND");
    CHECK(c.goal == "64 ROUNDS KEPT");
    CHECK(c.status == "= " + rm::NairaText(2560) + " AT THE END  NO AMMO DROPS");
    c = roundbet::Live(doubled, 1);
    CHECK(c.goal == "1 ROUND KEPT");
    CHECK(c.status == "= " + rm::NairaText(100) + " AT THE END  NO AMMO OR HERB DROPS");
    c = roundbet::Live(take, -1);  // not counted yet
    CHECK(c.rounds == 0);
    CHECK(c.goal == "0 ROUNDS KEPT");
    const roundbet::Terms trio{40, true, false, 3};
    CHECK(roundbet::Live(trio, 30).pay == "40/3 A ROUND");
    CHECK(roundbet::Worth(trio, 30) == 400);
    auto trioHost = trio;
    trioHost.receivesRemainder = true;
    CHECK(roundbet::Worth(trioHost, 1) == 14);
    CHECK(roundbet::Worth(trio, 1) == 13);
    CHECK(roundbet::Worth(trioHost, 30) == 400);
    CHECK(roundbet::Settle(13, 30, 400, false).sub == "30 rounds kept.");
    const roundbet::Terms four{40, true, false, 4};
    CHECK(roundbet::Live(four, 30).pay == "10 A ROUND");
    CHECK(roundbet::Worth(four, 30) == 300);

    roundbet::End e = roundbet::Settle(40, 64, 2560, false);
    CHECK(e.label == "THE BET");
    CHECK(e.sub == "64 rounds kept, 40 Naira each.");
    CHECK(e.toast == "The bet: 64 rounds kept, +" + rm::NairaText(2560));
    nativemenu::StageClear::Line line = roundbet::ClearLine(e);
    CHECK(line.label == "THE BET");
    CHECK(line.number == 2560);  // counting up as Naira
    CHECK(line.naira);
    CHECK(line.prefix == "+");

    e = roundbet::Settle(40, 64, 0, true);
    CHECK(e.sub == "The arena was ended early. No pay.");
    line = roundbet::ClearLine(e);
    CHECK(line.value == "NO PAY");
    CHECK_FALSE(line.naira);
    e = roundbet::Settle(100, 0, 0, false);
    CHECK(e.sub == "No rounds left. Nothing to buy back.");
    CHECK(roundbet::Settle(100, -1, 0, false).sub == "No rounds left. Nothing to buy back.");
}
