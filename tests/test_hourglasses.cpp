// Hourglasses everywhere (the user's answers, 2026-12-15, https://claude.ai/artifact/M17khFiFKmucWQHLpvC7JL): Bonus Time on the
// maps that have no hourglass of their own - two a campaign arena at chest spots its chests leave free, one near the start in a
// boss's arena, drawn each arena from the run's seed; the boss's four cards (Pour It On, Untouchable, Mixed Arsenal, Show
// Off); a card never asks for more kills than enemies still to come; the cards' times; the stage's end and Hourglass Hunter.
#include <algorithm>
#include <array>
#include <cmath>
#include <set>
#include <string>
#include <vector>

#include <catch_amalgamated.hpp>
#include <nlohmann/json.hpp>

#include "../adapters/re5/src/glass_stand.h"
#include "rm/achievements.h"
#include "rm/director.h"
#include "rm/missions.h"
#include "rm/run_resume.h"
#include "test_support.h"

#include <optional>

using namespace rm;
using nlohmann::json;

namespace {

using Spot = std::array<double, 3>;

double Apart(const Spot& a, const Spot& b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

constexpr const char* kMaps = R"({"schema_version": 1, "maps": [
  {"id": "base", "name": "Base", "stage": 1, "points": [[0, 0, 0]], "roster": [{"class": "uEm10"}],
   "chests": [[1000, 0, 0], [3000, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0]]},
  {"id": "field", "name": "Field", "stage": 300, "start": [0, 0, 0], "points": [[2000, 0, 2000]], "roster": [{"class": "uEm10"}],
   "chests": [[1000, 0, 0], [3000, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0]]},
  {"id": "lair", "name": "Lair", "stage": 301, "start": [0, 0, 0], "points": [[0, 0, 0]],
   "chests": [[200, 0, 0], [900, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0]],
   "boss": {"class": "uEm40", "name": "Beast", "hp": 5000}},
  {"id": "pit", "name": "Pit", "stage": 302, "start": [0, 0, 0], "points": [[0, 0, 0]], "chests": [[900, 0, 0], [5000, 0, 0]],
   "boss": {"class": "uEm41", "name": "Giant", "hp": 5000}},
  {"id": "deck", "name": "Deck", "stage": 303, "points": [[0, 0, 0]],
   "chests": [[100, 0, 0], [900, 0, 0], [5000, 0, 0], [7000, 0, 0], [9000, 0, 0], [11000, 0, 0]],
   "boss": {"class": "uEm42", "name": "Queen", "hp": 5000}},
  {"id": "pair", "name": "Pair", "stage": 304, "start": [0, 0, 0], "start2": [5000, 0, 0], "points": [[5100, 0, 0], [2000, 0, 2000]],
   "roster": [{"class": "uEm10"}], "chests": [[3000, 0, 0], [5200, 0, 0], [9000, 0, 0]]}]})";

json BonusSection() {
    return {{"enabled", true}, {"game_item", "0x0608"}, {"par_share", 0.1}, {"naira_chest_mult", 2.0}, {"reward_tier_up", 1.0},
            {"miss_enemy_mult", 1.15}, {"campaign_per_arena", 2}, {"boss_per_arena", 1}, {"boss_taunt_meters", 10},
            {"no_melee_bosses", {"uEm41"}}};
}
json MeleeCard(int count = 2) {
    return {{"id", "m_closeup"}, {"name", "Close"}, {"kind", "kills"}, {"melee", true}, {"ask", "{n} melee kills"}, {"count", count}, {"seconds", 40}};
}
json Burst() { return {{"id", "bm_burst"}, {"name", "Pour It On"}, {"kind", "boss_burst"}, {"ask", "Take {n}% of its health"}, {"count", 10}, {"seconds", 20}}; }
json Untouched() { return {{"id", "bm_untouched"}, {"name", "Untouchable"}, {"kind", "boss_untouched"}, {"ask", "{n} seconds without a hit"}, {"count", 20}, {"seconds", 20}}; }
json Mixed(int count = 3) { return {{"id", "bm_mixed"}, {"name", "Mixed Arsenal"}, {"kind", "boss_mixed"}, {"ask", "{n} weapon types"}, {"count", count}, {"seconds", 30}}; }
json Taunt() { return {{"id", "bm_taunt"}, {"name", "Show Off"}, {"kind", "boss_taunt"}, {"ask", "Taunt, then {n} seconds"}, {"count", 5}, {"seconds", 30}}; }

std::shared_ptr<const Content> Maps(const json& list) {
    ContentSources src = test::FixtureSources();
    src.maps = kMaps;
    src.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", list}, {"bonus_time", BonusSection()}}.dump();
    return test::Load(src);
}

// An arena of `stage` begun at 0; the boss out (or not) is the caller's.
void Begin(test::Harness& h, int stage, std::uint64_t seed = 7) {
    REQUIRE(h.rc.StartRun("alpha", seed).ok());
    h.rc.SetMapStage(stage);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.director() != nullptr);
}

RunController::BonusBoss Boss(double hp, double max = 5000.0) {
    RunController::BonusBoss b;
    b.here = true;
    b.hp = hp;
    b.hp_max = max;
    return b;
}
MissionContext BossCtx(double share = 1.0) {
    MissionContext ctx;
    ctx.boss_here = true;
    ctx.boss_hp = share;
    return ctx;
}
MissionState Card(const test::Harness& h, double now) {
    const auto view = h.rc.BonusMission(now);
    REQUIRE(view);
    return view->state;
}
RunController::BonusBoss Down() {  // down between two phases: its health is not read
    RunController::BonusBoss b;
    b.down = true;
    b.held = true;
    return b;
}
// The boss sent by the director, then dead: the arena is over, its fall still plays.
void KillTheBoss(RunController& rc, double now) {
    std::vector<SpawnRequest> sent;
    double clock = now - 0.5;
    for (int tries = 0; sent.empty() && tries < 50; ++tries) sent = rc.DirectorTick(clock += 1.0, std::array<double, 3>{0, 0, 0});
    REQUIRE(sent.size() == 1);
    rc.DirectorSpawned(sent[0].ticket, "boss");
    KillEvent kill;
    kill.now = now;
    kill.by_player = true;
    kill.target_is_boss = true;
    kill.enemy_id = "boss";
    REQUIRE(rc.OnEnemyKilled(kill).counted);
    REQUIRE(rc.IsArenaComplete());
}
// `n` kills by the player's melee of the arena's own enemies (the director's: only they count), the first at `now`.
void Kill(RunController& rc, int n, double now) {
    for (int i = 0; i < n; ++i) {
        std::vector<SpawnRequest> sent;
        double clock = now - 0.5;
        for (int tries = 0; sent.empty() && tries < 50; ++tries) sent = rc.DirectorTick(clock += 1.0, std::array<double, 3>{0, 0, 0});
        REQUIRE_FALSE(sent.empty());
        for (std::size_t k = 1; k < sent.size(); ++k) rc.DirectorSpawnFailed(sent[k].ticket);  // asked for again
        const std::string id = "unit" + std::to_string(sent[0].ticket);
        rc.DirectorSpawned(sent[0].ticket, id);
        KillEvent kill;
        kill.now = now + 0.01 * i;
        kill.by_player = true;
        kill.was_melee = true;
        kill.enemy_id = id;
        REQUIRE(rc.OnEnemyKilled(kill).counted);
    }
}
void Hurt(RunController& rc, double now) {
    DamageEvent hit;
    hit.now = now;
    hit.amount = 50.0;
    hit.hp_before = 1000.0;
    hit.hp_after = 950.0;
    hit.hp_max = 1000.0;
    rc.OnPlayerDamaged(hit);
}
HitContext OnTheBoss(double now, const char* gun, bool melee) {
    HitContext hit;
    hit.now = now;
    hit.base_damage = 10.0;
    if (gun != nullptr) hit.weapon_id = std::string(gun);
    hit.is_melee = melee;
    hit.target_is_boss = true;
    return hit;
}

}  // namespace

TEST_CASE("every shipped campaign map has room for its hourglasses, away from the chests, the start and each other", "[hourglass]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const Content& c = *shipped.content;
    const BonusTimeConfig& bt = c.missions().bonus_time;
    CHECK(bt.campaign_per_arena == 2);
    CHECK(bt.boss_per_arena == 1);
    int campaign = 0, bosses = 0;
    for (const MapDef& map : c.maps()) {
        if (map.stage < 100) continue;
        INFO(map.id);
        const bool boss = map.boss.has_value();
        ++(boss ? bosses : campaign);
        const int want = boss ? bt.boss_per_arena : bt.campaign_per_arena;
        const double least = boss ? 400.0 : 600.0;
        for (const int chests : {c.economy().chests.per_arena, c.economy().chests.per_arena + 3}) {  // and Locksmith's three more
            std::set<Spot> seen;
            for (std::uint64_t seed = 1; seed <= 60; ++seed) {
                INFO("chests " << chests << " seed " << seed);
                Director d(map, 10, 1, seed);
                d.PickChests(chests);
                const auto spots = d.PickHourglasses(want, seed * 31, boss, {});
                REQUIRE(spots.size() == static_cast<std::size_t>(want));
                for (const Spot& s : spots) {
                    seen.insert(s);
                    if (map.start) CHECK(Apart(s, *map.start) >= least);
                    if (map.start2) CHECK(Apart(s, *map.start2) >= least);  // split screen's player 2
                    for (const Spot& chest : d.chests()) CHECK(Apart(s, chest) >= 100.0);
                    const bool onChestSpot = std::find(map.chests.begin(), map.chests.end(), s) != map.chests.end();
                    const bool onGround = std::find(map.points.begin(), map.points.end(), s) != map.points.end();
                    CHECK((onChestSpot || onGround));
                }
                if (spots.size() == 2) CHECK(Apart(spots[0], spots[1]) >= 500.0);
                // The same seed, the same spots (a daily is everyone's).
                Director again(map, 10, 1, seed);
                again.PickChests(chests);
                CHECK(again.PickHourglasses(want, seed * 31, boss, {}) == spots);
            }
            CHECK(seen.size() >= 2);  // not always the same place
        }
    }
    CHECK(campaign == 30);  // map pack 1's four yards, pack 2's two and pack 3's four with them
    CHECK(bosses == 8);
}

TEST_CASE("hourglass spots: free chest spots first, one left for a supply crate, nothing on a stop's ring, the boss's nearest", "[hourglass]") {
    const auto content = Maps(json::array({MeleeCard()}));
    const MapDef& field = *content->FindMapByStage(300);
    Director d(field, 10, 1, 3);
    REQUIRE(d.PickChests(3).size() == 3);
    const auto two = d.PickHourglasses(2, 5, false, {});
    REQUIRE(two.size() == 2);
    for (const Spot& s : two) CHECK(std::find(field.chests.begin(), field.chests.end(), s) != field.chests.end());
    // Four chests taken leave two spots: one hourglass on a chest spot, the other on the open ground.
    Director full(field, 10, 1, 3);
    REQUIRE(full.PickChests(4).size() == 4);
    const auto mixed = full.PickHourglasses(2, 5, false, {});
    REQUIRE(mixed.size() == 2);
    CHECK(std::count(mixed.begin(), mixed.end(), field.points[0]) == 1);
    // None asked for, none; a spot something else has is not drawn.
    CHECK(full.PickHourglasses(0, 5, false, {}).empty());
    for (std::uint64_t seed = 1; seed < 30; ++seed) {
        Director t(field, 10, 1, 3);
        for (const Spot& s : t.PickHourglasses(2, seed, false, {{5000, 0, 0}})) CHECK(s != Spot{5000, 0, 0});
    }
    // A boss's: the free spot nearest the start, not the one under the player's feet.
    const MapDef& lair = *content->FindMapByStage(301);
    Director b(lair, 1, 1, 3);
    const auto one = b.PickHourglasses(1, 5, true, {});
    REQUIRE(one.size() == 1);
    CHECK(one[0] == Spot{900, 0, 0});
    // The director's own dice are not touched: the same chests and enemies with or without hourglasses.
    Director with(field, 10, 1, 9), without(field, 10, 1, 9);
    with.PickHourglasses(2, 77, false, {});
    CHECK(with.PickChests(3) == without.PickChests(3));
}

// Where a hourglass stands (Discord "Unreachable Hourglasses" 1582715601405743207): the heights are the stages' own, read from
// their two collision meshes at the spots of maps.json.
namespace {

struct Layer {
    rmre5::StandMesh mesh;
    double y;
    bool water = false;
};
constexpr auto kWalked = rmre5::StandMesh::Walked;
constexpr auto kSeen = rmre5::StandMesh::Seen;

rmre5::GlassStand StandAt(double spot, const std::vector<Layer>& layers) {
    return rmre5::StandGlass(static_cast<float>(spot), [&](rmre5::StandMesh mesh, float from, float to) -> std::optional<rmre5::StandHit> {
        std::optional<rmre5::StandHit> first;
        for (const Layer& l : layers) {
            const float y = static_cast<float>(l.y);
            if (l.mesh == mesh && y <= from && y >= to && (!first || y > first->y)) first = rmre5::StandHit{y, l.water};
        }
        return first;
    });
}

// What the game's PICK UP prompt asks (0x00BE77E0): the item's base no more than 5 under the floor that is seen.
bool PromptReaches(double stands, double seenFloor) { return stands + 5.0 > seenFloor; }

}  // namespace

TEST_CASE("a hourglass stands over the floor one sees, where its pick up prompt can be had", "[hourglass]") {
    // The report's: the Burning Yard's by the striped wall, the Floodlight Yard's two. At the spot's own height none could be taken.
    struct Reported { double spot, walked, seen; };
    for (const Reported& r : {Reported{-1309.8, -1300.8, -1300.5}, Reported{-183.1, -183.6, -172.3}, Reported{667.8, 670.5, 682.3}}) {
        INFO(r.spot);
        CHECK_FALSE(PromptReaches(r.spot, r.seen));
        const rmre5::GlassStand s = StandAt(r.spot, {{kWalked, r.walked}, {kSeen, r.seen}});
        REQUIRE(s.fits);
        CHECK(PromptReaches(s.y, r.seen));
        CHECK_THAT(s.y, Catch::Matchers::WithinAbs(r.seen + 9.0, 0.01));
    }
    // A spot that floated over its floor comes down to it (Floodlight Yard, 18 cm).
    CHECK_THAT(StandAt(699.0, {{kWalked, 680.4}, {kSeen, 682.3}}).y, Catch::Matchers::WithinAbs(691.3, 0.01));
    // The higher of the two floors, whichever it is (Worship Area); the walked one alone (the Burning Yard's far corner).
    CHECK_THAT(StandAt(1361.5, {{kWalked, 1400.0}, {kSeen, 1385.4}}).y, Catch::Matchers::WithinAbs(1409.0, 0.01));
    CHECK_THAT(StandAt(-850.1, {{kWalked, -862.1}}).y, Catch::Matchers::WithinAbs(-853.1, 0.01));
}

TEST_CASE("a hourglass's floor: through water, up from under the ground, not inside a ledge", "[hourglass]") {
    // The Sewers' water, half a metre over the floor, and over a heap under it.
    const rmre5::GlassStand sewer = StandAt(0.1, {{kWalked, 0.2}, {kSeen, 50.0, true}, {kSeen, 0.0}});
    CHECK(sewer.fits);
    CHECK_THAT(sewer.y, Catch::Matchers::WithinAbs(9.2, 0.01));
    CHECK_THAT(StandAt(0.0, {{kWalked, 0.2}, {kSeen, 50.0, true}, {kSeen, 36.2}}).y, Catch::Matchers::WithinAbs(45.2, 0.01));
    // Water high over a spot (The Port, 1.1 m) is nothing solid.
    CHECK(StandAt(-393.0, {{kWalked, -393.3}, {kSeen, -395.0}, {kSeen, -280.0, true}}).fits);
    // Savanna: the spot 93 cm under the ground, which is all there is.
    const rmre5::GlassStand savanna = StandAt(-93.4, {{kWalked, 0.0}, {kSeen, 0.0}});
    CHECK(savanna.fits);
    CHECK_THAT(savanna.y, Catch::Matchers::WithinAbs(9.0, 0.01));
    // The Sewers' spot inside a ledge a metre high, Ship Deck's under a stack of pipes: refused, and it says what is over it.
    const rmre5::GlassStand ledge = StandAt(0.0, {{kWalked, 0.2}, {kWalked, 100.5}, {kSeen, 100.0}});
    CHECK_FALSE(ledge.fits);
    REQUIRE(ledge.over);
    CHECK_THAT(*ledge.over, Catch::Matchers::WithinAbs(100.5, 0.01));
    CHECK_FALSE(StandAt(0.0, {{kWalked, 0.0}, {kSeen, 0.0}, {kSeen, 52.0}, {kSeen, 131.5}}).fits);
    // A ceiling or a walkway a person fits under is none of it.
    CHECK(StandAt(0.0, {{kWalked, 0.0}, {kSeen, 0.0}, {kWalked, 190.0}}).fits);
    // The Engine Room's, which hangs 1.7 m over the only floor: refused, with nothing over it.
    const rmre5::GlassStand none = StandAt(474.6, {{kWalked, 300.0}, {kSeen, 300.4}});
    CHECK_FALSE(none.fits);
    CHECK_FALSE(none.over);
    // Worship Area's, on a top one sees but cannot get to, 2 m over where one walks: refused.
    const rmre5::GlassStand top = StandAt(1784.4, {{kWalked, 1584.0}, {kSeen, 1781.4}});
    CHECK_FALSE(top.fits);
    CHECK_FALSE(top.over);
}

TEST_CASE("a hourglass spot refused: others are drawn, the refused one never again", "[hourglass]") {
    const auto content = Maps(json::array({MeleeCard()}));
    for (std::uint64_t seed = 1; seed <= 12; ++seed) {
        INFO(seed);
        test::Harness h(content);
        Begin(h, 300, seed);
        std::vector<Spot> refused;
        for (int k = 0; k < 3; ++k) {
            const std::vector<Spot> spots = h.rc.director()->hourglasses();
            REQUIRE(spots.size() == 2);
            for (const Spot& r : refused) CHECK(std::find(spots.begin(), spots.end(), r) == spots.end());
            refused.push_back(spots[0]);
            h.rc.HourglassesElsewhere({spots[0]});
        }
        // Nothing refused: as they are.
        const std::vector<Spot> now = h.rc.director()->hourglasses();
        h.rc.HourglassesElsewhere({});
        CHECK(h.rc.director()->hourglasses() == now);
        // Every spot refused: none, and it stays at none.
        for (int k = 0; k < 8; ++k) h.rc.HourglassesElsewhere(h.rc.director()->hourglasses());
        CHECK(h.rc.director()->hourglasses().empty());
        // The next arena begun on it starts afresh.
        REQUIRE(h.rc.AbandonRun(1.0).ok());
        REQUIRE(h.rc.EndRun().ok());
        Begin(h, 300, seed);
        CHECK(h.rc.director()->hourglasses().size() == 2);
    }
    // Where the players stand stays kept away from (a map without a start).
    int atTheirFeetFree = 0;
    for (std::uint64_t seed = 1; seed < 20; ++seed) {
        INFO("no start, seed " << seed);
        test::Harness h(content);
        Begin(h, 303, seed);
        h.rc.HourglassArrivals({{100, 0, 0}});
        const std::vector<Spot> first = h.rc.director()->hourglasses();
        REQUIRE(first.size() == 1);
        const std::vector<Spot>& chests = h.rc.director()->chests();
        if (std::find(chests.begin(), chests.end(), Spot{100, 0, 0}) == chests.end()) ++atTheirFeetFree;  // the nearest of all, under them
        h.rc.HourglassesElsewhere(first);
        const std::vector<Spot> second = h.rc.director()->hourglasses();
        REQUIRE(second.size() == 1);
        CHECK(second[0] != first[0]);
        CHECK(second[0][0] >= 900);
    }
    CHECK(atTheirFeetFree > 0);
}

TEST_CASE("a run's arena: two hourglasses on a campaign map, one in a boss's, none on a map with its own, none with Bonus Time off", "[hourglass]") {
    const auto content = Maps(json::array({MeleeCard(), Burst()}));
    const auto count = [](const std::shared_ptr<const Content>& c, int stage) {
        test::Harness h(c);
        Begin(h, stage);
        return h.rc.director()->hourglasses().size();
    };
    CHECK(count(content, 300) == 2);
    CHECK(count(content, 301) == 1);
    CHECK(count(content, 1) == 0);
    ContentSources off = test::FixtureSources();
    off.maps = kMaps;
    json bt = BonusSection();
    bt["enabled"] = false;
    off.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", json::array({MeleeCard()})}, {"bonus_time", bt}}.dump();
    CHECK(count(test::Load(off), 300) == 0);
    // The same seed, the same spots; another arena of the run draws its own.
    test::Harness a(content), b(content), other(content);
    Begin(a, 300, 11);
    Begin(b, 300, 11);
    CHECK(a.rc.director()->hourglasses() == b.rc.director()->hourglasses());
    int differ = 0;
    for (std::uint64_t seed = 12; seed < 24; ++seed) {
        test::Harness h(content);
        Begin(h, 300, seed);
        differ += h.rc.director()->hourglasses() != a.rc.director()->hourglasses();
    }
    CHECK(differ > 0);
}

TEST_CASE("a card never asks for more kills than there are enemies still to come", "[hourglass]") {
    MissionsConfig c;
    MissionContext ctx;
    ctx.style = false;
    ctx.enemies_left = 3;
    const auto def = [](MissionKind kind, int count) {
        MissionDef m;
        m.kind = kind;
        m.count_first = m.count_last = count;
        return m;
    };
    CHECK(missions::Possible(c, def(MissionKind::Kills, 3), ctx));
    CHECK_FALSE(missions::Possible(c, def(MissionKind::Kills, 4), ctx));
    CHECK(missions::Possible(c, def(MissionKind::Grenade, 1), ctx));        // two kills
    CHECK_FALSE(missions::Possible(c, def(MissionKind::Grenade, 2), ctx));  // four
    CHECK_FALSE(missions::Possible(c, def(MissionKind::Double, 2), ctx));
    CHECK(missions::Possible(c, def(MissionKind::Combo, 1), ctx));  // a melee kill and a headshot kill
    ctx.enemies_left = 1;
    CHECK_FALSE(missions::Possible(c, def(MissionKind::Combo, 1), ctx));
    ctx.enemies_left = -1;  // a style stage: no limit
    CHECK(missions::Possible(c, def(MissionKind::Kills, 40), ctx));
    // In a run: two left fit a card of two, one left gets none (and the card under way is left alone).
    test::Harness h(Maps(json::array({MeleeCard(2)})));
    Begin(h, 300);
    Kill(h.rc, h.rc.RemainingEnemies() - 2, 1.0);
    REQUIRE(h.rc.RemainingEnemies() == 2);
    CHECK(h.rc.OnBonusTime(10.0, {}) == 1.0);
    Kill(h.rc, 1, 11.0);
    REQUIRE(h.rc.RemainingEnemies() == 1);
    const int given = h.rc.state().arenas.back().bonus_given;
    CHECK(h.rc.OnBonusTime(12.0, {}) == 0.0);
    CHECK(h.rc.state().arenas.back().bonus_given == given);
    CHECK(Card(h, 12.0).Open(12.0));
}

TEST_CASE("boss cards come only in a boss's arena, and no other card there", "[hourglass]") {
    MissionsConfig c;
    MissionDef boss, plain;
    boss.kind = MissionKind::BossUntouched;
    plain.kind = MissionKind::Kills;
    plain.count_first = plain.count_last = 1;
    MissionContext ctx;
    CHECK_FALSE(missions::Possible(c, boss, ctx));  // a style stage's draw never has one
    CHECK(missions::Possible(c, plain, ctx));
    ctx.style = false;
    ctx.boss = true;
    CHECK(missions::Possible(c, boss, ctx));
    CHECK_FALSE(missions::Possible(c, plain, ctx));
    // Too little left to take 10 percent; too few weapon types.
    boss.kind = MissionKind::BossBurst;
    boss.count_first = boss.count_last = 10;
    ctx.boss_hp = 0.11;
    CHECK(missions::Possible(c, boss, ctx));
    ctx.boss_hp = 0.10;
    CHECK_FALSE(missions::Possible(c, boss, ctx));
    boss.kind = MissionKind::BossMixed;
    boss.count_first = boss.count_last = 3;
    ctx.categories = {"handgun"};
    CHECK_FALSE(missions::Possible(c, boss, ctx));
    ctx.grenades = true;
    CHECK(missions::Possible(c, boss, ctx));  // handgun, melee, grenade
    ctx.melee_reaches = false;
    CHECK_FALSE(missions::Possible(c, boss, ctx));
    ctx.categories = {"handgun", "shotgun"};
    CHECK(missions::Possible(c, boss, ctx));
    // In a run: a boss's arena draws them alone, the seeds round.
    const auto content = Maps(json::array({MeleeCard(1), Burst(), Untouched(), Mixed(2), Taunt()}));
    std::set<std::string> seen;
    for (std::uint64_t seed = 1; seed < 60; ++seed) {
        test::Harness h(content);
        Begin(h, 301, seed);
        REQUIRE(h.rc.OnBonusTime(5.0, BossCtx()) == 1.0);
        seen.insert(Card(h, 5.0).id);
    }
    CHECK(seen == std::set<std::string>{"bm_burst", "bm_untouched", "bm_mixed", "bm_taunt"});
}

TEST_CASE("hourglasses: never at player 2's start; on a map without a start, away from where the players stand", "[hourglass]") {
    const auto content = Maps(json::array({MeleeCard()}));
    const MapDef& pair = *content->FindMapByStage(304);
    for (std::uint64_t seed = 1; seed < 40; ++seed) {
        Director d(pair, 10, 1, 3);
        for (const Spot& s : d.PickHourglasses(2, seed, false, {})) {
            CHECK(s != Spot{5200, 0, 0});  // 2 m from player 2
            CHECK(s != Spot{5100, 0, 0});
        }
    }
    // Aheri's kind of map: nothing is known of the start till the players stand there.
    int atTheirFeetFree = 0;
    for (std::uint64_t seed = 1; seed < 20; ++seed) {
        INFO("seed " << seed);
        test::Harness h(Maps(json::array({Burst()})));
        Begin(h, 303, seed);
        REQUIRE(h.rc.director()->hourglasses().size() == 1);
        h.rc.HourglassArrivals({{50, 0, 0}, {120, 0, 0}});
        const auto here = h.rc.director()->hourglasses();
        REQUIRE(here.size() == 1);
        const std::vector<Spot>& chests = h.rc.director()->chests();
        const auto chestOn = [&](const Spot& s) { return std::find(chests.begin(), chests.end(), s) != chests.end(); };
        if (!chestOn({100, 0, 0})) ++atTheirFeetFree;  // the nearest of all, but under them: never that one
        if (!chestOn({900, 0, 0})) CHECK(here[0] == Spot{900, 0, 0});  // the nearest that is not
        CHECK(Apart(here[0], {50, 0, 0}) >= 400.0);
        CHECK(Apart(here[0], {120, 0, 0}) >= 400.0);
        h.rc.HourglassArrivals({{50, 0, 0}, {120, 0, 0}});  // the same dice
        CHECK(h.rc.director()->hourglasses() == here);
        h.rc.HourglassArrivals({});
        CHECK(h.rc.director()->hourglasses() == here);
    }
    CHECK(atTheirFeetFree > 0);
    // A map with a start keeps what it drew.
    test::Harness known(Maps(json::array({Burst()})));
    Begin(known, 301);
    const auto drawn = known.rc.director()->hourglasses();
    known.rc.HourglassArrivals({{900, 0, 0}});
    CHECK(known.rc.director()->hourglasses() == drawn);
}

TEST_CASE("Pour It On: the blow that puts a boss down between two phases counts all it had left", "[hourglass]") {
    test::Harness h(Maps(json::array({Burst()})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx(0.16)) == 1.0);
    h.rc.BonusTick(1.0, Boss(800));
    h.rc.BonusTick(2.0, Boss(600));  // 4 percent, 12 left
    CHECK(Card(h, 2.0).progress == 4);
    h.rc.BonusTick(2.1, Down());
    CHECK(Card(h, 2.1).done);
    CHECK(h.rc.state().arenas.back().bonus_done == 1);
    h.rc.BonusTick(2.2, Down());  // once
    CHECK(h.rc.state().arenas.back().bonus_done == 1);
    // Less than it asks: counted once, and the refill is no new loss.
    test::Harness few(Maps(json::array({Burst()})));
    Begin(few, 301);
    REQUIRE(few.rc.OnBonusTime(1.0, BossCtx(0.16)) == 1.0);
    few.rc.BonusTick(1.0, Boss(800));
    few.rc.BonusTick(1.5, Boss(300));  // 10: done before
    CHECK(Card(few, 1.5).done);
    test::Harness least(Maps(json::array({Burst()})));
    Begin(least, 301);
    REQUIRE(least.rc.OnBonusTime(1.0, BossCtx(0.16)) == 1.0);
    least.rc.BonusTick(1.0, Boss(300));
    least.rc.BonusTick(1.5, Down());
    least.rc.BonusTick(2.0, Down());
    CHECK(Card(least, 2.0).progress == 6);
    least.rc.BonusTick(6.0, Boss(5000));
    CHECK(Card(least, 6.0).progress == 6);
}

TEST_CASE("a boss card's clock waits while the boss cannot be hurt, the game's pause on top counted once", "[hourglass]") {
    test::Harness h(Maps(json::array({Mixed(2)})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    h.rc.BonusTick(1.0, Boss(5000));
    h.rc.BonusTick(11.0, Boss(4900));
    for (int i = 1; i <= 80; ++i) h.rc.BonusTick(11.0 + 0.05 * i, Down());  // 4 s down
    CHECK(Card(h, 15.0).ends == Catch::Approx(35.0));
    // Paused 10 s while down: ten seconds, not twenty.
    for (int i = 1; i <= 200; ++i) {
        h.rc.PauseClocks(15.0 + 0.05 * i, 0.05);
        h.rc.BonusTick(15.0 + 0.05 * i, Down());
    }
    CHECK(Card(h, 25.0).ends == Catch::Approx(45.0));
    h.rc.BonusTick(44.9, Boss(4900));
    CHECK_FALSE(Card(h, 44.9).failed);
    h.rc.BonusTick(45.1, Boss(4900));
    CHECK(Card(h, 45.1).failed);
    // A champion's pause: the seconds without a hit do not run either, and a waiting card starts after it.
    test::Harness held(Maps(json::array({Untouched()})));
    Begin(held, 301);
    auto paused = Boss(5000);
    paused.held = true;
    CHECK(held.rc.OnBonusTime(1.0, {}) == -1.0);
    held.rc.BonusTick(2.0, paused);
    CHECK_FALSE(held.rc.BonusMission(2.0));
    held.rc.BonusTick(3.0, Boss(5000));
    REQUIRE(held.rc.BonusMission(3.0));
    held.rc.BonusTick(13.0, Boss(5000));
    CHECK(Card(held, 13.0).progress == 10);
    held.rc.BonusTick(17.0, paused);
    CHECK(Card(held, 17.0).progress == 10);
}

TEST_CASE("the boss dead, its fall still playing: an open card is neither paid nor missed, and no new one starts", "[hourglass]") {
    test::Harness h(Maps(json::array({Mixed(2)})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    h.rc.BonusTick(29.0, Boss(100));
    KillTheBoss(h.rc, 30.0);
    h.rc.BonusTick(31.5, {});  // its time is over in the fall
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    CHECK(h.rc.state().stop_next.enemy_mult == Catch::Approx(1.0));
    CHECK_FALSE(h.rc.BonusMission(31.5));  // gone from the screen
    CHECK(h.rc.OnBonusTime(31.6, {}) == 0.0);
    CHECK(h.rc.state().arenas.back().bonus_waiting == -1);
    const auto cleared = h.rc.CompleteArena(32.0);
    REQUIRE(cleared.ok());
    CHECK(cleared->bonus_given == 1);
    CHECK(cleared->bonus_done == 0);
    CHECK(cleared->bonus_missed == 0);
    // Untouchable: neither the seconds nor a hit in the fall.
    test::Harness u(Maps(json::array({Untouched()})));
    Begin(u, 301);
    REQUIRE(u.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    u.rc.BonusTick(19.0, Boss(100));
    KillTheBoss(u.rc, 19.5);
    Hurt(u.rc, 20.0);
    u.rc.BonusTick(21.5, {});
    CHECK(u.rc.state().arenas.back().bonus_missed == 0);
    CHECK(u.rc.state().arenas.back().bonus_done == 0);
}

TEST_CASE("a card picked up before the boss is out starts with it", "[hourglass]") {
    test::Harness h(Maps(json::array({Untouched()})));
    Begin(h, 301);
    CHECK(h.rc.OnBonusTime(2.0, {}) == -1.0);
    CHECK_FALSE(h.rc.BonusMission(2.0));
    CHECK(h.rc.state().arenas.back().bonus_given == 0);
    h.rc.BonusTick(10.0);  // still none
    CHECK_FALSE(h.rc.BonusMission(10.0));
    h.rc.BonusTick(12.0, Boss(5000));
    const MissionState s = Card(h, 12.0);
    CHECK(s.id == "bm_untouched");
    CHECK(s.started == Catch::Approx(12.0));
    CHECK(s.ends == Catch::Approx(32.0));
    CHECK(h.rc.state().arenas.back().bonus_given == 1);
    h.rc.BonusTick(13.0, Boss(5000));  // once
    CHECK(h.rc.state().arenas.back().bonus_given == 1);
}

TEST_CASE("Pour It On: 10 percent of the boss's health in the card's time; a refill takes nothing back", "[hourglass]") {
    test::Harness h(Maps(json::array({Burst()})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    CHECK(Card(h, 1.0).text == "Take 10% of its health");
    h.rc.BonusTick(1.0, Boss(5000));
    h.rc.BonusTick(5.0, Boss(4800));  // 4 percent
    CHECK(Card(h, 5.0).progress == 4);
    h.rc.BonusTick(6.0);  // nothing read
    h.rc.BonusTick(8.0, Boss(5000));  // its health filled up
    CHECK(Card(h, 8.0).progress == 4);
    h.rc.BonusTick(9.0, Boss(4750));  // 5 more
    CHECK(Card(h, 9.0).progress == 9);
    const std::int64_t before = h.rc.Snapshot(9.0).supplies;
    h.rc.BonusTick(10.0, Boss(4700));
    CHECK(Card(h, 10.0).done);
    CHECK(h.rc.Snapshot(10.0).supplies > before);
    CHECK(h.rc.state().arenas.back().bonus_done == 1);
    // Not enough in time: missed, the next arena a little harder.
    test::Harness slow(Maps(json::array({Burst()})));
    Begin(slow, 301);
    REQUIRE(slow.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    slow.rc.BonusTick(1.0, Boss(5000));
    slow.rc.BonusTick(20.9, Boss(4600));
    CHECK(Card(slow, 20.9).progress == 8);
    slow.rc.BonusTick(21.0, Boss(4000));  // too late
    CHECK(Card(slow, 21.0).failed);
    CHECK(slow.rc.state().arenas.back().bonus_missed == 1);
    CHECK(slow.rc.state().stop_next.enemy_mult == Catch::Approx(1.15));
}

TEST_CASE("Pour It On: the blow that ends the boss counts what it had left", "[hourglass]") {
    MissionsConfig c;
    MissionDef m;
    m.id = "bm_burst";
    m.kind = MissionKind::BossBurst;
    MissionState s;
    missions::Start(s, m, 0, 10, "", 0.0, 20.0);
    CHECK_FALSE(missions::OnBossTick(s, m, 0.0, 600.0, 5000.0));
    CHECK_FALSE(missions::OnBossTick(s, m, 1.0, 400.0, 5000.0));  // 4 percent
    MissionKill add;
    add.now = 2.0;
    CHECK_FALSE(missions::OnKill(c, s, m, add));  // one of its men
    add.boss = true;
    CHECK(missions::OnKill(c, s, m, add));  // 4 + 8
    CHECK(s.done);
}

TEST_CASE("Untouchable on a boss: done at the last second, a hit fails it", "[hourglass]") {
    test::Harness h(Maps(json::array({Untouched()})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    h.rc.BonusTick(11.5, Boss(5000));
    CHECK(Card(h, 11.5).progress == 10);
    CHECK_FALSE(Card(h, 11.5).done);
    h.rc.PauseClocks(50.0, 30.0);  // the game's pause: 30 s that are not the card's
    h.rc.BonusTick(50.0, Boss(5000));
    CHECK_FALSE(Card(h, 50.0).done);
    h.rc.BonusTick(51.1, Boss(5000));
    CHECK(Card(h, 51.1).done);  // on the second its time ends: done, not missed
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    REQUIRE(h.rc.OnBonusTime(60.0, BossCtx()) == 1.0);
    Hurt(h.rc, 65.0);
    CHECK(Card(h, 65.0).failed);
    CHECK(h.rc.state().arenas.back().bonus_missed == 1);
    h.rc.BonusTick(81.0, Boss(5000));
    CHECK_FALSE(Card(h, 81.0).done);
    CHECK(h.rc.state().arenas.back().bonus_missed == 1);
}

TEST_CASE("Mixed Arsenal on a boss: three kinds of hits, each once; a hit on another enemy is none", "[hourglass]") {
    bool found = false;
    for (std::uint64_t seed = 1; seed < 40 && !found; ++seed) {
        test::Harness g(Maps(json::array({Mixed(3)})));
        Begin(g, 301, seed);
        MissionContext ctx = BossCtx();
        ctx.grenades = true;
        if (g.rc.OnBonusTime(1.0, ctx) != 1.0) continue;  // the fixture's character carries a gun: melee and a grenade besides
        found = true;
        const std::string gun = g.rc.state().weapons.front().base_id;
        HitContext other = OnTheBoss(2.0, gun.c_str(), false);
        other.target_is_boss = false;
        (void)g.rc.ComputeOutgoingMultiplier(other);
        CHECK(Card(g, 2.0).progress == 0);
        (void)g.rc.ComputeOutgoingMultiplier(OnTheBoss(3.0, gun.c_str(), false));
        (void)g.rc.ComputeOutgoingMultiplier(OnTheBoss(3.5, gun.c_str(), false));
        CHECK(Card(g, 3.5).progress == 1);
        (void)g.rc.ComputeOutgoingMultiplier(OnTheBoss(4.0, gun.c_str(), true));  // a kick, the gun still in hand
        CHECK(Card(g, 4.0).progress == 2);
        g.rc.NoteBonusBossHit("grenade", 5.0);
        CHECK(Card(g, 5.0).done);
    }
    CHECK(found);
    // A boss no knife reaches: the same guns and a grenade are one kind short, so the card isn't drawn.
    test::Harness pit(Maps(json::array({Mixed(3)})));
    Begin(pit, 302);
    MissionContext ctx = BossCtx();
    ctx.grenades = true;
    std::set<WeaponCategory> kinds;
    for (const WeaponInstance& w : pit.rc.state().weapons) kinds.insert(pit.rc.content().FindWeapon(w.base_id)->category);
    CHECK(pit.rc.OnBonusTime(1.0, ctx) == (kinds.size() >= 2 ? 1.0 : 0.0));
}

TEST_CASE("Show Off: a taunt near the boss, then five seconds without a hit; a hit and it takes another taunt", "[hourglass]") {
    test::Harness h(Maps(json::array({Taunt()})));
    Begin(h, 301);
    REQUIRE(h.rc.OnBonusTime(1.0, BossCtx()) == 1.0);
    h.rc.NoteTaunt(2.0, 14.0);  // too far
    h.rc.BonusTick(8.0, Boss(5000));
    CHECK(Card(h, 8.0).progress == 0);
    h.rc.NoteTaunt(9.0, 9.5);
    h.rc.BonusTick(12.0, Boss(5000));
    CHECK(Card(h, 12.0).progress == 3);
    Hurt(h.rc, 12.5);
    CHECK_FALSE(Card(h, 12.5).failed);
    h.rc.BonusTick(20.0, Boss(5000));
    CHECK(Card(h, 20.0).progress == 0);
    // Taunted with two seconds left: its five seconds still fit.
    h.rc.NoteTaunt(29.0, 3.0);
    h.rc.BonusTick(31.5, Boss(5000));
    CHECK(Card(h, 31.5).Open(31.5));
    h.rc.BonusTick(34.0, Boss(5000));
    CHECK(Card(h, 34.0).done);
    CHECK(h.rc.state().arenas.back().bonus_missed == 0);
    // Online or before the boss: no distance, no taunt.
    MissionsConfig c;
    MissionDef m;
    m.kind = MissionKind::BossTaunt;
    MissionState s;
    missions::Start(s, m, 0, 5, "", 0.0, 30.0);
    CHECK_FALSE(missions::OnTaunt(c, s, m, 1.0));
    CHECK(s.step == 0);
}

TEST_CASE("the stage's end keeps the cards done and missed and what they paid, a save too", "[hourglass]") {
    test::Harness h(Maps(json::array({MeleeCard(1)})));
    Begin(h, 300);
    REQUIRE(h.rc.OnBonusTime(1.0, {}) == 1.0);
    Kill(h.rc, 1, 2.0);
    REQUIRE(Card(h, 2.0).done);
    REQUIRE(h.rc.OnBonusTime(3.0, {}) == 1.0);
    h.rc.BonusTick(43.0);
    REQUIRE(Card(h, 43.0).failed);
    Kill(h.rc, h.rc.RemainingEnemies(), 44.0);
    const auto r = h.rc.CompleteArena(60.0);
    REQUIRE(r.ok());
    const std::int64_t paid = 2 * h.rc.content().economy().chests.supplies_base;
    RunState back;
    REQUIRE(ParseRunResume(SerializeRunResume(h.rc.state()), back).ok());
    const ArenaResult& kept = back.results.back();
    for (const ArenaResult* a : {&r.value(), &kept}) {
        CHECK(a->bonus_given == 2);
        CHECK(a->bonus_done == 1);
        CHECK(a->bonus_missed == 1);
        CHECK(a->bonus_naira == paid);
        CHECK(a->bonus_points == r.value().bonus_points);
    }
}

TEST_CASE("Hourglass Hunter: cards done on ten different maps, the same map once", "[hourglass][achievements]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    std::vector<achievements::CharacterName> names;
    for (const CharacterDef& c : shipped.content->characters()) {
        if (c.enabled && !c.tester_only) names.push_back({c.id, c.name, c.short_name});
    }
    std::string error;
    auto cat = achievements::LoadCatalogue(test::ReadText(test::ConfigDir() / "achievements.json"), names, &error);
    INFO(error);
    REQUIRE(cat);
    const auto it = std::find_if(cat->list.begin(), cat->list.end(), [](const auto& d) { return d.id == "feat-hourglass"; });
    REQUIRE(it != cat->list.end());
    CHECK(it->target == 10);
    Profile p;
    p.achievements.counters["bonus_maps"] = 9;
    CHECK(achievements::ProgressOf(*cat, *it, p, {}).count == 9);
    CHECK(achievements::ProgressOf(*cat, *it, p, {}).next_goal == 10);
    CHECK(achievements::Award(*cat, p, {}, {}, "").empty());
    CHECK(achievements::NearText({"feat-hourglass", "Hourglass Hunter", "bonus_maps", 1}) == "1 MAP TO GO");
    p.achievements.counters["bonus_maps"] = 10;
    const auto earned = achievements::Award(*cat, p, {}, {}, "");
    REQUIRE(earned.size() == 1);
    CHECK(earned[0].id == "feat-hourglass");
    // A feat that counts to nothing, or counts something unknown, is refused.
    const auto load = [&](const json& feat) {
        json doc = json::parse(test::ReadText(test::ConfigDir() / "achievements.json"));
        doc["achievements"].push_back(feat);
        std::string why;
        return achievements::LoadCatalogue(doc.dump(), names, &why).has_value();
    };
    json feat{{"id", "feat-x"}, {"tab", "feats"}, {"name", "X"}, {"icon", "clock"}, {"metal", "silver"}, {"count", "bonus_maps"}, {"target", 3}, {"text", "X."}};
    CHECK(load(feat));
    feat["target"] = 0;
    CHECK_FALSE(load(feat));
    feat["target"] = 3;
    feat["count"] = "hugs";
    CHECK_FALSE(load(feat));

    // In a run: two cards on one map count one map, another map one more.
    const auto content = Maps(json::array({MeleeCard(1)}));
    test::Harness h(content);
    h.rc.SetAchievements(std::make_shared<const achievements::Catalogue>(*cat));
    h.rc.SetReceiptContext(ReceiptContext{"test", false});
    Begin(h, 300);
    for (const double t : {1.0, 3.0}) {
        REQUIRE(h.rc.OnBonusTime(t, {}) == 1.0);
        Kill(h.rc, 1, t + 1.0);
        REQUIRE(Card(h, t + 1.0).done);
        CHECK(h.rc.profile().achievements.counters.at("bonus_maps") == 1);
    }
    h.rc.SetMapStage(1);  // the next card elsewhere
    REQUIRE(h.rc.OnBonusTime(6.0, {}) == 1.0);
    Kill(h.rc, 1, 7.0);
    CHECK(h.rc.profile().achievements.counters.at("bonus_maps") == 2);
}

TEST_CASE("the shipped cards' times and the boss's four", "[hourglass]") {
    const ContentLoadResult shipped = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(shipped.ok());
    const MissionsConfig& c = shipped.content->missions();
    CHECK(c.Find("m_headshots")->seconds == Catch::Approx(40.0));
    CHECK(c.Find("m_chain")->seconds == Catch::Approx(45.0));
    CHECK(c.Find("m_closeup")->seconds == Catch::Approx(50.0));
    CHECK(c.Find("m_grenade")->seconds == Catch::Approx(60.0));
    CHECK(c.Find("m_combo")->seconds == Catch::Approx(60.0));
    CHECK(c.length == Catch::Approx(30.0));  // a style stage's own stay
    const auto is = [&](const char* id, MissionKind kind, int count, double seconds) {
        const MissionDef* m = c.Find(id);
        REQUIRE(m != nullptr);
        CHECK(m->kind == kind);
        CHECK(m->count_first == count);
        CHECK(m->count_last == count);
        CHECK(m->seconds == Catch::Approx(seconds));
    };
    is("bm_burst", MissionKind::BossBurst, 10, 20);
    is("bm_untouched", MissionKind::BossUntouched, 20, 20);
    is("bm_mixed", MissionKind::BossMixed, 3, 30);
    is("bm_taunt", MissionKind::BossTaunt, 5, 30);
    CHECK(c.bonus_time.boss_taunt_meters == Catch::Approx(10.0));
    CHECK(c.bonus_time.sign_meters == Catch::Approx(15.0));
    // The Hourglass pointer answers (2026-12-18): hidden within 8 m of an enemy or 4 s after a hit, its arrow till seen.
    CHECK(c.bonus_time.sign_fight_meters == Catch::Approx(8.0));
    CHECK(c.bonus_time.sign_hit_seconds == Catch::Approx(4.0));
    CHECK(c.bonus_time.sign_near_seconds == Catch::Approx(1.0));
    CHECK(c.bonus_time.sign_seen_seconds == Catch::Approx(0.5));
    CHECK(c.bonus_time.sign_fade_in == Catch::Approx(0.5));
    CHECK(c.bonus_time.sign_fade_out == Catch::Approx(0.25));
    // Each boss named out of a knife's reach is a boss of the maps.
    std::set<std::string> bosses;
    for (const MapDef& m : shipped.content->maps()) {
        if (m.boss) bosses.insert(m.boss->unit_class);
    }
    bosses.insert(shipped.content->economy().project_bingo.giant.unit_class);  // another mod's, on a map of his own
    for (const std::string& b : c.bonus_time.no_melee_bosses) CHECK(bosses.count(b) == 1);
    // A card whose time can't hold its seconds is refused.
    json bad = Untouched();
    bad["seconds"] = 10;
    ContentSources src = test::FixtureSources();
    src.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", json::array({bad})}, {"bonus_time", BonusSection()}}.dump();
    CHECK_FALSE(Content::LoadFromStrings(src).ok());
    // The signs' numbers: read as given, refused out of range.
    const auto withSign = [&](const char* key, double value) {
        json section = BonusSection();
        section[key] = value;
        ContentSources s = test::FixtureSources();
        s.missions = json{{"schema_version", 1}, {"enabled", true}, {"missions", json::array({MeleeCard(), Untouched()})}, {"bonus_time", section}}.dump();
        return Content::LoadFromStrings(s);
    };
    const ContentLoadResult fight = withSign("sign_fight_meters", 6.0);
    REQUIRE(fight.ok());
    CHECK(fight.content->missions().bonus_time.sign_fight_meters == Catch::Approx(6.0));
    CHECK(fight.content->missions().bonus_time.sign_hit_seconds == Catch::Approx(4.0));  // not given: the default
    CHECK_FALSE(withSign("sign_fight_meters", -1.0).ok());
    CHECK_FALSE(withSign("sign_hit_seconds", 61.0).ok());
    CHECK_FALSE(withSign("sign_near_seconds", -0.5).ok());
    CHECK_FALSE(withSign("sign_seen_seconds", 11.0).ok());
    CHECK_FALSE(withSign("sign_fade_in", 6.0).ok());
    CHECK_FALSE(withSign("sign_fade_out", -0.1).ok());
}
