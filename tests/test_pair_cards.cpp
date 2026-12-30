// Bonus Time with two players, split screen and online (the user's Hourglasses online answers, 2026-12-17,
// https://claude.ai/artifact/LbwADbgAU3X1Aa29F7WN6p): a card picked up while one runs waits for it and starts with its full
// time; done, the better reward is both players'; only a hit on the one who picked it up fails Untouchable; three hourglasses
// on a campaign map online, two alone; and the five cards for two (Tag Team, In Step, Fair Share, High Five, Double Trouble),
// about one in three, never for one player.
#include <set>
#include <string>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "rm/director.h"
#include "rm/missions.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

json Section(double pair_share = 0.0) {
    return {{"enabled", true}, {"game_item", "0x0608"}, {"par_share", 0.1}, {"naira_chest_mult", 2.0}, {"reward_tier_up", 1.0},
            {"miss_enemy_mult", 1.15}, {"campaign_per_arena", 2}, {"online_per_arena", 3}, {"boss_per_arena", 1}, {"pair_share", pair_share},
            {"step_seconds", 3}, {"high_five_meters", 5}, {"high_five_seconds", 3}, {"next_delay", 2.5}};
}
json Kills(const char* id = "m_kills", int count = 2, double seconds = 40) {
    return {{"id", id}, {"name", id}, {"kind", "kills"}, {"ask", "{n} kills"}, {"count", count}, {"seconds", seconds}};
}
json Untouched() { return {{"id", "m_untouched"}, {"name", "Untouchable"}, {"kind", "untouched"}, {"ask", "{n} kills without a hit"}, {"count", 3}, {"seconds", 40}}; }
json Pair(const char* kind, int count, double seconds = 50) {
    return {{"id", kind}, {"name", kind}, {"kind", kind}, {"ask", "{n}"}, {"count", count}, {"seconds", seconds}};
}

constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "field", "name": "Field", "stage": 300, "start": [0, 0, 0], "points": [[2000, 0, 2000]], "roster": [{"class": "uEm10"}],
   "chests": [[1000, 0, 0], [3000, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0], [13000, 0, 0]]},
  {"id": "lair", "name": "Lair", "stage": 301, "start": [0, 0, 0], "points": [[0, 0, 0]],
   "chests": [[200, 0, 0], [900, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0], [13000, 0, 0]], "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}}]})";

std::shared_ptr<const Content> With(const json& list, double pair_share = 0.0, bool maps = false) {
    ContentSources src = test::FixtureSources();
    if (maps) src.maps = kMaps;
    src.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", list}, {"bonus_time", Section(pair_share)}}.dump();
    return test::Load(src);
}

// Two players in an arena begun at 0 (one with `two` off).
void Begin(test::Harness& h, bool two = true, int stage = -1) {
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    if (two) REQUIRE(h.rc.AddSeat("beta", "").ok());
    if (stage >= 0) h.rc.SetMapStage(stage);
    REQUIRE(h.rc.BeginArena(0.0).ok());
}
double PickUp(RunController& rc, int seat, double now, MissionContext ctx = {}) {
    SeatScope turn(rc, seat);
    return rc.OnBonusTime(now, ctx);
}
void Kill(RunController& rc, int seat, double now, unsigned hurt_by = 0) {
    SeatScope turn(rc, seat);
    KillEvent k;
    k.by_player = true;
    k.target_hp_max = 600.0;
    k.now = now;
    k.hurt_by = hurt_by | (1u << seat);
    REQUIRE(rc.OnEnemyKilled(k).counted);
}
void Hurt(RunController& rc, int seat, double now) {
    SeatScope turn(rc, seat);
    DamageEvent hit;
    hit.now = now;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    rc.OnPlayerDamaged(hit);
}
void Taunt(RunController& rc, int seat, double now, double partner_meters) {
    SeatScope turn(rc, seat);
    rc.NoteTaunt(now, -1.0, partner_meters);
}
RunController::MissionView View(const test::Harness& h, double now) {
    const auto view = h.rc.BonusMission(now);
    REQUIRE(view);
    return *view;
}

}  // namespace

TEST_CASE("two players: a card picked up while one runs waits for it and starts with its full time", "[pair]") {
    test::Harness h(With(json::array({Kills("m_a", 2, 40), Kills("m_b", 2, 50)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    const std::string first = View(h, 1.0).state.id;
    CHECK(View(h, 1.0).owner == 0);
    CHECK(View(h, 1.0).next.empty());
    CHECK(h.rc.BonusNextSeat() == -1);
    Kill(h.rc, 0, 2.0);
    // The partner's waits: the first goes on, with its mark and its clock.
    REQUIRE(PickUp(h.rc, 1, 10.0) == 2.0);
    CHECK(View(h, 10.0).state.id == first);
    CHECK(View(h, 10.0).state.progress == 1);
    CHECK_FALSE(View(h, 10.0).state.failed);
    const std::string next = View(h, 10.0).next;
    CHECK(next == (first == "m_a" ? "m_b" : "m_a"));  // never the same card twice in a row
    CHECK(h.rc.BonusNextSeat() == 1);
    // The partner's kill ends the first: its result shows for a moment, then the other starts, the partner's, its time whole.
    Kill(h.rc, 1, 20.0);
    REQUIRE(View(h, 20.0).state.done);
    h.rc.BonusTick(22.0);
    CHECK(View(h, 22.0).state.id == first);
    h.rc.BonusTick(22.6);
    const auto second = View(h, 22.6);
    CHECK(second.state.id == next);
    CHECK(second.owner == 1);
    CHECK(second.next.empty());
    CHECK(second.state.progress == 0);
    CHECK(second.state.ends == Catch::Approx(22.6 + (next == "m_b" ? 50.0 : 40.0)));
    CHECK(h.rc.BonusNextSeat() == -1);
    // Nothing was missed on the way.
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));
}

TEST_CASE("two players: a waiting card starts after a missed one too; one that never starts costs nothing", "[pair]") {
    test::Harness h(With(json::array({Kills("m_a", 2, 40), Kills("m_b", 2, 40)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    REQUIRE(PickUp(h.rc, 1, 2.0) == 2.0);
    REQUIRE(PickUp(h.rc, 1, 3.0) == 2.0);  // a third behind it
    h.rc.BonusTick(41.0);
    REQUIRE(View(h, 41.0).state.failed);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
    h.rc.BonusTick(43.6);
    CHECK(View(h, 43.6).state.Open(43.6));
    CHECK(View(h, 43.6).owner == 1);
    CHECK_FALSE(View(h, 43.6).next.empty());
    // The arena ends with one open and one waiting: neither paid nor missed.
    test::KillN(h.rc, h.rc.RemainingEnemies(), 44.0);
    const auto r = h.rc.CompleteArena(60.0);
    REQUIRE(r.ok());
    CHECK(r.value().bonus_missed == 1);
    CHECK(r.value().bonus_given == 2);  // the third never started
}

TEST_CASE("two players: a waiting card that can't be finished any more is another, or none, for free", "[pair]") {
    test::Harness h(With(json::array({Kills("m_one", 1, 40), Kills("m_four", 4, 40)})));
    Begin(h);
    REQUIRE(h.rc.RemainingEnemies() >= 6);
    // The one under way first (by whichever was drawn), the other waits.
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    REQUIRE(PickUp(h.rc, 1, 1.5) == 2.0);
    const std::string first = View(h, 1.5).state.id;
    h.rc.BonusTick(41.0);
    REQUIRE(View(h, 41.0).state.failed);
    test::KillN(h.rc, h.rc.RemainingEnemies() - 2, 41.1);  // two left: four kills can't be had
    h.rc.BonusTick(44.0);
    const auto card = View(h, 44.0);
    INFO(first);
    CHECK(card.state.id == "m_one");
    CHECK(card.state.Open(44.0));
    CHECK(h.rc.state().arenas.back().bonus_missed == 1);
    // None at all: the only card asks for four of the two left.
    test::Harness none(With(json::array({Kills("m_four", 4, 40)})));
    Begin(none);
    REQUIRE(PickUp(none.rc, 0, 1.0) == 1.0);
    REQUIRE(PickUp(none.rc, 1, 1.5) == 2.0);
    none.rc.BonusTick(41.0);
    test::KillN(none.rc, none.rc.RemainingEnemies() - 2, 41.1);
    none.rc.BonusTick(44.0);
    CHECK(View(none, 44.0).state.failed);  // still the first one's
    CHECK(View(none, 44.0).next.empty());
    CHECK(none.rc.BonusNextSeat() == -1);
    CHECK(none.rc.state().arenas.back().bonus_missed == 1);
    CHECK(none.rc.state().arenas.back().bonus_given == 1);
}

TEST_CASE("one player: a new card still replaces the one under way", "[pair]") {
    test::Harness h(With(json::array({Kills("m_a"), Kills("m_b")})));
    Begin(h, false);
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);
    REQUIRE(h.rc.OnBonusTime(5.0, {}) == 1.0);
    CHECK(View(h, 5.0).state.started == Catch::Approx(5.0));
    CHECK(View(h, 5.0).next.empty());
}

TEST_CASE("two players: a card done makes the next reward better for both", "[pair]") {
    const auto shifts = [](bool card) {
        test::Harness h(With(json::array({Kills("m_a", 2, 40)})));
        Begin(h);
        if (card) REQUIRE(PickUp(h.rc, 1, 1.0) == 1.0);
        Kill(h.rc, 0, 2.0);
        Kill(h.rc, 1, 3.0);
        test::KillN(h.rc, h.rc.RemainingEnemies(), 4.0);
        REQUIRE(h.rc.CompleteArena(20.0).ok());
        std::array<double, 2> out{};
        for (int seat = 0; seat < 2; ++seat) {
            SeatScope turn(h.rc, seat);
            out[static_cast<std::size_t>(seat)] = h.rc.state().reward_rarity_shift;
        }
        return out;
    };
    const auto with = shifts(true), without = shifts(false);
    CHECK(with[0] >= without[0] + 1.0 - 1e-9);  // not the one who picked it up
    CHECK(with[1] >= without[1] + 1.0 - 1e-9);
}

TEST_CASE("two players: only a hit on the one who picked it up fails Untouchable, and the partner's kills count", "[pair]") {
    test::Harness h(With(json::array({Untouched()})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 1, 1.0) == 1.0);
    Hurt(h.rc, 0, 2.0);
    CHECK_FALSE(View(h, 2.0).state.failed);
    Kill(h.rc, 0, 3.0);
    CHECK(View(h, 3.0).state.progress == 1);
    Hurt(h.rc, 1, 4.0);
    CHECK(View(h, 4.0).state.failed);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
}

TEST_CASE("Show Off with two players: a hit on the one who taunted starts it over, the partner's doesn't", "[pair]") {
    test::Harness h(With(json::array({Pair("boss_taunt", 5, 30)}), 0.0, true));
    Begin(h, true, 301);
    RunController::BonusBoss boss;
    boss.here = true;
    boss.hp = boss.hp_max = 5000.0;
    MissionContext ctx;
    ctx.boss_here = true;
    REQUIRE(PickUp(h.rc, 0, 1.0, ctx) == 1.0);
    {
        SeatScope partner(h.rc, 1);
        h.rc.NoteTaunt(2.0, 4.0);
    }
    h.rc.BonusTick(4.0, boss);
    CHECK(View(h, 4.0).state.progress == 2);
    Hurt(h.rc, 0, 4.1);  // not the one who taunted
    h.rc.BonusTick(5.0, boss);
    CHECK(View(h, 5.0).state.progress == 3);
    Hurt(h.rc, 1, 5.1);
    h.rc.BonusTick(6.0, boss);
    CHECK(View(h, 6.0).state.progress == 0);
}

TEST_CASE("Tag Team: the enemies one player hurt and the other finished", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_tag", 2)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    CHECK(View(h, 1.0).state.target == 2);
    Kill(h.rc, 0, 2.0);          // alone
    Kill(h.rc, 1, 3.0);
    CHECK(View(h, 3.0).state.progress == 0);
    Kill(h.rc, 0, 4.0, 1u << 1);  // the partner hurt it first
    CHECK(View(h, 4.0).state.progress == 1);
    Kill(h.rc, 1, 5.0, 1u << 0);
    CHECK(View(h, 5.0).state.done);
}

TEST_CASE("In Step: a kill each within three seconds, each kill used once", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_step", 2)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    Kill(h.rc, 0, 2.0);
    Kill(h.rc, 0, 3.0);  // the same player
    CHECK(View(h, 3.0).state.progress == 0);
    Kill(h.rc, 1, 5.9);  // 2.9 s after the last
    CHECK(View(h, 5.9).state.progress == 1);
    Kill(h.rc, 0, 6.0);  // the partner's was used
    CHECK(View(h, 6.0).state.progress == 1);
    Kill(h.rc, 1, 9.5);  // 3.5 s
    CHECK(View(h, 9.5).state.progress == 1);
    Kill(h.rc, 0, 10.0);
    CHECK(View(h, 10.0).state.done);
}

TEST_CASE("Fair Share: so many kills each; one player's alone never finish it", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_share", 2)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    CHECK(View(h, 1.0).state.target == 4);  // a mark a kill
    for (const double t : {2.0, 3.0, 4.0}) Kill(h.rc, 0, t);
    CHECK(View(h, 4.0).state.progress == 2);
    Kill(h.rc, 1, 5.0);
    CHECK(View(h, 5.0).state.progress == 3);
    Kill(h.rc, 1, 6.0);
    CHECK(View(h, 6.0).state.done);
}

TEST_CASE("High Five: both taunt, near each other and close together", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_taunt", 1)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    Taunt(h.rc, 0, 2.0, 3.0);
    Taunt(h.rc, 0, 3.0, 3.0);  // alone
    CHECK(View(h, 3.0).state.progress == 0);
    Taunt(h.rc, 1, 7.0, 3.0);  // too late
    CHECK(View(h, 7.0).state.progress == 0);
    Taunt(h.rc, 0, 8.0, 12.0);  // too far; the next try starts with it
    CHECK(View(h, 8.0).state.progress == 0);
    Taunt(h.rc, 1, 9.0, 4.0);
    CHECK(View(h, 9.0).state.done);
    // The partner not in the arena (-1) is too far.
    test::Harness alone(With(json::array({Pair("pair_taunt", 1)})));
    Begin(alone);
    REQUIRE(PickUp(alone.rc, 0, 1.0) == 1.0);
    Taunt(alone.rc, 0, 2.0, -1.0);
    Taunt(alone.rc, 1, 2.5, -1.0);
    CHECK_FALSE(View(alone, 2.5).state.done);
}

TEST_CASE("Double Trouble: each takes their percent of the boss's health", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_boss", 5, 25)}), 1.0, true));
    Begin(h, true, 301);
    MissionContext ctx;
    ctx.boss_here = true;
    ctx.boss_hp = 0.09;
    CHECK(PickUp(h.rc, 0, 1.0, ctx) == 0.0);  // not five from each any more
    ctx.boss_hp = 1.0;
    REQUIRE(PickUp(h.rc, 0, 1.0, ctx) == 1.0);
    CHECK(View(h, 1.0).state.target == 10);
    const auto hurt = [&](int seat, double damage, double now) {
        SeatScope turn(h.rc, seat);
        h.rc.NoteBonusBossHurt(damage, 5000.0, now);
    };
    hurt(0, 1000.0, 2.0);  // 20 percent: five count
    CHECK(View(h, 2.0).state.progress == 5);
    hurt(1, 120.0, 3.0);
    CHECK(View(h, 3.0).state.progress == 7);
    hurt(1, 120.0, 4.0);
    CHECK(View(h, 4.0).state.progress == 9);
    hurt(1, 10.0, 5.0);
    CHECK(View(h, 5.0).state.done);
}

TEST_CASE("the cards for two: never alone, never with the partner down, about one in three with both", "[pair]") {
    const auto shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const MissionsConfig& c = shipped.content->missions();
    const auto share = [&c](int players, bool style, bool boss, int from, int to, int team = 0) {
        MissionContext ctx;
        ctx.players = players;
        ctx.team_size = team;
        ctx.style = style;
        ctx.boss = boss;
        ctx.boss_here = boss;
        ctx.enemies_left = boss ? 1 : 30;
        ctx.categories = {"handgun", "shotgun", "rifle"};
        int pairs = 0;
        std::string last;
        std::set<std::string> seen;
        for (int slot = from; slot < to; ++slot) {
            std::string category;
            const MissionDef* m = missions::Draw(c, ctx, 77u, slot, last, &category);
            REQUIRE(m != nullptr);
            last = m->id;
            if (!IsPairKind(m->kind)) continue;
            ++pairs;
            seen.insert(m->id);
        }
        return std::pair{static_cast<double>(pairs) / (to - from), seen};
    };
    CHECK(share(1, false, false, 0, 400).first == 0.0);
    CHECK(share(1, false, true, 0, 400).first == 0.0);
    CHECK(share(2, true, false, 0, 400).first == 0.0);  // a style stage's are each player's own
    for (const int team : {3, 4}) {
        for (const bool boss : {false, true}) {
            const std::set<std::string> expected = boss ? std::set<std::string>{"gm_burst"} :
                std::set<std::string>{"pm_tag", "gm_relay", "gm_shared"};
            CHECK(share(team, false, boss, 0, 100, team).second == expected);
            CHECK(share(2, false, boss, 0, 100, team).second == expected); // two survivors still have group seat IDs
            CHECK(share(1, false, boss, 0, 100, team).first == 0.0);
        }
    }
    const auto field = share(2, false, false, 0, 2000);
    CHECK(field.first > 0.28);
    CHECK(field.first < 0.40);
    CHECK(field.second == std::set<std::string>{"pm_tag", "pm_step", "pm_share", "pm_five"});
    const auto boss = share(2, false, true, 0, 2000);
    CHECK(boss.first > 0.22);  // only one of them there, never twice in a row
    CHECK(boss.first < 0.40);
    CHECK(boss.second == std::set<std::string>{"pm_boss"});
    // One player's draws are the same as before there were any: the usual list alone gives the same cards.
    MissionsConfig old = c;
    std::erase_if(old.missions, [](const MissionDef& m) { return IsPairKind(m.kind); });
    for (int slot = 0; slot < 50; ++slot) {
        MissionContext ctx;
        ctx.categories = {"handgun"};
        CHECK(missions::Draw(c, ctx, 5u, slot, "", nullptr)->id == missions::Draw(old, ctx, 5u, slot, "", nullptr)->id);
    }

    // In a run: the partner down, only the others; one open when the partner falls ends for free.
    test::Harness h(With(json::array({Pair("pair_step", 2)}), 1.0));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    {
        SeatScope partner(h.rc, 1);
        REQUIRE(h.rc.OnPlayerDied(2.0).ok());
    }
    h.rc.BonusTick(2.1);
    CHECK_FALSE(h.rc.BonusMission(2.1));
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));
    CHECK(PickUp(h.rc, 0, 3.0) == 0.0);
}

TEST_CASE("the partner gone: the card under way and those waiting end for free", "[pair]") {
    test::Harness h(With(json::array({Kills("m_a"), Kills("m_b")})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    REQUIRE(PickUp(h.rc, 1, 2.0) == 2.0);
    h.rc.EndBonusCards(3.0, "the partner left");
    CHECK_FALSE(h.rc.BonusMission(3.0));
    h.rc.BonusTick(60.0);
    CHECK_FALSE(h.rc.BonusMission(60.0));
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));
    REQUIRE(PickUp(h.rc, 0, 61.0) == 1.0);  // the next one is as always
}

TEST_CASE("two players in a boss's arena: the first card waits for the boss, the second for the first", "[pair]") {
    test::Harness h(With(json::array({Pair("boss_burst", 10, 20), Pair("boss_mixed", 1, 20)}), 0.0, true));
    Begin(h, true, 301);
    REQUIRE(PickUp(h.rc, 1, 1.0) == -1.0);
    CHECK(h.rc.BonusNextSeat() == 1);
    REQUIRE(PickUp(h.rc, 0, 2.0) == 2.0);
    CHECK(h.rc.BonusNextSeat() == 1);  // the one for the boss first
    RunController::BonusBoss boss;
    boss.here = true;
    boss.hp = boss.hp_max = 5000.0;
    h.rc.BonusTick(10.0, boss);
    CHECK(View(h, 10.0).owner == 1);
    CHECK_FALSE(View(h, 10.0).next.empty());
    CHECK(h.rc.BonusNextSeat() == 0);
    boss.held = true;  // between two phases none starts
    h.rc.BonusTick(30.0, boss);
    h.rc.EndBonusCards(30.0, "test");
    CHECK(h.rc.BonusNextSeat() == -1);
}

TEST_CASE("two players in a boss's arena: the card that waited for the boss is never the one drawn to follow it", "[pair]") {
    const auto content = With(json::array({Pair("boss_burst", 10, 20), Pair("boss_mixed", 1, 20)}), 0.0, true);
    for (std::uint64_t seed = 1; seed <= 24; ++seed) {
        INFO("seed " << seed);
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        REQUIRE(h.rc.AddSeat("beta", "").ok());
        h.rc.SetMapStage(301);
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(PickUp(h.rc, 0, 1.0) == -1.0);
        REQUIRE(PickUp(h.rc, 1, 2.0) == 2.0);
        RunController::BonusBoss boss;
        boss.here = true;
        boss.hp = boss.hp_max = 5000.0;
        h.rc.BonusTick(10.0, boss);
        const auto view = View(h, 10.0);
        CHECK(view.state.id != view.next);
    }
}

TEST_CASE("three hourglasses on a campaign map online, two alone and in split screen, one in a boss's arena", "[pair][hourglass]") {
    const auto content = With(json::array({Kills()}), 0.0, true);
    const auto count = [&](bool online, int stage, bool two) {
        RunControllerOptions o;
        o.capabilities = Capabilities::All();
        o.online = online;
        RunController rc(content, Profile{}, o);
        REQUIRE(rc.StartRun("alpha", 7).ok());
        if (two) REQUIRE(rc.AddSeat("beta", "").ok());
        rc.SetMapStage(stage);
        REQUIRE(rc.BeginArena(0.0).ok());
        REQUIRE(rc.director() != nullptr);
        return rc.director()->hourglasses().size();
    };
    CHECK(count(true, 300, true) == 3);
    CHECK(count(false, 300, true) == 2);
    CHECK(count(false, 300, false) == 2);
    CHECK(count(true, 301, true) == 1);
}

TEST_CASE("a pause moves the cards for two's windows with it", "[pair]") {
    test::Harness h(With(json::array({Pair("pair_step", 1)})));
    Begin(h);
    REQUIRE(PickUp(h.rc, 0, 1.0) == 1.0);
    Kill(h.rc, 0, 2.0);
    h.rc.PauseClocks(103.0, 100.0);  // paused 3 to 103
    Kill(h.rc, 1, 104.0);            // two seconds of play after it
    CHECK(View(h, 104.0).state.done);
}

TEST_CASE("the shipped cards for two are the workshop's", "[pair]") {
    const auto shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const MissionsConfig& c = shipped.content->missions();
    const BonusTimeConfig& b = c.bonus_time;
    CHECK(b.online_per_arena == 3);
    CHECK(b.campaign_per_arena == 2);
    const auto is = [&](const char* id, const char* name, MissionKind kind, int count, double seconds, const char* text) {
        const MissionDef* m = c.Find(id);
        REQUIRE(m != nullptr);
        CHECK(m->name == name);
        CHECK(m->kind == kind);
        CHECK(m->count_first == count);
        CHECK(m->count_last == count);
        CHECK(m->seconds == Catch::Approx(seconds));
        CHECK(missions::Text(*m, count, "") == text);
        CHECK(missions::KindName(m->kind).substr(0, 5) == "pair_");
    };
    is("pm_tag", "Tag Team", MissionKind::PairTag, 4, 60, "One hurts it, the other finishes it, 4 times");
    is("pm_step", "In Step", MissionKind::PairStep, 3, 45, "A kill each within 3 seconds, 3 times");
    is("pm_share", "Fair Share", MissionKind::PairShare, 4, 50, "4 kills each");
    is("pm_five", "High Five", MissionKind::PairTaunt, 1, 30, "Both taunt, within 5 m and 3 seconds");
    is("pm_boss", "Double Trouble", MissionKind::PairBoss, 5, 25, "Each take 5% of its health");
    CHECK(b.step_seconds == Catch::Approx(3.0));  // what their words say
    CHECK(b.high_five_meters == Catch::Approx(5.0));
    CHECK(b.high_five_seconds == Catch::Approx(3.0));
    CHECK(b.next_delay > 2.4);  // the HUD shows a done card that long (DrawMissionCard)
}

TEST_CASE("P3 and P4 need another player's damage for Tag Team credit", "[pair][online]") {
    MissionsConfig config;
    MissionDef tag;
    tag.id = "pm_tag";
    tag.kind = MissionKind::PairTag;
    for (int killer : {2, 3}) {
        MissionState card;
        missions::Start(card, tag, 0, 2, "", 0.0, 60.0);
        MissionKill kill;
        kill.seat = killer;
        kill.hurt_by = 1u << killer;
        for (int n = 1; n <= 4; ++n) {
            kill.now = n;
            CHECK_FALSE(missions::OnKill(config, card, tag, kill));
        }
        CHECK(card.progress == 0);
        kill.hurt_by |= 0x10u;  // outside the roster
        CHECK_FALSE(missions::OnKill(config, card, tag, kill));
        CHECK(card.progress == 0);
        kill.now = 5;
        kill.hurt_by = (1u << killer) | 1u;
        CHECK_FALSE(missions::OnKill(config, card, tag, kill));
        CHECK(card.progress == 1);
        kill.now = 6;
        kill.hurt_by = (1u << 2) | (1u << 3);
        CHECK(missions::OnKill(config, card, tag, kill));
        CHECK(card.progress == 2);
    }
}

TEST_CASE("relay, shared takedowns and duo burst use the actual standing seats", "[missions][pair_cards]") {
    const auto loaded = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(loaded.ok());
    const auto& cfg = loaded.content->missions();
    const auto& relay = *cfg.Find("gm_relay");
    const auto& share = *cfg.Find("gm_shared");
    const auto& burst = *cfg.Find("gm_burst");
    MissionState card;
    missions::Start(card, relay, 0, 2, "", 0, 45);
    MissionKill k;
    auto kill = [&](const MissionDef& def, int seat, double now) {
        k.seat = seat;
        k.now = now;
        return missions::OnKill(cfg, card, def, k);
    };
    CHECK_FALSE(kill(relay, 2, 1));
    CHECK_FALSE(kill(relay, 3, 5));  // late
    CHECK_FALSE(kill(relay, 3, 6));
    CHECK(card.progress == 0);
    CHECK_FALSE(kill(relay, 2, 8));
    CHECK_FALSE(kill(relay, 0, 9));  // kills cannot count twice
    CHECK(kill(relay, 3, 10));
    missions::Start(card, share, 1, 2, "", 0, 50);
    k.standing = 0b1101;
    CHECK_FALSE(kill(share, 1, 1));
    CHECK_FALSE(kill(share, 2, 2));
    CHECK_FALSE(kill(share, 2, 3));
    CHECK_FALSE(kill(share, 2, 4));
    CHECK_FALSE(kill(share, 3, 5));
    CHECK_FALSE(kill(share, 0, 6));
    CHECK(card.progress == 3);
    CHECK(kill(share, 3, 7));
    missions::Start(card, burst, 2, 5, "", 0, 25);
    for (int seat : {0, 1, 2, 3, 0}) CHECK_FALSE(missions::OnBossHurt(card, burst, seat, 0.1, 7));
    CHECK(card.progress == 3);
    missions::Start(card, burst, 2, 5, "", 0, 25);
    for (int seat : {3, 3, 2, 2, 3, 2}) CHECK_FALSE(missions::OnBossHurt(card, burst, seat, 0.1, 10));
    CHECK(card.progress == 4);
    CHECK_FALSE(missions::OnBossHurt(card, burst, 3, 0, 12));
    CHECK(missions::OnBossHurt(card, burst, 3, 0.1, 24.9));
    CHECK_FALSE(missions::OnBossHurt(card, burst, 2, 0.1, 25));
    missions::Start(card, burst, 3, 5, "", 26, 51);
    CHECK_FALSE(missions::OnBossHurt(card, burst, 2, 0.1, 27));
    CHECK(card.progress == 1);
    MissionContext ctx;
    ctx.style = false;
    ctx.players = 2;
    for (int size : {3, 4}) {
        ctx.team_size = size;
        ctx.enemies_left = size == 3 ? 20 : 24;
        CHECK(missions::Possible(cfg, *cfg.Find("pm_tag"), ctx));
        --ctx.enemies_left;
        CHECK_FALSE(missions::Possible(cfg, *cfg.Find("pm_tag"), ctx));
        ctx.enemies_left = 10;
        CHECK_FALSE(missions::Possible(cfg, share, ctx));
        CHECK(missions::Possible(cfg, *cfg.Find("m_headshots"), ctx));
    }
}
