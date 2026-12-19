// The boss Jill's entrance (adapters/re5/src/boss_entrance.h; Discord #bug-reports "jill static in boss fight", raidmoderev2,
// 0.3.9b, 2026-12-17 23:16): spawned facing the player on the Monarch Room's corridor point (1195, 1, -190), her back flip
// (em84act 0x28: 5.5 m back, 6.5 m down) took her past the floor's edge to (1641, -649, -473), and her entrance waited for a
// landing for three minutes.
#include <catch_amalgamated.hpp>

#include <cmath>
#include <set>

#include "../adapters/re5/src/boss_entrance.h"

using namespace rmre5::bossentrance;

TEST_CASE("the bosses with an entrance that carries them back", "[director]") {
    const Entrance* jill = EntranceOf("uEm84");
    REQUIRE(jill != nullptr);
    CHECK(jill->reach >= 370.0f);  // she lands about 3.7 m back
    const Entrance* clone = EntranceOf("uEm83");
    REQUIRE(clone != nullptr);
    CHECK(clone->reach >= 550.0f);  // the clone slides 5.65 m
    CHECK(EntranceOf("uEm40") == nullptr);
    CHECK(EntranceOf("uEm10") == nullptr);
}

TEST_CASE("the ways tried: the one it was to face first, then further each side, all twelve", "[director]") {
    const float towards = 0.4f;
    CHECK(Turned(towards, 0) == Catch::Approx(towards));
    CHECK(DegreesApart(Turned(towards, 1), towards) == Catch::Approx(30.0f).margin(0.01));
    CHECK(DegreesApart(Turned(towards, 2), towards) == Catch::Approx(30.0f).margin(0.01));
    CHECK(DegreesApart(Turned(towards, 1), Turned(towards, 2)) == Catch::Approx(60.0f).margin(0.01));
    CHECK(DegreesApart(Turned(towards, kTurns - 1), towards) == Catch::Approx(180.0f).margin(0.01));
    std::set<long> seen;
    for (int n = 0; n < kTurns; ++n) {
        const float f = Turned(towards, n);
        CHECK(f > -kPi - 1e-4f);
        CHECK(f <= kPi + 1e-4f);
        if (n > 0) CHECK(DegreesApart(f, towards) >= DegreesApart(Turned(towards, n - 1), towards) - 0.01f);
        seen.insert(std::lround(std::atan2(std::sin(f), std::cos(f)) * 1000.0f));
    }
    CHECK(seen.size() == static_cast<std::size_t>(kTurns));
}

TEST_CASE("the tester's corridor point: she turns to face a way with floor behind her", "[director]") {
    const Entrance& jill = *EntranceOf("uEm84");
    // The corridor's floor ends 0.6 m south of her (z -250); her flip went along (472, -283) from (1195, -190).
    const float x = 1195.0f, z = -190.0f;
    const auto floorBehind = [](float, float pz) { return pz > -250.0f; };
    const float bx = 472.0f, bz = -283.0f;  // the way her flip went: she faced the other way
    const float towards = std::atan2(-bx, -bz);
    int tried = 0;
    const auto picked = PickFacing(jill, x, z, towards, floorBehind, &tried);
    REQUIRE(picked.has_value());
    // The way she faced is refused, 30 degrees one side too (its path still crosses z -250 by 4 m); 30 the other side is
    // the first with floor all along.
    CHECK(tried == 3);
    CHECK(DegreesApart(*picked, towards) == Catch::Approx(30.0f).margin(0.01));
    for (float d = 0.0f; d <= jill.reach; d += 25.0f) {
        INFO(d);
        CHECK(floorBehind(x - std::sin(*picked) * d, z - std::cos(*picked) * d));
    }
    // The way she faced that night, with no floor 4 m behind her: refused.
    bool towardsFloor = true;
    for (float d = jill.step; d <= jill.reach; d += jill.step) towardsFloor = towardsFloor && floorBehind(x - std::sin(towards) * d, z - std::cos(towards) * d);
    CHECK_FALSE(towardsFloor);
}

TEST_CASE("floor all round: she faces the player as before; none anywhere: nothing picked", "[director]") {
    const Entrance& jill = *EntranceOf("uEm84");
    int tried = 0;
    const auto open = PickFacing(jill, 0.0f, 0.0f, 1.2f, [](float, float) { return true; }, &tried);
    REQUIRE(open.has_value());
    CHECK(*open == Catch::Approx(1.2f));
    CHECK(tried == 1);
    const auto none = PickFacing(jill, 0.0f, 0.0f, 1.2f, [](float, float) { return false; }, &tried);
    CHECK_FALSE(none.has_value());
    CHECK(tried == kTurns);
}

TEST_CASE("a floor ending just past where she lands is enough for her, not for the clone", "[director]") {
    // Facing +z (0): her entrance goes along -z. The floor ends 4.2 m behind her.
    const auto floorBehind = [](float, float z) { return z > -420.0f; };
    int tried = 0;
    const auto jill = PickFacing(*EntranceOf("uEm84"), 0.0f, 0.0f, 0.0f, floorBehind, &tried);
    REQUIRE(jill.has_value());
    CHECK(*jill == Catch::Approx(0.0f));
    const auto clone = PickFacing(*EntranceOf("uEm83"), 0.0f, 0.0f, 0.0f, floorBehind, &tried);
    REQUIRE(clone.has_value());
    CHECK(DegreesApart(*clone, 0.0f) >= 30.0f);
}

TEST_CASE("her entrance: left alone for its length, ended past it, put back first when she fell", "[director]") {
    // The tester's entrances that ended by themselves: 4.23, 4.25, 4.26 s.
    for (const double s : {4.23, 4.25, 4.26, 6.0}) {
        INFO(s);
        CHECK(Next(s, true, 1.0f, 1.3f, 0, 99.0) == Step::Wait);
    }
    // Moved back onto the floor (-31, 133, -1096) by the stuck rescue and standing there: ended.
    CHECK(Next(kOverdue + 0.1, true, 133.3f, 133.3f, 0, 99.0) == Step::End);
    // Down at -649 under her spawn (1.3): put back first.
    CHECK(Next(kOverdue + 0.1, true, -649.0f, 1.3f, 0, 99.0) == Step::PutBackAndEnd);
    // Nothing known of where she was placed: her Wait alone.
    CHECK(Next(kOverdue + 0.1, false, -649.0f, 0.0f, 0, 99.0) == Step::End);
    // A step down (a stair) is no fall.
    CHECK(Next(kOverdue + 0.1, true, -100.0f, 1.3f, 0, 99.0) == Step::End);
}

// The second read: a Wesker's transformation holds every enemy 4 s (HoldStill: motion speed 0), a big Uroboros hit 0.7 s; her
// entrance stands still then and must not run out its 7 s.
TEST_CASE("her entrance counts only while her motion plays and the world runs", "[director]") {
    CHECK(LiveSeconds(0.016, false, 1.0f) == Catch::Approx(0.016));
    CHECK(LiveSeconds(0.016, false, 1.35f) == Catch::Approx(0.016));  // Nightmare's Swift: still real time
    CHECK(LiveSeconds(0.016, false, 0.0f) == 0.0);                    // held still
    CHECK(LiveSeconds(0.016, true, 1.0f) == 0.0);                     // paused
    CHECK(LiveSeconds(3.0, false, 1.0f) == Catch::Approx(0.5));       // a hitch
    CHECK(LiveSeconds(-1.0, false, 1.0f) == 0.0);
    // A normal 4.25 s entrance with a 4 s transformation scene in the middle: 8.25 s on the clock, 4.25 s played.
    double live = 0.0;
    for (int tick = 0; tick < 495; ++tick) {  // 8.25 s at 60 ticks a second
        const bool held = tick >= 120 && tick < 360;
        live += LiveSeconds(1.0 / 60.0, false, held ? 0.0f : 1.0f);
    }
    CHECK(live == Catch::Approx(4.25).margin(0.02));
    CHECK(Next(live, true, 120.0f, 1.3f, 0, 99.0) == Step::Wait);
}

TEST_CASE("her Wait refused: asked again a second later, five times at most", "[director]") {
    CHECK(Next(10.0, true, 1.0f, 1.0f, 1, 0.5) == Step::Wait);
    CHECK(Next(10.0, true, 1.0f, 1.0f, 1, kRetry + 0.01) == Step::End);
    CHECK(Next(30.0, true, 1.0f, 1.0f, kTries - 1, 5.0) == Step::End);
    CHECK(Next(30.0, true, 1.0f, 1.0f, kTries, 5.0) == Step::Wait);
}

TEST_CASE("only her entrance is watched", "[director]") {
    CHECK(InEntrance("cEm84ActAppear"));
    CHECK_FALSE(InEntrance("cEm84ActWait"));
    CHECK_FALSE(InEntrance("cEm83ActAppear"));  // the clone's ends with its motion
    CHECK_FALSE(InEntrance("cEm84ActJumpDown"));
}

// ---- Walls and stairs (Discord #bug-reports "Jill Boss Has No-Clip, ban her! She's Cheating!", MrPatriot, 2026-12-19) --------
// Their 0.3.9f log (2026-12-18 17:55:17): Nightmare Jill spawned on the Monarch Room's left staircase (-492, 147, -881), the
// player 10 m off on the hall's floor; her flip went back up the steps rising behind her and she came out 4.4 s later at
// (-719, 1, -1246), on the hall's floor under them.
namespace {
// The staircase as the arena's points give it: from the hall (-357, 38, -725) up past her spawn (-492, 147, -881) to the
// landing (-604, 251, -1055), 2 m wide; the hall's floor (0) all round, no other wall.
struct Stairs {
    float ax = -357.0f, az = -725.0f, ay = 38.0f;  // its foot
    float ux = -0.6f, uz = -0.8f;                  // up its flight
    float rise = 0.52f;                            // height for each unit along it
    float half = 100.0f;                           // half its width
    float length = 900.0f;
    [[nodiscard]] float StepsAt(float x, float z, bool& on) const {
        const float dx = x - ax, dz = z - az;
        const float along = dx * ux + dz * uz;
        const float across = std::fabs(dx * -uz + dz * ux);
        on = along >= 0.0f && along <= length && across <= half;
        return on ? ay + along * rise : 0.0f;
    }
    // A cast down from `fromY`: the steps when they are under its start, else the hall's floor under them.
    [[nodiscard]] float CastDown(float x, float z, float fromY) const {
        bool on = false;
        const float steps = StepsAt(x, z, on);
        return on && steps <= fromY ? steps : 0.0f;
    }
    // A level cast from `from` to `to` (WallSegment's): hits where the steps stand above it.
    [[nodiscard]] bool LevelHit(const float from[3], const float to[3]) const {
        for (int k = 1; k <= 60; ++k) {
            const float f = static_cast<float>(k) / 60.0f;
            bool on = false;
            if (StepsAt(from[0] + (to[0] - from[0]) * f, from[2] + (to[2] - from[2]) * f, on) > from[1]) return true;
        }
        return false;
    }
    // mod.cpp CheckEntrance with this model in place of the game's casts.
    [[nodiscard]] Tried Check(const Entrance& e, const float at[3], float towards, int* walled = nullptr) const {
        const auto floorBehind = [&](float x, float z) { return FloorFits(CastDown(x, z, at[1] + 150.0f), at[1]); };
        const auto blocked = [&](float bx, float bz) {
            for (const float h : kWallHeights) {
                float from[3], to[3];
                WallSegment(e, at, bx, bz, h, from, to);
                if (LevelHit(from, to)) {
                    if (walled) ++*walled;
                    return true;
                }
            }
            return false;
        };
        return Tried{true, PickFacing(e, at[0], at[2], towards, floorBehind, blocked)};
    }
};
constexpr float kFeet = 147.0f;
constexpr float kSpawn[3] = {-492.0f, kFeet, -881.0f};
// The Monarch Room's points nearest her spawn (configs/maps.json campaign_s309), her own first.
const std::vector<std::array<double, 3>> kPoints = {
    {-492.1, 146.8, -881.3}, {-604.0, 250.8, -1054.6}, {-356.9, 37.7, -725.3}, {-674.6, 0.0, -717.9}, {-737.1, 0.0, -888.6},
    {-511.2, 0.0, -576.8},   {-177.6, 1.4, -918.0},    {-140.3, 1.4, -710.8},  {-850.5, 268.0, -684.9}, {-853.4, 0.0, -673.8},
    {-22.5, 1.4, -883.1},    {-31.3, 133.3, -1096.2},  {-629.5, 375.9, -1320.4}, {-1097.2, 400.0, -1000.8}};
// The player: 10.1 m from her, on the hall's floor, the way she faced (her flip went along (-227, -369)).
const std::array<double, 3> kPlayer = {-492.0 + 0.524 * 1010.0, 0.0, -881.0 + 0.852 * 1010.0};
// The Monarch Room's rules for a boss's point (maps.json campaign_s309: min_player_distance 1000, a boss map: the player's level).
PointRules MonarchRules() {
    PointRules rules;
    rules.playerGap = 1000.0;
    rules.sameLevel = true;
    return rules;
}
const auto kAnyPoint = [](const std::array<double, 3>&) { return true; };
}  // namespace

TEST_CASE("the report's staircase: up the steps, down them or off their side, no way is clear", "[director]") {
    const Stairs stairs;
    bool on = false;
    CHECK(stairs.StepsAt(kSpawn[0], kSpawn[2], on) == Catch::Approx(kFeet).margin(5.0f));
    CHECK(on);
    CHECK(stairs.StepsAt(-604.0f, -1055.0f, on) == Catch::Approx(251.0f).margin(5.0f));
    const float towards = std::atan2(227.0f, 369.0f);  // she faced the player; her flip went along (-227, -369)
    const Entrance& jill = *EntranceOf("uEm84");

    // 0.3.9g's rule (a floor within 1.5 m of her feet, nothing else): the steps a metre up and, under the start of its cast,
    // the hall's floor 1.5 m down both counted as floor, and the way she faced passed.
    const auto oldFloor = [&](float x, float z) { return std::fabs(stairs.CastDown(x, z, kFeet + 150.0f) - kFeet) <= 150.0f; };
    int tried = 0;
    const auto old = PickFacing(jill, kSpawn[0], kSpawn[2], towards, oldFloor, &tried);
    REQUIRE(old.has_value());
    CHECK(tried == 1);

    // Now: the steps stand at her knees 1.2 m along the way she faced; every other way is up the steps too, or more than a
    // metre down (the hall beside the flight is 1.5 m under her).
    int walled = 0;
    const Tried now = stairs.Check(jill, kSpawn, towards, &walled);
    CHECK_FALSE(now.facing.has_value());
    CHECK(walled >= 1);
    float from[3], to[3];
    WallSegment(jill, kSpawn, -std::sin(towards), -std::cos(towards), kWallHeights[0], from, to);
    CHECK(stairs.LevelHit(from, to));
    CHECK_FALSE(FloorFits(0.0f, kFeet));
}

TEST_CASE("the report's staircase: she spawns at the nearest point with room and flips onto open floor there", "[director]") {
    const Stairs stairs;
    const Entrance& jill = *EntranceOf("uEm84");
    const std::vector<std::array<double, 3>> players = {kPlayer};
    int checked = 0;
    const auto placed = PlaceElsewhere(kPoints, kSpawn, 0.4f, players, MonarchRules(), kAnyPoint,
                                       [&](const float at[3], float towards) { return stairs.Check(jill, at, towards); }, &checked);
    REQUIRE(placed.has_value());
    const auto& p = kPoints[placed->index];
    INFO(p[0] << " " << p[1] << " " << p[2]);
    CHECK(placed->index != 0);  // never her own point
    CHECK(checked >= 1);
    CHECK(std::hypot(p[0] - kSpawn[0], p[2] - kSpawn[2]) <= kPointSearch);
    // As the director's own boss points: on the player's level, 10 m from them at least (the landing above her, 2.5 m up, and
    // the stair's foot, 8 m from the player, are not taken).
    CHECK(std::fabs(p[1] - kPlayer[1]) <= kSameLevel);
    CHECK(Distance(p, kPlayer[0], kPlayer[1], kPlayer[2]) >= 1000.0);
    // Her path from there: nothing at her knees or chest, a floor that fits all along.
    const float at[3] = {static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2])};
    const float bx = -std::sin(placed->facing), bz = -std::cos(placed->facing);
    float from[3], to[3];
    for (const float h : kWallHeights) {
        WallSegment(jill, at, bx, bz, h, from, to);
        CHECK_FALSE(stairs.LevelHit(from, to));
    }
    for (float d = 25.0f; d <= jill.reach; d += 25.0f) {
        INFO(d);
        CHECK(FloorFits(stairs.CastDown(at[0] + bx * d, at[2] + bz * d, at[1] + 150.0f), at[1]));
    }
    // It faced its nearest player, turned only as far as it had to.
    CHECK(placed->towards == Catch::Approx(std::atan2(kPlayer[0] - p[0], kPlayer[2] - p[2])));
}

TEST_CASE("the points tried in her point's place: near it, not on a player, nearest first, eight at most", "[director]") {
    const float at[3] = {0.0f, 0.0f, 0.0f};
    std::vector<std::array<double, 3>> points = {{0.0, 0.0, 0.0},    {300.0, 0.0, 0.0},  {100.0, 0.0, 0.0},  {1300.0, 0.0, 0.0},
                                                 {0.0, 0.0, -900.0}, {0.0, 0.0, 500.0}};
    const std::vector<std::array<double, 3>> players = {{0.0, 0.0, 800.0}};
    const auto nearby = EntrancePoints(points, at, players, PointRules{}, kAnyPoint);
    // Its own point, the one 13 m off and the one 3 m from the player are left out; the rest nearest first.
    REQUIRE(nearby.size() == 3);
    CHECK(nearby[0] == 2);
    CHECK(nearby[1] == 1);
    CHECK(nearby[2] == 4);
    for (int k = 0; k < 20; ++k) points.push_back({200.0 + k * 10.0, 0.0, -200.0});
    CHECK(EntrancePoints(points, at, players, PointRules{}, kAnyPoint).size() == kPointTries);
    // No collision query at a point: nothing chosen.
    CHECK_FALSE(PlaceElsewhere(points, at, 0.0f, players, PointRules{}, kAnyPoint, [](const float*, float) { return Tried{false, 1.0f}; })
                    .has_value());
    // None with room: nothing, every candidate tried.
    int checked = 0;
    CHECK_FALSE(PlaceElsewhere(points, at, 0.0f, players, PointRules{}, kAnyPoint, [](const float*, float) { return Tried{true, std::nullopt}; },
                               &checked)
                    .has_value());
    CHECK(checked == static_cast<int>(kPointTries));
}

TEST_CASE("the points tried in her point's place keep the director's rules for a boss's point", "[director]") {
    const float at[3] = {0.0f, 0.0f, 0.0f};
    const std::vector<std::array<double, 3>> players = {{0.0, 0.0, 1100.0}};
    // 2 m off on the player's level, 7 m from the player; 3 m off, 2.7 m up (the second read's balcony); 4 m off, 1.4 m up;
    // 5 m off, 11.5 m from the player.
    const std::vector<std::array<double, 3>> points = {{0.0, 0.0, 400.0}, {300.0, 270.0, 0.0}, {400.0, 140.0, 0.0}, {-500.0, 0.0, 0.0}};
    // The first rules: 6 m from the player, any height.
    CHECK(EntrancePoints(points, at, players, PointRules{}, kAnyPoint) == std::vector<std::size_t>{0, 1, 2, 3});
    PointRules monarch;
    monarch.playerGap = 1000.0;
    monarch.sameLevel = true;
    CHECK(EntrancePoints(points, at, players, monarch, kAnyPoint) == std::vector<std::size_t>{2, 3});
    // The caller's own (a clear line to the player): asked nearest first, only until eight are found.
    std::vector<std::size_t> asked;
    const auto refuseFirst = [&](const std::array<double, 3>& p) {
        asked.push_back(static_cast<std::size_t>(&p - points.data()));
        return asked.size() > 1;
    };
    CHECK(EntrancePoints(points, at, players, monarch, refuseFirst) == std::vector<std::size_t>{3});
    CHECK(asked == std::vector<std::size_t>{2, 3});
    std::vector<std::array<double, 3>> many(20, std::array<double, 3>{200.0, 0.0, -200.0});
    int calls = 0;
    CHECK(EntrancePoints(many, at, players, monarch, [&](const std::array<double, 3>&) { return ++calls > 0; }).size() == kPointTries);
    CHECK(calls == static_cast<int>(kPointTries));
}

TEST_CASE("two bosses that come together are put 3 m apart at least: Jill's spot is no point for her clone", "[director]") {
    // One director tick picked both points before either was put anywhere: Jill, moved off the stairs, stands at -737 0 -889.
    PointRules rules = MonarchRules();
    rules.taken.push_back({-737.1, 0.0, -888.6});
    CHECK(Taken(rules, -737.1, 0.0, -888.6));
    CHECK(Taken(rules, -737.1 + kApart - 1.0, 0.0, -888.6));
    CHECK_FALSE(Taken(rules, -737.1 + kApart + 1.0, 0.0, -888.6));
    CHECK_FALSE(Taken(PointRules{}, -737.1, 0.0, -888.6));
    // The clone's point on the stairs has no room either; the hall's floor has room everywhere (a way clear at each point).
    const std::vector<std::array<double, 3>> players = {kPlayer};
    const auto roomy = [](const float*, float towards) { return Tried{true, towards}; };
    const auto alone = PlaceElsewhere(kPoints, kSpawn, 0.4f, players, MonarchRules(), kAnyPoint, roomy);
    const auto apart = PlaceElsewhere(kPoints, kSpawn, 0.4f, players, rules, kAnyPoint, roomy);
    REQUIRE(alone.has_value());
    REQUIRE(apart.has_value());
    CHECK(kPoints[alone->index] == std::array<double, 3>{-737.1, 0.0, -888.6});  // without the rule: on top of her
    // With it: not hers, nor the next nearest 2.4 m from her (-853 0 -674); the one after.
    CHECK(kPoints[apart->index] == std::array<double, 3>{-31.3, 133.3, -1096.2});
    const auto& p = kPoints[apart->index];
    CHECK(Distance(p, -737.1, 0.0, -888.6) >= kApart);
}

TEST_CASE("the level casts go from her body back along her path, past her landing", "[director]") {
    const Entrance& jill = *EntranceOf("uEm84");
    CHECK(WallReach(jill) == Catch::Approx(jill.reach + kBodyHalf));
    const float pos[3] = {100.0f, 20.0f, -50.0f};
    // Facing +z (0): her path goes along -z.
    const float f = 0.0f;
    float from[3], to[3];
    WallSegment(jill, pos, -std::sin(f), -std::cos(f), 60.0f, from, to);
    CHECK(from[0] == Catch::Approx(100.0f));
    CHECK(from[1] == Catch::Approx(80.0f));
    CHECK(from[2] == Catch::Approx(-50.0f));
    CHECK(to[0] == Catch::Approx(100.0f).margin(0.01));
    CHECK(to[1] == Catch::Approx(80.0f));
    CHECK(to[2] == Catch::Approx(-50.0f - WallReach(jill)));
}

TEST_CASE("a floor that fits: a step up at most, a metre down at most", "[director]") {
    CHECK(FloorFits(100.0f, 100.0f));
    CHECK(FloorFits(100.0f + kRise, 100.0f));
    CHECK_FALSE(FloorFits(100.0f + kRise + 1.0f, 100.0f));
    CHECK(FloorFits(100.0f - kDrop, 100.0f));
    CHECK_FALSE(FloorFits(100.0f - kDrop - 1.0f, 100.0f));
}

TEST_CASE("a wall 3 m behind her on an open floor: she turns 60 degrees; walls all round: no way", "[director]") {
    const Entrance& jill = *EntranceOf("uEm84");
    // Facing +z (0): her path goes along -z; the wall is at z -300, her path WallReach long.
    const auto blocked = [&](float, float bz) { return bz * WallReach(jill) < -300.0f; };
    int tried = 0;
    const auto picked = PickFacing(jill, 0.0f, 0.0f, 0.0f, [](float, float) { return true; }, blocked, &tried);
    REQUIRE(picked.has_value());
    CHECK(tried == 4);  // 0, +30, -30 reach the wall; +60 is the first clear
    CHECK(DegreesApart(*picked, 0.0f) == Catch::Approx(60.0f).margin(0.01));
    CHECK(-std::cos(*picked) * WallReach(jill) >= -300.0f);
    const auto none = PickFacing(jill, 0.0f, 0.0f, 0.0f, [](float, float) { return true; }, [](float, float) { return true; }, &tried);
    CHECK_FALSE(none.has_value());
    CHECK(tried == kTurns);
}
