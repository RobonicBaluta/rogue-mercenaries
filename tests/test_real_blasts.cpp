// Real explosions (adapters/re5/src/real_blasts.h): the user, 2026-12-06, "explosive should have explosions. Real ones".
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/real_blasts.h"

using namespace rmre5::realblast;

TEST_CASE("a real grenade offline and online when it can be made, the look alone otherwise", "[elements]") {
    CHECK(Choose(false, true, true, 0).way == Way::Grenade);
    CHECK(Choose(false, true, true, kMostAtOnce - 1).way == Way::Grenade);
    // Online (desk next-things-for-online, 2026-12-28): the made grenade is this PC's alone (no network id), a real one too.
    CHECK(Choose(true, true, true, 0).way == Way::Grenade);
    CHECK(Choose(true, true, true, kMostAtOnce - 1).way == Way::Grenade);
    // ... unless one made earlier online had a network id (the game would share it): the look alone, saying so.
    CHECK(Choose(true, true, true, 0, true).way == Way::LookOnly);
    CHECK(std::string(Choose(true, true, true, 0, true).why).find("network id") != std::string::npos);
    CHECK(Choose(false, true, true, 0, true).way == Way::Grenade);  // offline nothing is shared
    // Online the other reasons hold as offline.
    CHECK(Choose(true, false, true, 0).way == Way::LookOnly);
    CHECK(Choose(true, true, false, 0).way == Way::LookOnly);
    CHECK(Choose(true, true, true, kMostAtOnce).way == Way::LookOnly);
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

TEST_CASE("online a made grenade goes off only while the game gave it no network id", "[elements]") {
    CHECK(MayGoOff(false, 0));
    CHECK(MayGoOff(false, 0x00010203));  // offline an id means nothing
    CHECK(MayGoOff(true, 0));
    CHECK_FALSE(MayGoOff(true, 1));
    CHECK_FALSE(MayGoOff(true, 0x00010203));
}
