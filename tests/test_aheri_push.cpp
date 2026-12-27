// Uroboros Aheri's push (adapters/re5/src/aheri_push.h; desk bug 1586846622820868357, Mew on 0.4.0c, 2026-12-27: "for two
// whole minutes while I was attacking him, he just wouldn't advance to the next phase"). Her main core comes out only from her
// own order once the cores it needs are broken; after core_wait seconds of her waiting the push breaks them through her hit check.
#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/aheri_push.h"

using namespace rmre5::aheri;

namespace {
Core Whole(const char* action, std::uint8_t flags, int health = 7000) { return Core{true, action, flags, health, false}; }
}  // namespace

TEST_CASE("Aheri's order needs her two front cores, then all four", "[director]") {
    CHECK(CoresNeeded(0x00) == 2);
    CHECK(CoresNeeded(kHerSecondRound) == 4);
    CHECK(CoresNeeded(kHerSecondRound | 0x20) == 4);
}

TEST_CASE("The push cuts only her plain wait with her main core in", "[director]") {
    CHECK(PushableWait("cEm42ActWait", 0x00));
    CHECK(PushableWait("cEm42ActWait", kHerSecondRound));  // her second round's wait (action 2)
    CHECK_FALSE(PushableWait("cEm42ActWait", kHerMainCoreOut));  // action 5: her main core out
    CHECK_FALSE(PushableWait("cEm42ActWait", kHerMainCoreHit));
    CHECK_FALSE(PushableWait("cEm42ActWait", kHerRound2Next));  // her order's next is her second round's entry
    for (const char* other : {"cEm42ActEnter", "cEm42ActCoreEnter", "cEm42ActCoreHide", "cEm42ActCoreDamage", "cEm42ActRound2Enter",
                              "cEm42ActDeathBeat", "cEm42ActDeathBeatEscape", "cEm42ActDead", "cEm42ActDeadLock", ""}) {
        INFO(other);
        CHECK_FALSE(PushableWait(other, 0x00));
    }
}

TEST_CASE("Mew's fight: a front core striking or flinching at the mark is pushed, not waited for", "[director]") {
    // 22:16:21 and 22:18:21 (core 0 striking), 22:17:01 (core 0 flinching, core 1 striking): the old rule wanted all four in
    // their wait and gave up each time; the push hits both front cores.
    const std::array<Core, 4> marks[] = {
        {Whole("cEm42CActBlow", 0x42), Whole("cEm42CActWait", 0x00), Whole("cEm42CActWait", 0x00), Whole("cEm42CActWait", 0x00)},
        {Whole("cEm42CActDamage", 0xC0), Whole("cEm42CActBlow", 0x40), Whole("cEm42CActWait", 0x04), Whole("cEm42CActWait", 0x04)},
        {Whole("cEm42CActWait", 0x02), Whole("cEm42CActWait", 0x02), Whole("cEm42CActWait", 0x02), Whole("cEm42CActWait", 0x02)},
    };
    for (const auto& cores : marks) {
        CHECK(CoresToBreak(0x00, cores) == std::vector<int>{0, 1});
        CHECK_FALSE(CountMet(0x00, cores));
    }
}

TEST_CASE("The push leaves broken, breaking and growing cores alone", "[director]") {
    std::array<Core, 4> cores{Whole("cEm42CActWait", 0x90), Whole("cEm42CActWait", 0x00), Whole("cEm42CActWait", 0x00),
                              Whole("cEm42CActWait", 0x00)};
    CHECK(CoresToBreak(0x00, cores) == std::vector<int>{1});  // core 0's break counted (0x10)
    cores[1] = Whole("cEm42CActBreak", 0x80);
    CHECK(CoresToBreak(0x00, cores).empty());  // breaking: her order counts it at its end
    CHECK_FALSE(CountMet(0x00, cores));
    cores[1] = Whole("cEm42CActWait", 0x10);
    CHECK(CountMet(0x00, cores));  // both front cores broken: her main core is hers to bring out
    CHECK(CoresToBreak(0x00, cores).empty());
    cores[1] = Whole("cEm42CActRegene", 0x00);
    CHECK(CoresToBreak(0x00, cores).empty());  // growing back
    cores[1] = Whole("cEm42CActDeathBeat", 0xC2);
    CHECK(CoresToBreak(0x00, cores).empty());
    cores[1] = Whole("cEm42CActWait", 0x00);
    cores[1].marked = true;  // her hit check marked it: its break is her order's to begin
    CHECK(CoresToBreak(0x00, cores).empty());
    cores[1] = Core{};
    CHECK(CoresToBreak(0x00, cores).empty());  // no core there
    CHECK_FALSE(CountMet(0x00, cores));
}

TEST_CASE("Her second round needs her far cores too", "[director]") {
    // The 2026-12-24 split-screen fight's second round: no player ever hit cores 2 and 3.
    const std::array<Core, 4> cores{Whole("cEm42CActWait", 0x90), Whole("cEm42CActBlow", 0x40), Whole("cEm42CActWait", 0x20),
                                    Whole("cEm42CActWait", 0x20)};
    CHECK(CoresToBreak(0x00, cores) == std::vector<int>{1});
    CHECK(CoresToBreak(kHerSecondRound, cores) == std::vector<int>{1, 2, 3});
}

TEST_CASE("The back cores' second and third blows are pushed as the first", "[director]") {
    // Logs of her second round: cores 2 and 3 strike for about 5 s open (flags 42/40) in cEm42CAct2ndBlow and 3rdBlow.
    const std::array<Core, 4> cores{Whole("cEm42CActWait", 0x10), Whole("cEm42CActWait", 0x10), Whole("cEm42CAct2ndBlow", 0x42),
                                    Whole("cEm42CAct3rdBlow", 0x40)};
    CHECK(CoresToBreak(kHerSecondRound, cores) == std::vector<int>{2, 3});
    CHECK_FALSE(CountMet(kHerSecondRound, cores));
    CHECK(CountMet(0x00, cores));
}

TEST_CASE("Her wait counts in play time: a pause stops it", "[director]") {
    WaitClock clock;
    CHECK(clock.Tick(100.0, false) == 0.0);  // her action's first tick
    CHECK(clock.Tick(105.0, false) == Catch::Approx(0.5));  // a hitch counts half a second at most
    for (double t = 105.1; t < 115.05; t += 0.1) clock.Tick(t, false);
    CHECK(clock.waited == Catch::Approx(10.5).margin(0.01));
    for (double t = 115.1; t < 145.05; t += 0.1) clock.Tick(t, true);  // 30 s paused: her 20 s are not reached
    CHECK(clock.waited == Catch::Approx(10.5).margin(0.01));
    for (double t = 145.1; t < 155.05; t += 0.1) clock.Tick(t, false);
    CHECK(clock.waited == Catch::Approx(20.5).margin(0.01));
    clock.Reset();
    CHECK(clock.Tick(156.0, false) == 0.0);
}

TEST_CASE("The push never hits paused, nor online at her last point or past the fight", "[director]") {
    CHECK(MayPush(false, false, false, 1));  // solo: AheriBoss already leaves her once down
    CHECK_FALSE(MayPush(true, false, true, 20000));
    CHECK(MayPush(false, true, true, 20000));
    CHECK_FALSE(MayPush(false, true, true, 1));  // online her last health point is her death (her adds still falling)
    CHECK_FALSE(MayPush(false, true, true, 0));
    CHECK_FALSE(MayPush(false, true, false, 20000));  // the results, the shop
    CHECK_FALSE(MayPush(true, true, true, 20000));
}

TEST_CASE("Open cores and the push hit's size", "[director]") {
    CHECK(Open(0x00));
    CHECK(Open(0x04));
    CHECK(Open(0x40));
    CHECK(Open(0x42));
    CHECK(Open(0xC0));
    CHECK_FALSE(Open(0x02));
    CHECK_FALSE(Open(0x92));
    CHECK(PushAmount(7000) == 7000);  // a whole core's health in one hit
    CHECK(PushAmount(1500) == kPushHit);
    CHECK(PushAmount(0) == kPushHit);  // past a shut core's flinch (800 x its factor) all the same
    CHECK(PushAmount(40000) == 32767);  // her health table is shorts
    CHECK(kPushHit > 1500);
    CHECK(kPushEvery > 0.0);
}
