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

TEST_CASE("A cheat death catches the hit that leaves the player at the game's dying line, in whole points", "[perks][combat]") {
    // Discord "Sherry's G-Virus" (2026-12-12): the game turns a player its hit leaves at 2 or less into a dying one.
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    h.rc.SetInstalledModSkins({"sherry_asia"});  // she plays only in her mod skins
    REQUIRE(h.rc.StartRun("sherry", 3, "sherry_asia").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.DevGrantPerk("sherry_g_virus").ok());  // once an arena, half her health
    const IncomingProfile profile = h.rc.MakeIncomingProfile();
    REQUIRE(profile.cheat_deaths_left == 1);
    CHECK(profile.leave_fraction == Catch::Approx(0.5));
    const EconomyConfig& eco = r.content->economy();
    const double m = ApplyIncomingProfile(profile, Hit(1.0, 100.0, 800.0, 800.0), eco).multiplier;
    REQUIRE(m > 0.0);

    // A hit leaving her at 2: no killing blow where only zero is one, the dying line's where it is 2.
    IncomingContext toTwo = Hit(1.0, 298.0 / m, 300.0, 800.0);
    CHECK_FALSE(ApplyIncomingProfile(profile, toTwo, eco).prevent_death);
    toTwo.down_at_hp = 2.0;
    const IncomingResult caught = ApplyIncomingProfile(profile, toTwo, eco);
    CHECK(caught.prevent_death);
    CHECK(caught.leave_hp == Catch::Approx(400.0));
    // Whole points: 299.6 is the 300 the game takes.
    CHECK(ApplyIncomingProfile(profile, Hit(1.0, 299.6 / m, 300.0, 800.0), eco).prevent_death);
    CHECK_FALSE(ApplyIncomingProfile(profile, Hit(1.0, 299.4 / m, 300.0, 800.0), eco).prevent_death);
    // Dying already (held at 1): any hit is caught.
    IncomingContext dying = Hit(1.0, 1.0 / m, 1.0, 800.0);
    dying.down_at_hp = 2.0;
    CHECK(ApplyIncomingProfile(profile, dying, eco).prevent_death);
    // A blast cut by the build (Safari Chris takes half of explosions) leaves her standing: no charge spent on it.
    CHECK(profile.explosion == Catch::Approx(1.0));  // Sherry's builds take explosions whole
    IncomingProfile halfBlasts = profile;
    halfBlasts.explosion = 0.5;
    IncomingContext grenade = Hit(1.0, 400.0 / m, 300.0, 800.0, "uWp06");
    grenade.down_at_hp = 2.0;
    grenade.blast = true;
    CHECK_FALSE(ApplyIncomingProfile(halfBlasts, grenade, eco).prevent_death);  // 200 of 300
    CHECK(ApplyIncomingProfile(profile, grenade, eco).prevent_death);           // whole: 400 of 300
    grenade.blast = false;
    CHECK(ApplyIncomingProfile(halfBlasts, grenade, eco).prevent_death);  // not a blast: no cut

    // The share stays above the line, whatever the fraction.
    IncomingProfile thin = profile;
    thin.leave_fraction = 0.0001;
    CHECK(ApplyIncomingProfile(thin, toTwo, eco).leave_hp == Catch::Approx(3.0));

    // The run spends its charge on it, and its event says the health the blow found.
    CHECK(h.rc.ComputeIncoming(toTwo).prevent_death);
    const Event* told = nullptr;
    for (const Event& e : h.sink.events) {
        const FieldValue* trigger = e.Find("trigger");
        if (e.type == EventType::PerkTriggered && trigger && std::get<std::string>(*trigger) == "cheat_death") told = &e;
    }
    REQUIRE(told != nullptr);
    CHECK(std::get<double>(*told->Find("hp")) == Catch::Approx(300.0));
    CHECK(std::get<std::string>(*told->Find("source")) == "sherry_g_virus");
    CHECK(h.rc.MakeIncomingProfile().cheat_deaths_left == 0);
    CHECK_FALSE(h.rc.ComputeIncoming(toTwo).prevent_death);
}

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
