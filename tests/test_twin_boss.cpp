#include <catch_amalgamated.hpp>

#include "../adapters/re5/src/twin_boss.h"

using namespace rmre5;
using Catch::Approx;

TEST_CASE("Twin Fury's bullets hurt a boss, each use up to its share of the boss's health", "[twin_boss]") {
    SECTION("a bullet deals its damage while the use's share lasts") {
        CHECK(twinboss::BulletDamage(70, 0, 15000, twinboss::ShareOf("dual_smg")) == 70);
        CHECK(twinboss::BulletDamage(450, 2000, 15000, twinboss::ShareOf("smg_spin")) == 450);
    }
    SECTION("the last bullets fill the share exactly, then none") {
        const double share = twinboss::ShareOf("dual_smg");  // a twelfth: 1250 of 15000
        CHECK(twinboss::BulletDamage(70, 1200, 15000, share) == 50);
        CHECK(twinboss::BulletDamage(70, 1250, 15000, share) == 0);
        CHECK(twinboss::BulletDamage(70, 5000, 15000, share) == 0);
    }
    SECTION("a whole 7 s spin can't end Uroboros's fight on its own: at most a fifth") {
        int dealt = 0;
        for (int bullet = 0; bullet < 200; ++bullet) dealt += twinboss::BulletDamage(450, dealt, 15000, twinboss::ShareOf("smg_spin"));
        CHECK(dealt == 3000);
    }
    SECTION("each move's share") {
        CHECK(twinboss::ShareOf("smg_spin") == Approx(0.20));
        CHECK(twinboss::ShareOf("smg_slide") == Approx(0.0625));
        CHECK(twinboss::ShareOf("smg_stream") == Approx(1.0 / 12.0));
        CHECK(twinboss::ShareOf("dual_smg") == Approx(1.0 / 12.0));
    }
    SECTION("nothing to read: nothing dealt") {
        CHECK(twinboss::BulletDamage(70, 0, 0, 0.2) == 0);
        CHECK(twinboss::BulletDamage(0, 0, 15000, 0.2) == 0);
        CHECK(twinboss::BulletDamage(70, -50, 100, 0.5) == 50);  // a small boss: its cap, not the bullet's damage
    }
}
