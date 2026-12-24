// UNRANKED runs (the Unranked runs for mods workshop, answered 2026-12-24, https://claude.ai/artifact/48dn1U4LxdUsZrQZyiPFFz;
// desk offline-unranked-mode-for-mods, TarantulaFudge's suggestion): RANKING on RUN LENGTH, DAILY RUN and STYLE RUN, the last
// pick kept in the profile; an UNRANKED run is fixed so from its start (CONTINUE RUN keeps it), pays Credits, unlocks and
// STATISTICS as any run, and its record never goes in the outbox. Online the host's pick is the run's: each PC's checkpoint is
// marked, stays marked, and neither PC queues its record. Browse Hosts and the lobby show it before anyone joins.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/online_lobby_screen.h"
#include "rm/content.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "rm/rng.h"
#include "rm/run_resume.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

constexpr const char* kPartner = "0f8fad5b-d9cb-469f-a165-70867728950e";

// A profile file changed by hand, its checksum made again (as test_online_boards' Resealed).
std::string Resealed(json j) {
    j.erase("checksum");
    const std::string body = j.dump();
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
    j["checksum"] = std::string("fnv1a64:") + hex;
    return j.dump();
}

// From the results of the arena just cleared to the next arena's fall and the run's end.
RunSummary EndAfterArenaOne(RunController& rc, double t) {
    REQUIRE(rc.ContinueToRewards().ok());
    REQUIRE(rc.ChooseReward(0).ok());
    REQUIRE(rc.LeaveShop().ok());
    REQUIRE(rc.ChooseRoute(0).ok());
    REQUIRE(rc.BeginArena(t + 100.0).ok());
    test::KillN(rc, 2, t + 101.0);
    REQUIRE(rc.OnPlayerDied(t + 110.0).ok());
    const Result<RunSummary> s = rc.EndRun();
    REQUIRE(s.ok());
    return *s;
}

std::shared_ptr<const Content> Shipped() {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    return r.content;
}

std::int64_t Paid(const Content& content, int kills, std::optional<Rating> rating) {
    const auto& credits = content.economy().credits;
    const double base = static_cast<double>(credits.per_kill) * kills +
        (rating ? static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(*rating)] : 0.0);
    return std::llround(base * content.routes().front().credit_mult);
}

OnlineArenaEarnings Cleared(const Content& content, int stage, int kills, std::int64_t score) {
    OnlineArenaEarnings a{kills, kills, Paid(content, kills, Rating::B), Rating::B, false};
    a.stage = stage;
    a.seconds = 90.0;
    a.hits = 1;
    a.score = score;
    return a;
}

OnlineArenaEarnings Wiped(const Content& content, int stage, int kills) {
    OnlineArenaEarnings a{30, kills, Paid(content, kills, std::nullopt), std::nullopt, false};
    a.stage = stage;
    a.seconds = 40.0;
    return a;
}

}  // namespace

TEST_CASE("UNRANKED: RANKING's pick is kept in the profile, RANKED when a profile has none", "[unranked]") {
    test::Harness h;
    CHECK_FALSE(h.rc.UnrankedPick());
    CHECK(SerializeProfile(h.rc.profile()).find("\"unranked\"") == std::string::npos);  // a RANKED profile writes nothing new
    REQUIRE(h.rc.SetUnrankedPick(true).ok());
    CHECK(h.rc.UnrankedPick());
    const std::string text = SerializeProfile(h.rc.profile());
    const auto loaded = ParseProfile(text);
    INFO(loaded.status().message);
    REQUIRE(loaded.ok());
    CHECK(loaded->profile.unranked_pick);
    // A value that is not true or false is refused, not read as either.
    json doc = json::parse(text);
    doc["unranked"] = "yes";
    CHECK_FALSE(ParseProfile(Resealed(doc)).ok());
    doc["unranked"] = true;
    CHECK(ParseProfile(Resealed(doc)).ok());  // the control: the same file with a real value reads
    REQUIRE(h.rc.SetUnrankedPick(false).ok());
    CHECK_FALSE(h.rc.UnrankedPick());
}

TEST_CASE("UNRANKED: the run plays and pays as any run, and its record never goes in the outbox", "[unranked][leaderboard]") {
    // The control: the same run RANKED posts.
    {
        test::Harness h;
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9q", false});
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        CHECK_FALSE(h.rc.state().unranked);
        test::ClearArena(h.rc, 0.0);
        const RunSummary s = EndAfterArenaOne(h.rc, 10.0);
        CHECK_FALSE(s.unranked);
        CHECK(s.receipt_refusal.empty());
        CHECK(s.receipt_queued);
        CHECK(h.rc.profile().leaderboard_outbox.size() == 1);
    }
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9q", false});
    REQUIRE(h.rc.SetUnrankedPick(true).ok());
    const std::int64_t creditsBefore = h.rc.profile().credits.balance();
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.state().unranked);
    // Fixed at its start: RANKING changed during the run is the next run's.
    REQUIRE(h.rc.SetUnrankedPick(false).ok());
    CHECK(h.rc.state().unranked);
    // Its point between arenas keeps it (CONTINUE RUN in a later session goes on UNRANKED).
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    CHECK(back.unranked);
    const ArenaResult cleared = test::ClearArena(h.rc, 0.0);
    CHECK(cleared.supplies_awarded > 0);
    const RunSummary s = EndAfterArenaOne(h.rc, 10.0);
    CHECK(s.unranked);
    CHECK(s.receipt.unranked);
    CHECK(s.receipt_refusal == "unranked");
    CHECK_FALSE(s.receipt_queued);
    CHECK(h.rc.profile().leaderboard_outbox.empty());
    // Credits and STATISTICS as any run.
    CHECK(s.credits_banked > 0);
    CHECK(h.rc.profile().credits.balance() > creditsBefore);
    CHECK(h.rc.profile().stats.runs_failed == 1);
    // Never in the record's JSON: an UNRANKED record is never sent, so the server never sees the field.
    CHECK(json::parse(SerializeReceipt(s.receipt)).contains("unranked") == false);
}

TEST_CASE("UNRANKED: a run begun RANKED stays RANKED; a resumed save from before UNRANKED is RANKED", "[unranked]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.SetUnrankedPick(true).ok());
    CHECK_FALSE(h.rc.state().unranked);
    json old = json::parse(SerializeRunResume(h.rc.state()));
    CHECK_FALSE(old.contains("unranked"));
    RunState back;
    REQUIRE(ParseRunResume(old.dump(), back).ok());
    CHECK_FALSE(back.unranked);
}

TEST_CASE("UNRANKED: the player's own pick is the first reason a record stays off the boards", "[unranked][leaderboard]") {
    RunSummary s;
    s.run_id = "run_1";
    s.character_id = "alpha";
    s.unranked = true;
    RunReceipt r = MakeReceipt(s, ReceiptContext{"0.3.9q", false}, 1, false, false);
    CHECK(r.unranked);
    CHECK(ReceiptRefusal(r) == "unranked");
    r.unlocked = true;  // the unlocked package has the row too: the end screen says UNRANKED there as well
    r.developer = true;
    CHECK(ReceiptRefusal(r) == "unranked");
    r.unranked = false;
    CHECK(ReceiptRefusal(r) == "unlocked");
}

TEST_CASE("UNRANKED: the style run takes RANKING's pick too", "[unranked][style]") {
    test::Harness h(Shipped());
    REQUIRE(h.rc.SetUnrankedPick(true).ok());
    const Status started = h.rc.StartStyleRun("chris", 5);
    INFO(started.message);
    REQUIRE(started.ok());
    CHECK(h.rc.state().style);
    CHECK(h.rc.state().unranked);
}

TEST_CASE("UNRANKED online: the host's pick marks each PC's checkpoint, it stays marked, and neither PC queues its record",
          "[unranked][online][leaderboard]") {
    const auto content = Shipped();
    constexpr std::uint64_t epoch = 9101;
    // The control: a RANKED online run queues its record on each PC.
    {
        test::Harness h(content);
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9q", false});
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, 20, 9000)).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, Wiped(*content, 1, 5)).ok());
        CHECK_FALSE(h.rc.profile().online_run->unranked);
        auto banked = h.rc.BankOnlineEarnings(epoch, false);
        REQUIRE(banked.ok());
        RunSummary s = *banked;
        CHECK_FALSE(s.unranked);
        h.rc.QueueOnlineReceipt(s, true, kPartner, false);
        CHECK(s.receipt_queued);
        CHECK(h.rc.profile().leaderboard_outbox.size() == 1);
    }
    // The host's PC (its own pick) and the guest's (the host's lobby): the same on both.
    for (const bool host : {true, false}) {
        INFO((host ? "host" : "guest"));
        test::Harness h(content);
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9q", false});
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, 20, 9000), false, 0, {}, true).ok());
        REQUIRE(h.rc.profile().online_run.has_value());
        CHECK(h.rc.profile().online_run->unranked);
        // Kept in the profile file: a CONTINUE in a later game goes on UNRANKED (the host's lobby publishes the saved run's own).
        const auto loaded = ParseProfile(SerializeProfile(h.rc.profile()));
        INFO(loaded.status().message);
        REQUIRE(loaded.ok());
        REQUIRE(loaded->profile.online_run.has_value());
        CHECK(loaded->profile.online_run->unranked);
        // An arena recorded after a lobby that could no longer be read (false) leaves it marked.
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, Wiped(*content, 1, 5), false, 0, {}, false).ok());
        CHECK(h.rc.profile().online_run->unranked);
        auto banked = h.rc.BankOnlineEarnings(epoch, false);
        INFO(banked.status().message);
        REQUIRE(banked.ok());
        RunSummary s = *banked;
        CHECK(s.unranked);
        CHECK(s.credits_banked > 0);  // it pays as any online run
        h.rc.QueueOnlineReceipt(s, host, kPartner, false);
        CHECK(s.receipt_refusal == "unranked");
        CHECK_FALSE(s.receipt_queued);
        CHECK(h.rc.profile().leaderboard_outbox.empty());
    }
}

TEST_CASE("UNRANKED online: an older save's checkpoint reads RANKED; a bad value is refused", "[unranked][online]") {
    const auto content = Shipped();
    test::Harness h(content);
    REQUIRE(h.rc.RecordOnlineEarnings(77, "chris", 1, Cleared(*content, 2, 10, 4000)).ok());
    json doc = json::parse(SerializeProfile(h.rc.profile()));
    CHECK_FALSE(doc["online_run"].contains("unranked"));
    auto loaded = ParseProfile(Resealed(doc));
    REQUIRE(loaded.ok());
    CHECK_FALSE(loaded->profile.online_run->unranked);
    doc["online_run"]["unranked"] = 1;
    CHECK_FALSE(ParseProfile(Resealed(doc)).ok());
}

TEST_CASE("UNRANKED online: Browse Hosts shows the host's pick before anyone joins", "[unranked][online]") {
    namespace ol = rmre5::online_lobby;
    ol::Listing listing;
    listing.unranked = true;
    listing.ascension = 2;
    ol::Row row;
    row.Take(listing);
    CHECK(row.unranked);
    const auto h = ol::BrowseHostOf(row, 0, nullptr);
    CHECK(h.unranked);
    CHECK(h.ascension == 2);
    listing.unranked = false;
    row.Take(listing);
    CHECK_FALSE(ol::BrowseHostOf(row, 0, nullptr).unranked);
}
