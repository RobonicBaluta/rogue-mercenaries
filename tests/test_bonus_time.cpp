// Mercenaries' Bonus Time pickup in runs (rm/missions.h BonusTimeConfig; the user's Hourglass Missions answers, 2026-12-04,
// https://claude.ai/artifact/6DUR1mKqdi272uCq4hNpKQ): a normal arena's card (by mission, the style list but Climb, a share of
// the par, twice a chest's Naira, the next reward a rarity better, the picker's; missed: the next arena a little harder;
// a new one replaces it), and a style stage's clock (+30 s picked up, missions by how hard they are, -5 s a miss, +45 s at
// most, the seconds over it points, a fourth harder card worth double).
#include <cmath>
#include <cstdlib>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/missions.h"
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

json BonusSection(double cap = 45.0) {
    return {{"enabled", true},          {"game_item", "0x0608"},     {"par_share", 0.1},       {"naira_chest_mult", 2.0},
            {"reward_tier_up", 1.0},    {"miss_enemy_mult", 1.15},   {"pickup_seconds", 30},   {"stage_cap", cap},
            {"miss_seconds", 5},        {"finale_cards", 1},         {"finale_count_mult", 1.5}, {"finale_pay_mult", 2.0},
            {"spare_second_points", 50}};
}

// Melee kills: 2, the card 40 s, a done one gives a style stage 10 s.
json MeleeList() {
    return json::array({{{"id", "m_closeup"}, {"name", "Close"}, {"kind", "kills"}, {"melee", true}, {"ask", "{n} melee kills"},
                         {"count", 2}, {"seconds", 40}, {"bonus", 10}}});
}

ContentSources Sources(const json& list, const json& bonus = BonusSection()) {
    ContentSources src = test::EditFixture([](json&, json&, json&, json&, json& economy) { economy["style"] = StyleSection(); });
    json doc{{"schema_version", 1}, {"enabled", true}, {"first_at", 10}, {"length", 30}, {"gap", 5}, {"letters", 1}, {"points", 300},
             {"streak_step", 0.25}, {"streak_max", 2.0}, {"missions", list}};
    if (!bonus.is_null()) doc["bonus_time"] = bonus;
    src.missions = doc.dump();
    return src;
}

// Alpha's shotgun with an evolved Toxic (Plague): the elemental gun the run carries, so an Elemental card can come up
// (FillMissionContext's `element`).
void GrantPlagueGun(test::Harness& h) {
    WeaponInstance toxic = MakeStartingWeapon("shotgun", "w_toxic");
    toxic.elements = {Element::Toxic};
    toxic.element_evolved = true;
    REQUIRE(h.rc.DevGrantWeapon(toxic).ok());
}

KillEvent Melee(double now) {
    KillEvent k;
    k.by_player = true;
    k.was_melee = true;
    k.target_hp_max = 600.0;
    k.now = now;
    return k;
}

}  // namespace

TEST_CASE("the shipped missions.json has Bonus Time: the game's item, each mission's card and seconds", "[missions]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const MissionsConfig& c = shipped.content->missions();
    const BonusTimeConfig& b = c.bonus_time;
    CHECK(b.enabled);
    CHECK(b.game_item == 0x0608);
    CHECK(b.par_share == Catch::Approx(0.1));
    CHECK(b.naira_chest_mult == Catch::Approx(2.0));
    CHECK(b.pickup_seconds == Catch::Approx(30.0));
    CHECK(b.stage_cap == Catch::Approx(45.0));
    CHECK(b.miss_seconds == Catch::Approx(5.0));
    CHECK(b.finale_cards == 1);
    for (const MissionDef& m : c.missions) {
        INFO(m.id);
        CHECK(m.seconds >= 20.0);  // "by mission: 20 to 60 s"
        CHECK(m.seconds <= 60.0);
        CHECK(m.bonus_seconds >= 5.0);  // "+5 for an easy card up to +20 for a hard one"
        CHECK(m.bonus_seconds <= 20.0);
    }
    CHECK(c.Find("m_headshots")->seconds < c.Find("m_behind")->seconds);  // quick for a headshot, longer for melee chains
    CHECK(c.Find("m_double")->bonus_seconds == Catch::Approx(20.0));     // Double Tap: a hard one
    // The loader refuses a share over the whole par.
    json bad = BonusSection();
    bad["par_share"] = 2.0;
    CHECK_FALSE(Content::LoadFromStrings(Sources(MeleeList(), bad)).ok());
}

TEST_CASE("a stage's slots: three in two minutes, a fourth once it lasts 2:25", "[missions]") {
    MissionsConfig c;
    c.first_at = 10.0;
    c.length = 30.0;
    c.gap = 5.0;
    CHECK(missions::SlotsIn(c, 120.0) == 3);
    CHECK(missions::SlotsIn(c, 144.0) == 3);
    CHECK(missions::SlotsIn(c, 145.0) == 4);
    CHECK(missions::SlotsIn(c, 39.0) == 0);
    CHECK(missions::SlotsIn(c, 40.0) == 1);
    // Climb needs the style gauge: a normal run's card never asks it.
    MissionDef climb;
    climb.kind = MissionKind::Climb;
    MissionContext ctx;
    CHECK(missions::Possible(c, climb, ctx));
    ctx.style = false;
    CHECK_FALSE(missions::Possible(c, climb, ctx));
}

TEST_CASE("a normal arena: Bonus Time starts a card; done, a share of the par, twice a chest's Naira and a better reward", "[missions]") {
    // `atDone`: the Naira the card's last kill brought (the card pays when it is done, as it says: MrPatriot's report,
    // 2026-12-08, the money came only at the clear); `naira`: what the clear brought.
    const auto play = [](bool finish, ArenaResult& result, std::int64_t& atDone, std::int64_t& naira, double& shift) {
        test::Harness h(test::Load(Sources(MeleeList())));
        REQUIRE(h.rc.StartRun("alpha", 7).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        CHECK_FALSE(h.rc.BonusMission(1.0));  // none before the first
        if (finish) {
            CHECK(h.rc.OnBonusTime(2.0, {}) == 1.0);
            const auto card = h.rc.BonusMission(2.0);
            REQUIRE(card);
            CHECK(card->state.id == "m_closeup");
            CHECK(card->state.text == "2 melee kills");
            CHECK(card->state.ends == Catch::Approx(42.0));  // the mission's own 40 s
            CHECK_FALSE(h.rc.Mission(2.0));                  // not a style stage's
        }
        // The same kills either way: the card is the only difference.
        h.rc.OnEnemyKilled(Melee(3.0));
        const std::int64_t beforeDone = h.rc.Snapshot(3.5).supplies;
        h.rc.OnEnemyKilled(Melee(4.0));
        atDone = h.rc.Snapshot(4.5).supplies - beforeDone;
        if (finish) CHECK(h.rc.BonusMission(4.0)->state.done);
        if (finish) CHECK(h.rc.state().arenas.back().bonus_last_naira > 0);  // what the HUD's card shows (DONE +N)
        const std::int64_t before = h.rc.Snapshot(5.0).supplies;
        test::KillN(h.rc, h.rc.RemainingEnemies(), 6.0);
        REQUIRE(h.rc.IsArenaComplete());
        auto r = h.rc.CompleteArena(20.0);
        REQUIRE(r.ok());
        result = r.value();
        naira = h.rc.Snapshot(21.0).supplies - before;
        shift = h.rc.state().reward_rarity_shift;
    };
    ArenaResult done, plain;
    std::int64_t doneAtDone = 0, plainAtDone = 0, doneNaira = 0, plainNaira = 0;
    double doneShift = 0.0, plainShift = 0.0;
    play(true, done, doneAtDone, doneNaira, doneShift);
    play(false, plain, plainAtDone, plainNaira, plainShift);
    CHECK(done.bonus_given == 1);
    CHECK(done.bonus_done == 1);
    CHECK(plain.bonus_done == 0);
    CHECK(done.bonus_points > 0);
    CHECK(std::llabs(done.bonus_points - std::llround(static_cast<double>(done.score_par) * 0.1)) <= 1);  // a tenth of the par
    CHECK(done.score > plain.score);
    const auto shipped = test::Load(Sources(MeleeList()));  // kept: the reference below is into it
    const EconomyConfig& eco = shipped->economy();
    CHECK(doneAtDone - plainAtDone == 2 * eco.chests.supplies_base);  // arena 1: twice a chest's, the moment it is done
    CHECK(doneNaira == plainNaira);                                    // and not again at the clear
    CHECK(done.supplies_awarded - plain.supplies_awarded == 2 * eco.chests.supplies_base);  // the stage's Naira counts it
    CHECK(doneShift >= plainShift + 1.0 - 1e-9);  // the next reward a rarity better (and the rank its points lifted, its own)
}

TEST_CASE("a normal arena: a missed card makes the next arena a little harder, once; a new one replaces the card", "[missions]") {
    test::Harness h(test::Load(Sources(MeleeList())));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);
    h.rc.OnEnemyKilled(Melee(2.0));
    // A second picked up while it runs: the old one ends unpaid, no curse; a new card from now.
    REQUIRE(h.rc.OnBonusTime(10.0, {}) == 1.0);
    auto card = h.rc.BonusMission(10.0);
    REQUIRE(card);
    CHECK(card->state.progress == 0);
    CHECK(card->state.given == 2);
    CHECK(card->state.ends == Catch::Approx(50.0));
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));
    // Let it run out: missed, the next arena's enemies x1.15.
    h.rc.BonusTick(49.0);
    CHECK_FALSE(h.rc.BonusMission(49.0)->state.failed);
    h.rc.BonusTick(50.0);
    CHECK(h.rc.BonusMission(50.0)->state.failed);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
    // Another missed in the same arena: no second curse.
    REQUIRE(h.rc.OnBonusTime(60.0, {}) == 1.0);
    h.rc.BonusTick(100.0);
    CHECK(h.rc.BonusMission(100.0)->state.failed);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
    // Bonus Time off: nothing.
    json off = BonusSection();
    off["enabled"] = false;
    test::Harness none(test::Load(Sources(MeleeList(), off)));
    REQUIRE(none.rc.StartRun("alpha", 7).ok());
    REQUIRE(none.rc.BeginArena(0.0).ok());
    CHECK(none.rc.OnBonusTime(1.0, {}) == 0.0);
    CHECK_FALSE(none.rc.BonusMission(1.0));
}

// The game's pause (2026-12-08, MrPatriot's report: timers ran on in the pause menu; the user: everything stops): a card's
// 40 s are 40 s of play, its length (the bar) its own; a card over before the pause stays over.
TEST_CASE("a pause stops a Bonus Time card's clock", "[missions]") {
    test::Harness h(test::Load(Sources(MeleeList())));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);  // until 41
    h.rc.PauseClocks(130.0, 100.0);               // paused 30 to 130
    auto card = h.rc.BonusMission(130.0);
    REQUIRE(card);
    CHECK(card->state.ends == Catch::Approx(141.0));
    CHECK(card->state.ends - card->state.started == Catch::Approx(40.0));
    h.rc.BonusTick(140.0);
    CHECK_FALSE(h.rc.BonusMission(140.0)->state.failed);
    h.rc.OnEnemyKilled(Melee(140.5));
    h.rc.OnEnemyKilled(Melee(140.8));
    CHECK(h.rc.BonusMission(140.8)->state.done);
    // Over before a pause: stays over.
    REQUIRE(h.rc.OnBonusTime(150.0, {}) == 1.0);  // until 190
    h.rc.BonusTick(190.0);
    REQUIRE(h.rc.BonusMission(190.0)->state.failed);
    h.rc.PauseClocks(260.0, 60.0);
    CHECK(h.rc.BonusMission(260.0)->state.failed);
    CHECK(h.rc.BonusMission(260.0)->state.ends == Catch::Approx(190.0));
}

TEST_CASE("an Untouchable card fails on a hit in a normal arena", "[missions]") {
    const json list = json::array({{{"id", "m_untouched"}, {"name", "Untouchable"}, {"kind", "untouched"}, {"ask", "{n} kills without a hit"},
                                    {"count", 2}, {"seconds", 40}, {"bonus", 10}}});
    test::Harness h(test::Load(Sources(list)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);
    DamageEvent hit;
    hit.now = 3.0;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(hit);
    CHECK(h.rc.BonusMission(3.0)->state.failed);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
}

// A tester's Plague flamethrower (Discord, 2026-12-26, "Flametrower with plague not counting for clock challenge - 'kills with
// elemental weapons'"): the adapter's kills of the mod's own damage came in with no gun, so the card never counted them. Now the
// flame's own kill names the flamethrower, and a kill of an element's burn, poison, jump or blast says so (KillEvent::by_element).
TEST_CASE("an Elemental card counts an element's burn or poison and an elemental gun's own kills, not another death", "[missions]") {
    const json list = json::array({{{"id", "m_element"}, {"name", "Elemental"}, {"kind", "element"}, {"ask", "{n} kills with an elemental gun"},
                                    {"count", 3}, {"seconds", 35}, {"bonus", 5}}});
    test::Harness h(test::Load(Sources(list)));
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    GrantPlagueGun(h);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);
    REQUIRE(h.rc.BonusMission(1.0));
    REQUIRE(h.rc.BonusMission(1.0)->state.id == "m_element");
    const auto kill = [](double now) {
        KillEvent k;
        k.by_player = true;
        k.was_melee = false;
        k.target_hp_max = 1000.0;
        k.now = now;
        return k;
    };
    // A death the player is credited with but no element made (a fall, a perk's damage): not the card's.
    h.rc.OnEnemyKilled(kill(2.0));
    CHECK(h.rc.BonusMission(2.0)->state.progress == 0);
    // A kill of its poison's tick (no gun named): the card's.
    KillEvent poison = kill(3.0);
    poison.by_element = true;
    h.rc.OnEnemyKilled(poison);
    CHECK(h.rc.BonusMission(3.0)->state.progress == 1);
    // A plain gun's kill: not the card's.
    KillEvent pistol = kill(4.0);
    pistol.weapon_id = "pistol";
    h.rc.OnEnemyKilled(pistol);
    CHECK(h.rc.BonusMission(4.0)->state.progress == 1);
    // The elemental gun's own kill, as the flame's are now that the adapter names the flamethrower (a gun's named kill counted
    // before too: the control).
    KillEvent own = kill(5.0);
    own.weapon_id = "shotgun";
    h.rc.OnEnemyKilled(own);
    CHECK(h.rc.BonusMission(5.0)->state.progress == 2);
    KillEvent cloud = kill(6.0);
    cloud.by_element = true;  // Plague's cloud
    h.rc.OnEnemyKilled(cloud);
    CHECK(h.rc.BonusMission(6.0)->state.done);
    // The log says it: enemy_killed's by_element on the two element kills only.
    int byElement = 0;
    for (const Event& e : h.sink.events) {
        if (e.type == EventType::EnemyKilled && e.Find("by_element") != nullptr) ++byElement;
    }
    CHECK(byElement == 2);
}

TEST_CASE("a style stage's Elemental mission counts an element's burn or poison", "[missions]") {
    const json list = json::array({{{"id", "m_element"}, {"name", "Elemental"}, {"kind", "element"}, {"ask", "{n} kills with an elemental gun"},
                                    {"count", 2}, {"seconds", 35}, {"bonus", 5}}});
    test::Harness h(test::Load(Sources(list)));
    REQUIRE(h.rc.StartStyleRun("alpha", 5).ok());
    GrantPlagueGun(h);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    h.rc.MissionTick(10.0, {});
    REQUIRE(h.rc.Mission(10.0));
    REQUIRE(h.rc.Mission(10.0)->state.id == "m_element");
    KillEvent k;
    k.by_player = true;
    k.was_melee = false;
    k.target_hp_max = 1000.0;
    k.now = 11.0;
    h.rc.OnEnemyKilled(k);  // nothing elemental about it
    CHECK(h.rc.Mission(11.0)->state.progress == 0);
    k.by_element = true;
    k.now = 12.0;
    h.rc.OnEnemyKilled(k);
    k.now = 13.0;
    h.rc.OnEnemyKilled(k);
    CHECK(h.rc.Mission(13.0)->state.done);
}

TEST_CASE("a style stage: Bonus Time +30 s, a mission done its seconds, a miss -5 s, at most +45 s, the rest points", "[missions]") {
    test::Harness h(test::Load(Sources(MeleeList())));
    REQUIRE(h.rc.StartStyleRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.ArenaTimeLeft(0.0).value() == Catch::Approx(120.0));
    CHECK(h.rc.OnBonusTime(5.0, {}) == Catch::Approx(30.0));
    CHECK(h.rc.ArenaTimeLeft(5.0).value() == Catch::Approx(145.0));  // 2:30 in all
    CHECK_FALSE(h.rc.BonusMission(5.0));                              // no card in a style stage
    RunSnapshot snap = h.rc.Snapshot(5.0);
    CHECK(snap.clock_change == Catch::Approx(30.0));
    const int serial = snap.clock_serial;
    // The first mission done: its 10 s.
    h.rc.MissionTick(10.0, {});
    h.rc.OnEnemyKilled(Melee(11.0));
    h.rc.OnEnemyKilled(Melee(12.0));
    REQUIRE(h.rc.Mission(12.0)->state.done);
    CHECK(h.rc.ArenaTimeLeft(12.0).value() == Catch::Approx(148.0));  // 160 s now
    CHECK(h.rc.Snapshot(12.0).clock_serial == serial + 1);
    // The second missed: 5 s off.
    h.rc.MissionTick(45.0, {});
    h.rc.MissionTick(75.0, {});
    REQUIRE(h.rc.Mission(75.0)->state.failed);
    CHECK(h.rc.ArenaTimeLeft(75.0).value() == Catch::Approx(80.0));  // 155 s
    CHECK(h.rc.Snapshot(75.0).clock_change == Catch::Approx(-5.0));
    // Two more picked up: 10 s to the cap (165), the other 20 and then 30 over it.
    CHECK(h.rc.OnBonusTime(76.0, {}) == Catch::Approx(10.0));
    CHECK(h.rc.OnBonusTime(77.0, {}) == Catch::Approx(0.0));
    CHECK(h.rc.ArenaTimeLeft(77.0).value() == Catch::Approx(88.0));  // 2:45, the most
    // Its end: the 50 seconds over the cap, 50 points each.
    h.rc.MissionTick(165.0, {});
    REQUIRE(h.rc.ArenaTimeUp(165.0));
    auto r = h.rc.CompleteArena(165.0);
    REQUIRE(r.ok());
    CHECK(r.value().bonus_points == 50 * 50);
    CHECK(r.value().style_added == Catch::Approx(45.0));
}

TEST_CASE("a style stage that lasts past 2:25 gets a fourth card, harder and paying double, and no fifth", "[missions]") {
    test::Harness h(test::Load(Sources(MeleeList(), BonusSection(200.0))));
    REQUIRE(h.rc.StartStyleRun("alpha", 5).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    for (int i = 0; i < 4; ++i) REQUIRE(h.rc.OnBonusTime(1.0 + i, {}) == Catch::Approx(30.0));  // 240 s
    for (const double t : {10.0, 45.0, 80.0}) h.rc.MissionTick(t, {});
    REQUIRE(h.rc.Mission(80.0)->state.slot == 2);
    REQUIRE(h.rc.Mission(80.0)->state.text == "2 melee kills");
    // Slot 3 (115 to 145 s): past the stage's own three, a finale: 3 kills (2 x 1.5), its pay doubled.
    h.rc.MissionTick(115.0, {});
    auto finale = h.rc.Mission(115.0);
    REQUIRE(finale);
    CHECK(finale->state.slot == 3);
    CHECK(finale->state.text == "3 melee kills");
    for (const double t : {116.0, 117.0, 118.0}) h.rc.OnEnemyKilled(Melee(t));
    finale = h.rc.Mission(118.0);
    REQUIRE(finale->state.done);
    // A fresh streak's first done card: 300 x its letter's multiplier x 2.
    CHECK(finale->state.last_points % 2 == 0);
    CHECK(finale->state.last_points >= 2 * 300);
    // Slot 4 (150 to 180 s) fits the 240 s stage but only one finale comes.
    const int given = finale->state.given;
    h.rc.MissionTick(150.0, {});
    CHECK(h.rc.Mission(150.0)->state.given == given);
    CHECK(h.rc.Mission(150.0)->state.slot == 4);
}
