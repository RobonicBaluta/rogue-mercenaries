// Score climb (2026-11-29, the user's pick on the page "Rating rework"): rm/score.h.
#include <catch_amalgamated.hpp>

#include "rm/score.h"
#include "test_support.h"

using namespace rm;
using score::Rules;

TEST_CASE("A kill is worth its enemy's health, a boss its own, an elite twice", "[economy]") {
    const Rules r;
    CHECK(score::KillPoints(r, 600.0, false, false) == 100);   // a Majini
    CHECK(score::KillPoints(r, 2400.0, false, false) == 400);  // a big one
    CHECK(score::KillPoints(r, 60.0, false, false) == 50);     // never under min_points
    CHECK(score::KillPoints(r, 90000.0, false, false) == 2500);  // nor over max_points
    CHECK(score::KillPoints(r, 0.0, false, false) == 100);     // no health known: default_points
    CHECK(score::KillPoints(r, 600.0, false, true) == 200);    // an elite
    CHECK(score::KillPoints(r, 600.0, true, false) == 5000);   // a boss
}

TEST_CASE("The chain multiplies from x1 to x2 at ten kills; the clean streak adds 10 percent every 10 s", "[economy]") {
    const Rules r;
    CHECK(score::ChainMult(r, 0) == 1.0);
    CHECK(score::ChainMult(r, 1) == 1.0);
    CHECK(score::ChainMult(r, 10) == Catch::Approx(2.0));
    CHECK(score::ChainMult(r, 30) == Catch::Approx(2.0));
    CHECK(score::ChainMult(r, 5) > score::ChainMult(r, 4));
    CHECK(score::CleanBonus(r, 9.9) == 0.0);
    CHECK(score::CleanBonus(r, 10.0) == Catch::Approx(0.1));
    CHECK(score::CleanBonus(r, 31.0) == Catch::Approx(0.3));
    CHECK(score::CleanBonus(r, 600.0) == Catch::Approx(0.5));
    CHECK(score::CleanBonus(r, -5.0) == 0.0);
    CHECK(score::KillScore(r, 100, 1, 0.0) == 100);
    CHECK(score::KillScore(r, 100, 10, 50.0) == 300);  // x2 chain, +50 percent clean
}

TEST_CASE("The clear pays Untouched, Quick and Finisher on the score so far", "[economy]") {
    const Rules r;
    const auto all = score::ClearBonuses(r, 10000, true, 70.0, 100.0, true);
    CHECK(all.untouched == 2500);
    CHECK(all.quick == 3000);  // 30 s under par: +30 percent (the cap)
    CHECK(all.finisher == 500);
    CHECK(all.Total() == 6000);
    const auto some = score::ClearBonuses(r, 10000, false, 95.0, 100.0, false);
    CHECK(some.untouched == 0);
    CHECK(some.quick == 500);
    CHECK(some.finisher == 0);
    CHECK(score::ClearBonuses(r, 10000, false, 120.0, 100.0, false).Total() == 0);  // over par
    CHECK(score::ClearBonuses(r, 10000, false, 10.0, 0.0, false).quick == 0);       // no par
}

TEST_CASE("The letters light up as the score passes each mark of the arena's par", "[economy]") {
    const Rules r;
    // An arena worth 10,000 (its kills at x1.0): par 20,000; C 8,000, B 12,000, A 16,000, S 20,000, S+ 26,000.
    auto g = score::GradeOf(r, 0, 10000);
    CHECK(g.par == 20000);
    CHECK_FALSE(g.letter);
    CHECK(g.passed == 0);
    REQUIRE(g.next);
    CHECK(*g.next == 8000);
    g = score::GradeOf(r, 12000, 10000);
    REQUIRE(g.letter);
    CHECK(*g.letter == Rating::B);
    CHECK(*g.next == 16000);
    g = score::GradeOf(r, 20000, 10000);
    CHECK(*g.letter == Rating::S);
    CHECK_FALSE(g.plus);
    CHECK(*g.next == 26000);
    g = score::GradeOf(r, 26000, 10000);
    CHECK(*g.letter == Rating::S);
    CHECK(g.plus);
    CHECK(g.passed == 5);
    CHECK_FALSE(g.next);
    CHECK_FALSE(score::GradeOf(r, 5000, 0).letter);  // nothing to grade on
    // Clearing every enemy at x1.0 and no bonus reaches C only; the letters need chains and clean streaks.
    CHECK(*score::GradeOf(r, 10000, 10000).letter == Rating::C);
    // The worth while the arena runs: the kills so far and the rest at their average.
    CHECK(score::WorthEstimate(r, 1000, 5, 10) == 3000);
    CHECK(score::WorthEstimate(r, 0, 0, 30) == 3000);  // default_points before a kill
}

// The run: kills feed the team's score through the chain and the clean streak, a hit restarts the streak, the clear adds
// its bonuses and grades on the arena's own par.
TEST_CASE("A run's arena builds its score from kills and grades the clear on it", "[economy]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto& rules = h.rc.content().economy().rating.score;
    REQUIRE(rules.enabled);
    const int budget = h.rc.Snapshot(0.0).budget;
    REQUIRE(budget >= 3);
    const auto kill = [&](double t, double hp, bool melee = false) {
        KillEvent k;
        k.now = t;
        k.by_player = true;
        k.target_hp_max = hp;
        k.was_melee = melee;
        return h.rc.OnEnemyKilled(k);
    };
    // The first kill at 12 s: a Majini's 100 points, x1.0 chain, +10 percent clean.
    auto out = kill(12.0, 600.0);
    CHECK(out.score_gained == 110);
    CHECK(out.score_chain == 1);
    // A second within the chain's window: x1.11.
    out = kill(13.0, 600.0);
    CHECK(out.score_chain == 2);
    CHECK(out.score_gained == score::KillScore(rules, 100, 2, 13.0));
    auto s = h.rc.Snapshot(13.5);
    CHECK(s.score == 110 + out.score_gained);
    CHECK(s.score_chain == 2);
    CHECK(s.score_clean == Catch::Approx(0.1));
    REQUIRE(s.score_next);
    // A hit restarts the clean streak, never the score.
    DamageEvent hit;
    hit.now = 14.0;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    h.rc.OnPlayerDamaged(hit);
    s = h.rc.Snapshot(15.0);
    CHECK(s.score_clean_seconds == Catch::Approx(1.0));
    CHECK(s.score_clean == 0.0);
    CHECK(s.score == 110 + out.score_gained);
    // The chain breaks after its window.
    out = kill(30.0, 600.0);
    CHECK(out.score_chain == 1);
    CHECK(out.score_gained == score::KillScore(rules, 100, 1, 16.0));
    // The rest, the last one in melee.
    for (int i = 3; i < budget; ++i) out = kill(31.0 + 0.5 * (i - 3), 600.0, i + 1 == budget);
    const auto result = h.rc.CompleteArena(40.0);
    REQUIRE(result.ok());
    const ArenaResult& r = result.value();
    CHECK_FALSE(r.no_damage);
    CHECK(r.bonus_untouched == 0);
    CHECK(r.bonus_finisher == rules.finisher_points);
    CHECK(r.score_par == std::llround(100.0 * budget * rules.par_mult));
    const auto grade = score::GradeOf(rules, r.score, 100LL * budget);
    CHECK(r.rating == grade.letter.value_or(Rating::C));
    CHECK(r.plus == grade.plus);
    // The stage's end screen (2026-12-01): the marks the score passed, the kills in melee, the hits, the best chain.
    CHECK(r.score_marks == grade.passed);
    CHECK(r.melee_kills == 1);
    CHECK(r.hits == 1);
    CHECK(r.best_chain == h.rc.state().arenas.back().best_chain);
    CHECK(r.best_chain >= budget - 3);
    CHECK(h.sink.Count(EventType::ArenaCompleted) == 1);
}

// The Taunts workshop's qp-effect (2026-12-29): a taunt near a live enemy keeps the chain going (no points), once each
// taunt_cooldown seconds; too far, no chain, or the arena over: nothing.
TEST_CASE("A taunt near an enemy keeps the chain going, no points, once each cooldown", "[economy][taunts]") {
    test::Harness h;
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto& rules = h.rc.content().economy().rating.score;
    REQUIRE(rules.taunt_meters > 0.0);
    const auto kill = [&](double t) {
        KillEvent k;
        k.now = t;
        k.by_player = true;
        k.target_hp_max = 600.0;
        return h.rc.OnEnemyKilled(k);
    };
    CHECK_FALSE(h.rc.TauntNear(5.0, 2.0));  // no chain yet: nothing kept, the cooldown not spent
    REQUIRE(kill(10.0).score_chain == 1);
    const std::int64_t score = h.rc.Snapshot(10.0).score;
    CHECK_FALSE(h.rc.TauntNear(11.0, rules.taunt_meters + 0.5));  // too far
    CHECK_FALSE(h.rc.TauntNear(11.0, -1.0));                      // no enemy
    CHECK(h.rc.TauntNear(13.0, 2.0));                              // within the window: kept from 13 s
    CHECK(h.rc.Snapshot(13.0).score == score);                     // no points
    // A kill past the old window but within the new one still chains.
    REQUIRE(13.0 + rules.chain_seconds - 0.5 > 10.0 + rules.chain_seconds);
    CHECK(kill(13.0 + rules.chain_seconds - 0.5).score_chain == 2);
    // The cooldown: the next one counts taunt_cooldown seconds later.
    const double next = 13.0 + rules.chain_seconds - 0.4;
    CHECK_FALSE(h.rc.TauntNear(next, 2.0));
    REQUIRE(kill(13.0 + rules.taunt_cooldown + 1.0).score_chain == 1);
    CHECK(h.rc.TauntNear(13.0 + rules.taunt_cooldown + 2.0, 1.0));
}

TEST_CASE("Points read with thousands marks, the fifth mark is S+", "[economy]") {
    CHECK(score::FormatPoints(0) == "0");
    CHECK(score::FormatPoints(950) == "950");
    CHECK(score::FormatPoints(24350) == "24,350");
    CHECK(score::FormatPoints(1234567) == "1,234,567");
    CHECK(score::FormatPoints(-1500) == "-1,500");
    CHECK(score::MarkLetter(1) == "C");
    CHECK(score::MarkLetter(4) == "S");
    CHECK(score::MarkLetter(5) == "S+");
    CHECK(score::MarkLetter(0).empty());
    CHECK(score::MarkLetter(6).empty());
}
