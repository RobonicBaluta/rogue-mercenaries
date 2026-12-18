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
