// The Cheaters workshop (2026-12-17, https://claude.ai/artifact/71TMiAFKCJnzc1Qq5P4mer): a fight left comes back with the
// health and ammo it was left with and no Untouched bonus ("leave"), a real crash gives it back as before it ("crash"), an
// older save put back keeps the run off the boards ("copy"), changed rule files pay Credits but never post ("files"), the
// game's trainer marks (adapters/re5/src/fair_play.h, "trainer"), the redone arenas on the boards and the notices' cards
// ("tell").
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/fair_play.h"
#include "../adapters/re5/src/gameplay_options.h"
#include "../adapters/re5/src/aim_options.h"
#include "../adapters/re5/src/send_logs.h"
#include "rm/leaderboard.h"
#include "rm/profile.h"
#include "rm/receipt.h"
#include "rm/run_resume.h"
#include "rm/rule_files.h"
#include "rm/season.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

constexpr const char* kBefore = R"({"before":1})";
constexpr const char* kFight = R"({"fight":1})";

// A run in its first arena, its point before the arena saved, the fight as it goes kept: what the profile holds when the
// game is closed there (QUIT, RETRY, Alt+F4, the Task Manager).
Profile LeftDuringArenaOne() {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.NoteFight(kFight).ok());
    test::KillN(h.rc, 2, 1.0);
    return h.rc.profile();
}

// From the results of the arena just cleared to the next arena's fall and the run's end: the record it leaves.
json EndAfterArenaOne(RunController& rc, double t) {
    REQUIRE(rc.ContinueToRewards().ok());
    REQUIRE(rc.ChooseReward(0).ok());
    REQUIRE(rc.LeaveShop().ok());
    REQUIRE(rc.ChooseRoute(0).ok());
    REQUIRE(rc.BeginArena(t + 100.0).ok());
    test::KillN(rc, 2, t + 101.0);
    REQUIRE(rc.OnPlayerDied(t + 110.0).ok());
    REQUIRE(rc.EndRun().ok());
    REQUIRE(rc.profile().leaderboard_outbox.size() == 1);
    return json::parse(rc.profile().leaderboard_outbox.front());
}

}  // namespace

TEST_CASE("A fight left: CONTINUE RUN plays the arena again as it was left, with no Untouched bonus, and its record says so", "[cheaters]") {
    // The control: the same arena cleared without a hit, never left, is Untouched.
    {
        test::Harness h;
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        const ArenaResult clean = test::ClearArena(h.rc, 0.0);
        CHECK(clean.no_damage);
        CHECK_FALSE(clean.redone);
    }
    const Profile left = LeftDuringArenaOne();
    REQUIRE(left.active_run.has_value());
    CHECK(left.active_run->fight_arena > 0);
    CHECK(left.active_run->fight_adapter == kFight);

    test::Harness g(test::LoadFixture(), left);
    g.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
    REQUIRE(g.rc.CanResumeRun());
    CHECK(g.rc.SavedFightKind() == 1);
    const Result<std::string> adapter = g.rc.ResumeRun();
    REQUIRE(adapter.ok());
    CHECK(*adapter == kFight);  // the health and grid of the moment it was left, not the point before the arena
    CHECK(g.rc.state().redos == 1);
    const ArenaResult again = test::ClearArena(g.rc, 10.0);
    CHECK(again.redone);
    CHECK_FALSE(again.no_damage);  // no hit taken, and still no Untouched: it was played before
    // Cleared: the next point has no fight in it.
    REQUIRE(g.rc.SaveResumePoint(kBefore).ok());
    CHECK(g.rc.profile().active_run->fight_arena == 0);
    CHECK(g.rc.profile().active_run->fight_adapter.empty());

    const json record = EndAfterArenaOne(g.rc, 20.0);
    CHECK(record["redos"] == 1);
    CHECK(record["arenas"][0]["redo"] == true);
    CHECK_FALSE(record["arenas"][1].contains("redo"));  // only on the arenas played again
    const auto parsed = ParseReceipt(record.dump());
    REQUIRE(parsed.has_value());
    CHECK(parsed->redos == 1);
    CHECK(parsed->arenas[0].redo);
    CHECK(ReceiptRefusal(*parsed).empty());  // a redone arena still posts: the boards show it
}

TEST_CASE("Leaving the arena played again counts once more and brings back the same moment", "[cheaters]") {
    test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
    REQUIRE(g.rc.ResumeRun().ok());
    CHECK(g.rc.state().redo_carried);
    // The moment it was left is the resume point's now; no fight is under way until the arena begins again.
    CHECK(g.rc.profile().active_run->resume_adapter == kFight);
    CHECK(g.rc.profile().active_run->fight_arena == 0);
    REQUIRE(g.rc.BeginArena(10.0).ok());  // left again before NoteFight wrote a newer state
    test::Harness k(test::LoadFixture(), g.rc.profile());
    CHECK(k.rc.SavedFightKind() == 1);
    const Result<std::string> adapter = k.rc.ResumeRun();
    REQUIRE(adapter.ok());
    CHECK(*adapter == kFight);
    CHECK(k.rc.state().redos == 2);
    CHECK(k.rc.state().redo_carried);  // still from the moment it was first left, not its start
    const ArenaResult again = test::ClearArena(k.rc, 20.0);
    CHECK(again.redone);
    CHECK_FALSE(again.no_damage);
}

TEST_CASE("Backing out before the arena played again begins counts no second time", "[cheaters]") {
    test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
    REQUIRE(g.rc.ResumeRun().ok());
    CHECK(g.rc.state().redos == 1);
    // The game closed on the loading screen, before the arena began: CONTINUE RUN again.
    test::Harness k(test::LoadFixture(), g.rc.profile());
    CHECK(k.rc.SavedFightKind() == 0);
    const Result<std::string> adapter = k.rc.ResumeRun();
    REQUIRE(adapter.ok());
    CHECK(*adapter == kFight);  // the same moment
    CHECK(k.rc.state().redos == 1);
    CHECK(k.rc.state().redo_carried);
    const ArenaResult again = test::ClearArena(k.rc, 10.0);
    CHECK(again.redone);  // still the arena played again
    CHECK_FALSE(again.no_damage);
}

TEST_CASE("A crash in the arena played again gives back the moment it was left, not the start", "[cheaters]") {
    test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
    REQUIRE(g.rc.ResumeRun().ok());
    REQUIRE(g.rc.BeginArena(10.0).ok());
    REQUIRE(g.rc.NoteFight(R"({"later":1})").ok());
    test::Harness k(test::LoadFixture(), g.rc.profile());
    REQUIRE(k.rc.NoteFightCrashed());
    const Result<std::string> adapter = k.rc.ResumeRun();
    REQUIRE(adapter.ok());
    CHECK(*adapter == kFight);
    CHECK(k.rc.state().redos == 1);
    const ArenaResult again = test::ClearArena(k.rc, 20.0);
    CHECK(again.redone);
    CHECK_FALSE(again.no_damage);
}

TEST_CASE("A fight found left stays left: a later session's crash is not its", "[cheaters]") {
    // The next start read the last session's log and found no crash: left for good.
    {
        test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
        REQUIRE(g.rc.NoteFightLeft());
        CHECK_FALSE(g.rc.NoteFightLeft());  // once
        test::Harness k(test::LoadFixture(), g.rc.profile());
        CHECK_FALSE(k.rc.NoteFightCrashed());  // the session after crashed in the menus
        CHECK(k.rc.SavedFightKind() == 1);
        const Result<std::string> adapter = k.rc.ResumeRun();
        REQUIRE(adapter.ok());
        CHECK(*adapter == kFight);
        CHECK(k.rc.state().redos == 1);
    }
    // QUIT, RETRY or SAVE AND LEAVE during the fight: left at once.
    {
        test::Harness h;
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.NoteFight(kFight).ok());
        REQUIRE(h.rc.SuspendRun(5.0, "quit").ok());
        CHECK(h.rc.profile().active_run->fight_left);
        test::Harness k(test::LoadFixture(), h.rc.profile());
        CHECK_FALSE(k.rc.NoteFightCrashed());
        CHECK(k.rc.SavedFightKind() == 1);
    }
    // The control: a crash the session right after found, never left before.
    {
        test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
        CHECK(g.rc.NoteFightCrashed());
        CHECK_FALSE(g.rc.NoteFightLeft());
        CHECK(g.rc.SavedFightKind() == 2);
    }
}

TEST_CASE("A trainer's marks seen in a fight stay with the run when it is left", "[cheaters]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.NoteFight(kFight).ok());
    h.rc.NoteMark(rmre5::fairplay::kFastFire);
    h.rc.NoteMark(rmre5::fairplay::kFastFire);
    CHECK(h.rc.profile().active_run->fight_marks.at(rmre5::fairplay::kFastFire) == 2);
    for (const bool crashed : {false, true}) {
        test::Harness k(test::LoadFixture(), h.rc.profile());
        if (crashed) REQUIRE(k.rc.NoteFightCrashed());
        REQUIRE(k.rc.ResumeRun().ok());
        CHECK(k.rc.state().marks.at(rmre5::fairplay::kFastFire) == 2);
        CHECK(k.rc.profile().active_run->fight_marks.empty());
        // Backing out and going on again: the same two, not four.
        test::Harness again(test::LoadFixture(), k.rc.profile());
        REQUIRE(again.rc.ResumeRun().ok());
        CHECK(again.rc.state().marks.at(rmre5::fairplay::kFastFire) == 2);
    }
    // The profile file keeps them.
    test::TempDir dir("cheaters_marks");
    ProfileStore store(dir.path() / "profile.json");
    REQUIRE(store.Save(h.rc.profile()).ok());
    const ProfileLoadResult loaded = store.Load();
    REQUIRE(loaded.profile.active_run.has_value());
    CHECK(loaded.profile.active_run->fight_marks.at(rmre5::fairplay::kFastFire) == 2);
}

TEST_CASE("An arena played again from the moment it was left gives its start's things no second time", "[cheaters]") {
    // The point before arena 1 with a stop's supply drop for it.
    Profile left = LeftDuringArenaOne();
    RunState point;
    REQUIRE(ParseRunResume(left.active_run->resume, point).ok());
    point.stop_next.supply_drop = {{772, 1}};
    // And a supply perk's item still waiting at the point (it is given once the arena's clock runs).
    point.item_grants.push_back(ItemGrant{775, 2, "perk"});
    left.active_run->resume = SerializeRunResume(point);
    const auto drops = [](RunController& rc) {
        int n = 0;
        for (const ItemGrant& g : rc.ConsumeItemGrants()) n += g.game_item == 772 ? g.count : 0;
        return n;
    };
    const auto waiting = [](RunController& rc) {
        int n = 0;
        for (const ItemGrant& g : rc.ConsumeItemGrants()) n += g.game_item == 775 ? g.count : 0;
        return n;
    };
    // The control: a crash gives the fight back as before it, the drop and the perk's item with it.
    {
        test::Harness k(test::LoadFixture(), left);
        REQUIRE(k.rc.NoteFightCrashed());
        REQUIRE(k.rc.ResumeRun().ok());
        CHECK(waiting(k.rc) == 2);
        REQUIRE(k.rc.BeginArena(10.0).ok());
        CHECK(drops(k.rc) == 1);
    }
    // Left: the grid of then has them (or had them, used) already.
    {
        test::Harness k(test::LoadFixture(), left);
        REQUIRE(k.rc.ResumeRun().ok());
        CHECK(waiting(k.rc) == 0);
        REQUIRE(k.rc.BeginArena(10.0).ok());
        CHECK(drops(k.rc) == 0);
    }
    // Left before its state was kept (a stop's rule lending guns): from its start, the drop given.
    {
        Profile early = left;
        early.active_run->fight_adapter.clear();
        test::Harness k(test::LoadFixture(), early);
        REQUIRE(k.rc.ResumeRun().ok());
        CHECK_FALSE(k.rc.state().redo_carried);
        CHECK(waiting(k.rc) == 2);
        REQUIRE(k.rc.BeginArena(10.0).ok());
        CHECK(drops(k.rc) == 1);
        CHECK(k.rc.state().arenas.back().redone);
    }
}

TEST_CASE("A real crash gives the fight back as before it, Untouched still to win", "[cheaters]") {
    test::Harness g(test::LoadFixture(), LeftDuringArenaOne());
    REQUIRE(g.rc.NoteFightCrashed());
    CHECK(g.rc.SavedFightKind() == 2);
    const Result<std::string> adapter = g.rc.ResumeRun();
    REQUIRE(adapter.ok());
    CHECK(*adapter == kBefore);
    CHECK(g.rc.state().redos == 0);
    const ArenaResult again = test::ClearArena(g.rc, 10.0);
    CHECK_FALSE(again.redone);
    CHECK(again.no_damage);

    // No fight in the saved run: nothing to give back.
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    test::Harness between(test::LoadFixture(), h.rc.profile());
    CHECK(between.rc.SavedFightKind() == 0);
    CHECK_FALSE(between.rc.NoteFightCrashed());
}

TEST_CASE("The seal: an older save put back keeps the run going, off the boards", "[cheaters]") {
    test::TempDir dir("cheaters_seal");
    ProfileStore store(dir.path() / "profile.json");
    test::Harness h(test::LoadFixture(), Profile{}, Capabilities::All(), &store);
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
    const std::string id = h.rc.SealId();
    CHECK(id.size() == 16);
    CHECK(id.find_first_not_of("0123456789abcdef") == std::string::npos);
    CHECK(h.rc.SealId() == id);  // made once
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    const std::uint64_t serial = h.rc.SealSerial();
    CHECK(serial > 0);  // each save counts
    CHECK_FALSE(h.rc.CheckSeal(serial));
    CHECK_FALSE(h.rc.CheckSeal(serial + 1, 1));  // the .bak copy is one save behind
    CHECK_FALSE(h.rc.state().save_mismatch);
    CHECK(h.rc.CheckSeal(serial + 5));
    CHECK(h.rc.state().save_mismatch);
    CHECK(h.rc.SealSerial() >= serial + 5);  // caught up: the next saves are past the seal
    CHECK_FALSE(h.rc.CheckSeal(serial + 5));

    // It stays with the run through a quit and CONTINUE RUN.
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    REQUIRE(h.rc.SuspendRun(1.0, "test").ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.state().save_mismatch);
    test::ClearArena(h.rc, 2.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    REQUIRE(h.rc.OnPlayerDied(110.0).ok());
    const Result<RunSummary> s = h.rc.EndRun();
    REQUIRE(s.ok());
    CHECK(s->save_mismatch);
    CHECK(h.rc.profile().leaderboard_outbox.empty());  // never posted
    // The record itself says why, if it were sent.
    RunReceipt r = MakeReceipt(*s, ReceiptContext{"0.3.9b", false}, 1, false, false);
    CHECK(ReceiptRefusal(r) == "save");
    store.Flush();
}

TEST_CASE("Changed rule files: the run plays and pays, and never posts", "[cheaters]") {
    // The control: the same run with the shipped rules posts.
    {
        test::Harness h;
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        test::ClearArena(h.rc, 0.0);
        const json record = EndAfterArenaOne(h.rc, 10.0);
        CHECK(record["rules_changed"] == false);
        CHECK(record["save_mismatch"] == false);
        CHECK(record["marks"] == json::object());
    }
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
    h.rc.SetRulesChanged({"perks.json"});
    CHECK(h.rc.RulesChanged() == std::vector<std::string>{"perks.json"});
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.state().rules_changed);
    const ArenaResult cleared = test::ClearArena(h.rc, 0.0);
    CHECK(cleared.supplies_awarded > 0);  // it plays and pays as any run
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(100.0).ok());
    REQUIRE(h.rc.OnPlayerDied(110.0).ok());
    const Result<RunSummary> s = h.rc.EndRun();
    REQUIRE(s.ok());
    CHECK(s->rules_changed);
    CHECK(h.rc.profile().leaderboard_outbox.empty());
    CHECK(ReceiptRefusal(MakeReceipt(*s, ReceiptContext{"0.3.9b", false}, 1, false, false)) == "rules");
}

TEST_CASE("P2 free aim on continue follows the saved seats, independent of title menu selection", "[gameplay-options][cheaters]") {
    const bool two = GENERATE(false, true);
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    if (two) REQUIRE(h.rc.AddSeat("beta", "").ok());
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    test::Harness g(test::LoadFixture(), h.rc.profile());
    REQUIRE(g.rc.ResumeRun(true).ok());
    CHECK(g.rc.state().enhanced_movement == two);
    RunState stored;
    REQUIRE(ParseRunResume(g.rc.profile().active_run->resume, stored).ok());
    CHECK(stored.enhanced_movement == two);
}

TEST_CASE("Built-in walking or free aim keeps ranked runs on WITH EM through OFF and a save, then resets for a new run",
          "[cheaters][gameplay-options]") {
    const bool freeAim = GENERATE(false, true);
    const auto marked = [freeAim](bool on) {
        rmre5::aim::Profiles local;
        local[0].free = freeAim && on;
        return rmre5::gameplay::MovementFor(!freeAim && on, true, false, false).withEm ||
               rmre5::aim::WithEm(local, true, false);
    };
    for (bool startOn : {false, true}) {
        test::Harness h;
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
        h.rc.SetEnhancedMovement(marked(startOn));
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        CHECK_FALSE(h.rc.state().unranked);
        CHECK(h.rc.state().enhanced_movement == startOn);
        if (!startOn) h.rc.SetEnhancedMovement(marked(true));
        h.rc.SetEnhancedMovement(marked(false));
        CHECK_FALSE(h.rc.EnhancedMovement());
        RunState back;
        REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
        CHECK(back.enhanced_movement);
        test::ClearArena(h.rc, 0.0);
        const auto posted = ParseReceipt(EndAfterArenaOne(h.rc, 10.0).dump());
        REQUIRE(posted.has_value());
        CHECK(posted->enhanced_movement);
        CHECK(ReceiptRefusal(*posted).empty());
        REQUIRE(h.rc.StartRun("alpha", 8).ok());
        CHECK_FALSE(h.rc.state().enhanced_movement);
    }
}

TEST_CASE("Continuing with walking ON marks even a clean checkpoint before a mid-fight exit", "[cheaters][gameplay-options]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.SaveResumePoint(kBefore).ok());
    REQUIRE(h.rc.SuspendRun(1.0, "leave").ok());
    h.rc.SetEnhancedMovement(true);
    REQUIRE(h.rc.ResumeRun().ok());
    REQUIRE(h.rc.BeginArena(2.0).ok());
    REQUIRE(h.rc.NoteFight(kFight).ok());
    REQUIRE(h.rc.SuspendRun(3.0, "leave").ok());
    h.rc.SetEnhancedMovement(false);
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.state().enhanced_movement);
}

TEST_CASE("Enhanced Movement in the game: the run's record says so, and it posts as any run", "[cheaters][emlimits]") {
    // The Enhanced Movement in runs workshop (2026-12-23): EM is limited in runs and its runs get a board of their own.
    {
        test::Harness h;  // the control: without it
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        test::ClearArena(h.rc, 0.0);
        CHECK(EndAfterArenaOne(h.rc, 10.0)["enhanced_movement"] == false);
    }
    {
        // Its DLL seen only once the run is on (the adapter's first look): the run is marked from then.
        test::Harness h;
        h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        CHECK_FALSE(h.rc.state().enhanced_movement);
        h.rc.SetEnhancedMovement(true);
        CHECK(h.rc.EnhancedMovement());
        CHECK(h.rc.state().enhanced_movement);
        // Its point between arenas keeps it (a run continued in a later session).
        RunState back;
        REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
        CHECK(back.enhanced_movement);
        test::ClearArena(h.rc, 0.0);
        const json record = EndAfterArenaOne(h.rc, 10.0);
        CHECK(record["enhanced_movement"] == true);
        const auto parsed = ParseReceipt(record.dump());
        REQUIRE(parsed.has_value());
        CHECK(parsed->enhanced_movement);
        CHECK(ReceiptRefusal(*parsed).empty());  // it posts
    }
    // A run begun with it in the game: marked from its start.
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
    h.rc.SetEnhancedMovement(true);
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    CHECK(h.rc.state().enhanced_movement);
    test::ClearArena(h.rc, 0.0);
    CHECK(EndAfterArenaOne(h.rc, 10.0)["enhanced_movement"] == true);
}

TEST_CASE("The rule files: the repository's are the shipped ones; a changed number is caught, line endings and the fan maps switch are not", "[cheaters]") {
    const ContentSources shipped = ReadContentSources(test::ConfigDir());
    CHECK(ChangedRuleFiles(shipped).empty());
    CHECK(ShippedRuleHashes().size() == ContentFiles().size());

    ContentSources crlf = shipped;
    std::string with;
    for (const char c : crlf.perks) {
        if (c == '\n') with += '\r';
        with += c;
    }
    crlf.perks = "\xEF\xBB\xBF" + with;  // saved by Notepad: a BOM and CRLF
    CHECK(ChangedRuleFiles(crlf).empty());

    // The package turns the fan maps off while they are held back; a player may turn them on: neither is a change.
    ContentSources fan = shipped;
    const std::size_t block = fan.economy.find("\"fan_maps\": {");
    REQUIRE(block != std::string::npos);
    const std::size_t on = fan.economy.find("\"enabled\": true", block);
    REQUIRE(on != std::string::npos);
    fan.economy.replace(on, 15, "\"enabled\": false");
    CHECK(ChangedRuleFiles(fan).empty());

    ContentSources edited = shipped;
    const std::size_t digit = edited.weapons.find_first_of("123456789");
    REQUIRE(digit != std::string::npos);
    edited.weapons[digit] = edited.weapons[digit] == '9' ? '8' : static_cast<char>(edited.weapons[digit] + 1);
    edited.economy += " ";
    CHECK(ChangedRuleFiles(edited) == std::vector<std::string>{"weapons.json", "economy.json"});

    ContentSources missing = shipped;
    missing.stops.clear();
    CHECK(ChangedRuleFiles(missing) == std::vector<std::string>{"stops.json"});

    CHECK(RuleFileHash("perks.json", "a\r\nb") == RuleFileHash("perks.json", "a\nb"));
    CHECK(RuleFileHash("perks.json", "a\nb") != RuleFileHash("perks.json", "a\nc"));
    CHECK(RuleFileHash("perks.json", "x").size() == 16);
}

TEST_CASE("A trainer's marks: hits that take no health, a magazine that never empties, a gun faster than any gun", "[cheaters]") {
    using namespace rmre5::fairplay;
    const int down = 300;
    CHECK(HitTookNoHealth(200, 1000, 1000, false, down));
    CHECK_FALSE(HitTookNoHealth(200, 1000, 800, false, down));   // it took health
    CHECK_FALSE(HitTookNoHealth(0, 1000, 1000, false, down));    // the mod let none through (a dodge, a block)
    CHECK_FALSE(HitTookNoHealth(200, 1000, 1000, true, down));   // a cheat death caught it
    CHECK_FALSE(HitTookNoHealth(800, 1000, 1000, false, down));  // to the dying line or past it: the game's own rules there

    // Sixty hits over twenty seconds, not one round spent: a magazine that never empties, marked once.
    {
        MagazineWatch w;
        int marks = 0;
        for (int i = 0; i < 80; ++i) {
            const double t = i * 0.4;
            w.Tick(t, 0x1000, 0x010, 12, false);
            marks += w.Hit(t, 0x1000, 0x010, 12, false).endless ? 1 : 0;
        }
        CHECK(marks == 1);
    }
    // The same hits with rounds spent (and reloads), or a gun that never runs out by the run's rules: nothing.
    {
        MagazineWatch w;
        bool marked = false;
        int count = 12;
        for (int i = 0; i < 80; ++i) {
            const double t = i * 0.4;
            count = count == 1 ? 12 : count - 1;
            w.Tick(t, 0x1000, 0x010, count, false);
            marked |= w.Hit(t, 0x1000, 0x010, count, false).endless;
        }
        CHECK_FALSE(marked);
        MagazineWatch inf;
        for (int i = 0; i < 80; ++i) marked |= inf.Hit(i * 0.4, 0x1000, 0x010, 12, true).endless;
        CHECK_FALSE(marked);
    }
    // Sixty quick hits in under twenty seconds (a shotgun's pellets on a crowd): not yet a mark.
    {
        MagazineWatch w;
        bool marked = false;
        for (int i = 0; i < 60; ++i) marked |= w.Hit(i * 0.1, 0x1000, 0x010, 8, false).endless;
        CHECK_FALSE(marked);
    }
    // Rounds out faster than any gun: 50 in one second; a machine gun's 15 a second is not.
    {
        MagazineWatch w;
        int count = 100;
        bool fast = false;
        for (int i = 0; i <= 20; ++i) {
            fast |= w.Tick(i * 0.05, 0x2000, 0x020, count, false).fast;
            count -= 1;  // 20 a second
        }
        CHECK_FALSE(fast);
        for (int i = 0; i <= 20; ++i) {
            fast |= w.Tick(2.0 + i * 0.02, 0x2000, 0x020, count, false).fast;
            count -= 3;  // 150 a second
        }
        CHECK(fast);
    }
    // A gun swapped for another with fewer rounds is no shot.
    {
        MagazineWatch w;
        w.Tick(0.0, 0x2000, 0x020, 100, false);
        CHECK_FALSE(w.Tick(0.01, 0x3000, 0x030, 1, false).fast);
        CHECK_FALSE(w.Tick(0.02, 0x2000, 0x020, 50, false).fast);
    }
    // The same slot laid out anew with another gun, fewer rounds in it: no shots. Fifty rounds gone in one tick (a hand-back,
    // a long hitch): none either. The control: the same fifty over ten ticks are fast.
    {
        MagazineWatch w;
        bool fast = false;
        fast |= w.Tick(0.0, 0x2000, 0x020, 100, false).fast;
        fast |= w.Tick(0.01, 0x2000, 0x021, 2, false).fast;
        fast |= w.Tick(0.02, 0x2000, 0x020, 100, false).fast;
        fast |= w.Tick(0.03, 0x2000, 0x020, 50, false).fast;
        CHECK_FALSE(fast);
        int count = 50;
        for (int i = 1; i <= 10; ++i) fast |= w.Tick(0.03 + i * 0.05, 0x2000, 0x020, count -= 5, false).fast;
        CHECK(fast);
    }
    // Hits counted for one gun are not another's that comes into its slot.
    {
        MagazineWatch w;
        bool marked = false;
        for (int i = 0; i < 59; ++i) marked |= w.Hit(i * 0.4, 0x1000, 0x010, 12, false).endless;
        for (int i = 0; i < 5; ++i) marked |= w.Hit(30.0 + i * 0.4, 0x1000, 0x011, 12, false).endless;
        CHECK_FALSE(marked);
    }
}

TEST_CASE("A trainer's marks are counted in the run and its record", "[cheaters]") {
    test::Harness h;
    h.rc.SetReceiptContext(ReceiptContext{"0.3.9b", false});
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.NoteMark(rmre5::fairplay::kHitNoHealth);
    h.rc.NoteMark(rmre5::fairplay::kHitNoHealth);
    test::KillN(h.rc, h.rc.RemainingEnemies(), 1.0);
    REQUIRE(h.rc.CompleteArena(30.0).ok());
    const json record = EndAfterArenaOne(h.rc, 40.0);
    CHECK(record["marks"] == json{{"hit_no_health", 2}});
    const auto parsed = ParseReceipt(record.dump());
    REQUIRE(parsed.has_value());
    CHECK(parsed->marks.at("hit_no_health") == 2);
    CHECK(ReceiptRefusal(*parsed).empty());  // it posts, and the server holds it for a look
}

TEST_CASE("The record's new fields: an older record reads, bad ones do not", "[cheaters]") {
    const std::string old = test::ReadText(test::ConfigDir().parent_path() / "server" / "supabase" / "tests" / "receipt_from_core.json");
    json j = json::parse(old);
    for (const char* k : {"redos", "save_mismatch", "rules_changed", "marks", "enhanced_movement"}) j.erase(k);
    const auto before = ParseReceipt(j.dump());
    REQUIRE(before.has_value());
    CHECK(before->redos == 0);
    CHECK_FALSE(before->save_mismatch);
    CHECK(before->marks.empty());
    CHECK_FALSE(before->enhanced_movement);
    json bad = json::parse(old);
    bad["enhanced_movement"] = "yes";
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = json::parse(old);
    bad["marks"] = json::array();
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = json::parse(old);
    bad["redos"] = -1;
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
    bad = json::parse(old);
    bad["arenas"][0]["redo"] = "yes";
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
}

TEST_CASE("The boards show the redone arenas", "[cheaters]") {
    const std::string body = R"([{"place": 1, "run": 9, "player": "p", "name": "A", "total": 100,
        "arenas": [{"n": 1, "map": "Village", "boss": false, "seconds": 10, "kills": 5, "hits": 0, "score": 50, "cleared": true, "redo": true},
                   {"n": 2, "map": "The Mines", "boss": false, "seconds": 10, "kills": 5, "hits": 0, "score": 50, "cleared": true}]}])";
    const auto page = leaderboard::ParsePage(body);
    REQUIRE(page.has_value());
    REQUIRE(page->rows.size() == 1);
    REQUIRE(page->rows[0].arenas.size() == 2);
    CHECK(page->rows[0].arenas[0].redo);
    CHECK_FALSE(page->rows[0].arenas[1].redo);
    CHECK(leaderboard::RedoneArenas(page->rows[0].arenas) == 1);
}

TEST_CASE("The notices' cards: why a run is held or hidden, many of a kind in one card", "[cheaters]") {
    const auto list = season::ParseNotices(R"({"ok": true, "notices": [
        {"run_id": "run_0274", "state": "held", "why": "arena 18: 3,029 points a kill, the most is 3,000", "at": "x"},
        {"run_id": "run_0139", "state": "hidden", "why": "scores the rules can't give"},
        {"run_id": "run_0090", "state": "maybe", "why": "?"},
        {"state": "hidden"},
        {"run_id": "run_0012", "state": "approved", "why": ""}]})");
    REQUIRE(list.size() == 3);
    CHECK(season::NoticeText(list[0]) == "Your run 274 is held for a look: arena 18: 3,029 points a kill, the most is 3,000.");
    CHECK(season::NoticeText(list[1]) == "Your run 139 was taken off the boards: scores the rules can't give.");
    CHECK(season::NoticeText(list[2]) == "Your run 12 is back on the boards after a look.");
    CHECK(season::NoticeKey(list[1]) == "run_0139:hidden");
    CHECK(season::ParseNotices("{broken").empty());

    // JackRoanoke's 54: one card, not 54.
    std::vector<season::Notice> many;
    for (int n = 139; n >= 84; --n) {
        if (n % 20 == 0) continue;
        char id[16];
        std::snprintf(id, sizeof(id), "run_%04d", n);
        many.push_back({id, "hidden", "scores the rules can't give"});
    }
    many.push_back({"run_0274", "held", "why"});
    const auto cards = season::NoticeTexts(many);
    REQUIRE(cards.size() == 2);
    CHECK(cards[0] == "Your run 274 is held for a look: why.");
    CHECK(cards[1] == std::to_string(many.size() - 1) + " of your runs were taken off the boards (runs 84 to 139): scores the rules can't give.");
    CHECK(season::NoticeTexts({}).empty());
}

TEST_CASE("The last session's end: the mod's crash file and the game's fatal error are real crashes, a game closed is not", "[cheaters]") {
    using namespace rmre5::sendlogs;
    const LastExit crash = ReadPreviousLog("12:00 [E] UNHANDLED exception 0xC0000005 at 0x00401000 info=x\n");
    CHECK(crash.crashed);
    CHECK(crash.real);
    const LastExit fatal = ReadPreviousLog("12:00 [E] game fatal error (the game shows it and exits): out of memory\n");
    CHECK(fatal.real);
    const LastExit closed = ReadPreviousLog("12:00 [I] arena 3 started\n12:01 [I] season: asked\n");
    CHECK_FALSE(closed.real);
}

TEST_CASE("A Nightmare boss's arena is marked in the run's record, and only that arena", "[cheaters][nightmare]") {
    // The Interactive Leaderboard workshop (2026-12-19): the server's boss ceiling is higher for a Nightmare's arena (a second
    // boss or a crew beside it), so the record says which arena was one.
    RunSummary s;
    ArenaResult fight;
    fight.arena = 1;
    fight.arena_name = "Village";
    fight.kills = 30;
    fight.score = 30000;
    fight.time_seconds = 200.0;
    ArenaResult boss;
    boss.arena = 2;
    boss.arena_name = "Mining Area";
    boss.boss = true;
    boss.kills = 2;
    boss.score = 25000;
    boss.time_seconds = 150.0;
    boss.nightmare = "Nightmare Jill";
    s.arenas = {fight, boss};
    s.run_score = 55000;
    const RunReceipt r = MakeReceipt(s, ReceiptContext{"0.3.9h"}, 1, false, false);
    REQUIRE(r.arenas.size() == 2);
    CHECK_FALSE(r.arenas[0].nightmare);
    CHECK(r.arenas[1].nightmare);
    const json record = json::parse(SerializeReceipt(r));
    CHECK_FALSE(record["arenas"][0].contains("nightmare"));  // a record keeps its size
    CHECK(record["arenas"][1]["nightmare"] == true);
    const auto parsed = ParseReceipt(record.dump());
    REQUIRE(parsed.has_value());
    CHECK_FALSE(parsed->arenas[0].nightmare);
    CHECK(parsed->arenas[1].nightmare);
    json bad = record;
    bad["arenas"][1]["nightmare"] = "yes";
    CHECK_FALSE(ParseReceipt(bad.dump()).has_value());
}
