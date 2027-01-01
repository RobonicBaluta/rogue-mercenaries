// Online runs on the boards (2026-12-21, desk online-runs-on-the-boards-with-bounty, the "Online: the same run as solo"
// workshop's L, L1 "pair"): each PC's record of the run (its arenas as the host's clear said them, the arena the team wiped in,
// its length), its record for the boards with the pair's side and the partner's id, the run's end's feats and CAREER's kinds
// of kill online, the clear's kinds on the wire, and the CO-OP board's one row for the two.
#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <limits>

#include "../adapters/re5/src/board_menus.h"
#include "../adapters/re5/src/gameplay_options.h"
#include "../adapters/re5/src/aim_options.h"
#include "../adapters/re5/src/online_arena_codec.h"
#include "../adapters/re5/src/online_run_screens.h"
#include "../adapters/re5/src/online_saved_board.h"
#include "../adapters/re5/src/online_stage_startup.h"
#include "rm/achievements.h"
#include "rm/content.h"
#include "rm/leaderboard.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "rm/rng.h"
#include "test_support.h"

using namespace rm;
namespace aw = rmre5::netprobe::arena_wire;
namespace os = rmre5::online_screens;

namespace {

constexpr const char* kPartner = "0f8fad5b-d9cb-469f-a165-70867728950e";

std::shared_ptr<const Content> Shipped() {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    return r.content;
}

// What an arena pays online (RecordOnlineEarnings checks it): the kills, and a clear's part by its letter.
std::int64_t Paid(const Content& content, int kills, std::optional<Rating> rating) {
    const auto& credits = content.economy().credits;
    const double base = static_cast<double>(credits.per_kill) * kills +
        (rating ? static_cast<double>(credits.per_arena_clear) * credits.rating_mult[RatingIndex(*rating)] : 0.0);
    return std::llround(base * content.routes().front().credit_mult);
}

OnlineArenaEarnings Cleared(const Content& content, int stage, Rating rating, int kills, double seconds, int hits, std::int64_t score) {
    OnlineArenaEarnings a{kills, kills, Paid(content, kills, rating), rating, hits == 0};
    a.stage = stage;
    a.seconds = seconds;
    a.hits = hits;
    a.score = score;
    return a;
}

OnlineArenaEarnings Wiped(const Content& content, int stage, int kills, double seconds) {
    OnlineArenaEarnings a{30, kills, Paid(content, kills, std::nullopt), std::nullopt, false};
    a.stage = stage;
    a.seconds = seconds;
    return a;
}

std::string MapName(const Content& content, int stage) {
    const MapDef* map = content.FindMapByStage(stage);
    REQUIRE(map != nullptr);
    return map->name;
}

std::string Resealed(nlohmann::json j) {
    j.erase("checksum");
    const std::string body = j.dump();
    char hex[17];
    std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
    j["checksum"] = std::string("fnv1a64:") + hex;
    return j.dump();
}

// The run's end's feats and CAREER's kinds of kill (configs/achievements.json's ids are its own; these are the test's).
std::shared_ptr<const achievements::Catalogue> Feats(const Content& content) {
    nlohmann::json j = nlohmann::json::parse(R"({
      "schema": 1,
      "points": {"bronze": 10, "silver": 25, "gold": 50, "platinum": 100},
      "tier_metals": ["bronze", "bronze", "silver", "gold", "platinum"],
      "tier_credits": [100, 250, 500, 1000, 2500],
      "tabs": [{"id": "career", "name": "CAREER"}, {"id": "feats", "name": "FEATS"}],
      "achievements": [
        {"id": "car-head", "tab": "career", "name": "Headhunter", "icon": "skull", "count": "headshot_kills", "tiers": [3, 60, 90, 120, 150], "text": "{n} headshots."},
        {"id": "car-melee", "tab": "career", "name": "Hands On", "icon": "fist", "count": "melee_kills", "tiers": [2, 500, 2500, 7500, 20000], "text": "{n} melee kills."},
        {"id": "car-blast", "tab": "career", "name": "Demolition", "icon": "skull", "count": "explosive_kills", "tiers": [1, 50, 90, 120, 150], "text": "{n} blast kills."},
        {"id": "feat-flawless", "tab": "feats", "name": "Flawless", "icon": "trophy", "metal": "gold", "feat": "flawless_short", "text": "Win a short run untouched."},
        {"id": "feat-handgun", "tab": "feats", "name": "Sidearm", "icon": "trophy", "metal": "silver", "feat": "handgun_short", "text": "Win a short run with handguns."},
        {"id": "feat-frugal", "tab": "feats", "name": "Frugal", "icon": "credits", "metal": "silver", "feat": "no_shop", "text": "Win a run buying nothing."},
        {"id": "feat-quick", "tab": "feats", "name": "Quick Exit", "icon": "skull", "metal": "bronze", "feat": "quick_death", "text": "Die in 30 seconds."}
      ],
      "mastery": [{"id": "runs", "name": "Regular", "icon": "trophy", "metal": "bronze", "count": "runs_as", "target": 1, "text": "Complete a run as {name}."}],
      "mastery_title": "{short} Master"
    })");
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& c : content.characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto c = achievements::LoadCatalogue(j.dump(), names, &error);
    INFO(error);
    REQUIRE(c.has_value());
    return std::make_shared<const achievements::Catalogue>(std::move(*c));
}

bool Has(const std::vector<achievements::Earned>& list, const std::string& id) {
    return std::any_of(list.begin(), list.end(), [&](const achievements::Earned& e) { return e.id == id; });
}

// A short run's four arenas, each with this player's kinds (handgun kills, a headshot and a melee kill, untouched).
void RecordShortRun(test::Harness& h, const Content& content, std::uint64_t epoch, bool hit = false, bool other = false,
                    bool kinds = true) {
    for (int arena = 1; arena <= 4; ++arena) {
        OnlineArenaEarnings a = Cleared(content, arena - 1, Rating::A, 10, 100.0, 0, 5000);
        a.own_kills = 6;
        a.kinds = kinds;
        if (kinds) {
            a.own_handgun = 4;
            a.own_headshots = 1;
            a.own_melee = 1;
            a.own_hit = hit && arena == 2;
            a.own_other = other && arena == 3;
        }
        const Status status = h.rc.RecordOnlineEarnings(epoch, "chris", arena, a);
        INFO(status.message);
        REQUIRE(status.ok());
    }
}

}  // namespace

// 2026-12-21: a boss's or champion's arena has one target, and its adds are kills too. The save's own rule (every version's)
// is no more kills than the target.
TEST_CASE("An arena with more kills than its one boss banks on both PCs, and its save loads again", "[online][online_boards]") {
    const auto content = Shipped();
    CHECK(rmre5::online_startup::AwardTarget(30, 12) == 30);
    CHECK(rmre5::online_startup::AwardTarget(1, 1) == 1);
    CHECK(rmre5::online_startup::AwardTarget(1, 7) == 7);
    CHECK(rmre5::online_startup::AwardTarget(1, UINT64_MAX) == INT32_MAX);
    const bool wiped = GENERATE(false, true);
    auto award = wiped ? Wiped(*content, 511, 7, 90.0) : Cleared(*content, 511, Rating::A, 7, 90.0, 2, 4000);
    award.target = 1;
    test::Harness raw(content);
    CHECK_FALSE(raw.rc.RecordOnlineEarnings(41, "chris", 1, award).ok());  // as it was recorded until now: refused
    award.target = rmre5::online_startup::AwardTarget(1, 7);
    test::Harness h(content);
    const Status status = h.rc.RecordOnlineEarnings(41, "chris", 1, award);
    INFO(status.message);
    REQUIRE(status.ok());
    const std::string text = SerializeProfile(h.rc.profile());
    const auto loaded = ParseProfile(text);
    INFO(loaded.status().message);
    REQUIRE(loaded.ok());
    REQUIRE(loaded->profile.online_run);
    CHECK(loaded->profile.online_run->arenas == h.rc.profile().online_run->arenas);
    CHECK(loaded->profile.online_run->arenas.back().kills == 7);
}

TEST_CASE("Online run on the boards: each PC's record has the host's arenas, the one the team wiped in and the run's length",
          "[online][online_boards][leaderboard]") {
    const auto content = Shipped();
    const auto* length = content->economy().ladder.Find("long");
    REQUIRE(length != nullptr);
    test::Harness h(content);
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9k-test", false});
    constexpr std::uint64_t epoch = 9001;
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, Rating::S, 20, 120.5, 2, 9000)).ok());
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 2, OnlineArenaEarnings::Stop()).ok());
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 3, Cleared(*content, 1, Rating::B, 25, 200.0, 5, 7000)).ok());
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 4, Wiped(*content, 0, 5, 40.0)).ok());
    OnlineRunFacts facts;
    facts.length = "long";
    auto banked = h.rc.BankOnlineEarnings(epoch, false, &facts);
    INFO(banked.status().message);
    REQUIRE(banked.ok());
    RunSummary s = *banked;
    CHECK(s.run_id == "online_9001");
    CHECK(s.end_reason == "died");
    CHECK(s.length_id == "long");
    CHECK(s.arena_count == length->arenas);
    CHECK_FALSE(s.endless);
    REQUIRE(s.arenas.size() == 3);
    CHECK(s.arenas[0].arena == 1);
    CHECK(s.arenas[0].arena_name == MapName(*content, 2));
    CHECK(s.arenas[0].rating == Rating::S);
    CHECK(s.arenas[0].time_seconds == 120.5);
    CHECK(s.arenas[0].kills == 20);
    CHECK(s.arenas[0].hits == 2);
    CHECK(s.arenas[0].score == 9000);
    CHECK_FALSE(s.arenas[0].boss);
    CHECK(s.arenas[1].stop_id == "stop");  // a "?" stop's place: no fight
    CHECK(s.arenas[1].arena_name.empty());
    CHECK(s.arenas[2].arena == 3);
    CHECK(s.arenas[2].arena_name == MapName(*content, 1));
    CHECK(s.arenas[2].rating == Rating::B);
    CHECK(s.unfinished);
    CHECK(s.final_arena == MapName(*content, 0));
    CHECK(s.unfinished_seconds == 40.0);
    CHECK(s.unfinished_kills == 5);
    CHECK(s.run_score == 16000);
    CHECK(s.time_seconds == Catch::Approx(360.5));
    CHECK(s.arenas_cleared == 3);

    // Its record for the boards: two players online, the host's side and its partner, on the CO-OP board.
    RunSummary host = s;
    host.skin_id = "chris_bsaa";
    h.rc.QueueOnlineReceipt(host, true, kPartner, false);
    INFO(host.receipt_refusal);
    CHECK(host.receipt_refusal.empty());
    CHECK(host.receipt_queued);
    REQUIRE(h.rc.profile().leaderboard_outbox.size() == 1);
    const auto r = ParseReceipt(h.rc.profile().leaderboard_outbox.front());
    REQUIRE(r.has_value());
    CHECK(*r == host.receipt);
    CHECK(r->board == "runs");
    CHECK(r->day.empty());
    CHECK(r->players == 2);
    CHECK(r->online);
    CHECK(r->pair_host);
    CHECK(r->partner == kPartner);
    CHECK(r->run_id == "online_9001");
    CHECK(r->character_id == "chris");
    CHECK(r->skin_id == "chris_bsaa");
    CHECK(r->length_id == "long");
    CHECK(r->arena_count == length->arenas);
    CHECK(r->total == 16000);
    CHECK(r->total == ArenasTotal(*r));
    CHECK_FALSE(r->completed);
    CHECK(r->end_reason == "died");
    REQUIRE(r->arenas.size() == 4);
    CHECK(r->arenas[0].map == MapName(*content, 2));
    CHECK(r->arenas[0].seconds == 120.5);
    CHECK(r->arenas[0].hits == 2);
    CHECK(r->arenas[1].map.empty());
    CHECK(r->arenas[1].score == 0);
    CHECK(r->arenas[3].map == MapName(*content, 0));
    CHECK_FALSE(r->arenas[3].cleared);
    CHECK(r->arenas[3].kills == 5);
    CHECK(r->arenas[3].score == 0);  // an online wipe sends no points
    const auto j = nlohmann::json::parse(h.rc.profile().leaderboard_outbox.front());
    CHECK(j["pair"]["host"] == true);
    CHECK(j["pair"]["partner"] == kPartner);
    // Once: the same run again (a retry of the banking's write) queues nothing more.
    RunSummary again = s;
    again.skin_id = "chris_bsaa";
    h.rc.QueueOnlineReceipt(again, true, kPartner, false);
    CHECK(again.receipt_queued);
    CHECK(h.rc.profile().leaderboard_outbox.size() == 1);

    // The guest's PC: its own record of the same run, the guest's side; a partner it does not know, or no id, left out.
    test::Harness guest(content);
    guest.rc.SetReceiptContext(ReceiptContext{"0.3.9k-test", false});
    RunSummary g = s;
    g.skin_id = "sheva_bsaa";
    guest.rc.QueueOnlineReceipt(g, false, "Grindin", false);
    CHECK(g.receipt_queued);
    CHECK_FALSE(g.receipt.pair_host);
    CHECK(g.receipt.partner.empty());
    CHECK(g.receipt.run_id == host.receipt.run_id);
    CHECK(MakeOnlineReceipt(s, ReceiptContext{"v", false}, false, false, "0F8FAD5B-D9CB-469F-A165-70867728950E").partner.empty());
    CHECK(MakeOnlineReceipt(s, ReceiptContext{"v", false}, false, false, kPartner).partner == kPartner);

    // Developer settings on during it, or the unlocked package: not posted.
    test::Harness dev(content);
    dev.rc.SetReceiptContext(ReceiptContext{"0.3.9k-test", false});
    RunSummary d = s;
    dev.rc.QueueOnlineReceipt(d, true, kPartner, true);
    CHECK(d.receipt_refusal == "developer");
    CHECK_FALSE(d.receipt_queued);
    CHECK(dev.rc.profile().leaderboard_outbox.empty());
    test::Harness unlocked(content);
    unlocked.rc.SetReceiptContext(ReceiptContext{"0.3.9k-test", true});
    RunSummary u = s;
    unlocked.rc.QueueOnlineReceipt(u, true, kPartner, false);
    CHECK(u.receipt_refusal == "unlocked");
    CHECK(unlocked.rc.profile().leaderboard_outbox.empty());

    // A co-op daily ranks with the other runs for two: the daily board is one player's a day. Its day goes with it, for
    // DAILY FOR TWO's own board (the Online leaderboards workshop, 2026-12-24), in the record and back.
    RunSummary daily = s;
    daily.daily_date = "2026-12-21";
    CHECK(MakeReceipt(daily, ReceiptContext{"v", false}, 1, false, false).board == "daily");
    for (int players : {3,4}) {
        const auto group = MakeOnlineReceipt(s,ReceiptContext{"v",false},false,false,kPartner,players,players-1);
        CHECK(group.players == players);
        CHECK(group.partner.empty());
        const auto wire = SerializeReceipt(group);
        CHECK_FALSE(nlohmann::json::parse(wire).contains("pair"));
        const auto decoded = ParseReceipt(wire);
        REQUIRE(decoded);
        CHECK(decoded->group_seat == players-1);
        auto wrong = nlohmann::json::parse(wire);
        wrong["group_seat"] = players;
        CHECK_FALSE(ParseReceipt(wrong.dump()));
    }
    const RunReceipt coop = MakeOnlineReceipt(daily, ReceiptContext{"v", false}, false, true, kPartner);
    CHECK(coop.board == "runs");
    CHECK(coop.day.empty());
    CHECK(coop.coop_day == "2026-12-21");
    CHECK(ReceiptRefusal(coop).empty());
    const auto coopJson = nlohmann::json::parse(SerializeReceipt(coop));
    CHECK(coopJson["coop_day"] == "2026-12-21");
    CHECK(coopJson["day"] == "");
    const auto back = ParseReceipt(SerializeReceipt(coop));
    REQUIRE(back.has_value());
    CHECK(*back == coop);
    // Any other online run has none; nor may a run that is not online.
    CHECK_FALSE(nlohmann::json::parse(SerializeReceipt(MakeOnlineReceipt(s, ReceiptContext{"v", false}, false, true, kPartner))).contains("coop_day"));
    RunReceipt offline = coop;
    offline.online = false;
    offline.pair_host = false;
    offline.partner.clear();
    CHECK(ReceiptRefusal(offline) == "pair");
    auto solo = nlohmann::json::parse(SerializeReceipt(coop));
    solo["online"] = false;
    solo.erase("pair");
    CHECK_FALSE(ParseReceipt(solo.dump()).has_value());
    // One player in both seats (one leaderboards file on both PCs): the record names its own player as the partner, and the
    // board counts the run once (board_view5's "both").
    CHECK(MakeOnlineReceipt(s, ReceiptContext{"v", false}, false, false, kPartner).partner == kPartner);
}

TEST_CASE("Online run on the boards: a run that earned the finale has its 13 arenas; a length not known, at least its clears",
          "[online][online_boards][leaderboard]") {
    const auto content = Shipped();
    const auto* marathon = content->economy().ladder.Find("marathon");
    REQUIRE(marathon != nullptr);
    for (const bool known : {true, false}) {
        test::Harness h(content);
        constexpr std::uint64_t epoch = 9003;
        for (int arena = 1; arena <= 5; ++arena)
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", arena, Cleared(*content, arena - 1, Rating::B, 10, 60.0, 1, 3000)).ok());
        OnlineRunFacts facts;
        if (known) {
            facts.length = "marathon";
            facts.arena_count = marathon->arenas + 1;  // the host's run end: the finale's arena added
        }
        auto banked = h.rc.BankOnlineEarnings(epoch, false, &facts);
        REQUIRE(banked.ok());
        CHECK(banked->arena_count == (known ? marathon->arenas + 1 : 5));  // never fewer than its clears (the boards refuse that)
        CHECK(banked->length_id == (known ? "marathon" : ""));
        RunSummary s = *banked;
        s.skin_id = "chris_bsaa";
        const RunReceipt r = MakeOnlineReceipt(s, ReceiptContext{"v", false}, false, true, kPartner);
        CHECK(r.arenas_cleared <= r.arena_count);
    }
}

// Enhanced Movement in runs (2026-12-23, the workshop's "split" boards): an online run with it in the game for one of its arenas
// says so in this PC's record even when it is banked in a later game without it (its saved run keeps the mark).
TEST_CASE("Online run on the boards: free aim, walking or Enhanced Movement in one arena marks the record through a save",
          "[online][online_boards][leaderboard][emlimits][gameplay-options]") {
    const int source = GENERATE(0, 1, 2);
    const bool builtIn = source != 0;
    rmre5::aim::Profiles local;
    local[0].free = source == 2;
    const auto content = Shipped();
    const ReceiptContext ctx{"0.3.9k-test", false};
    test::TempDir dir("online-em-mark");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 9010;
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        h.rc.SetEnhancedMovement(rmre5::gameplay::MovementFor(source == 1, true, !builtIn, !builtIn).withEm ||
                                 rmre5::aim::WithEm(local, true, false));
        h.rc.NoteOnlineMovement(epoch);
        if (builtIn) h.rc.SetEnhancedMovement(false);  // the input hook became unavailable before the first award
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, Rating::A, 10, 90.0, 1, 4000)).ok());
        REQUIRE(h.rc.profile().online_run);
        CHECK(h.rc.profile().online_run->enhanced_movement);
    }
    const auto reloaded = store.Load();
    REQUIRE(reloaded.profile.online_run);
    CHECK(reloaded.profile.online_run->enhanced_movement);
    test::Harness later(content, reloaded.profile, Capabilities::All(), &store);  // a game without it
    auto banked = later.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(banked.ok());
    CHECK(banked->enhanced_movement);
    RunSummary s = *banked;
    s.skin_id = "chris_bsaa";
    CHECK(nlohmann::json::parse(SerializeReceipt(MakeOnlineReceipt(s, ctx, false, true, kPartner)))["enhanced_movement"] == true);

    // Without it: unmarked, and a save from before the mark reads back unmarked; a mark that is not true or false is refused.
    test::TempDir plainDir("online-em-plain");
    ProfileStore plainStore(plainDir.path() / "profile.json");
    {
        test::Harness h(content, {}, Capabilities::All(), &plainStore);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch + 1, "chris", 1, Cleared(*content, 2, Rating::A, 10, 90.0, 1, 4000)).ok());
        CHECK_FALSE(h.rc.profile().online_run->enhanced_movement);
        auto saved = nlohmann::json::parse(SerializeProfile(h.rc.profile()));
        CHECK_FALSE(saved["online_run"].contains("enhanced_movement"));
        const auto older = ParseProfile(Resealed(saved));
        REQUIRE(older.ok());
        CHECK_FALSE(older.value().profile.online_run->enhanced_movement);
        saved["online_run"]["enhanced_movement"] = true;
        const auto marked = ParseProfile(Resealed(saved));
        REQUIRE(marked.ok());
        CHECK(marked.value().profile.online_run->enhanced_movement);
        saved["online_run"]["enhanced_movement"] = "yes";
        CHECK_FALSE(ParseProfile(Resealed(saved)).ok());
        // Turning ON in the menu before abandoning the old save cannot reclassify it.
        h.rc.SetEnhancedMovement(true);
        auto plain = h.rc.BankOnlineEarnings(epoch + 1, false);
        REQUIRE(plain.ok());
        CHECK_FALSE(plain->enhanced_movement);
        RunSummary old = *plain;
        old.skin_id = "chris_bsaa";
        h.rc.QueueOnlineReceipt(old, true, kPartner, false);
        CHECK_FALSE(old.receipt.enhanced_movement);
    }
}

TEST_CASE("An online guest who walks then leaves mid-fight keeps WITH EM on the matching save",
          "[online][online_boards][gameplay-options]") {
    const auto content = Shipped();
    test::TempDir dir("online-em-midfight");
    ProfileStore store(dir.path() / "profile.json");
    constexpr std::uint64_t epoch = 9020;
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, Rating::A, 10, 90.0, 1, 4000)).ok());
        h.rc.SetEnhancedMovement(true);
        h.rc.NoteOnlineMovement(epoch + 1);
        CHECK_FALSE(h.rc.profile().online_run->enhanced_movement);
        h.rc.NoteOnlineMovement(epoch);
    }
    test::Harness later(content, store.Load().profile, Capabilities::All(), &store);
    REQUIRE_FALSE(later.rc.EnhancedMovement());
    const auto banked = later.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(banked.ok());
    RunSummary s = *banked;
    s.skin_id = "chris_bsaa";
    later.rc.QueueOnlineReceipt(s, false, kPartner, false);
    CHECK(s.receipt.enhanced_movement);
}

TEST_CASE("Online run on the boards: the pair is an online record's alone, and reads back only as one",
          "[online][online_boards][leaderboard]") {
    const auto content = Shipped();
    test::Harness h(content);
    constexpr std::uint64_t epoch = 9002;
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "chris", 1, Cleared(*content, 2, Rating::A, 10, 90.0, 1, 4000)).ok());
    auto banked = h.rc.BankOnlineEarnings(epoch, false);
    REQUIRE(banked.ok());
    RunSummary s = *banked;
    s.skin_id = "chris_bsaa";
    const ReceiptContext ctx{"0.3.9k-test", false};
    RunReceipt solo = MakeReceipt(s, ctx, 1, false, false);
    CHECK(ReceiptRefusal(solo).empty());
    CHECK_FALSE(nlohmann::json::parse(SerializeReceipt(solo)).contains("pair"));  // only an online record says it
    solo.pair_host = true;
    CHECK(ReceiptRefusal(solo) == "pair");
    solo.pair_host = false;
    solo.partner = kPartner;
    CHECK(ReceiptRefusal(solo) == "pair");

    const RunReceipt online = MakeOnlineReceipt(s, ctx, false, true, kPartner);
    CHECK(ReceiptRefusal(online).empty());
    const auto j = nlohmann::json::parse(SerializeReceipt(online));
    REQUIRE(ParseReceipt(j.dump()).has_value());
    CHECK(*ParseReceipt(j.dump()) == online);
    auto bad = j;
    bad["pair"]["partner"] = "Grindin";
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = j;
    bad["pair"]["host"] = "yes";
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = j;
    bad["pair"] = true;
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = j;
    bad["pair"].erase("partner");
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = j;
    bad["online"] = false;  // a pair on a record that is not online
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    // An online record from before the pair: none.
    bad = j;
    bad.erase("pair");
    const auto older = ParseReceipt(bad.dump());
    REQUIRE(older.has_value());
    CHECK_FALSE(older->pair_host);
    CHECK(older->partner.empty());
    // The guest's side with no partner known still says its side.
    const auto guest = nlohmann::json::parse(SerializeReceipt(MakeOnlineReceipt(s, ctx, false, false, "")));
    CHECK(guest["pair"]["host"] == false);
    CHECK(guest["pair"]["partner"] == "");
}

TEST_CASE("Online run's end: its feats from each PC's record, CAREER's kinds of kill from the host's clears",
          "[online][online_boards][achievements]") {
    const auto content = Shipped();
    REQUIRE(content->economy().ladder.Find("short") != nullptr);
    REQUIRE(content->economy().ladder.Find("short")->arenas == 4);
    const auto feats = Feats(*content);
    OnlineRunFacts facts;
    facts.length = "short";
    facts.bought = false;
    facts.naira_left = 120;

    SECTION("a short run won untouched with handguns, buying nothing") {
        test::Harness h(content);
        h.rc.SetAchievements(feats);
        h.rc.SetClockHour([] { return 12; });
        RecordShortRun(h, *content, 31);
        // CAREER's counts as each arena is recorded: this player's own kinds.
        CHECK(h.rc.profile().achievements.counters.at("headshot_kills") == 4);
        CHECK(h.rc.profile().achievements.counters.at("melee_kills") == 4);
        CHECK(h.rc.profile().achievements.counters.count("explosive_kills") == 0);
        const auto counted = h.rc.TakeAchievements();
        CHECK(Has(counted, "car-head"));
        CHECK(Has(counted, "car-melee"));
        CHECK_FALSE(Has(counted, "car-blast"));
        REQUIRE(h.rc.BankOnlineEarnings(31, true, &facts).ok());
        const auto got = h.rc.TakeAchievements();
        CHECK(Has(got, "feat-flawless"));
        CHECK(Has(got, "feat-handgun"));
        CHECK(Has(got, "feat-frugal"));
        CHECK_FALSE(Has(got, "feat-quick"));
        REQUIRE(h.rc.OnlineRunAchievements(31) != nullptr);
    }
    SECTION("hit once, another gun once, a purchase: none of those") {
        test::Harness h(content);
        h.rc.SetAchievements(feats);
        h.rc.SetClockHour([] { return 12; });
        RecordShortRun(h, *content, 32, true, true);
        (void)h.rc.TakeAchievements();
        OnlineRunFacts bought = facts;
        bought.bought = true;
        REQUIRE(h.rc.BankOnlineEarnings(32, true, &bought).ok());
        const auto got = h.rc.TakeAchievements();
        CHECK_FALSE(Has(got, "feat-flawless"));
        CHECK_FALSE(Has(got, "feat-handgun"));
        CHECK_FALSE(Has(got, "feat-frugal"));
    }
    SECTION("an older record without kinds: the run's own facts unknown") {
        test::Harness h(content);
        h.rc.SetAchievements(feats);
        h.rc.SetClockHour([] { return 12; });
        RecordShortRun(h, *content, 33, false, false, false);
        CHECK(h.rc.profile().achievements.counters.count("headshot_kills") == 0);
        (void)h.rc.TakeAchievements();
        REQUIRE(h.rc.BankOnlineEarnings(33, true, &facts).ok());
        const auto got = h.rc.TakeAchievements();
        CHECK_FALSE(Has(got, "feat-flawless"));
        CHECK_FALSE(Has(got, "feat-handgun"));
        CHECK(Has(got, "feat-frugal"));  // the host's run end said it
    }
    SECTION("no facts (a run left before its end): no feats") {
        test::Harness h(content);
        h.rc.SetAchievements(feats);
        h.rc.SetClockHour([] { return 12; });
        RecordShortRun(h, *content, 34);
        (void)h.rc.TakeAchievements();
        REQUIRE(h.rc.BankOnlineEarnings(34, true).ok());
        const auto got = h.rc.TakeAchievements();
        CHECK_FALSE(Has(got, "feat-flawless"));
        CHECK_FALSE(Has(got, "feat-frugal"));
    }
    SECTION("a team wipe in the first arena: quick_death within 30 seconds, from the wipe's own time") {
        for (const double seconds : {25.0, 45.0}) {
            test::Harness h(content);
            h.rc.SetAchievements(feats);
            h.rc.SetClockHour([] { return 12; });
            REQUIRE(h.rc.RecordOnlineEarnings(35, "chris", 1, Wiped(*content, 2, 3, seconds)).ok());
            REQUIRE(h.rc.BankOnlineEarnings(35, false, &facts).ok());
            CHECK(Has(h.rc.TakeAchievements(), "feat-quick") == (seconds <= 30.0));
        }
    }
}

TEST_CASE("Online run on the boards: an arena's kinds, map, time and hits are checked, saved and read back",
          "[online][online_boards][persistence]") {
    const auto content = Shipped();
    OnlineArenaEarnings a = Cleared(*content, 3, Rating::A, 12, 75.25, 3, 6000);
    a.kinds = true;
    a.own_headshots = 2;
    a.own_melee = 1;
    a.own_explosive = 3;
    a.own_handgun = 5;
    a.own_other = true;
    a.own_hit = true;
    {
        test::Harness h(content);
        const auto refused = [&](const std::function<void(OnlineArenaEarnings&)>& edit) {
            OnlineArenaEarnings b = a;
            edit(b);
            return !h.rc.RecordOnlineEarnings(80, "chris", 1, b).ok();
        };
        CHECK(refused([](auto& b) { b.own_melee = 13; }));      // above the team's kills
        CHECK(refused([](auto& b) { b.own_handgun = -1; }));
        CHECK(refused([](auto& b) { b.kinds = false; }));       // kinds without saying so
        CHECK(refused([](auto& b) { b.stage = -2; }));
        CHECK(refused([](auto& b) { b.seconds = -1.0; }));
        CHECK(refused([](auto& b) { b.seconds = std::numeric_limits<double>::quiet_NaN(); }));
        CHECK(refused([](auto& b) { b.hits = -1; }));
        REQUIRE(h.rc.RecordOnlineEarnings(80, "chris", 1, a).ok());
    }
    Profile p;
    p.online_run = OnlineRunCheckpoint{80, "chris", {a, OnlineArenaEarnings::Stop()}};
    const std::string text = SerializeProfile(p);
    auto parsed = ParseProfile(text);
    INFO(parsed.status().message);
    REQUIRE(parsed.ok());
    REQUIRE(parsed->profile.online_run);
    CHECK(parsed->profile.online_run->arenas == p.online_run->arenas);
    auto j = nlohmann::json::parse(text);
    CHECK_FALSE(j["online_run"]["arenas"][1].contains("stage"));  // a stop's place: no map
    // An older save has none: unknown.
    auto older = j;
    for (const char* key : {"kinds", "stage", "seconds", "hits"}) older["online_run"]["arenas"][0].erase(key);
    parsed = ParseProfile(Resealed(older));
    REQUIRE(parsed.ok());
    const OnlineArenaEarnings& o = parsed->profile.online_run->arenas[0];
    CHECK_FALSE(o.kinds);
    CHECK(o.own_melee == 0);
    CHECK(o.stage == -1);
    CHECK(o.seconds == 0.0);
    CHECK(o.hits == 0);
    // A bad one is refused, by name.
    const auto refusedAs = [&](const std::function<void(nlohmann::json&)>& edit, const std::string& why) {
        auto bad = j;
        edit(bad["online_run"]["arenas"][0]);
        const auto r = ParseProfile(Resealed(bad));
        if (r.ok()) return false;
        INFO(r.status().message);
        return r.status().message.find(why) != std::string::npos;
    };
    CHECK(refusedAs([](auto& row) { row["kinds"]["melee"] = 13; }, "invalid online arena kinds"));
    CHECK(refusedAs([](auto& row) { row["kinds"].erase("hit"); }, "invalid online arena kinds"));
    CHECK(refusedAs([](auto& row) { row["kinds"] = 4; }, "invalid online arena kinds"));
    CHECK(refusedAs([](auto& row) { row["stage"] = 70000; }, "invalid online arena stage"));
    CHECK(refusedAs([](auto& row) { row["seconds"] = -2.0; }, "invalid online arena seconds"));
    CHECK(refusedAs([](auto& row) { row["hits"] = "three"; }, "invalid online arena hits"));
}

TEST_CASE("Online clear on the wire: each player's kinds of kill and whether they were hit", "[online][online_boards][arena_codec]") {
    rmre5::netprobe::ArenaClear clear{Rating::A, 46, 30, 18, 50, 4};
    rmre5::netprobe::ArenaClearDetail detail;
    detail.hits = 3;
    detail.seats[0] = {4, 2, 1, 6, true, false};
    detail.seats[1] = {0, 9, 0, 0, false, true};
    clear.detail = detail;
    aw::Message m;
    m.slot = 0;
    m.senderIsHost = true;
    m.resourcesReady = true;
    m.senderChallenge = 11;
    m.recipientChallenge = 12;
    m.snapshot.epoch = 5;
    m.snapshot.sequence = 9;
    m.snapshot.target = 30;
    m.snapshot.remaining = 0;
    m.snapshot.phase = rmre5::netprobe::ArenaPhase::Cleared;
    m.snapshot.stage = 0;
    m.snapshot.result = clear;
    aw::Packet packet{};
    REQUIRE(aw::Encode(m, packet));
    aw::Message back;
    REQUIRE(aw::Decode(packet.data(), packet.size(), back));
    REQUIRE(back.snapshot.result);
    REQUIRE(back.snapshot.result->detail);
    CHECK(back.snapshot.result->detail->seats == detail.seats);
    // None above the team's kills.
    auto many = m;
    many.snapshot.result->detail->seats[1].melee = 31;
    CHECK_FALSE(aw::Encode(many, packet));
    // A flag it does not know, or the pad, refused.
    REQUIRE(aw::Encode(m, packet));
    const std::size_t flags = aw::kClearDetailAt + aw::kClearSeatsAt + aw::kClearSeatSize + 8;
    CHECK(packet[flags] == 2);  // the guest: hit
    auto odd = packet;
    odd[flags] |= 64;  // 4 is "climbed El Gigante" since 2026-12-25 (Project Bingo online); 8, 16, 32 since 2026-12-28
    CHECK_FALSE(aw::Decode(odd.data(), odd.size(), back));
    odd = packet;
    odd[aw::kClearDetailAt + 15] = 1;  // the header's last pad
    CHECK_FALSE(aw::Decode(odd.data(), odd.size(), back));
    odd = packet;
    odd[aw::kClearDetailAt + 3] |= 8;  // a flag past half the par time
    CHECK_FALSE(aw::Decode(odd.data(), odd.size(), back));
    // Every achievement online (2026-12-28, desk next-things-for-online's A): each seat's best blast, its boss hits by the knife
    // and by anything else, its build's stats and uncapped gun level, and the team's half the par time, read back the same.
    auto feats = m;
    auto& d = *feats.snapshot.result->detail;
    d.halfPar = true;
    d.seats[0].bestBlast = 5;
    d.seats[0].bossKnife = true;
    d.seats[0].topLevel = 11;
    d.seats[1].bestBlast = 2;
    d.seats[1].bossOther = true;
    d.seats[1].statsFull = true;
    REQUIRE(aw::Encode(feats, packet));
    CHECK(packet[flags] == (2 | 16 | 32));
    CHECK(packet[flags + 1] == 0);
    CHECK(packet[flags - aw::kClearSeatSize + 1] == 11);
    REQUIRE(aw::Decode(packet.data(), packet.size(), back));
    REQUIRE(back.snapshot.result->detail);
    CHECK(*back.snapshot.result->detail == d);
    CHECK(back.snapshot.result->detail->seats[0].bestBlast == 5);
    CHECK(back.snapshot.result->detail->seats[1].statsFull);
    odd = packet;
    odd[aw::kClearDetailAt + aw::kClearSeatsAt + 2] = 31;  // the host's melee kills above the team's
    CHECK_FALSE(aw::Decode(odd.data(), odd.size(), back));
}

TEST_CASE("Online run's end on the wire: each player's shopping and curses and the team's purse", "[online][online_boards][online_screens]") {
    struct Seats {
        std::array<bool, 2> bought{};
        std::array<int, 2> curses{};
        bool SeatBought(int seat) const { return bought[static_cast<std::size_t>(seat)]; }
        int SeatCurses(int seat) const { return curses[static_cast<std::size_t>(seat)]; }
    };
    os::RunEnd e;
    e.known = true;
    e.flags = os::kEndCompleted;
    e.arenaCount = 4;
    e.nairaLeft = 7340;
    e.arenas.push_back({2, os::kArenaClean, 2, 0, 9000, 8000, 120, 20});
    Seats seats;
    seats.bought = {false, true};
    seats.curses = {3, 400};
    os::AddSeats(e, seats);
    CHECK(e.bought == 2);
    CHECK(e.curses[0] == 3);
    CHECK(e.curses[1] == 255);  // a byte's worth
    REQUIRE(os::ValidEnd(e));
    std::array<std::uint8_t, 256> bytes{};
    std::uint8_t* t = bytes.data();
    REQUIRE(os::PutEnd(t, bytes.data() + bytes.size(), e));
    CHECK(static_cast<std::size_t>(t - bytes.data()) == os::EndBytes(e));
    const std::uint8_t* r = bytes.data();
    os::RunEnd back;
    REQUIRE(os::GetEnd(r, bytes.data() + bytes.size(), back));
    CHECK(back == e);
    auto bad = e;
    bad.bought = 4;  // a third seat
    CHECK_FALSE(os::ValidEnd(bad));
    // No run's end known: nothing added.
    os::RunEnd unknown;
    os::AddSeats(unknown, seats);
    CHECK(unknown == os::RunEnd{});
}

TEST_CASE("After an online run: its landing is the run's own row, else its duo's, never another partner's", "[online][online_boards][menu]") {
    leaderboard::Page page;
    page.entries = 9;
    const auto row = [](std::int64_t place, std::string player, std::string partner, std::string run, std::int64_t ranked) {
        leaderboard::Row r;
        r.place = place;
        r.player = std::move(player);
        r.name = r.player;
        r.partner = std::move(partner);
        r.partner_name = r.partner;
        r.run_id = std::move(run);
        r.total = r.ranked = ranked;
        return r;
    };
    page.rows = {row(1, "p-other", "me", "online_5", 90000), row(3, "me", "p-host", "online_7", 60000), row(4, "me", "", "split_1", 50000)};
    using rmre5::boardmenus::LandingRow;
    // This run is on the board: its own row.
    CHECK(LandingRow(page, "me", "online_7", true, "p-host") == &page.rows[1]);
    CHECK(LandingRow(page, "me", "online_7", true, "") == &page.rows[1]);
    // Not (yet): the duo's row (its best stands), never the row with another partner; no duo row without the partner known.
    CHECK(LandingRow(page, "me", "online_9", true, "p-host") == &page.rows[1]);
    CHECK(LandingRow(page, "me", "online_9", true, "") == nullptr);
    CHECK(LandingRow(page, "me", "online_9", true, "p-nobody") == nullptr);
    // The board shows a run that is either one's best: with a better one with someone else, theirs stands and nothing is
    // waited for; a run above all of theirs waits for the partner's record.
    CHECK(LandingRow(page, "me", "online_9", true, "p-nobody", 80000) == &page.rows[0]);
    CHECK(LandingRow(page, "me", "online_9", true, "", 90000) == &page.rows[0]);
    CHECK(LandingRow(page, "me", "online_9", true, "p-nobody", 90001) == nullptr);
    CHECK(LandingRow(page, "me", "online_9", true, "p-host", 80000) == &page.rows[1]);
    // A split-screen run: the player's own row, not a pair's above it.
    CHECK(LandingRow(page, "me", "split_2", false) == &page.rows[2]);
    CHECK(LandingRow(page, "", "online_7", true, "p-host") == nullptr);
    const auto content = Shipped();
    const auto tabs = leaderboard::Tabs(content->economy());
    const auto l = rmre5::boardmenus::LandingOf(tabs[0], page, "me", leaderboard::Period::Week, 3, "online_9", rmre5::metamenus::Same, true, "p-host");
    REQUIRE(l.has_value());
    CHECK(l->place == "3RD");
    CHECK(l->chips.front() == "YOUR BEST STANDS");
    const auto other = rmre5::boardmenus::LandingOf(tabs[0], page, "me", leaderboard::Period::Week, 0, "online_9", rmre5::metamenus::Same, true, "p-nobody", 80000);
    REQUIRE(other.has_value());
    CHECK(other->place == "1ST");
    CHECK(other->chips.front() == "YOUR BEST STANDS");
    CHECK_FALSE(rmre5::boardmenus::LandingOf(tabs[0], page, "me", leaderboard::Period::Week, 0, "online_9", rmre5::metamenus::Same, true, "p-nobody", 95000).has_value());
}

TEST_CASE("ONLINE board: an online pair's one row, the host first, both busts, and either player's own", "[online][online_boards][menu]") {
    const char* body = R"([{"place":1,"entries":2,"player":"p-host","name":"SUPER HOT","character":"chris","skin":"chris_bsaa",
      "total":50000,"ranked":50000,"arenas_cleared":4,"arena_count":4,"partner":"p-guest","partner_name":"Grindin",
      "partner_verified":true,"partner_character":"sheva","partner_skin":"sheva_bsaa","run_id":"online_77"},
      {"place":2,"entries":2,"player":"p-solo","name":"Couch","character":"chris","skin":"chris_bsaa","total":40000,"ranked":40000,
      "arenas_cleared":4,"arena_count":4,"partner":null}])";
    const auto page = leaderboard::ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 2);
    const leaderboard::Row& pair = page->rows[0];
    CHECK(pair.partner == "p-guest");
    CHECK(pair.partner_name == "Grindin");
    CHECK(pair.partner_verified);
    CHECK(pair.partner_character == "sheva");
    CHECK(pair.partner_skin == "sheva_bsaa");
    CHECK(page->rows[1].partner.empty());
    CHECK(pair.Played("p-host"));
    CHECK(pair.Played("p-guest"));
    CHECK_FALSE(pair.Played("p-solo"));
    CHECK_FALSE(pair.Played(""));
    CHECK(leaderboard::Mine(*page, "p-guest") == &page->rows[0]);
    CHECK(leaderboard::Mine(*page, "p-solo") == &page->rows[1]);

    CHECK(rmre5::boardmenus::RowKey(pair) == "p-host+p-guest");
    CHECK(rmre5::boardmenus::RowKey(page->rows[1]) == "p-solo");
    CHECK(rmre5::boardmenus::RowName(pair, rmre5::metamenus::Same) == "SUPER HOT & Grindin");

    const auto content = Shipped();
    const auto tabs = leaderboard::Tabs(content->economy());
    std::size_t coop = tabs.size();
    for (std::size_t i = 0; i < tabs.size(); ++i)
        if (tabs[i].title == "ONLINE") coop = i;  // CO-OP until 2026-12-24 (the Online leaderboards workshop)
    REQUIRE(coop < tabs.size());
    std::vector<rmre5::boardmenus::Board> boards(tabs.size());
    boards[coop].page = *page;
    rmre5::boardmenus::BoardInputs in;
    in.tabs = &tabs;
    in.boards = &boards;
    in.me = "p-guest";
    in.today = "2026-12-21";
    in.period = leaderboard::Period::Week;
    const auto parts = rmre5::boardmenus::BoardScreen(*content, in, rmre5::metamenus::Same, [](const std::string& c, const std::string&) {
        return c == "sheva" ? 9 : 7;
    });
    REQUIRE(parts.table);
    const std::string key = "lb/" + std::to_string(coop) + "/p-host+p-guest";
    const auto item = std::find_if(parts.items.begin(), parts.items.end(), [&](const auto& i) { return i.key == key; });
    REQUIRE(item != parts.items.end());
    CHECK(item->label == "SUPER HOT & Grindin");
    CHECK(item->help.find(" & ") != std::string::npos);
    const auto row = std::find_if(parts.table->rows.begin(), parts.table->rows.end(), [](const auto& r) { return r.name == "SUPER HOT & Grindin"; });
    REQUIRE(row != parts.table->rows.end());
    CHECK(row->mine);  // the guest's own row too
    CHECK(row->partnerPortrait == 9);
    CHECK(std::any_of(row->stats.begin(), row->stats.end(), [](const auto& s) { return s.label == "ONLINE"; }));
    const int mine = rmre5::boardmenus::MineIndex(parts.items, static_cast<int>(coop), "p-guest");
    REQUIRE(mine >= 0);
    CHECK(parts.items[static_cast<std::size_t>(mine)].key == key);
    CHECK(rmre5::boardmenus::MineIndex(parts.items, static_cast<int>(coop), "p-host") == mine);
    CHECK(rmre5::boardmenus::MineIndex(parts.items, static_cast<int>(coop), "p-solo") >= 0);
    CHECK(rmre5::boardmenus::MineIndex(parts.items, static_cast<int>(coop), "p-") == -1);

    // The run's card: both busts.
    rmre5::boardmenus::RunCardInputs card;
    card.tab = &tabs[coop];
    card.page = &*page;
    card.me = "p-host";
    const auto runs = rmre5::boardmenus::RunCards(*content, card, rmre5::metamenus::Same, [](const std::string& c, const std::string&) {
        return c == "sheva" ? 9 : 7;
    });
    REQUIRE(runs.runs);
    REQUIRE(runs.items.size() == 2);
    CHECK(runs.items[0].key == "run/p-host+p-guest");
    CHECK(runs.items[0].category == runs.items[0].key);  // LB and RB step run to run
    const auto& first = (*runs.runs)[0];
    CHECK(first.mine);
    CHECK(first.portrait == 7);
    CHECK(first.partnerPortrait == 9);
    CHECK_FALSE(first.partnerCharacter.empty());
    CHECK((*runs.runs)[1].partnerPortrait == -1);

    // After the run: the guest's place on the CO-OP board is the pair's.
    const auto landing = rmre5::boardmenus::LandingOf(tabs[coop], *page, "p-guest", leaderboard::Period::Week, 0, "online_77");
    REQUIRE(landing.has_value());
    CHECK(landing->place == "1ST");
    REQUIRE_FALSE(landing->nearby.empty());
    CHECK(landing->nearby[0].name == "SUPER HOT & Grindin");
    CHECK(landing->nearby[0].mine);
}

// The user, 2026-12-21: "check that 'better together' achievement is achievable too" (the winter event's "Clear 20 arenas online",
// counted from the runs the boards got): a saved online run given up is sent as solo's abandoned one, with what its save kept.
TEST_CASE("a saved online run given up is sent to the boards with the arenas it cleared", "[online][leaderboard]") {
    const auto content = Shipped();
    test::Harness h(content);
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9k-test", false});
    constexpr std::uint64_t kEpoch = 4242;
    for (int arena = 1; arena <= 3; ++arena)
        REQUIRE(h.rc.RecordOnlineEarnings(kEpoch, "chris", arena, Cleared(*content, arena - 1, Rating::A, 10, 100.0, 0, 5000)).ok());
    rmre5::saved_board::Board kept;
    kept.arenas = 4;
    kept.partner = kPartner;
    kept.perks = {{"chris_pocket_grenades", 1}, {"iron_grip", 2}};
    nlohmann::json own = {{"stage", 3}, {"arena", 4}, {"character", "chris"}, {"skin", "chris_bsaa"}, {"arenas", 4}};
    rmre5::saved_board::Put(own, kept);
    REQUIRE(h.rc.RecordOnlineResume(kEpoch, true, "Sheva Alomar", "{}", own.dump()).ok());

    rmre5::saved_board::Board back;
    REQUIRE(rmre5::saved_board::Read(h.rc.profile().online_run->own, back));
    CHECK(back.skin == "chris_bsaa");
    CHECK(back.arenas == 4);
    CHECK(back.partner == kPartner);
    CHECK(back.perks == kept.perks);
    CHECK_FALSE(back.developer);
    OnlineRunFacts facts;
    facts.length = "short";
    auto banked = h.rc.BankOnlineEarnings(kEpoch, false, &facts);
    REQUIRE(banked.ok());
    RunSummary s = *banked;
    s.skin_id = back.skin;
    s.perks = back.perks;
    h.rc.QueueOnlineReceipt(s, true, back.partner, back.developer);
    INFO(s.receipt_refusal);
    REQUIRE(s.receipt_queued);
    const std::string record = h.rc.profile().leaderboard_outbox.back();
    INFO(record);
    const auto r = ParseReceipt(record);
    REQUIRE(r);
    CHECK(r->online);
    CHECK(r->players == 2);
    CHECK_FALSE(r->completed);
    CHECK(r->length_id == "short");
    CHECK(r->partner == kPartner);
    CHECK(r->total == 15000);
    CHECK(std::count_if(r->arenas.begin(), r->arenas.end(), [](const ReceiptArena& a) { return a.cleared; }) == 3);

    // Played with developer settings: the save says so, and the record stays here.
    kept.developer = true;
    rmre5::saved_board::Put(own, kept);
    REQUIRE(rmre5::saved_board::Read(own.dump(), back));
    CHECK(back.developer);
    // An older save, a broken one and one without a skin have no record to send.
    own.erase("board");
    CHECK_FALSE(rmre5::saved_board::Read(own.dump(), back));
    CHECK_FALSE(rmre5::saved_board::Read("", back));
    CHECK_FALSE(rmre5::saved_board::Read("[1]", back));
    CHECK_FALSE(rmre5::saved_board::Read(R"({"skin":"a","board":3})", back));
    CHECK_FALSE(rmre5::saved_board::Read(R"({"skin":"","board":{}})", back));
    REQUIRE(rmre5::saved_board::Read(R"({"skin":"a","board":{"arenas":"x","partner":3,"perks":{"p":"q","z":0},"developer":1}})", back));
    CHECK(back.arenas == -1);
    CHECK(back.partner.empty());
    CHECK(back.perks.empty());
    CHECK_FALSE(back.developer);
}

TEST_CASE("ONLINE board: a record whose partner's has not come, one player in both seats, RT's lengths and the door", "[online][online_boards][menu]") {
    // The Online leaderboards workshop (2026-12-24): "show it at once, with the partner named; the two become one row when the
    // partner's arrives"; "count it, one row with the name once (BOTH SEATS)"; "a length chip on RT"; "a LEADERBOARDS door in
    // ONLINE CO-OP".
    const char* body = R"([{"place":1,"entries":3,"player":"p-oso","name":"OsoLibertoso","character":"hunk","skin":"hunk_default",
      "total":66839,"ranked":66839,"arenas_cleared":4,"arena_count":4,"partner":null,"online":true,"pair_state":"both","run_id":"online_5"},
      {"place":2,"entries":3,"player":"p-doro","name":"Doro","character":"claire","skin":"claire_default","total":42081,"ranked":42081,
      "arenas_cleared":4,"arena_count":4,"partner":"p-spider","partner_name":"SpiderFudgeX","partner_verified":false,
      "partner_character":null,"partner_skin":null,"online":true,"pair_state":"lone","run_id":"online_6"},
      {"place":3,"entries":3,"player":"p-x","name":"Alone","character":"chris","skin":"chris_bsaa","total":1000,"ranked":1000,
      "arenas_cleared":1,"arena_count":4,"partner":null,"online":true,"pair_state":"lone","run_id":"online_7"}])";
    const auto page = leaderboard::ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 3);
    const auto& both = page->rows[0];
    const auto& lone = page->rows[1];
    CHECK(rmre5::boardmenus::RowName(both, rmre5::metamenus::Same) == "OsoLibertoso");
    CHECK(rmre5::boardmenus::RowName(lone, rmre5::metamenus::Same) == "Doro & SpiderFudgeX");
    CHECK(rmre5::boardmenus::RowName(page->rows[2], rmre5::metamenus::Same) == "Alone");
    CHECK(rmre5::boardmenus::OnlineLine(both, rmre5::metamenus::Same) == "Both seats: OsoLibertoso");
    CHECK(rmre5::boardmenus::OnlineLine(lone, rmre5::metamenus::Same) == "SpiderFudgeX's record to come");
    CHECK(rmre5::boardmenus::OnlineLine(page->rows[2], rmre5::metamenus::Same) == "Alone's record only");
    // A partner the board could not name (no players row): the record's own name only, never "Doro & ".
    auto unnamed = lone;
    unnamed.partner_name.clear();
    CHECK(rmre5::boardmenus::RowName(unnamed, rmre5::metamenus::Same) == "Doro");
    CHECK(rmre5::boardmenus::OnlineLine(unnamed, rmre5::metamenus::Same) == "Doro's record only");

    const auto content = Shipped();
    const auto tabs = leaderboard::Tabs(content->economy());
    const auto chips = leaderboard::LengthChips(content->economy());
    REQUIRE(tabs.size() > 1);
    REQUIRE(tabs[1].title == "ONLINE");
    std::vector<rmre5::boardmenus::Board> boards(tabs.size());
    boards[1].page = *page;
    rmre5::boardmenus::BoardInputs in;
    in.tabs = &tabs;
    in.boards = &boards;
    in.me = "p-doro";
    in.today = "2026-12-24";
    in.period = leaderboard::Period::Week;
    in.lengthChips = &chips;
    in.lengthChip = 1;
    const auto parts = rmre5::boardmenus::BoardScreen(*content, in, rmre5::metamenus::Same, [](const std::string& c, const std::string&) {
        return c.empty() ? -2 : 7;
    });
    REQUIRE(parts.table);
    const auto& t = *parts.table;
    CHECK(t.lengths == std::vector<std::string>{"ALL LENGTHS", "SHORT", "LONG", "MARATHON", "ENDLESS"});
    CHECK(t.length == 1);
    CHECK(t.tabs[1].lengths);
    CHECK_FALSE(t.tabs[0].lengths);
    CHECK(t.tabs[1].info.front() == "Online runs for two, by score.");
    // The lone row: one bust (no partner's character), the partner named, the preview says whose record it is.
    const auto row = std::find_if(t.rows.begin(), t.rows.end(), [](const auto& r) { return r.name == "Doro & SpiderFudgeX"; });
    REQUIRE(row != t.rows.end());
    CHECK(row->partnerPortrait == -1);
    CHECK(row->mine);
    CHECK(std::any_of(row->stats.begin(), row->stats.end(), [](const auto& s) { return s.label == "ONLINE" && s.value == "SpiderFudgeX's record to come"; }));
    const auto who = std::find_if(parts.items.begin(), parts.items.end(), [](const auto& i) { return i.label == "Doro & SpiderFudgeX"; });
    REQUIRE(who != parts.items.end());
    CHECK(who->help.find(" & ") == std::string::npos);  // one character: the record's own
    const auto seats = std::find_if(t.rows.begin(), t.rows.end(), [](const auto& r) { return r.name == "OsoLibertoso"; });
    REQUIRE(seats != t.rows.end());
    CHECK(std::any_of(seats->stats.begin(), seats->stats.end(), [](const auto& s) { return s.value == "Both seats: OsoLibertoso"; }));
    // The run card of a lone row: no partner's bust.
    rmre5::boardmenus::RunCardInputs card;
    card.tab = &tabs[1];
    card.page = &*page;
    card.me = "p-doro";
    card.period = leaderboard::Period::Week;
    card.length = "SHORT";
    const auto runs = rmre5::boardmenus::RunCards(*content, card, rmre5::metamenus::Same, [](const std::string&, const std::string&) { return 7; });
    REQUIRE(runs.runs);
    CHECK((*runs.runs)[1].partnerPortrait == -1);
    CHECK((*runs.runs)[1].partnerCharacter.empty());
    CHECK((*runs.runs)[1].board == "ONLINE SHORT, THIS WEEK");

    // The run's end: the lone record says so; one player in both seats, BOTH SEATS.
    const auto landed = rmre5::boardmenus::LandingOf(tabs[1], *page, "p-doro", leaderboard::Period::All, 0, "online_6",
                                                     rmre5::metamenus::Same, true, "p-spider", 42081, "SHORT");
    REQUIRE(landed.has_value());
    CHECK(landed->title == "SENT TO THE ONLINE BOARD, SHORT");
    CHECK(landed->place == "2ND");
    CHECK(landed->line == "Shown with your side only until your partner's record comes.");
    const auto seated = rmre5::boardmenus::LandingOf(tabs[1], *page, "p-oso", leaderboard::Period::All, 0, "online_5",
                                                     rmre5::metamenus::Same, true, "p-oso", 66839);
    REQUIRE(seated.has_value());
    CHECK(seated->title == "SENT TO THE ONLINE BOARD");
    CHECK(std::find(seated->chips.begin(), seated->chips.end(), "BOTH SEATS") != seated->chips.end());
    CHECK(seated->line == "First place.");
}

// Every achievement online (2026-12-28, desk next-things-for-online's A): an arena's feats beyond its record (the host's clear's
// chain, blast, par and boss hits, this PC's health), Wanderer's stops and Hourglass Hunter's maps listed with the run, and the
// run's end's heals, build and RANDOM's draw.
TEST_CASE("Every achievement online: an arena's feats, a stop, a Bonus Time map and the run's end's", "[online][online_boards][achievements]") {
    const auto content = Shipped();
    const MapDef* bossMap = content->FindMapByStage(103);
    REQUIRE(bossMap != nullptr);
    REQUIRE(bossMap->boss.has_value());
    const std::string cls = bossMap->boss->Key().substr(5);
    nlohmann::json j = nlohmann::json::parse(R"({
      "schema": 1,
      "points": {"bronze": 10, "silver": 25, "gold": 50, "platinum": 100},
      "tier_metals": ["bronze", "bronze", "silver", "gold", "platinum"],
      "tier_credits": [100, 250, 500, 1000, 2500],
      "tabs": [{"id": "career", "name": "CAREER"}, {"id": "feats", "name": "FEATS"}, {"id": "secrets", "name": "SECRETS"}],
      "achievements": [
        {"id": "feat-chain", "tab": "feats", "name": "Chain Reaction", "icon": "skull", "metal": "silver", "feat": "chain_30", "text": "A chain of 30."},
        {"id": "feat-five", "tab": "feats", "name": "Five for One", "icon": "skull", "metal": "silver", "feat": "grenade_5", "text": "5 with one blast."},
        {"id": "feat-knuckles", "tab": "feats", "name": "Bare Knuckles", "icon": "fist", "metal": "silver", "feat": "melee_arena", "text": "Melee only."},
        {"id": "feat-blitz", "tab": "feats", "name": "Blitz", "icon": "clock", "metal": "silver", "feat": "half_par", "text": "Half the par."},
        {"id": "feat-breath", "tab": "feats", "name": "Last Breath", "icon": "skull", "metal": "silver", "feat": "low_health_clear", "text": "Under 5%."},
        {"id": "sec-knife", "tab": "secrets", "name": "Sharp", "icon": "fist", "metal": "gold", "feat": "boss_knife", "text": "Knife only.", "hint": "Bring a knife."},
        {"id": "feat-nm", "tab": "feats", "name": "Nightmare", "icon": "skull", "metal": "gold", "feat": "nightmare_boss:CLS", "text": "Beat it."},
        {"id": "car-stops", "tab": "career", "name": "Wanderer", "icon": "flag", "count": "stops", "tiers": [1, 2, 3, 4, 5], "text": "{n} stops."},
        {"id": "feat-hourglass", "tab": "feats", "name": "Hourglass Hunter", "icon": "clock", "metal": "silver", "count": "bonus_maps", "target": 1, "text": "1 map."},
        {"id": "feat-iron", "tab": "feats", "name": "Iron Will", "icon": "trophy", "metal": "gold", "feat": "no_heal_long", "text": "No heals."},
        {"id": "sec-reliable", "tab": "secrets", "name": "Old Reliable", "icon": "trophy", "metal": "gold", "feat": "barry_m29_10", "text": "M29.", "hint": "Barry."},
        {"id": "feat-dice", "tab": "feats", "name": "Roll the Dice", "icon": "trophy", "metal": "silver", "feat": "random_win", "text": "RANDOM."},
        {"id": "feat-wheel", "tab": "feats", "name": "Wheel of Fortune", "icon": "trophy", "metal": "gold", "count": "random_wins", "target": 1, "text": "1."}
      ],
      "mastery": [{"id": "runs", "name": "Regular", "icon": "trophy", "metal": "bronze", "count": "runs_as", "target": 1, "text": "Complete a run as {name}."}],
      "mastery_title": "{short} Master"
    })");
    for (auto& a : j["achievements"])
        if (a["id"] == "feat-nm") a["feat"] = "nightmare_boss:" + cls;
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& c : content->characters())
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    std::string error;
    auto loaded = achievements::LoadCatalogue(j.dump(), names, &error);
    INFO(error);
    REQUIRE(loaded.has_value());
    const auto cat = std::make_shared<const achievements::Catalogue>(std::move(*loaded));
    const auto record = [&](test::Harness& h, std::uint64_t epoch, int arena, const OnlineArenaFeats* feats, int melee = 6, int boss = -1) {
        OnlineArenaEarnings a = Cleared(*content, boss >= 0 ? boss : arena - 1, Rating::A, 6, 100.0, 0, 5000);
        a.own_kills = 6;
        a.kinds = true;
        a.own_melee = melee;
        if (boss >= 0) {
            a.boss = boss;
            a.nightmare = true;
        }
        const Status status = h.rc.RecordOnlineEarnings(epoch, "barry", arena, a, false, 0, {}, false, feats);
        INFO(status.message);
        REQUIRE(status.ok());
        return h.rc.TakeAchievements();
    };

    SECTION("the arena's feats come with its record: the team's chain and par, this player's blast, melee and health") {
        test::Harness h(content);
        h.rc.SetAchievements(cat);
        h.rc.SetClockHour([] { return 12; });
        OnlineArenaFeats f;
        f.best_chain = 30;
        f.best_blast = 5;
        f.half_par = true;
        f.health_left = 0.03;
        const auto got = record(h, 41, 1, &f);
        CHECK(Has(got, "feat-chain"));
        CHECK(Has(got, "feat-five"));
        CHECK(Has(got, "feat-knuckles"));
        CHECK(Has(got, "feat-blitz"));
        CHECK(Has(got, "feat-breath"));
        REQUIRE(h.rc.OnlineArenaAchievements(41, 1) != nullptr);
        CHECK(Has(*h.rc.OnlineArenaAchievements(41, 1), "feat-blitz"));
    }
    SECTION("short of each: none of them") {
        test::Harness h(content);
        h.rc.SetAchievements(cat);
        h.rc.SetClockHour([] { return 12; });
        OnlineArenaFeats f;
        f.best_chain = 29;
        f.best_blast = 4;
        f.health_left = 0.5;
        const auto got = record(h, 42, 1, &f, 5);
        CHECK_FALSE(Has(got, "feat-chain"));
        CHECK_FALSE(Has(got, "feat-five"));
        CHECK_FALSE(Has(got, "feat-knuckles"));
        CHECK_FALSE(Has(got, "feat-blitz"));
        CHECK_FALSE(Has(got, "feat-breath"));
        // No feats told (an older build's write): melee alone still from the record's own kinds.
        test::Harness none(content);
        none.rc.SetAchievements(cat);
        none.rc.SetClockHour([] { return 12; });
        const auto plain = record(none, 43, 1, nullptr);
        CHECK(Has(plain, "feat-knuckles"));
        CHECK_FALSE(Has(plain, "feat-breath"));
    }
    SECTION("a Nightmare boss beaten with the knife alone: Sharp and its Nightmare feat; another hit takes Sharp away") {
        for (const bool other : {false, true}) {
            test::Harness h(content);
            h.rc.SetAchievements(cat);
            h.rc.SetClockHour([] { return 12; });
            OnlineArenaFeats f;
            f.boss_knife = true;
            f.boss_other = other;
            const auto got = record(h, 44, 1, &f, 6, 103);
            CHECK(Has(got, "feat-nm"));
            CHECK(Has(got, "sec-knife") == !other);
        }
    }
    SECTION("a stop and a Bonus Time map: counted in this profile, listed with the run and the next arena") {
        test::Harness h(content);
        h.rc.SetAchievements(cat);
        h.rc.SetClockHour([] { return 12; });
        (void)record(h, 45, 1, nullptr);
        h.rc.CountOnlineStop(45);
        h.rc.RecordOnlineBonusMap(0, 45);
        const auto got = h.rc.TakeAchievements();
        CHECK(Has(got, "car-stops"));
        CHECK(Has(got, "feat-hourglass"));
        CHECK(h.rc.profile().achievements.counters.at("stops") == 1);
        REQUIRE(h.rc.OnlineRunAchievements(45) != nullptr);
        CHECK(Has(*h.rc.OnlineRunAchievements(45), "car-stops"));
        CHECK(Has(*h.rc.OnlineRunAchievements(45), "feat-hourglass"));
        (void)record(h, 45, 2, nullptr);
        REQUIRE(h.rc.OnlineArenaAchievements(45, 2) != nullptr);
        CHECK(Has(*h.rc.OnlineArenaAchievements(45, 2), "car-stops"));
        CHECK(Has(*h.rc.OnlineArenaAchievements(45, 2), "feat-hourglass"));
        (void)record(h, 45, 3, nullptr);
        REQUIRE(h.rc.OnlineArenaAchievements(45, 3) != nullptr);
        CHECK(h.rc.OnlineArenaAchievements(45, 3)->empty());  // listed once
    }
    SECTION("the same stop again after CONTINUE: Wanderer counts it once, the next stop again") {
        test::Harness h(content);
        h.rc.SetAchievements(cat);
        h.rc.SetClockHour([] { return 12; });
        (void)record(h, 47, 1, nullptr);
        h.rc.CountOnlineStop(47, 2);
        h.rc.CountOnlineStop(47, 2);  // CONTINUE from arena 1's won save: its layer's stop at arena 2 again
        CHECK(h.rc.profile().achievements.counters.at("stops") == 1);
        REQUIRE(h.rc.profile().online_run.has_value());
        CHECK(h.rc.profile().online_run->stops_counted == 2);
        h.rc.CountOnlineStop(47, 4);
        CHECK(h.rc.profile().achievements.counters.at("stops") == 2);
    }
    SECTION("the run's end: no heals in a long run, Barry's M29 past 10, RANDOM's draw won") {
        for (const bool known : {true, false}) {
            test::Harness h(content);
            h.rc.SetAchievements(cat);
            h.rc.SetClockHour([] { return 12; });
            for (int arena = 1; arena <= 4; ++arena) (void)record(h, 46, arena, nullptr);
            OnlineRunFacts facts;
            facts.length = "long";
            facts.heals = known ? 0 : -1;
            facts.top_level = known ? 11 : 10;
            facts.random = known;
            REQUIRE(h.rc.BankOnlineEarnings(46, true, &facts).ok());
            const auto got = h.rc.TakeAchievements();
            CHECK(Has(got, "feat-iron") == known);
            CHECK(Has(got, "sec-reliable") == known);
            CHECK(Has(got, "feat-dice") == known);
            CHECK(Has(got, "feat-wheel") == known);
            CHECK(h.rc.profile().achievements.counters.count("random_win:barry") == (known ? 1u : 0u));
        }
    }
}
