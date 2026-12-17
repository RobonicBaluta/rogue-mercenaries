// A style stage's missions (rm/missions.h; the user's Style Missions Workshop answers, 2026-12-02): the schedule
// (10 s in, 30 on, 5 off since 2026-12-03), only missions the player can finish, the counts growing with the stage, each kind's rules, the
// pay (a letter and points, a quarter more each in a row), a miss costing only the streak, the stage's tally, the shipped
// missions.json and what the loader refuses.
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/missions.h"
#include "rm/style.h"
#include "rm/weapons.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

json StyleSection() {
    return {{"enabled", true},
            {"stages", 3},
            {"seconds", 120},
            {"step", 100},
            {"drain", {0, 0, 0, 0, 0}},
            {"mult", {1.0, 1.5, 2.0, 2.5, 3.0}},
            {"kill_gain", 10},
            {"melee_gain", 1.0},
            {"big_gain", 1.0},
            {"big_hp", 2000},
            {"repeat_gain", 1.0},
            {"variety", 2},
            {"hit_letters", 1},
            {"par_per_second", 10},
            {"par_per_level", 0.25},
            {"marks", {0.4, 0.6, 0.8, 1.0, 1.3}},
            {"tiers", {"common", "uncommon", "rare", "epic", "legendary"}},
            {"wheel", {{"none", {7, 3, 0, 0, 0}}, {"C", {5, 4, 1, 0, 0}}, {"B", {3, 4, 3, 0, 0}}, {"A", {1, 3, 4, 2, 0}}, {"S", {0, 1, 4, 4, 1}}}},
            {"splus_min", 2},
            {"splus_max", 3},
            {"loot", 3},
            {"named_chance", 0.0}};
}

// The missions' numbers as shipped, with `list` as the missions.
std::string MissionsDoc(const json& list) {
    return json{{"schema_version", 1}, {"enabled", true}, {"first_at", 10}, {"length", 20}, {"gap", 10}, {"letters", 1}, {"points", 300},
                {"streak_step", 0.25}, {"streak_max", 2.0}, {"missions", list}}
        .dump();
}

ContentSources Sources(const json& list) {
    ContentSources src = test::EditFixture([](json&, json&, json&, json&, json& economy) { economy["style"] = StyleSection(); });
    src.missions = MissionsDoc(list);
    return src;
}

MissionsConfig Config(const json& list) { return test::Load(Sources(list))->missions(); }

MissionDef Def(MissionKind kind, int first = 2, int last = 2, bool melee = false) {
    MissionDef m;
    m.id = "m_test";
    m.name = "Test";
    m.ask = "{n} of them";
    m.kind = kind;
    m.count_first = first;
    m.count_last = last;
    m.melee = melee;
    return m;
}

MissionKill Kill(double now, bool melee = false, std::string kind = "handgun") {
    MissionKill k;
    k.now = now;
    k.melee = melee;
    k.kind = melee ? "melee" : std::move(kind);
    return k;
}

// A mission of `m` open from 0 to 20 s.
MissionState Running(const MissionDef& m, int count) {
    MissionState s;
    missions::Start(s, m, 0, count, "handgun", 0.0, 20.0);
    return s;
}

}  // namespace

TEST_CASE("missions come 10 seconds in, 30 seconds each and 5 apart: three in a two-minute stage", "[missions]") {
    // 20 on and 10 off until 2026-12-03 (the user: "they go away too fast, you don't have time to compelete").
    MissionsConfig c;
    CHECK(missions::SlotAt(c, 5.0, 120.0).index == -1);
    const auto first = missions::SlotAt(c, 10.0, 120.0);
    CHECK(first.index == 0);
    CHECK(first.active);
    CHECK(first.end == Catch::Approx(40.0));
    CHECK(missions::SlotAt(c, 39.0, 120.0).active);
    CHECK_FALSE(missions::SlotAt(c, 42.0, 120.0).active);  // the gap
    CHECK(missions::SlotAt(c, 45.0, 120.0).index == 1);
    CHECK(missions::SlotAt(c, 80.0, 120.0).index == 2);
    CHECK(missions::SlotAt(c, 109.0, 120.0).active);         // the third ends 10 s before the stage
    CHECK_FALSE(missions::SlotAt(c, 116.0, 120.0).active);   // a fourth would outlast it: none
    CHECK_FALSE(missions::SlotAt(c, 85.0, 100.0).active);    // one that would outlast the stage does not start
}

TEST_CASE("a gun type mission never asks for a gun of category_skip (the rocket launcher's one shot)", "[missions]") {
    const json list = json::array({{{"id", "m_sidearm"}, {"name", "Sidearm"}, {"kind", "category"}, {"ask", "{n} kills with a {category}"},
                                    {"count", 4}}});
    const auto categories = [&](bool skip) {
        ContentSources src = Sources(list);
        json doc = json::parse(src.missions);
        if (skip) doc["category_skip"] = {"shotgun"};
        src.missions = doc.dump();
        const auto content = test::Load(src);
        std::set<std::string> seen;
        for (std::uint64_t seed = 1; seed <= 24; ++seed) {
            test::Harness h(content);
            REQUIRE(h.rc.StartStyleRun("alpha", seed).ok());
            REQUIRE(h.rc.DevGrantWeapon(MakeStartingWeapon("shotgun", "w_shotgun")).ok());
            REQUIRE(h.rc.BeginArena(0.0).ok());
            h.rc.MissionTick(10.0, {});
            const auto m = h.rc.Mission(10.0);
            REQUIRE(m);
            if (!m->state.id.empty()) seen.insert(m->state.category);
        }
        return seen;
    };
    CHECK(categories(false).count("shotgun") == 1);  // carried, so asked for
    const std::set<std::string> skipped = categories(true);
    CHECK(skipped.count("shotgun") == 0);
    CHECK_FALSE(skipped.empty());  // the pistol still is
    // An unknown gun in the list is refused.
    ContentSources bad = Sources(list);
    json doc = json::parse(bad.missions);
    doc["category_skip"] = {"no_such_gun"};
    bad.missions = doc.dump();
    CHECK_FALSE(Content::LoadFromStrings(bad).ok());
}

TEST_CASE("a grenade's kill (no gun, no melee) is its own weapon type for Mixed Arsenal and counts for Fire in the Hole", "[missions]") {
    // The user's style run on the Deck, 2026-12-03: "killing with nades doesn't work, killing with nades doesn't count for
    // multiple weapon kills" (the adapter gave them to nobody; it now sends them as KillEvent::grenade, by the player).
    const json list = json::array({{{"id", "m_mixed"}, {"name", "Mixed"}, {"kind", "mixed"}, {"ask", "Kills with {n} different weapon types"},
                                    {"count", 2}},
                                   {{"id", "m_grenade"}, {"name", "Fire"}, {"kind", "grenade"}, {"ask", "2 kills with one grenade, {n} times"},
                                    {"count", 1}}});
    const auto content = test::Load(Sources(list));
    KillEvent melee;
    melee.by_player = true;
    melee.was_melee = true;
    melee.target_hp_max = 600.0;
    KillEvent grenade;
    grenade.by_player = true;
    grenade.grenade = true;
    grenade.target_hp_max = 600.0;
    bool sawMixed = false, sawGrenade = false;
    for (std::uint64_t seed = 1; seed <= 16 && !(sawMixed && sawGrenade); ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartStyleRun("alpha", seed).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        h.rc.MissionTick(10.0, {});
        const std::string id = h.rc.Mission(10.0)->state.id;
        if (id == "m_mixed" && !sawMixed) {
            sawMixed = true;
            melee.now = 11.0;
            h.rc.OnEnemyKilled(melee);
            CHECK_FALSE(h.rc.Mission(11.0)->state.done);
            grenade.now = 12.0;
            h.rc.OnEnemyKilled(grenade);
            CHECK(h.rc.Mission(12.0)->state.done);  // melee and a grenade: two types
        } else if (id == "m_grenade" && !sawGrenade) {
            sawGrenade = true;
            grenade.now = 11.0;
            h.rc.OnEnemyKilled(grenade);
            grenade.now = 11.2;
            h.rc.OnEnemyKilled(grenade);
            CHECK(h.rc.Mission(11.2)->state.done);  // two in one blast
        }
    }
    CHECK(sawMixed);
    CHECK(sawGrenade);
}

TEST_CASE("a mission's count grows from the first stage's to the last's; its ask names it; the streak pays a quarter more", "[missions]") {
    MissionDef m = Def(MissionKind::Headshots, 3, 5);
    m.ask = "{n} headshot kills";
    CHECK(missions::CountFor(m, 1, 6) == 3);
    CHECK(missions::CountFor(m, 6, 6) == 5);
    CHECK(missions::CountFor(m, 3, 6) == 4);  // 3.8, rounded
    CHECK(missions::Text(m, 4, "") == "4 headshot kills");
    MissionDef g = Def(MissionKind::Category);
    g.ask = "{n} kills with a {category}";
    CHECK(missions::Text(g, 4, "machine_gun") == "4 kills with a machine gun");
    MissionsConfig c;
    CHECK(missions::StreakMult(c, 0) == Catch::Approx(1.0));
    CHECK(missions::StreakMult(c, 2) == Catch::Approx(1.5));
    CHECK(missions::StreakMult(c, 9) == Catch::Approx(2.0));  // up to x2
}

TEST_CASE("only missions the player can finish come up, never the same twice in a row unless it is the only one", "[missions]") {
    MissionsConfig c;
    for (const auto& [id, kind] : std::vector<std::pair<std::string, MissionKind>>{
             {"big", MissionKind::Big}, {"frozen", MissionKind::Frozen}, {"element", MissionKind::Element}, {"edge", MissionKind::Edge},
             {"climb", MissionKind::Climb}, {"category", MissionKind::Category}}) {
        MissionDef m = Def(kind);
        m.id = id;
        if (kind == MissionKind::Category) m.ask = "{n} with a {category}";
        c.missions.push_back(m);
    }
    MissionContext ctx;
    ctx.letter = 4;  // S: no Climb
    ctx.hp_fraction = 1.0;
    // Nothing possible: no gun, no big one, no Cryo or element, full health, at S.
    CHECK(missions::Draw(c, ctx, 1, 0, "", nullptr) == nullptr);
    ctx.categories = {"melee", "shotgun"};
    std::string category;
    const MissionDef* pick = missions::Draw(c, ctx, 1, 0, "", &category);
    REQUIRE(pick != nullptr);
    CHECK(pick->id == "category");
    CHECK(category == "shotgun");  // a gun type it carries, never melee
    // The only one possible comes again.
    CHECK(missions::Draw(c, ctx, 1, 1, "category", nullptr) == pick);
    ctx.big_alive = true;
    ctx.cryo = true;
    for (int slot = 0; slot < 20; ++slot) {
        const MissionDef* m = missions::Draw(c, ctx, 3, slot, "big", nullptr);
        REQUIRE(m != nullptr);
        CHECK(m->id != "big");
        CHECK(m->id != "edge");   // full health
        CHECK(m->id != "climb");  // already at S
    }
    // The same seed and slot draw the same one.
    CHECK(missions::Draw(c, ctx, 11, 2, "", nullptr) == missions::Draw(c, ctx, 11, 2, "", nullptr));
}

TEST_CASE("each kind counts its own kills", "[missions]") {
    MissionsConfig c;
    SECTION("melee kills") {
        const MissionDef m = Def(MissionKind::Kills, 2, 2, true);
        MissionState s = Running(m, 2);
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(1.0)));  // a gun's kill
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(2.0, true)));
        CHECK(missions::OnKill(c, s, m, Kill(3.0, true)));
        CHECK(s.done);
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(4.0, true)));  // done once
    }
    SECTION("one gun type") {
        const MissionDef m = Def(MissionKind::Category);
        MissionState s = Running(m, 2);  // its type: handgun
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(1.0, false, "shotgun")));
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(2.0)));
        CHECK(missions::OnKill(c, s, m, Kill(3.0)));
    }
    SECTION("different kinds") {
        const MissionDef m = Def(MissionKind::Mixed, 3, 3);
        MissionState s = Running(m, 3);
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(1.0)));
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(2.0)));  // the same again
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(3.0, true)));
        CHECK(missions::OnKill(c, s, m, Kill(4.0, false, "rifle")));
    }
    SECTION("a chain breaks after 3 seconds") {
        const MissionDef m = Def(MissionKind::Chain, 3, 3);
        MissionState s = Running(m, 3);
        missions::OnKill(c, s, m, Kill(1.0));
        missions::OnKill(c, s, m, Kill(2.0));
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(6.0)));  // 4 s: starts again
        CHECK(s.progress == 1);
        missions::OnKill(c, s, m, Kill(7.0));
        CHECK(missions::OnKill(c, s, m, Kill(9.5)));
    }
    SECTION("two kills within half a second; a grenade's only with one") {
        const MissionDef m = Def(MissionKind::Double, 1, 1);
        MissionState s = Running(m, 1);
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(1.0)));
        CHECK_FALSE(missions::OnKill(c, s, m, Kill(2.0)));
        CHECK(missions::OnKill(c, s, m, Kill(2.3)));
        const MissionDef g = Def(MissionKind::Grenade, 1, 1);
        MissionState gs = Running(g, 1);
        missions::OnKill(c, gs, g, Kill(1.0));
        CHECK_FALSE(missions::OnKill(c, gs, g, Kill(1.2)));  // no grenade
        MissionKill a = Kill(3.0), b = Kill(3.2);
        a.grenade = b.grenade = true;
        missions::OnKill(c, gs, g, a);
        CHECK(missions::OnKill(c, gs, g, b));
    }
    SECTION("headshots, from behind, the knee, frozen, elemental, low health") {
        MissionKill head = Kill(1.0);
        head.headshot = true;
        const MissionDef h = Def(MissionKind::Headshots, 1, 1);
        MissionState hs = Running(h, 1);
        CHECK_FALSE(missions::OnKill(c, hs, h, Kill(0.5)));
        CHECK(missions::OnKill(c, hs, h, head));
        MissionKill back = Kill(1.0, true);
        back.behind = true;
        const MissionDef b = Def(MissionKind::Behind, 1, 1);
        MissionState bs = Running(b, 1);
        CHECK_FALSE(missions::OnKill(c, bs, b, Kill(0.5, true)));  // a melee kill from the front
        CHECK(missions::OnKill(c, bs, b, back));
        MissionKill knee = Kill(1.0, true);
        knee.knee = true;
        const MissionDef k = Def(MissionKind::Knee, 1, 1);
        MissionState ks = Running(k, 1);
        CHECK(missions::OnKill(c, ks, k, knee));
        MissionKill cold = Kill(1.0);
        cold.frozen = true;
        const MissionDef f = Def(MissionKind::Frozen, 1, 1);
        MissionState fs = Running(f, 1);
        CHECK(missions::OnKill(c, fs, f, cold));
        MissionKill low = Kill(1.0);
        low.hp_fraction = 0.2;
        const MissionDef e = Def(MissionKind::Edge, 1, 1);
        MissionState es = Running(e, 1);
        CHECK_FALSE(missions::OnKill(c, es, e, Kill(0.5)));
        CHECK(missions::OnKill(c, es, e, low));
    }
}

TEST_CASE("a taunt after a melee kill, the combo in its order, a hit ends Untouchable, the gauge at A ends Climb", "[missions]") {
    MissionsConfig c;
    const MissionDef show = Def(MissionKind::Showboat, 1, 1);
    MissionState s = Running(show, 1);
    CHECK_FALSE(missions::OnTaunt(c, s, show, 1.0));  // no melee kill before it
    missions::OnKill(c, s, show, Kill(2.0, true));
    CHECK_FALSE(missions::OnTaunt(c, s, show, 5.5));  // 3.5 s later: too late
    missions::OnKill(c, s, show, Kill(6.0, true));
    CHECK(missions::OnTaunt(c, s, show, 7.0));

    const MissionDef combo = Def(MissionKind::Combo, 1, 1);
    MissionState cs = Running(combo, 1);
    MissionKill head = Kill(2.0);
    head.headshot = true;
    missions::OnKill(c, cs, combo, head);  // out of order: nothing
    CHECK(cs.step == 0);
    missions::OnKill(c, cs, combo, Kill(3.0, true));
    missions::OnKill(c, cs, combo, head);
    CHECK(cs.step == 2);
    CHECK(missions::OnTaunt(c, cs, combo, 4.0));

    const MissionDef un = Def(MissionKind::Untouched, 3, 3);
    MissionState us = Running(un, 3);
    missions::OnKill(c, us, un, Kill(1.0));
    missions::OnHit(us, un, 2.0);
    CHECK(us.failed);
    CHECK_FALSE(missions::OnKill(c, us, un, Kill(3.0)));

    const MissionDef climb = Def(MissionKind::Climb, 1, 1);
    MissionState ls = Running(climb, 1);
    CHECK_FALSE(missions::OnLetter(c, ls, climb, 2, 1.0));
    CHECK(missions::OnLetter(c, ls, climb, 3, 2.0));
    // A mission past its time takes nothing more.
    const MissionDef melee = Def(MissionKind::Kills, 1, 1);
    MissionState late = Running(melee, 1);
    CHECK_FALSE(missions::OnKill(c, late, melee, Kill(25.0)));
}

TEST_CASE("in a style stage: a mission 10 s in, done it lifts the gauge a letter and pays, a miss costs the streak only", "[missions]") {
    const json list = json::array({{{"id", "m_closeup"}, {"name", "Close"}, {"kind", "kills"}, {"melee", true}, {"ask", "{n} melee kills"},
                                    {"count", {2, 3}}}});
    test::Harness h(test::Load(Sources(list)));
    REQUIRE(h.rc.StartStyleRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.MissionTick(5.0, {});
    REQUIRE(h.rc.Mission(5.0));
    CHECK(h.rc.Mission(5.0)->state.id.empty());  // none before 10 s
    h.rc.MissionTick(10.0, {});
    const auto first = h.rc.Mission(10.0);
    REQUIRE(first);
    CHECK(first->state.id == "m_closeup");
    CHECK(first->state.text == "2 melee kills");  // stage 1 of 3
    CHECK(first->state.ends == Catch::Approx(30.0));
    const int letterBefore = h.rc.StyleGauge(11.0).letter;
    KillEvent k;
    k.by_player = true;
    k.was_melee = true;
    k.target_hp_max = 600.0;
    k.now = 11.0;
    h.rc.OnEnemyKilled(k);
    k.now = 12.0;
    const KillOutcome done = h.rc.OnEnemyKilled(k);
    const auto after = h.rc.Mission(12.0);
    REQUIRE(after);
    CHECK(after->state.done);
    CHECK(after->state.streak == 1);
    CHECK(h.rc.StyleGauge(12.0).letter == letterBefore + 1);  // the kills' 20 points stay in D, the mission adds a letter
    CHECK(after->state.last_points == 300 * 1.5);  // at C: x1.5, the first in a row: x1
    CHECK(done.score_gained > after->state.last_points);  // the kill's own points and the mission's
    // The second, done too, pays a quarter more.
    h.rc.MissionTick(40.0, {});
    REQUIRE(h.rc.Mission(40.0)->state.slot == 1);
    k.now = 41.0;
    h.rc.OnEnemyKilled(k);
    k.now = 42.0;
    h.rc.OnEnemyKilled(k);
    CHECK(h.rc.Mission(42.0)->state.last_points == static_cast<std::int64_t>(300 * 2.0 * 1.25));  // at B
    // The third missed: nothing lost but the streak.
    h.rc.MissionTick(70.0, {});
    const std::int64_t pointsBefore = h.rc.Mission(70.0)->state.points;
    h.rc.MissionTick(95.0, {});
    const auto missed = h.rc.Mission(95.0);
    CHECK(missed->state.failed);
    CHECK(missed->state.streak == 0);
    CHECK(missed->state.points == pointsBefore);
    CHECK(missed->state.given == 3);
    CHECK(missed->state.finished == 2);
    // The stage's result keeps the tally.
    h.rc.MissionTick(100.0, {});
    REQUIRE(h.rc.CompleteArena(121.0).ok());
    REQUIRE_FALSE(h.rc.state().results.empty());
    const ArenaResult& r = h.rc.state().results.back();
    CHECK(r.missions_given == 4);
    CHECK(r.missions_done == 2);
    CHECK(r.mission_points == pointsBefore);
}

TEST_CASE("an Untouchable mission fails on a hit and takes the streak; a normal run has no missions", "[missions]") {
    const json list = json::array({{{"id", "m_untouched"}, {"name", "Untouchable"}, {"kind", "untouched"}, {"ask", "{n} kills without a hit"},
                                    {"count", 2}}});
    test::Harness h(test::Load(Sources(list)));
    REQUIRE(h.rc.StartStyleRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.MissionTick(10.0, {});
    DamageEvent hit;
    hit.now = 12.0;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(hit);
    CHECK(h.rc.Mission(12.0)->state.failed);

    test::Harness normal(test::Load(Sources(list)));
    REQUIRE(normal.rc.StartRun("alpha", 5).ok());
    REQUIRE(normal.rc.BeginArena(0.0).ok());
    normal.rc.MissionTick(10.0, {});
    CHECK_FALSE(normal.rc.Mission(10.0));
}

TEST_CASE("the shipped missions.json loads: all 17 of the workshop, the four of a boss's arena and the five for two, each kind's ask fills in", "[missions]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const MissionsConfig& c = shipped.content->missions();
    CHECK(c.enabled);
    CHECK(c.missions.size() == 26);
    CHECK(c.first_at == Catch::Approx(10.0));
    CHECK(c.length == Catch::Approx(30.0));
    CHECK(c.gap == Catch::Approx(5.0));
    CHECK(c.category_skip == std::vector<std::string>{"rocket_launcher"});
    for (const char* id : {"m_closeup", "m_sidearm", "m_mixed", "m_chain", "m_untouched", "m_biggame", "m_double", "m_shatter", "m_element",
                           "m_edge", "m_climb", "m_headshots", "m_behind", "m_taunt", "m_knee", "m_combo", "m_grenade"}) {
        INFO(id);
        const MissionDef* m = c.Find(id);
        REQUIRE(m != nullptr);
        const std::string text = missions::Text(*m, missions::CountFor(*m, 6, 6), "handgun");
        CHECK(text.find('{') == std::string::npos);
        CHECK(missions::CountFor(*m, 6, 6) >= missions::CountFor(*m, 1, 6));
    }
}

TEST_CASE("the loader refuses an unknown kind, a gun type mission without {category}, a count of 0", "[missions]") {
    const auto errors = [](const json& list) {
        const ContentLoadResult r = Content::LoadFromStrings(Sources(list));
        return r.ok() ? 0 : static_cast<int>(r.errors.size());
    };
    CHECK(errors(json::array({{{"id", "a"}, {"name", "A"}, {"kind", "dance"}, {"ask", "x"}}})) > 0);
    CHECK(errors(json::array({{{"id", "a"}, {"name", "A"}, {"kind", "category"}, {"ask", "{n} kills"}}})) > 0);
    CHECK(errors(json::array({{{"id", "a"}, {"name", "A"}, {"kind", "kills"}, {"ask", "x"}, {"count", 0}}})) > 0);
    CHECK(errors(json::array({{{"id", "a"}, {"name", "A"}, {"kind", "kills"}, {"ask", "{n} kills"}, {"count", {2, 4}}}})) == 0);
}

TEST_CASE("the content folder's one file list reads the stops and the missions, as the game loads them", "[missions]") {
    // 2026-12-02: the game's own list had neither stops.json nor missions.json, so no "?" stop and no mission ever came in
    // a game while every test (LoadFromDirectory) had them. The game now reads rm::ReadContentSources, the list below.
    std::vector<std::string> errors;
    const ContentSources src = ReadContentSources(test::ConfigDir(), &errors);
    CHECK(errors.empty());
    for (const ContentFile& f : ContentFiles()) {
        INFO(f.name);
        CHECK_FALSE((src.*f.field).empty());  // every shipped file is read
    }
    const ContentLoadResult r = Content::LoadFromStrings(src);
    REQUIRE(r.ok());
    CHECK(r.content->stops().enabled);
    CHECK(r.content->stops().stops.size() == 21);
    CHECK(r.content->missions().enabled);
    CHECK(r.content->missions().missions.size() == 26);
    // A required file missing is named.
    std::vector<std::string> none;
    (void)ReadContentSources(test::ConfigDir() / "no-such-folder", &none);
    CHECK(none.size() == 5);
}
