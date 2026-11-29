// M11b B3: a seat's incoming damage as plain numbers (IncomingProfile), which an online guest applies to its own player.
#include <catch_amalgamated.hpp>

#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;

namespace {
IncomingContext Hit(double now, double amount, double hp, double hpMax, std::string by = {}) {
    IncomingContext c;
    c.now = now;
    c.amount = amount;
    c.hp = hp;
    c.hp_max = hpMax;
    c.attacker_class = std::move(by);
    return c;
}
}  // namespace

TEST_CASE("An incoming profile applied elsewhere gives the run's own incoming damage", "[online][combat]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    REQUIRE(h.rc.StartRun("wesker", 3, "wesker_stars").ok());
    CHECK_FALSE(h.rc.MakeIncomingProfile().active);  // no arena yet: x1
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.DevGrantPerk("adrenaline_shield").ok());  // -30 % under 35 % health
    REQUIRE(h.rc.DevGrantPerk("wesker_superior_being").ok());
    REQUIRE(h.rc.DevGrantPerk("second_wind").ok());  // one cheat death an arena, at 25 %

    const IncomingProfile profile = h.rc.MakeIncomingProfile();
    REQUIRE(profile.active);
    CHECK(profile.low_hp.size() == 1);
    CHECK(profile.cheat_deaths_left == 1);
    CHECK(profile.leave_fraction == Catch::Approx(0.25));

    const EconomyConfig& eco = r.content->economy();
    for (const IncomingContext& hit : {Hit(1.0, 100.0, 900.0, 1000.0), Hit(1.0, 100.0, 300.0, 1000.0),
                                       Hit(1.0, 100.0, 300.0, 1000.0, "uEm24")}) {
        const IncomingResult there = ApplyIncomingProfile(profile, hit, eco);
        const IncomingResult here = h.rc.ComputeIncoming(hit);
        CHECK(there.multiplier == Catch::Approx(here.multiplier));
        CHECK(there.raw_multiplier == Catch::Approx(here.raw_multiplier));
        CHECK_FALSE(there.prevent_death);
    }
    // Under 35 % the shield counts.
    CHECK(ApplyIncomingProfile(profile, Hit(1.0, 100.0, 300.0, 1000.0), eco).multiplier <
          ApplyIncomingProfile(profile, Hit(1.0, 100.0, 900.0, 1000.0), eco).multiplier);

    // A killing blow: both cheat death, then the run's charge is spent and its next profile has none.
    const IncomingContext lethal = Hit(2.0, 5000.0, 200.0, 1000.0);
    const IncomingResult there = ApplyIncomingProfile(profile, lethal, eco);
    const IncomingResult here = h.rc.ComputeIncoming(lethal);
    CHECK(there.prevent_death);
    CHECK(here.prevent_death);
    CHECK(there.leave_hp == Catch::Approx(here.leave_hp));
    const IncomingProfile spent = h.rc.MakeIncomingProfile();
    CHECK(spent.cheat_deaths_left == 0);
    CHECK_FALSE(ApplyIncomingProfile(spent, lethal, eco).prevent_death);
    CHECK_FALSE(h.rc.ComputeIncoming(lethal).prevent_death);

    CHECK(ApplyIncomingProfile(IncomingProfile{}, lethal, eco).multiplier == 1.0);  // inactive: x1
}
