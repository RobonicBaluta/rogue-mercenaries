// Real explosions (adapters/re5/src/real_blasts.h): the user, 2026-12-06, "explosive should have explosions. Real ones".
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/real_blasts.h"

using namespace rmre5::realblast;

TEST_CASE("a real grenade offline when it can be made, the look alone otherwise", "[elements]") {
    CHECK(Choose(false, true, true, 0).way == Way::Grenade);
    CHECK(Choose(false, true, true, kMostAtOnce - 1).way == Way::Grenade);
    // Online the game shares its units: the look only.
    CHECK(Choose(true, true, true, 0).way == Way::LookOnly);
    CHECK(std::string(Choose(true, true, true, 0).why).find("online") != std::string::npos);
    CHECK(Choose(false, false, true, 0).way == Way::LookOnly);
    // Its archive missing would end the game.
    CHECK(Choose(false, true, false, 0).way == Way::LookOnly);
    CHECK(std::string(Choose(false, true, false, 0).why).find("uWp06") != std::string::npos);
    CHECK(Choose(false, true, true, kMostAtOnce).way == Way::LookOnly);
}

TEST_CASE("a made grenade goes off with its sound, else without it after a quarter second", "[elements]") {
    // Its setup gave it its sound: off with it at once.
    CHECK(WhenToSetOff(10.0, 10.0, true, true) == Step::WithSound);
    // Not yet: it waits ...
    CHECK(WhenToSetOff(10.0, 10.1, false, true) == Step::Wait);
    // ... no longer than kSoundWait.
    CHECK(WhenToSetOff(10.0, 10.0 + kSoundWait, false, true) == Step::Silent);
    // No player to play it through: off at once, silent.
    CHECK(WhenToSetOff(10.0, 10.0, true, false) == Step::Silent);
    CHECK(WhenToSetOff(10.0, 10.0, false, false) == Step::Silent);
}
