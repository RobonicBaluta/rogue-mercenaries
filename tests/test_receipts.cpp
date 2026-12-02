// A finished run's record for the online leaderboards (rm/receipt.h; the plan's step 1 and the user's answers of
// 2026-12-02): the board, the arenas and the total, what keeps a run off the boards, and the profile's outbox.
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/daily.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "test_support.h"

using namespace rm;

namespace {

ReceiptContext Context(bool unlocked = false) { return ReceiptContext{"0.3.5-test", unlocked}; }

// Alpha clears one arena, then falls in the second after three kills.
RunSummary ClearOneThenFall(test::Harness& h, bool developer = false) {
    REQUIRE(h.rc.StartRun("alpha", 11).ok());
    if (developer) h.rc.MarkDeveloperRun();
    double t = 0.0;
    test::ClearArena(h.rc, t);
    t += 100.0;
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(t).ok());
    test::KillN(h.rc, 3, t + 1.0);
    REQUIRE(h.rc.OnPlayerDied(t + 10.0).ok());
    const auto s = h.rc.EndRun();
    REQUIRE(s.ok());
    return s.value();
}

}  // namespace

TEST_CASE("a run's record names its board, each arena and the total it ranks by, the fall's arena too", "[run]") {
    test::Harness h;
    h.rc.SetReceiptContext(Context());
    const RunSummary s = ClearOneThenFall(h);
    const RunReceipt& r = s.receipt;
    CHECK(r.board == "runs");
    CHECK(r.day.empty());
    CHECK(r.run_id == s.run_id);
    CHECK(r.character_id == "alpha");
    CHECK(r.mod_version == "0.3.5-test");
    CHECK(r.players == 1);
    CHECK_FALSE(r.online);
    CHECK_FALSE(r.completed);
    REQUIRE(r.arenas.size() == 2);
    CHECK(r.arenas[0].number == 1);
    CHECK(r.arenas[0].cleared);
    CHECK(r.arenas[0].score == s.arenas[0].score);
    CHECK(r.arenas[0].kills == s.arenas[0].kills);
    CHECK(r.arenas[1].number == 2);
    CHECK_FALSE(r.arenas[1].cleared);
    CHECK(r.arenas[1].kills == 3);
    CHECK(r.arenas[1].score == s.unfinished_points);
    CHECK(r.total == s.run_score);
    CHECK(r.total == ArenasTotal(r));
    CHECK(r.total > 0);
    CHECK(r.arenas_cleared == 1);
    // It may post, so it waits in the profile's outbox as it was made.
    CHECK(s.receipt_refusal.empty());
    CHECK(s.receipt_queued);
    REQUIRE(h.rc.profile().leaderboard_outbox.size() == 1);
    const auto back = ParseReceipt(h.rc.profile().leaderboard_outbox.front());
    REQUIRE(back.has_value());
    CHECK(*back == r);
}

TEST_CASE("a daily's record is on the daily board, its day named, its total the day's score", "[run][daily]") {
    // test_daily's ladder: three arenas and a boss map for each kind, the daily drawing its short length.
    ContentSources src = test::EditFixture([](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& economy) {
        economy["ladder"] = {{"enabled", true},
                             {"lengths", {{{"id", "short"}, {"name", "Short"}, {"arenas", 3}, {"easy_boss", 200}, {"hard_boss", 201}}}}};
        economy["daily"] = {{"enabled", true}, {"lengths", {{"short", 1}}}};
    });
    src.maps = R"({"schema_version": 1, "maps": [
      {"id": "a0", "name": "Arena Zero", "stage": 0, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "a1", "name": "Arena One", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "a2", "name": "Arena Two", "stage": 2, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}]},
      {"id": "lair", "name": "Lair", "stage": 200, "points": [[0, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
      {"id": "dome", "name": "Dome", "stage": 201, "points": [[0, 0, 0]], "boss": {"class": "uEm43", "name": "Giant", "hp": 8000}}]})";
    test::Harness h(test::Load(src));
    h.rc.SetReceiptContext(Context());
    std::string day;
    for (std::int64_t d = 0; d < 400 && day.empty(); ++d) {
        const std::string date = DailyDate(1796042096 + d * 86400);
        const DailyPlan plan = h.rc.Daily(date);
        if (plan.valid() && plan.character_id == "alpha") day = date;
    }
    REQUIRE_FALSE(day.empty());
    REQUIRE(h.rc.StartDailyRun(day).ok());
    test::ClearArena(h.rc, 0.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    REQUIRE(h.rc.OnPlayerDied(110.0).ok());
    const auto s = h.rc.EndRun();
    REQUIRE(s.ok());
    CHECK(s.value().receipt.board == "daily");
    CHECK(s.value().receipt.day == day);
    CHECK(s.value().receipt.total == s.value().daily_score);
    CHECK(s.value().receipt.length_id == "short");
    CHECK(s.value().receipt_queued);
}

TEST_CASE("the unlocked package's runs and runs with developer settings never go in the outbox", "[run]") {
    SECTION("the unlocked package") {
        test::Harness h;
        h.rc.SetReceiptContext(Context(true));
        const RunSummary s = ClearOneThenFall(h);
        CHECK(s.receipt.unlocked);
        CHECK(s.receipt_refusal == "unlocked");
        CHECK_FALSE(s.receipt_queued);
        CHECK(h.rc.profile().leaderboard_outbox.empty());
    }
    SECTION("developer settings") {
        test::Harness h;
        h.rc.SetReceiptContext(Context());
        const RunSummary s = ClearOneThenFall(h, true);
        CHECK(s.receipt.developer);
        CHECK(s.receipt_refusal == "developer");
        CHECK(h.rc.profile().leaderboard_outbox.empty());
        // The mark is the run's own: the next run may post.
        const RunSummary next = ClearOneThenFall(h);
        CHECK_FALSE(next.receipt.developer);
        CHECK(next.receipt_queued);
    }
    SECTION("no version told") {
        test::Harness h;
        const RunSummary s = ClearOneThenFall(h);
        CHECK(s.receipt_refusal == "version");
        CHECK(h.rc.profile().leaderboard_outbox.empty());
    }
}

TEST_CASE("a record whose total is not its arenas' is refused; one that is not a record is not read", "[run]") {
    RunReceipt r;
    r.board = "runs";
    r.mod_version = "0.3.5";
    r.arenas = {ReceiptArena{1, "Village", false, 60.0, 20, 0, 9000, true}, ReceiptArena{2, "Mines", false, 30.0, 5, 2, 1200, false}};
    r.total = 10200;
    CHECK(ReceiptRefusal(r).empty());
    r.total = 99999;
    CHECK(ReceiptRefusal(r) == "total");
    r.total = 10200;
    r.board = "arcade";
    CHECK(ReceiptRefusal(r) == "board");
    r.board = "runs";
    r.seed = 0xFFFFFFFFFFFFFFFFull;  // all 64 bits come back
    const auto back = ParseReceipt(SerializeReceipt(r));
    REQUIRE(back.has_value());
    CHECK(*back == r);
    CHECK_FALSE(ParseReceipt("{").has_value());
    CHECK_FALSE(ParseReceipt(R"({"schema": 2})").has_value());
    auto text = nlohmann::json::parse(SerializeReceipt(r));
    text["arenas"][0]["score"] = "a lot";
    CHECK_FALSE(ParseReceipt(text.dump()).has_value());
}

TEST_CASE("the outbox keeps the newest fifty and lives in the profile file", "[run][persistence]") {
    test::Harness h;
    h.rc.SetReceiptContext(Context());
    for (int i = 0; i < 3; ++i) (void)ClearOneThenFall(h);
    REQUIRE(h.rc.profile().leaderboard_outbox.size() == 3);
    const auto parsed = ParseProfile(SerializeProfile(h.rc.profile()));
    REQUIRE(parsed.ok());
    CHECK(parsed.value().profile.leaderboard_outbox == h.rc.profile().leaderboard_outbox);

    Profile many;
    for (std::size_t i = 0; i < kOutboxMax; ++i) many.leaderboard_outbox.push_back("old " + std::to_string(i));
    test::Harness full(test::LoadFixture(), many);
    full.rc.SetReceiptContext(Context());
    const RunSummary s = ClearOneThenFall(full);
    const auto& outbox = full.rc.profile().leaderboard_outbox;
    REQUIRE(outbox.size() == kOutboxMax);
    CHECK(outbox.front() == "old 1");  // the oldest went
    CHECK(ParseReceipt(outbox.back()).has_value());
    CHECK(ParseReceipt(outbox.back())->run_id == s.run_id);
}
