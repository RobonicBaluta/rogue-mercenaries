// The Shock element's stuns (adapters/re5/src/shock_stuns.h; a tester via the user, 2026-12-06: "the constant face-targeting
// when It links to other enemies"): knees, a stagger or the face, not the flash grenade's face every time.
#include <catch_amalgamated.hpp>

#include <string>

#include "../adapters/re5/src/shock_stuns.h"

using namespace rmre5::shockstun;

TEST_CASE("a shock stuns the knees, a stagger or the face, not the face every time", "[elements]") {
    CHECK(Pick(0.0) == Stun::Knee);
    CHECK(Pick(0.399) == Stun::Knee);
    CHECK(Pick(0.4) == Stun::Stagger);
    CHECK(Pick(0.699) == Stun::Stagger);
    CHECK(Pick(0.7) == Stun::Face);
    CHECK(Pick(0.999) == Stun::Face);
    int knee = 0, stagger = 0, face = 0;
    for (int i = 0; i < 1000; ++i) {
        switch (Pick(i / 1000.0)) {
            case Stun::Knee: ++knee; break;
            case Stun::Stagger: ++stagger; break;
            case Stun::Face: ++face; break;
        }
    }
    CHECK(knee == 400);
    CHECK(stagger == 300);
    CHECK(face == 300);  // the face (the flash grenade's stun) under a third of the time
}

TEST_CASE("a stun is kept a few seconds, so a chain's next jump or a flame's tick keeps it", "[elements]") {
    CHECK(kKeep >= 1.0);
    CHECK(kKeep <= 5.0);
    CHECK(std::string(Name(Stun::Knee)) == "its knees");
}
