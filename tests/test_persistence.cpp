#include <cstdio>
#include <cmath>
#include <fstream>

#include <catch_amalgamated.hpp>

#include "rm/profile.h"
#include "test_support.h"

using namespace rm;
namespace fs = std::filesystem;

namespace {

Profile SampleProfile() {
    Profile p;
    REQUIRE(p.credits.Credit("bank:run_0001", 120) == TxResult::Applied);
    REQUIRE(p.credits.Debit("unlock:character:gamma", 100) == TxResult::Applied);
    REQUIRE(p.credits.Credit("bank:run_0002", 75) == TxResult::Applied);
    p.unlocked_characters = {"gamma"};
    p.unlocked_perks = {"jackpot"};
    p.unlocked_weapons = {"rifle"};
    p.unlocked_albums = {"chelas-test"};
    p.unlocked_voices = {"stranger"};
    p.cosmetics = {"hat"};
    p.stats = {3, 1, 1, 3, 77};
    p.stats.credits_earned = 195;
    p.stats.no_damage_arenas = 2;
    p.stats.s_rank_arenas = 1;
    p.stats.runs_completed_as = {{"alpha", 1}};
    p.next_run_number = 4;
    p.active_run = ActiveRunCheckpoint{"run_0003", "alpha", 0xFFFFFFFFFFFFFFFFull, 1, 9, 31};
    return p;
}

void CheckEqual(const Profile& a, const Profile& b) {
    CHECK(a.schema_version == b.schema_version);
    CHECK(a.credits.balance() == b.credits.balance());
    CHECK(a.credits.transactions() == b.credits.transactions());
    CHECK(a.unlocked_characters == b.unlocked_characters);
    CHECK(a.unlocked_perks == b.unlocked_perks);
    CHECK(a.unlocked_weapons == b.unlocked_weapons);
    CHECK(a.unlocked_albums == b.unlocked_albums);
    CHECK(a.unlocked_voices == b.unlocked_voices);
    CHECK(a.cosmetics == b.cosmetics);
    CHECK(a.emotes == b.emotes);
    CHECK(a.stats.runs_started == b.stats.runs_started);
    CHECK(a.stats.runs_completed == b.stats.runs_completed);
    CHECK(a.stats.runs_failed == b.stats.runs_failed);
    CHECK(a.stats.best_arena == b.stats.best_arena);
    CHECK(a.stats.total_kills == b.stats.total_kills);
    CHECK(a.stats.credits_earned == b.stats.credits_earned);
    CHECK(a.stats.no_damage_arenas == b.stats.no_damage_arenas);
    CHECK(a.stats.s_rank_arenas == b.stats.s_rank_arenas);
    CHECK(a.stats.runs_completed_as == b.stats.runs_completed_as);
    CHECK(a.next_run_number == b.next_run_number);
    REQUIRE(a.active_run.has_value() == b.active_run.has_value());
    if (a.active_run) {
        CHECK(a.active_run->run_id == b.active_run->run_id);
        CHECK(a.active_run->seed == b.active_run->seed);
        CHECK(a.active_run->credits_pending == b.active_run->credits_pending);
        CHECK(a.active_run->kills == b.active_run->kills);
        CHECK(a.active_run->arenas_cleared == b.active_run->arenas_cleared);
    }
}

std::size_t ErrorEvents(const MemorySink& sink) { return sink.Count(EventType::Error); }

}  // namespace

TEST_CASE("a profile saves and loads in a folder the system code page cannot name", "[persistence]") {
    // A friend's Windows user name decides the data folder: "Ștefan" has no ANSI form on most
    // systems, and std::filesystem::path::string() throws on it (2026-11-08).
    test::TempDir dir("unicode");
    const fs::path folder = dir.path() / L"Ștefan 世界";
    MemorySink sink;
    ProfileStore store(folder / "profile.json", &sink);
    Profile saved = SampleProfile();
    REQUIRE_NOTHROW(store.Save(saved));
    REQUIRE(store.Save(saved).ok());
    ProfileLoadResult loaded;
    REQUIRE_NOTHROW(loaded = store.Load());
    CHECK(loaded.source == ProfileSource::Main);
    // A damaged file there reports itself instead of throwing too.
    { std::ofstream(folder / "profile.json") << "not json"; }
    { std::ofstream(store.backup_path()) << "not json"; }
    REQUIRE_NOTHROW((void)store.Load());
}

TEST_CASE("profile serialisation round-trips with checksum", "[persistence]") {
    const Profile p = SampleProfile();
    const std::string text = SerializeProfile(p);
    CHECK(text.find("\"checksum\": \"fnv1a64:") != std::string::npos);
    Result<ParsedProfile> parsed = ParseProfile(text);
    REQUIRE(parsed.ok());
    CHECK(parsed->migrated_from == -1);
    CheckEqual(p, parsed->profile);
    CHECK(parsed->profile.BankedRunIds() == std::vector<std::string>{"run_0001", "run_0002"});
    CHECK(SerializeProfile(parsed->profile) == text);  // canonical
}

TEST_CASE("profile store saves atomically and keeps a backup", "[persistence]") {
    test::TempDir dir("store");
    MemorySink sink;
    ProfileStore store(dir.path() / "nested" / "profile.json", &sink);
    ProfileLoadResult fresh = store.Load();
    CHECK(fresh.source == ProfileSource::Default);
    CHECK(fresh.errors.empty());

    Profile p = SampleProfile();
    REQUIRE(store.Save(p).ok());
    CHECK(fs::exists(store.main_path()));
    CHECK_FALSE(fs::exists(store.temp_path()));
    CHECK_FALSE(fs::exists(store.backup_path()));  // nothing to rotate on the first save
    p.stats.total_kills = 100;
    REQUIRE(store.Save(p).ok());
    REQUIRE(fs::exists(store.backup_path()));
    CHECK(ParseProfile(test::ReadText(store.backup_path()))->profile.stats.total_kills == 77);

    ProfileLoadResult loaded = store.Load();
    CHECK(loaded.source == ProfileSource::Main);
    CheckEqual(p, loaded.profile);
    CHECK(sink.Count(EventType::ProfileSaved) == 2);
}

TEST_CASE("corrupt profiles are preserved and recovered from backup or default", "[persistence]") {
    test::TempDir dir("recover");
    const fs::path main = dir.path() / "profile.json";
    MemorySink sink;
    ProfileStore store(main, &sink);
    Profile good = SampleProfile();
    REQUIRE(store.Save(good).ok());
    good.stats.total_kills = 88;
    REQUIRE(store.Save(good).ok());  // main: 88, bak: 77

    SECTION("truncated JSON -> .bak") {
        const std::string text = test::ReadText(main);
        test::WriteText(main, text.substr(0, text.size() / 2));
        ProfileLoadResult r = store.Load();
        CHECK(r.source == ProfileSource::Backup);
        CHECK(r.profile.stats.total_kills == 77);
        REQUIRE(r.errors.size() == 1);
        CHECK(r.errors[0].find("invalid JSON") != std::string::npos);
        REQUIRE(r.preserved.size() == 1);
        CHECK(r.preserved[0].filename() == "profile.json.corrupt-1");
        CHECK(fs::exists(dir.path() / "profile.json.corrupt-1"));
        CHECK_FALSE(fs::exists(main));
        CHECK(ErrorEvents(sink) == 1);
        // Saving again restores main without clobbering the good backup.
        REQUIRE(store.Save(r.profile).ok());
        CHECK(store.Load().source == ProfileSource::Main);
    }
    SECTION("bad checksum -> .bak") {
        std::string text = test::ReadText(main);
        const auto pos = text.find("\"total_kills\": 88");
        REQUIRE(pos != std::string::npos);
        text.replace(pos, 17, "\"total_kills\": 99");
        test::WriteText(main, text);
        ProfileLoadResult r = store.Load();
        CHECK(r.source == ProfileSource::Backup);
        CHECK(r.errors[0].find("checksum mismatch") != std::string::npos);
    }
    SECTION("wrong schema -> .bak") {
        test::WriteText(main, R"({"schema_version": 99, "credits": 5})");
        ProfileLoadResult r = store.Load();
        CHECK(r.source == ProfileSource::Backup);
        CHECK(r.errors[0].find("unsupported schema_version 99") != std::string::npos);
    }
    SECTION("valid JSON with invalid fields -> .bak") {
        Profile tampered = good;
        nlohmann::json j = nlohmann::json::parse(SerializeProfile(tampered));
        j["credits"] = -5;
        j.erase("checksum");
        const std::string body = j.dump();
        char hex[17];
        std::snprintf(hex, sizeof(hex), "%016llx", static_cast<unsigned long long>(Fnv1a64(body)));
        j["checksum"] = std::string("fnv1a64:") + hex;
        test::WriteText(main, j.dump(2));
        ProfileLoadResult r = store.Load();
        CHECK(r.source == ProfileSource::Backup);
        CHECK(r.errors[0].find("'credits' must be >= 0") != std::string::npos);
    }
    SECTION("main and backup corrupt -> default, both preserved") {
        test::WriteText(main, "{\"schema_version\": 1");
        test::WriteText(store.backup_path(), "not json at all");
        ProfileLoadResult r = store.Load();
        CHECK(r.source == ProfileSource::Default);
        CHECK(r.profile.credits.balance() == 0);
        CHECK(r.errors.size() == 2);
        CHECK(fs::exists(dir.path() / "profile.json.corrupt-1"));
        CHECK(fs::exists(dir.path() / "profile.json.corrupt-2"));
        CHECK(ErrorEvents(sink) == 2);
    }
    SECTION("a corrupt main never overwrites a good backup") {
        test::WriteText(main, "garbage");
        Profile next;
        REQUIRE(store.Save(next).ok());
        CHECK(ParseProfile(test::ReadText(store.backup_path()))->profile.stats.total_kills == 77);
    }
}

TEST_CASE("schema 0 profiles migrate to schema 1", "[persistence]") {
    test::TempDir dir("migrate");
    const fs::path main = dir.path() / "profile.json";
    test::WriteText(main, R"({
      "schema_version": 0,
      "credits": 250,
      "unlocks": ["character:gamma", "perk:jackpot", "weapon:rifle"],
      "runs_started": 4,
      "runs_completed": 2,
      "banked_runs": ["run_0001", "run_0002"],
      "next_run": 5
    })");
    ProfileStore store(main);
    ProfileLoadResult r = store.Load();
    REQUIRE(r.errors.empty());
    CHECK(r.source == ProfileSource::Main);
    CHECK(r.migrated_from == 0);
    const Profile& p = r.profile;
    CHECK(p.schema_version == kProfileSchemaVersion);
    CHECK(p.credits.balance() == 250);
    CHECK(p.unlocked_characters == StringSet{"gamma"});
    CHECK(p.unlocked_perks == StringSet{"jackpot"});
    CHECK(p.unlocked_weapons == StringSet{"rifle"});
    CHECK(p.stats.runs_started == 4);
    CHECK(p.stats.runs_completed == 2);
    CHECK(p.next_run_number == 5);
    CHECK(p.IsRunBanked("run_0002"));
    CHECK(BankRunCredits(r.profile, "run_0001", 10) == TxResult::AlreadyApplied);
    // Saved back as schema 1 with a checksum.
    REQUIRE(store.Save(p).ok());
    const std::string saved = test::ReadText(main);
    CHECK(saved.find("\"schema_version\": 1") != std::string::npos);
    CHECK(store.Load().migrated_from == -1);

    CHECK_FALSE(ParseProfile(R"({"schema_version": 0, "credits": 1, "unlocks": ["hat"]})").ok());
}

TEST_CASE("EndRun banks exactly once across save and reload", "[persistence]") {
    test::TempDir dir("endrun");
    const fs::path main = dir.path() / "profile.json";
    std::string run_id;
    std::int64_t banked = 0;
    {
        ProfileStore store(main);
        test::Harness h(test::LoadFixture(), store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.StartRun("alpha", 99).ok());
        run_id = h.rc.state().run_id;
        for (int arena = 0; arena < 3; ++arena) {
            test::ClearArena(h.rc, arena * 100.0);
            REQUIRE(h.rc.ContinueToRewards().ok());
            if (arena < 2) {
                REQUIRE(h.rc.ChooseReward(0).ok());
                REQUIRE(h.rc.LeaveShop().ok());
                REQUIRE(h.rc.ChooseRoute(0).ok());
            }
        }
        Result<RunSummary> first = h.rc.EndRun();
        REQUIRE(first.ok());
        banked = first->credits_banked;
        CHECK(banked > 0);
        Result<RunSummary> second = h.rc.EndRun();
        REQUIRE(second.ok());
        CHECK(second->already_banked);
        CHECK(second->credits_banked == 0);
        CHECK(h.rc.profile().credits.balance() == banked);
    }
    // "Restart": new store and controller from disk.
    ProfileStore store(main);
    ProfileLoadResult loaded = store.Load();
    REQUIRE(loaded.source == ProfileSource::Main);
    CHECK(loaded.profile.credits.balance() == banked);
    CHECK(loaded.profile.IsRunBanked(run_id));
    CHECK_FALSE(loaded.profile.active_run.has_value());
    Profile reloaded = loaded.profile;
    CHECK(BankRunCredits(reloaded, run_id, banked) == TxResult::AlreadyApplied);
    CHECK(reloaded.credits.balance() == banked);

    test::Harness h2(test::LoadFixture(), loaded.profile, Capabilities::All(), &store);
    CHECK_FALSE(h2.rc.interrupted_run().has_value());
    CHECK(h2.rc.EndRun().code() == ErrorCode::NoActiveRun);
    REQUIRE(h2.rc.StartRun("alpha", 1).ok());
    CHECK(h2.rc.state().run_id == "run_0002");
    CHECK(h2.rc.profile().credits.balance() == banked);
}

TEST_CASE("a crash-interrupted run is banked once at the death rate", "[persistence]") {
    test::TempDir dir("interrupted");
    const fs::path main = dir.path() / "profile.json";
    std::int64_t pending = 0;
    {
        ProfileStore store(main);
        test::Harness h(test::LoadFixture(), store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.StartRun("alpha", 5).ok());
        test::ClearArena(h.rc, 0.0);  // checkpoint saved after the arena
        pending = h.rc.state().credits_pending;
        REQUIRE(pending > 0);
        // Process "crashes": controller destroyed without EndRun.
    }
    ProfileStore store(main);
    ProfileLoadResult loaded = store.Load();
    REQUIRE(loaded.profile.active_run.has_value());
    CHECK(loaded.profile.active_run->credits_pending == pending);

    test::Harness h(test::LoadFixture(), loaded.profile, Capabilities::All(), &store);
    REQUIRE(h.rc.interrupted_run().has_value());
    Result<RunSummary> settled = h.rc.RecoverInterruptedRun();
    REQUIRE(settled.ok());
    CHECK(settled->credits_banked == pending / 2);
    CHECK(settled->end_reason == "interrupted");
    CHECK(h.rc.RecoverInterruptedRun().code() == ErrorCode::NoActiveRun);
    CHECK(h.rc.profile().stats.runs_failed == 1);

    // Even a stale copy of the checkpoint cannot bank the same run twice.
    Profile stale = h.rc.profile();
    stale.active_run = loaded.profile.active_run;
    test::Harness again(test::LoadFixture(), stale);
    Result<RunSummary> repeat = again.rc.RecoverInterruptedRun();
    REQUIRE(repeat.ok());
    CHECK(repeat->already_banked);
    CHECK(repeat->credits_banked == 0);
    CHECK(again.rc.profile().credits.balance() == pending / 2);

    // StartRun settles automatically when the adapter did not.
    test::Harness auto_settle(test::LoadFixture(), loaded.profile);
    REQUIRE(auto_settle.rc.StartRun("alpha", 6).ok());
    CHECK(auto_settle.rc.profile().credits.balance() == pending / 2);
    CHECK(auto_settle.rc.state().run_id == "run_0002");
}

TEST_CASE("a run saved between arenas goes on there after a restart", "[persistence]") {
    test::TempDir dir("resume");
    const fs::path main = dir.path() / "profile.json";
    std::string run_id;
    std::int64_t supplies = 0;
    std::size_t weapons = 0, results = 0;
    int arena_index = 0, keys = 0;
    StringMap<int> perks;
    {
        ProfileStore store(main);
        test::Harness h(test::LoadFixture(), store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.StartRun("alpha", 42).ok());
        // Not in the middle of an arena (its results on are a point too since S3: test_resume_between_arenas.cpp).
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK(h.rc.SaveResumePoint("{}").code == ErrorCode::WrongPhase);
        test::KillN(h.rc, h.rc.RemainingEnemies(), 1.0);
        REQUIRE(h.rc.CompleteArena(30.0).ok());
        REQUIRE(h.rc.ContinueToRewards().ok());
        REQUIRE(h.rc.ChooseReward(0).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        REQUIRE(h.rc.SaveResumePoint(R"({"carry":[[258,1]]})").ok());
        run_id = h.rc.state().run_id;
        supplies = h.rc.state().supplies.balance();
        weapons = h.rc.state().weapons.size();
        results = h.rc.state().results.size();
        arena_index = h.rc.state().arena_index;
        keys = h.rc.state().keys;
        perks = h.rc.state().perks;
        // The game crashes: no EndRun.
    }
    ProfileStore store(main);
    ProfileLoadResult loaded = store.Load();
    REQUIRE(loaded.profile.active_run.has_value());
    CHECK_FALSE(loaded.profile.active_run->resume.empty());
    test::Harness h(test::LoadFixture(), loaded.profile, Capabilities::All(), &store);
    REQUIRE(h.rc.CanResumeRun());
    Result<std::string> adapter = h.rc.ResumeRun();
    INFO(adapter.status().message);
    REQUIRE(adapter.ok());
    CHECK(*adapter == R"({"carry":[[258,1]]})");
    const RunState& r = h.rc.state();
    CHECK(r.active);
    CHECK(r.run_id == run_id);
    CHECK(r.phase == Phase::RouteSelection);
    CHECK(r.route_chosen);
    CHECK(r.arena_index == arena_index);
    CHECK(r.supplies.balance() == supplies);
    CHECK(r.weapons.size() == weapons);
    CHECK(r.results.size() == results);
    CHECK(r.keys == keys);
    CHECK(r.perks == perks);
    CHECK_FALSE(r.character.id.empty());
    CHECK_FALSE(h.rc.CanResumeRun());
    // It plays on: the next arena begins and clears.
    REQUIRE(h.rc.BeginArena(500.0).ok());
    CHECK(h.rc.state().arena_index == arena_index + 1);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 501.0);
    CHECK(h.rc.IsArenaComplete());
}

TEST_CASE("a suspended run goes on from its resume point, the arena played again", "[persistence]") {
    test::Harness h(test::LoadFixture());
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    // Without a resume point it cannot be suspended (the adapter abandons it then).
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.SuspendRun(1.0).code == ErrorCode::NotEligible);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 2.0);
    REQUIRE(h.rc.CompleteArena(3.0).ok());
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    const int before = h.rc.state().arena_index;
    const std::int64_t supplies = h.rc.state().supplies.balance();
    REQUIRE(h.rc.BeginArena(10.0).ok());
    test::KillN(h.rc, h.rc.RemainingEnemies(), 11.0);  // kills in the arena that is then left
    REQUIRE(h.rc.SuspendRun(12.0).ok());
    CHECK_FALSE(h.rc.HasActiveRun());
    REQUIRE(h.rc.CanResumeRun());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.state().arena_index == before);
    CHECK(h.rc.state().supplies.balance() == supplies);
    REQUIRE(h.rc.BeginArena(20.0).ok());
    CHECK(h.rc.state().arena_index == before + 1);
    // Starting another run instead banks the old one (as an interrupted run).
    REQUIRE(h.rc.SuspendRun(21.0).ok());
    REQUIRE(h.rc.StartRun("alpha", 8).ok());
    CHECK_FALSE(h.rc.CanResumeRun());
}

// Background saves (the user's item 12, 2026-11-24: "Save the profile in the background").
TEST_CASE("background saves write the latest profile, in the order asked", "[persistence]") {
    test::TempDir dir("background");
    MemorySink sink;
    ProfileStore store(dir.path() / "profile.json", &sink);
    (void)store.Load();
    store.SetBackground(true);
    REQUIRE(store.background());
    Profile p = SampleProfile();
    for (int kills = 100; kills <= 140; kills += 10) {
        p.stats.total_kills = kills;
        REQUIRE(store.SaveInBackground(p).ok());  // returns at once; a newer one replaces one still waiting
    }
    store.Flush();
    CHECK(ParseProfile(test::ReadText(store.main_path()))->profile.stats.total_kills == 140);
    CHECK_FALSE(fs::exists(store.temp_path()));
    CHECK(store.PumpBackground().empty());
    CHECK(sink.Count(EventType::ProfileSaved) >= 1);  // emitted here, on the caller's thread
    CHECK(sink.Count(EventType::ProfileSaved) <= 5);

    // A save that waits for its file goes after the background one still pending.
    p.stats.total_kills = 150;
    REQUIRE(store.SaveInBackground(p).ok());
    p.stats.total_kills = 160;
    REQUIRE(store.Save(p).ok());
    CHECK(ParseProfile(test::ReadText(store.main_path()))->profile.stats.total_kills == 160);
    CHECK(ParseProfile(test::ReadText(store.backup_path()))->profile.stats.total_kills == 150);
    // Load waits for the worker too.
    p.stats.total_kills = 170;
    REQUIRE(store.SaveInBackground(p).ok());
    CHECK(store.Load().profile.stats.total_kills == 170);

    // Turned off: what waits is written first.
    p.stats.total_kills = 180;
    REQUIRE(store.SaveInBackground(p).ok());
    store.SetBackground(false);
    CHECK_FALSE(store.background());
    CHECK(ParseProfile(test::ReadText(store.main_path()))->profile.stats.total_kills == 180);
    CHECK(ErrorEvents(sink) == 0);
}

TEST_CASE("a background save that fails is reported on the caller's thread", "[persistence]") {
    test::TempDir dir("background-fail");
    // The profile's folder is a file: nothing can be written there.
    const fs::path blocker = dir.path() / "not-a-folder";
    { std::ofstream(blocker) << "x"; }
    MemorySink sink;
    ProfileStore store(blocker / "profile.json", &sink);
    store.SetBackground(true);
    REQUIRE(store.SaveInBackground(SampleProfile()).ok());
    store.Flush();
    const std::vector<Status> failed = store.PumpBackground();
    REQUIRE(failed.size() == 1);
    CHECK(failed[0].code == ErrorCode::PersistenceFailed);
    CHECK(sink.Count(EventType::ProfileSaved) == 0);
    CHECK(store.PumpBackground().empty());  // reported once
}

TEST_CASE("a run's saves go to the background, a purchase's waits for its file", "[persistence]") {
    test::TempDir dir("background-run");
    const fs::path main = dir.path() / "profile.json";
    std::int64_t banked = 0;
    {
        ProfileStore store(main);
        Profile rich = store.Load().profile;
        REQUIRE(rich.credits.Credit("bank:test_seed", 100000) == TxResult::Applied);
        test::Harness h(test::LoadFixture(), rich, Capabilities::All(), &store);
        store.SetBackground(true);
        // The purchase's save is on disk when the purchase returns (no Flush).
        REQUIRE(h.rc.PurchaseUnlock(UnlockKind::Character, "gamma").ok());
        CHECK(ParseProfile(test::ReadText(main))->profile.unlocked_characters.count("gamma") == 1);
        REQUIRE(h.rc.StartRun("alpha", 99).ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.AbandonRun(50.0).ok());
        Result<RunSummary> sum = h.rc.EndRun();
        REQUIRE(sum.ok());
        banked = sum->credits_banked;
        store.Flush();
        CHECK(ParseProfile(test::ReadText(main))->profile.credits.balance() == h.rc.profile().credits.balance());
        CHECK(banked > 0);
        CHECK_FALSE(ParseProfile(test::ReadText(main))->profile.active_run.has_value());
        banked = h.rc.profile().credits.balance();
    }  // the store's worker ends with it
    ProfileStore again(main);
    CHECK(again.Load().profile.credits.balance() == banked);
}

TEST_CASE("online partners keep independent credits after a wipe and retain their offline continue",
          "[persistence][online_credits]") {
    test::TempDir dir("online-earnings");
    const auto content = test::LoadFixture();
    const auto& economy = content->economy().credits;
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto first = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    const auto partial = OnlineArenaEarnings{10, 2, std::llround(2 * economy.per_kill * content->routes().front().credit_mult),
                                            {}, false};
    constexpr std::uint64_t epoch = UINT64_MAX - 20;
    for (const std::string owner : {"alpha", "beta"}) {
        CAPTURE(owner);
        ProfileStore store(dir.path() / (owner + ".json"));
        std::string offlineResume;
        std::int64_t offlineKills = 0;
        {
            test::Harness offline(content, {}, Capabilities::All(), &store);
            REQUIRE(offline.rc.StartRun("alpha", 42).ok());
            test::ClearArena(offline.rc, 0);
            REQUIRE(offline.rc.ContinueToRewards().ok());
            REQUIRE(offline.rc.ChooseReward(0).ok());
            REQUIRE(offline.rc.LeaveShop().ok());
            REQUIRE(offline.rc.ChooseRoute(0).ok());
            REQUIRE(offline.rc.SaveResumePoint(R"({"carry":[[258,1]]})").ok());
            offlineResume = offline.rc.profile().active_run->resume;
            offlineKills = offline.rc.profile().stats.total_kills;
        }
        {
            test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
            REQUIRE(h.rc.CanResumeRun());
            CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, owner, 2, partial).ok());
            auto forged = first;
            forged.credits += 100000;
            CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, owner, 1, forged).ok());
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, owner, 1, first).ok());
            CHECK_FALSE(h.rc.BankOnlineEarnings(epoch, true).ok());
            CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch + 1, owner, 1, first).ok());
            CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, owner, 1, partial).ok());
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, owner, 1, first).ok());
            CHECK(h.rc.profile().credits.balance() == 0);
        }
        {
            test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
            REQUIRE(h.rc.profile().online_run);
            REQUIRE(h.rc.profile().online_run->arenas == std::vector<OnlineArenaEarnings>{first});
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, owner, 2, partial).ok());
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, owner, 2, partial).ok());
            CHECK_FALSE(h.rc.RecordOnlineEarnings(epoch, owner, 3, first).ok());
            CHECK_FALSE(h.rc.BankOnlineEarnings(epoch, true).ok());
        }
        {
            test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
            const auto bestBefore = h.rc.profile().stats.best_arena;
            const auto receipt = h.rc.BankOnlineEarnings(epoch, false);
            REQUIRE(receipt.ok());
            CHECK(receipt->end_reason == "died");
            // The record before the run (2026-12-21): the online run's end's NEW BEST RUN, as solo's EndRun says it.
            CHECK(receipt->previous_best_arena == bestBefore);
            CHECK(receipt->character_id == owner);
            CHECK(receipt->arenas_cleared == 1);
            CHECK(receipt->total_kills == first.kills + partial.kills);
            CHECK(receipt->credits_pending == first.credits + partial.credits);
            CHECK(receipt->credits_banked == static_cast<std::int64_t>(std::floor(receipt->credits_pending * economy.death_rate)));
            CHECK(h.rc.profile().stats.runs_completed == 0);
            CHECK(h.rc.profile().stats.runs_failed == 1);
            CHECK(h.rc.profile().stats.total_kills == offlineKills + receipt->total_kills);
        }
        {
            test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
            const auto original = SerializeProfile(h.rc.profile());
            REQUIRE_FALSE(h.rc.profile().online_run);
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, owner, 1, first).ok());
            REQUIRE(h.rc.BankOnlineEarnings(epoch, false)->already_banked);
            CHECK(SerializeProfile(h.rc.profile()) == original);
            REQUIRE(h.rc.CanResumeRun());
            CHECK(h.rc.profile().active_run->resume == offlineResume);
            REQUIRE(h.rc.ResumeRun().value() == R"({"carry":[[258,1]]})");
        }
    }
}

TEST_CASE("online checkpoints and settlement retry atomically after disk failure",
          "[persistence][online_credits]") {
    test::TempDir dir("online-credit-retry");
    ProfileStore store(dir.path() / "profile.json");
    const auto content = test::LoadFixture();
    test::Harness h(content, {}, Capabilities::All(), &store);
    test::Harness combat(content);
    REQUIRE(combat.rc.StartRun("alpha", 8).ok());
    const auto clear = test::ClearArena(combat.rc, 0);
    const auto award = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    REQUIRE(fs::create_directory(store.temp_path()));
    CHECK(h.rc.RecordOnlineEarnings(912, "beta", 1, award).code == ErrorCode::PersistenceFailed);
    REQUIRE_FALSE(h.rc.profile().online_run);
    REQUIRE(fs::remove(store.temp_path()));
    REQUIRE(h.rc.RecordOnlineEarnings(912, "beta", 1, award).ok());
    const auto initial = SerializeProfile(h.rc.profile());
    REQUIRE(fs::create_directory(store.temp_path()));
    CHECK(h.rc.RecordOnlineEarnings(912, "beta", 2, award).code == ErrorCode::PersistenceFailed);
    CHECK(h.rc.BankOnlineEarnings(912, false).code() == ErrorCode::PersistenceFailed);
    CHECK(h.sink.Count(EventType::RunEnded) == 0);
    CHECK(h.sink.Count(EventType::CharacterUnlocked) == 0);
    CHECK(SerializeProfile(h.rc.profile()) == initial);
    CHECK(SerializeProfile(store.Load().profile) == initial);
    REQUIRE(fs::remove(store.temp_path()));
    SECTION("an interrupted owner receives only confirmed clears") {
        const auto receipt = h.rc.BankOnlineEarnings(912, false);
        REQUIRE(receipt.ok());
        CHECK(receipt->end_reason == "interrupted");
        CHECK(receipt->credits_pending == award.credits);
        CHECK_FALSE(receipt->completed);
        CHECK(store.Load().profile.stats.runs_failed == 1);
        CHECK(h.sink.Count(EventType::RunEnded) == 1);
    }
    SECTION("a full verified run pays its bonus and credits only its local character") {
        const int length = content->economy().run.arena_count;
        for (int arena = 2; arena <= length; ++arena) REQUIRE(h.rc.RecordOnlineEarnings(912, "beta", arena, award).ok());
        const auto receipt = h.rc.BankOnlineEarnings(912, true);
        REQUIRE(receipt.ok());
        CHECK(receipt->end_reason == "complete");
        CHECK(receipt->credits_banked == length * award.credits + content->economy().credits.run_complete_bonus);
        const auto persisted = store.Load().profile;
        CHECK(persisted.stats.runs_completed_as.at("beta") == 1);
        CHECK_FALSE(persisted.stats.runs_completed_as.contains("alpha"));
        CHECK(persisted.stats.runs_failed == 0);
        CHECK(h.rc.BankOnlineEarnings(912, true)->already_banked);
        CHECK(h.sink.Count(EventType::RunEnded) == 1);
    }
}

// 2026-11-30 (the Deck's save said arena 3, the host's arena 2, and CONTINUE ONLINE RUN could not go on): a guest keeps its
// part before the newest and goes on with the one its host's save is at, the other dropped.
TEST_CASE("an online guest keeps its part before the newest until one goes on", "[persistence][online_resume]") {
    test::TempDir dir("online-parts");
    const auto content = test::LoadFixture();
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto award = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    constexpr std::uint64_t epoch = 9100;
    const std::string arena2 = R"({"arena":2})", arena3 = R"({"arena":3})";
    ProfileStore store(dir.path() / "guest.json");
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena2).ok());
        CHECK(h.rc.OnlineContinue()->previous_own.empty());
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena2).ok());  // the same part again: nothing kept twice
        CHECK(h.rc.OnlineContinue()->previous_own.empty());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, award).ok());
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena3).ok());
        CHECK(h.rc.OnlineContinue()->own == arena3);
        CHECK(h.rc.OnlineContinue()->previous_own == arena2);
    }
    {
        // Both parts through the profile file.
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.OnlineContinue() != nullptr);
        CHECK(h.rc.OnlineContinue()->own == arena3);
        CHECK(h.rc.OnlineContinue()->previous_own == arena2);
        CHECK_FALSE(h.rc.KeepOnlinePart(epoch, R"({"arena":4})").ok());  // no such part
        CHECK_FALSE(h.rc.KeepOnlinePart(epoch + 1, arena2).ok());        // another run's
        // The host's save was at arena 2: that part goes on, arena 3's goes.
        REQUIRE(h.rc.KeepOnlinePart(epoch, arena2).ok());
        CHECK(h.rc.OnlineContinue()->own == arena2);
        CHECK(h.rc.OnlineContinue()->previous_own.empty());
    }
    {
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        CHECK(h.rc.OnlineContinue()->own == arena2);
        CHECK(h.rc.OnlineContinue()->previous_own.empty());
        // The next arena reached with nothing before the newest: no change, no failure.
        REQUIRE(h.rc.KeepOnlinePart(epoch, arena2).ok());
    }
}

// Discord #bug-reports "not to continue" (God-Wesker, 0.4.0, 2026-12-24): an online guest's run was kept for CONTINUE ONLINE RUN
// (arena 11 won, arena 12's trip stopped), the game crashed 5 s later, and the next start banked the run: no CONTINUE. A game
// start keeps a saved run that can go on and banks only one nothing can go on from.
TEST_CASE("a game start keeps the saved online run CONTINUE ONLINE RUN can go on with", "[persistence][online_resume]") {
    test::TempDir dir("online-start");
    const auto content = test::LoadFixture();
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto award = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    constexpr std::uint64_t epoch = 63309002478565ULL;
    const std::string part = R"({"arena":3})";
    SECTION("the guest's run, kept after a stop") {
        ProfileStore store(dir.path() / "guest.json");
        {
            test::Harness h(content, {}, Capabilities::All(), &store);
            CHECK_FALSE(h.rc.OnlineRunToBankAtStart());  // no online run
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, award).ok());
            REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", part).ok());
        }
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);  // the next start
        REQUIRE(h.rc.OnlineContinue() != nullptr);
        CHECK_FALSE(h.rc.OnlineRunToBankAtStart());
        CHECK(h.rc.OnlineContinue()->own == part);
    }
    SECTION("the host's run with its save") {
        ProfileStore store(dir.path() / "host.json");
        {
            test::Harness h(content, {}, Capabilities::All(), &store);
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());
            REQUIRE(h.rc.RecordOnlineResume(epoch, true, "Guest", R"({"next":2})", part).ok());
        }
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.OnlineContinue() != nullptr);
        CHECK_FALSE(h.rc.OnlineRunToBankAtStart());
    }
    SECTION("a run with no part to go on from is banked") {
        ProfileStore store(dir.path() / "partless.json");
        {
            test::Harness h(content, {}, Capabilities::All(), &store);
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());  // the game closed before its continuation was saved
        }
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        CHECK(h.rc.OnlineContinue() == nullptr);
        REQUIRE(h.rc.OnlineRunToBankAtStart() == epoch);
        REQUIRE(h.rc.BankOnlineEarnings(epoch, false).ok());
        CHECK_FALSE(h.rc.OnlineRunToBankAtStart());
    }
    SECTION("a kept run whose wipe's record came after it is banked as a death") {
        // The guest's stop kept the run, then the host's wipe arrived at the teardown and was recorded (the second read of
        // this fix): the run is over, not one to go on with.
        ProfileStore store(dir.path() / "wiped.json");
        {
            test::Harness h(content, {}, Capabilities::All(), &store);
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());
            REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", part).ok());
            const auto wipe = OnlineArenaEarnings{
                10, 2, std::llround(2 * content->economy().credits.per_kill * content->routes().front().credit_mult), {}, false};
            REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, wipe).ok());
        }
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        REQUIRE(h.rc.OnlineContinue() != nullptr);  // its part is still there
        REQUIRE(h.rc.OnlineRunToBankAtStart() == epoch);
        const auto banked = h.rc.BankOnlineEarnings(epoch, false);
        REQUIRE(banked.ok());
        CHECK(banked->end_reason == "died");
    }
}

// Card E (2026-12-22, "CONTINUE after a drop mid-fight with health and ammo"): each PC keeps its player's health and bag beside its
// parts as the fight goes (RecordOnlineFight); the parts and the host's save stay (the arena is still played again from the host's
// save before it). The fight stays until a newer one or forgotten: which part it goes with is the adapter's (online_fight_keep.h),
// so a guest whose host's save is at the arena before its newest part (a drop at the clear) still has it.
TEST_CASE("an online fight kept as it goes sits beside the parts until a newer one", "[persistence][online_resume]") {
    test::TempDir dir("online-fight");
    const auto content = test::LoadFixture();
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto award = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    constexpr std::uint64_t epoch = 9150;
    const std::string arena2 = R"({"arena":2})", arena3 = R"({"arena":3,"hp":1000})", won3 = R"({"arena":3,"won":true})";
    const std::string fight3 = R"({"arena":3,"hp":640,"fight":true})", fight3b = R"({"arena":3,"hp":410,"fight":true})";
    ProfileStore store(dir.path() / "guest.json");
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        CHECK_FALSE(h.rc.RecordOnlineFight(epoch, fight3).ok());  // no checkpoint
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, award).ok());
        CHECK_FALSE(h.rc.RecordOnlineFight(epoch, fight3).ok());  // no part to keep it with
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena2).ok());
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, award).ok());
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena3).ok());
        CHECK_FALSE(h.rc.RecordOnlineFight(epoch + 1, fight3).ok());  // another run's
        REQUIRE(h.rc.RecordOnlineFight(epoch, fight3).ok());
        CHECK(store.Load().profile.online_run->fight == fight3);  // saved at once
        REQUIRE(h.rc.RecordOnlineFight(epoch, fight3b).ok());
        const auto* cp = h.rc.OnlineContinue();
        REQUIRE(cp != nullptr);
        CHECK(cp->fight == fight3b);
        CHECK(cp->own == arena3);  // the parts as they were saved
        CHECK(cp->previous_own == arena2);
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", arena3).ok());  // the same part again: the fight stays
        CHECK(h.rc.OnlineContinue()->fight == fight3b);
    }
    {
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);  // through the profile file
        const auto* cp = h.rc.OnlineContinue();
        REQUIRE(cp != nullptr);
        CHECK(cp->fight == fight3b);
        CHECK(cp->own == arena3);
        CHECK(cp->previous_own == arena2);
        REQUIRE(h.rc.RecordOnlineFight(epoch, fight3b).ok());  // the same again: nothing changes
        // The newest part goes on (the next arena reached): the fight stays with it.
        REQUIRE(h.rc.KeepOnlinePart(epoch, arena3).ok());
        CHECK(h.rc.OnlineContinue()->fight == fight3b);
        // The arena won (this guest's save first): the fight stays beside the parts, for the part before the newest when the
        // host's save is still at the arena (a drop at the clear).
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "", won3).ok());
        CHECK(h.rc.OnlineContinue()->own == won3);
        CHECK(h.rc.OnlineContinue()->previous_own == arena3);
        CHECK(h.rc.OnlineContinue()->fight == fight3b);
        REQUIRE(h.rc.KeepOnlinePart(epoch, arena3).ok());
        CHECK(h.rc.OnlineContinue()->own == arena3);
        CHECK(h.rc.OnlineContinue()->fight == fight3b);
        CHECK(store.Load().profile.online_run->fight == fight3b);
        // Forgotten on its own (a run that goes on from its part before the arena).
        REQUIRE(h.rc.RecordOnlineFight(epoch, fight3b).ok());
        REQUIRE(h.rc.RecordOnlineFight(epoch, "").ok());
        CHECK(h.rc.OnlineContinue()->fight.empty());
        CHECK(store.Load().profile.online_run->fight.empty());
        REQUIRE(h.rc.BankOnlineEarnings(epoch, false).ok());
        CHECK_FALSE(h.rc.RecordOnlineFight(epoch, fight3).ok());  // banked: its checkpoint is gone, nothing to keep it with
    }
}

// A saved run that went on plays an arena again (it stopped after that arena's clear, before the next map's save): the
// replay's earnings replace that arena's and any after it; without the replay a changed award is still refused.
TEST_CASE("a replayed online arena's earnings replace it and the arenas after it", "[persistence][online_resume]") {
    const auto content = test::LoadFixture();
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto award = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    const auto wipe = OnlineArenaEarnings{clear.kills, 0, 0, std::nullopt, false};
    test::Harness h(content);
    constexpr std::uint64_t epoch = 9200;
    for (int arena = 1; arena <= 3; ++arena) REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", arena, award).ok());
    CHECK(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, award).ok());                                // a retry: the same
    CHECK(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, wipe).code == ErrorCode::InvalidArgument);  // changed, no replay
    REQUIRE(h.rc.profile().online_run->arenas.size() == 3);
    // Arena 2 again: arenas 2 and 3 go, its new earnings stand.
    REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 2, wipe, true).ok());
    REQUIRE(h.rc.profile().online_run);
    REQUIRE(h.rc.profile().online_run->arenas.size() == 2);
    CHECK(h.rc.profile().online_run->arenas[1] == wipe);
    // Out of order even as a replay: nothing changes.
    CHECK(h.rc.RecordOnlineEarnings(epoch, "alpha", 4, award, true).code == ErrorCode::WrongPhase);
    CHECK(h.rc.profile().online_run->arenas.size() == 2);
}

// M11b B9 (2026-11-30, the user: "maybe a way to continue playing the same run together after someone dropped"): the online
// checkpoint keeps where the run goes on from, through a save and a load, until the run is banked.
TEST_CASE("an online run's continuation survives the profile file and goes with its banking", "[persistence][online_resume]") {
    test::TempDir dir("online-continue");
    const auto content = test::LoadFixture();
    test::Harness simulation(content);
    REQUIRE(simulation.rc.StartRun("alpha", 42).ok());
    const auto clear = test::ClearArena(simulation.rc, 0);
    const auto first = OnlineArenaEarnings{clear.kills, clear.kills, clear.credits_accrued, clear.rating, clear.no_damage};
    constexpr std::uint64_t epoch = 9001;
    ProfileStore store(dir.path() / "host.json");
    {
        test::Harness h(content, {}, Capabilities::All(), &store);
        CHECK_FALSE(h.rc.RecordOnlineResume(epoch, true, "Partner", "{}", "{}").ok());  // no checkpoint yet
        REQUIRE(h.rc.RecordOnlineEarnings(epoch, "alpha", 1, first).ok());
        CHECK(h.rc.OnlineContinue() == nullptr);
        CHECK_FALSE(h.rc.RecordOnlineResume(epoch + 1, true, "Partner", "{}", "{}").ok());  // another run's
        CHECK_FALSE(h.rc.RecordOnlineResume(epoch, true, "Partner", "", "{}").ok());        // a host without its save
        CHECK_FALSE(h.rc.RecordOnlineResume(epoch, false, "Partner", "", "").ok());          // no own part
        REQUIRE(h.rc.RecordOnlineResume(epoch, true, "Partner", R"({"run":"saved"})", R"({"grid":[]})").ok());
        REQUIRE(h.rc.OnlineContinue() != nullptr);
    }
    {
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        const auto* go = h.rc.OnlineContinue();
        REQUIRE(go != nullptr);
        CHECK(go->first_epoch == epoch);
        CHECK(go->host);
        CHECK(go->partner == "Partner");
        CHECK(go->resume == R"({"run":"saved"})");
        CHECK(go->own == R"({"grid":[]})");
        CHECK(go->arenas.size() == 1);
        // The guest's has no save of the host's.
        REQUIRE(h.rc.RecordOnlineResume(epoch, false, "Host", "ignored", R"({"grid":[1]})").ok());
        CHECK(h.rc.OnlineContinue()->resume.empty());
        // Banked: the run cannot go on any more.
        REQUIRE(h.rc.BankOnlineEarnings(epoch, false).ok());
        CHECK(h.rc.OnlineContinue() == nullptr);
        CHECK_FALSE(h.rc.RecordOnlineResume(epoch, true, "Partner", "{}", "{}").ok());
    }
    {
        test::Harness h(content, store.Load().profile, Capabilities::All(), &store);
        CHECK(h.rc.OnlineContinue() == nullptr);
    }
}
