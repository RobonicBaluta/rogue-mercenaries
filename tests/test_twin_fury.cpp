// Battle Suit Jill's Twin Fury rebuilt (the Twin Fury rebuilt workshop, desk jill-ability, 2026-12-14): four moves on four
// buttons, each charged its own way (the user's note: "Spin would be the ultimate and works with killing enemies, slide (with
// 2 charges and a small cooldown in between) and sweep are on time cooldown and forward stream is killing and tied to spin, so
// it takes charges from spin"), and unstoppable while one plays ("armor": her hits hurt, no reaction, grabs break).
#include <algorithm>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

json TwinBuild() {
    return json{
        {"special",
         {{"kind", "smg_spin"}, {"name", "Spin"}, {"cooldown_seconds", 1}, {"power", 450}, {"duration_seconds", 3.5},
          {"charge", {{"kind", "stock"}, {"stock", 4}, {"kills", 5}, {"cost", 4}}}}},
        {"special_2",
         {{"kind", "dual_smg"}, {"name", "Sweep"}, {"cooldown_seconds", 20}, {"power", 70}, {"duration_seconds", 2.5},
          {"charge", {{"kind", "long"}, {"seconds_per_kill", 1}}}}},
        {"special_3",
         {{"kind", "smg_slide"}, {"name", "Slide"}, {"cooldown_seconds", 1.5}, {"power", 60}, {"duration_seconds", 2},
          {"charge", {{"kind", "charges"}, {"stock", 2}, {"seconds", 12}}}}},
        {"special_4",
         {{"kind", "smg_stream"}, {"name", "Stream"}, {"cooldown_seconds", 1}, {"power", 60}, {"duration_seconds", 2.5},
          {"charge", {{"kind", "shared"}, {"from", 0}, {"cost", 2}}}}},
    };
}

// Alpha's skins: alpha_base (no special) and alpha_twin (the four moves, `edit` changing them first).
ContentSources Sources(const std::function<void(json& build)>& edit = {}) {
    return test::EditFixture([&](json&, json&, json& characters, json&, json& eco) {
        json build = TwinBuild();
        if (edit) edit(build);
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_twin"}, {"name", "Twin"}, {"costume_index", 1}, {"build", build}},
        });
        eco["run"]["starting_supplies"] = 100000;
    });
}

std::vector<std::string> Errors(const std::function<void(json& build)>& edit) {
    const auto loaded = Content::LoadFromStrings(Sources(edit));
    for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
    return loaded.errors;
}

bool Has(const std::vector<std::string>& errors, std::string_view needle) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(needle) != std::string::npos; });
}

void Kill(RunController& rc, double now) {
    KillEvent k;
    k.now = now;
    k.by_player = true;
    rc.OnEnemyKilled(k);
}

void Kills(RunController& rc, int n, double from) {
    for (int i = 0; i < n; ++i) Kill(rc, from + i * 0.01);
}

constexpr int kSpin = 0, kSweep = 1, kSlide = 2, kStream = 3;

void Start(test::Harness& h) {
    REQUIRE(h.rc.StartRun("alpha", 7, "alpha_twin").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
}

Status Use(test::Harness& h, double now, int slot, double busy) { return h.rc.UseSpecial(now, 1.0, slot, busy); }

// The arena begun by Start played to its end (test::ClearArena begins one itself).
void Finish(test::Harness& h, double t) {
    test::KillN(h.rc, h.rc.RemainingEnemies(), t);
    REQUIRE(h.rc.IsArenaComplete());
    REQUIRE(h.rc.CompleteArena(t + 30.0).ok());
}

void ToNextArena(test::Harness& h, double t) {
    Finish(h, t);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    REQUIRE(h.rc.BeginArena(t + 100.0).ok());
}

}  // namespace

TEST_CASE("Twin Fury's spin: four pips, five kills each, a use takes all four", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    SpecialState spin = h.rc.Special(0.5, kSpin);
    CHECK(spin.kind == "smg_spin");
    CHECK(spin.charges == 0);
    CHECK(spin.charges_max == 4);
    CHECK(spin.cost == 4);
    CHECK(spin.fill_need == 5);
    CHECK_FALSE(spin.ready);
    CHECK(spin.line == "0 of 4");
    Kills(h.rc, 5, 1.0);
    spin = h.rc.Special(1.5, kSpin);
    CHECK(spin.charges == 1);
    CHECK_FALSE(spin.ready);  // one pip of four
    CHECK_FALSE(Use(h, 1.5, kSpin, 2.8).ok());
    Kills(h.rc, 15, 2.0);
    spin = h.rc.Special(3.0, kSpin);
    CHECK(spin.charges == 4);
    CHECK(spin.ready);
    REQUIRE(Use(h, 3.0, kSpin, 2.8).ok());
    CHECK(h.rc.Special(3.1, kSpin).active);
    CHECK(h.rc.Special(7.0, kSpin).charges == 0);
    CHECK_FALSE(h.rc.Special(7.0, kSpin).ready);
}

TEST_CASE("Twin Fury's stream spends two of the spin's pips; the spin then needs them again", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    SpecialState stream = h.rc.Special(0.5, kStream);
    CHECK(stream.kind == "smg_stream");
    CHECK(stream.charge == "shared");
    CHECK(stream.charges_max == 4);  // the spin's meter
    CHECK(stream.cost == 2);
    CHECK(stream.fill_need == 5);
    CHECK_FALSE(stream.ready);
    CHECK_FALSE(Use(h, 0.5, kStream, 2.0).ok());
    Kills(h.rc, 10, 1.0);
    stream = h.rc.Special(2.0, kStream);
    CHECK(stream.charges == 2);
    CHECK(stream.ready);
    CHECK(stream.line == "2 of 4");
    CHECK_FALSE(h.rc.Special(2.0, kSpin).ready);  // two of four
    REQUIRE(Use(h, 2.0, kStream, 2.0).ok());
    CHECK(h.rc.Special(5.0, kSpin).charges == 0);
    CHECK(h.rc.Special(5.0, kStream).charges == 0);
    CHECK_FALSE(h.rc.Special(5.0, kStream).ready);
    // The spin's own record is untouched by the stream's use (its clock, its move).
    CHECK_FALSE(h.rc.Special(5.0, kSpin).active);
    Kills(h.rc, 20, 6.0);
    REQUIRE(Use(h, 7.0, kSpin, 2.8).ok());  // all four back: the spin
    CHECK(h.rc.Special(11.0, kStream).charges == 0);
}

TEST_CASE("Twin Fury's slide: two charges, a short cooldown between, each back on its own clock from the move's end", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    SpecialState slide = h.rc.Special(0.5, kSlide);
    CHECK(slide.kind == "smg_slide");
    CHECK(slide.charges == 2);  // full at the arena's start
    CHECK(slide.charges_max == 2);
    CHECK(slide.ready);
    CHECK(slide.line == "2 of 2");
    REQUIRE(Use(h, 1.0, kSlide, 1.8).ok());  // its move plays to 2.8
    CHECK_FALSE(h.rc.Special(2.0, kSlide).ready);
    h.rc.SpecialMoveOver(2.0, kSlide, false);  // ended sooner: its cooldown and its clock from now
    slide = h.rc.Special(3.0, kSlide);
    CHECK(slide.charges == 1);
    CHECK(slide.cooldown_left == Catch::Approx(0.5));
    CHECK_FALSE(slide.ready);
    CHECK(slide.charge_left == Catch::Approx(11.0));  // 2.0 + 12
    CHECK(h.rc.Special(3.6, kSlide).ready);
    // Kills bring no charge back (its clock does).
    Kills(h.rc, 10, 3.7);
    CHECK(h.rc.Special(3.9, kSlide).charges == 1);
    REQUIRE(Use(h, 4.0, kSlide, 1.0).ok());  // the second
    slide = h.rc.Special(7.0, kSlide);
    CHECK(slide.charges == 0);
    CHECK_FALSE(slide.ready);
    CHECK(slide.line == "7 s");  // the first one's clock (14.0), one at a time
    CHECK_FALSE(Use(h, 7.0, kSlide, 1.0).ok());
    CHECK(h.rc.Special(13.9, kSlide).charges == 0);
    slide = h.rc.Special(14.0, kSlide);
    CHECK(slide.charges == 1);
    CHECK(slide.ready);
    CHECK(slide.line == "1 of 2");
    CHECK(slide.charge_left == Catch::Approx(12.0));
    CHECK(h.rc.Special(25.9, kSlide).charges == 1);
    CHECK(h.rc.Special(26.0, kSlide).charges == 2);
    CHECK(h.rc.Special(26.0, kSlide).charge_left == 0.0);
}

TEST_CASE("Twin Fury's slide: the pause holds its clock; a new arena fills it again", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    REQUIRE(Use(h, 1.0, kSlide, 1.0).ok());  // its clock: 2.0 + 12
    h.rc.PauseClocks(10.0, 5.0);
    CHECK(h.rc.Special(18.9, kSlide).charges == 1);
    CHECK(h.rc.Special(19.0, kSlide).charges == 2);
    REQUIRE(Use(h, 20.0, kSlide, 1.0).ok());
    REQUIRE(Use(h, 23.0, kSlide, 1.0).ok());
    CHECK(h.rc.Special(24.5, kSlide).charges == 0);
    ToNextArena(h, 30.0);
    const SpecialState slide = h.rc.Special(130.5, kSlide);
    CHECK(slide.charges == 2);
    CHECK(slide.ready);
}

TEST_CASE("Twin Fury's slide: a pause after its first charge came back holds the second", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    REQUIRE(Use(h, 1.0, kSlide, 1.0).ok());  // the first back at 14.0
    REQUIRE(Use(h, 4.0, kSlide, 1.0).ok());  // the second 12 s after it: 26.0
    h.rc.PauseClocks(80.0, 60.0);            // paused from 20.0 to 80.0, the first one back before it
    CHECK(h.rc.Special(80.5, kSlide).charges == 1);
    CHECK(h.rc.Special(85.9, kSlide).charges == 1);  // not back during the pause
    CHECK(h.rc.Special(86.0, kSlide).charges == 2);
}

TEST_CASE("an online guest's Twin Fury: the host's count of its kills charges the spin; each arena fills the slide", "[twin_fury]") {
    // The guest's shadow run (no store, never ticked): the host's arena mirrored, its kills fed (mod.cpp DriveOnlineSpecials).
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 1, "alpha_twin").ok());
    CHECK(h.rc.FeedSpecials(0.5, 5) == 0);  // no arena on
    REQUIRE(h.rc.MirrorOnlineArena(1, true, 1.0).ok());
    CHECK(h.rc.Special(1.0, kSlide).charges == 2);
    CHECK(h.rc.Special(1.0, kSpin).charges == 0);
    CHECK(h.rc.FeedSpecials(2.0, 10) == 10);
    CHECK(h.rc.Special(2.0, kSpin).charges == 2);
    CHECK(h.rc.Special(2.0, kStream).ready);
    REQUIRE(Use(h, 2.0, kStream, 2.0).ok());
    CHECK(h.rc.Special(5.0, kSpin).charges == 0);
    REQUIRE(Use(h, 5.0, kSweep, 2.0).ok());  // its clock: 27.0
    h.rc.FeedSpecials(8.0, 5);
    CHECK(h.rc.Special(8.0, kSweep).cooldown_left == Catch::Approx(14.0));
    REQUIRE(Use(h, 9.0, kSlide, 1.0).ok());
    REQUIRE(Use(h, 12.0, kSlide, 1.0).ok());
    CHECK(h.rc.Special(14.0, kSlide).charges == 0);
    REQUIRE(h.rc.MirrorOnlineArena(1, true, 15.0).ok());  // the same arena again: nothing filled
    CHECK(h.rc.Special(15.0, kSlide).charges == 0);
    REQUIRE(h.rc.MirrorOnlineArena(1, false, 16.0).ok());
    CHECK(h.rc.FeedSpecials(16.5, 3) == 0);
    REQUIRE(h.rc.MirrorOnlineArena(2, true, 20.0).ok());
    CHECK(h.rc.Special(20.0, kSlide).charges == 2);
    CHECK(h.rc.Special(20.0, kSpin).charges == 1);  // the kills carry, as offline
}

TEST_CASE("an online guest's hits while Twin Fury plays: unstoppable to its end", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    REQUIRE(h.rc.StartRun("alpha", 1, "alpha_twin").ok());
    REQUIRE(h.rc.MirrorOnlineArena(1, true, 1.0).ok());
    CHECK_FALSE(h.rc.Unstoppable(1.5));
    REQUIRE(Use(h, 2.0, kSlide, 2.0).ok());
    CHECK(h.rc.Unstoppable(3.0));
    h.rc.SpecialMoveOver(3.5, kSlide, false);
    CHECK_FALSE(h.rc.Unstoppable(3.6));
}

TEST_CASE("Twin Fury's sweep: 20 s, each kill a second sooner", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    SpecialState sweep = h.rc.Special(0.5, kSweep);
    CHECK(sweep.kind == "dual_smg");
    CHECK(sweep.ready);  // the clock's kinds start ready
    REQUIRE(Use(h, 1.0, kSweep, 2.0).ok());
    CHECK(h.rc.Special(4.0, kSweep).cooldown_left == Catch::Approx(19.0));
    Kills(h.rc, 5, 5.0);
    CHECK(h.rc.Special(5.1, kSweep).cooldown_left == Catch::Approx(12.9));
    CHECK_FALSE(h.rc.Special(5.1, kSweep).ready);
    CHECK(h.rc.Special(18.0, kSweep).ready);
}

TEST_CASE("Twin Fury is unstoppable while it plays: hits hurt, no reaction, grabs break; it ends with the move", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    CHECK_FALSE(h.rc.ComputeIncoming(IncomingContext{0.5, 200.0, 500.0, 1000.0}).no_reaction);
    CHECK_FALSE(h.rc.BreaksGrabs(0.5));
    SECTION("to its estimate") {
        REQUIRE(Use(h, 1.0, kSweep, 2.0).ok());
        const IncomingResult hit = h.rc.ComputeIncoming(IncomingContext{2.0, 200.0, 500.0, 1000.0});
        CHECK(hit.no_reaction);
        CHECK(hit.multiplier > 0.0);  // armor, not a shield
        CHECK(h.rc.BreaksGrabs(2.0));
        CHECK(h.rc.ComputeIncoming(IncomingContext{2.9, 200.0, 500.0, 1000.0}).no_reaction);
        CHECK_FALSE(h.rc.ComputeIncoming(IncomingContext{3.1, 200.0, 500.0, 1000.0}).no_reaction);
        CHECK_FALSE(h.rc.BreaksGrabs(3.1));
    }
    SECTION("to the move's real end") {
        REQUIRE(Use(h, 1.0, kSlide, 2.0).ok());
        CHECK(h.rc.BreaksGrabs(1.5));
        h.rc.SpecialMoveOver(1.6, kSlide, false);
        CHECK_FALSE(h.rc.ComputeIncoming(IncomingContext{1.7, 200.0, 500.0, 1000.0}).no_reaction);
        CHECK_FALSE(h.rc.BreaksGrabs(1.7));
    }
    SECTION("every one of the four") {
        Kills(h.rc, 20, 0.6);
        double t = 1.0;
        for (const int slot : {kSpin, kSweep, kSlide}) {
            INFO("slot " << slot);
            REQUIRE(Use(h, t, slot, 1.0).ok());
            CHECK(h.rc.BreaksGrabs(t + 0.5));
            h.rc.SpecialMoveOver(t + 0.8, slot, false);
            CHECK_FALSE(h.rc.BreaksGrabs(t + 0.9));
            t += 2.0;
        }
        Kills(h.rc, 10, t);
        REQUIRE(Use(h, t + 0.5, kStream, 1.0).ok());
        CHECK(h.rc.BreaksGrabs(t + 1.0));
    }
}

TEST_CASE("Twin Fury's charges come back with a saved run", "[twin_fury]") {
    test::Harness h(test::Load(Sources()));
    Start(h);
    Kills(h.rc, 7, 1.0);  // one pip and two kills of the next (the slide's charges: full again at each arena's start)
    Finish(h, 10.0);
    REQUIRE(h.rc.ContinueToRewards().ok());
    REQUIRE(h.rc.ChooseReward(0).ok());
    const SpecialState spin = h.rc.Special(50.0, kSpin);
    const SpecialState slide = h.rc.Special(50.0, kSlide);
    REQUIRE(spin.charges >= 1);
    REQUIRE(h.rc.SaveResumePoint("{}").ok());
    REQUIRE(h.rc.SuspendRun(60.0, "test").ok());
    REQUIRE(h.rc.ResumeRun().ok());
    CHECK(h.rc.Special(61.0, kSpin).charges == spin.charges);
    CHECK(h.rc.Special(61.0, kSpin).fill_count == spin.fill_count);
    CHECK(h.rc.Special(61.0, kStream).charges == spin.charges);
    CHECK(h.rc.Special(61.0, kSlide).charges == slide.charges);
    CHECK(h.rc.Special(61.0, kSweep).kind == "dual_smg");
}

TEST_CASE("Twin Fury's charges in the loader: what it refuses", "[twin_fury]") {
    CHECK(Errors({}).empty());
    CHECK(Has(Errors([](json& b) { b["special_4"]["charge"]["cost"] = 5; }), "its cost is more than its shared button holds"));
    CHECK(Has(Errors([](json& b) { b["special_4"]["charge"]["from"] = 3; }), "its shared charge names no other special's button"));
    CHECK(Has(Errors([](json& b) { b["special_4"]["charge"]["from"] = 1; }), "its shared charge's button holds no stock or charges"));
    CHECK(Has(Errors([](json& b) { b["special_4"]["charge"]["from"] = 4; }), "from"));
    CHECK(Has(Errors([](json& b) { b["special"]["charge"]["seconds"] = 5; }), "field 'seconds' belongs to the charges charge"));
    CHECK(Has(Errors([](json& b) { b["special_3"]["charge"].erase("seconds"); }), "seconds"));
    CHECK(Has(Errors([](json& b) { b["special_2"]["charge"]["from"] = 0; }), "field 'from' belongs to the shared charge"));
    CHECK(Has(Errors([](json& b) { b["special_2"]["charge"]["cost"] = 2; }), "field 'cost' belongs to a charge with charges"));
    CHECK(Has(Errors([](json& b) { b["special_3"]["charge"]["cost"] = 3; }), "special_3: its cost is more than it holds"));
    CHECK(Has(Errors([](json& b) { b["special_4"]["kind"] = "smg_twirl"; }), "unknown special kind 'smg_twirl'"));
    CHECK(Has(Errors([](json& b) { b["special_3"]["cooldown_seconds"] = 0; b["special_3"]["charge"] = {{"kind", "long"}}; }),
              "special_3: a long charge needs its cooldown_seconds"));
}

TEST_CASE("the shipped Battle Suit Jill: Twin Fury's four moves as the user picked them", "[twin_fury]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    const CharacterDef* jill = content->FindCharacter("jill");
    REQUIRE(jill != nullptr);
    const SkinDef* suit = FindSkin(*jill, "jill_battle_suit");
    REQUIRE(suit != nullptr);
    const SkinBuild& b = suit->build;
    CHECK(b.special.kind == "smg_spin");
    CHECK(b.special.charge.kind == "stock");
    CHECK(b.special.charge.cost == b.special.charge.Most());  // the ultimate: the whole meter
    CHECK(b.special_2.kind == "dual_smg");
    CHECK(b.special_2.charge.kind == "long");
    CHECK(b.special_2.cooldown_seconds == 20.0);
    CHECK(b.special_2.charge.seconds_per_kill == 1.0);
    CHECK(b.special_3.kind == "smg_slide");
    CHECK(b.special_3.charge.kind == "charges");
    CHECK(b.special_3.charge.Most() == 2);
    CHECK(b.special_4.kind == "smg_stream");
    CHECK(b.special_4.charge.kind == "shared");
    CHECK(b.special_4.charge.from == 0);
    CHECK(b.skill_slot == -1);
    for (int slot = 0; slot < kSpecialSlots; ++slot) {
        const SkinSpecial& sp = b.Special(slot);
        INFO("slot " << slot << " " << sp.kind);
        CHECK(IsTwinFuryKind(sp.kind));
        CHECK_FALSE(sp.text.empty());
        CHECK(sp.text.size() <= 80);
        CHECK(std::filesystem::exists(test::ConfigDir() / "icons" / (sp.icon + ".png")));
    }
}
