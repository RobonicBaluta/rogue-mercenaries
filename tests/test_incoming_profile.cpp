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
    REQUIRE(h.rc.DevGrantPerk("sherry_g_virus").ok());  // once an arena, a quarter of her health (the surge rework, 2026-12-27)
    const IncomingProfile profile = h.rc.MakeIncomingProfile();
    REQUIRE(profile.cheat_deaths_left == 1);
    CHECK(profile.leave_fraction == Catch::Approx(0.25));
    CHECK(profile.fill_skill);
    const EconomyConfig& eco = r.content->economy();
    const double m = ApplyIncomingProfile(profile, Hit(1.0, 100.0, 800.0, 800.0), eco).multiplier;
    REQUIRE(m > 0.0);

    // A hit leaving her at 2: no killing blow where only zero is one, the dying line's where it is 2.
    IncomingContext toTwo = Hit(1.0, 298.0 / m, 300.0, 800.0);
    CHECK_FALSE(ApplyIncomingProfile(profile, toTwo, eco).prevent_death);
    toTwo.down_at_hp = 2.0;
    const IncomingResult caught = ApplyIncomingProfile(profile, toTwo, eco);
    CHECK(caught.prevent_death);
    CHECK(caught.leave_hp == Catch::Approx(200.0));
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

// The Sherry surge rework (2026-12-27): two get-up perks give one get-up an arena, the better one, for everyone; of two that
// leave as much, Sherry's G-Virus, which gets her up with her G-Virus Surge full.
TEST_CASE("Two get-ups don't add up, and G-Virus gets Sherry up with her skill full", "[perks][combat]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    const EconomyConfig& eco = r.content->economy();
    IncomingContext lethal = Hit(2.0, 5000.0, 200.0, 800.0);
    lethal.down_at_hp = 2.0;

    SECTION("Sherry with G-Virus and Second Wind") {
        test::Harness h(r.content, open);
        h.rc.SetInstalledModSkins({"sherry_asia"});
        REQUIRE(h.rc.StartRun("sherry", 3, "sherry_asia").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.DevGrantPerk("second_wind").ok());  // 25 percent, first in her list
        REQUIRE(h.rc.DevGrantPerk("sherry_g_virus").ok());
        const IncomingProfile profile = h.rc.MakeIncomingProfile();
        CHECK(profile.cheat_deaths_left == 1);  // not 2
        CHECK(profile.leave_fraction == Catch::Approx(0.25));
        CHECK(profile.cheat_source == "sherry_g_virus");  // the tie goes to the one that fills her skill
        CHECK(profile.fill_skill);
        CHECK(h.rc.Snapshot(1.0).cheat_death_remaining == 1);
        const int slot = h.rc.SkillSlot();
        REQUIRE(slot >= 0);
        REQUIRE(h.rc.Special(1.0, slot).charges == 0);

        const IncomingResult up = h.rc.ComputeIncoming(lethal);
        CHECK(up.prevent_death);
        CHECK(up.leave_hp == Catch::Approx(200.0));
        CHECK(h.rc.Special(2.0, slot).charges == h.rc.Special(2.0, slot).charges_max);  // her surge full
        CHECK(h.rc.Special(2.0, slot).ready);
        bool told = false;
        for (const Event& e : h.sink.events) {
            const FieldValue* trigger = e.Find("trigger");
            if (e.type == EventType::PerkTriggered && trigger && std::get<std::string>(*trigger) == "skill_filled") told = true;
        }
        CHECK(told);
        // The arena's one get-up is spent: the next lethal hit puts her down, Second Wind or not.
        CHECK(h.rc.MakeIncomingProfile().cheat_deaths_left == 0);
        CHECK_FALSE(h.rc.ComputeIncoming(lethal).prevent_death);
        // An online guest's get-up (the host fills its seat's skill when the guest says so): full already, nothing to fill.
        CHECK(h.rc.GetUpFillsSkill());
        CHECK_FALSE(h.rc.FillSkill(3.0, "sherry_g_virus"));
    }
    SECTION("Anyone with two get-ups: one, the better") {
        test::Harness h(r.content, open);
        REQUIRE(h.rc.StartRun("wesker", 3, "wesker_stars").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.DevGrantPerk("second_wind").ok());     // 25 percent
        REQUIRE(h.rc.DevGrantPerk("leon_dsc_trait").ok());  // 30 percent
        const IncomingProfile profile = h.rc.MakeIncomingProfile();
        CHECK(profile.cheat_deaths_left == 1);
        CHECK(profile.leave_fraction == Catch::Approx(0.3));
        CHECK(profile.cheat_source == "leon_dsc_trait");
        CHECK_FALSE(profile.fill_skill);
        CHECK_FALSE(h.rc.GetUpFillsSkill());
        CHECK(ApplyIncomingProfile(profile, lethal, eco).leave_hp == Catch::Approx(240.0));
        CHECK(h.rc.ComputeIncoming(lethal).prevent_death);
        CHECK_FALSE(h.rc.ComputeIncoming(lethal).prevent_death);
    }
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
    // Held in a grab (grab from behind, 2026-12-21): the host's run and a guest applying the host's numbers cap it alike,
    // a quarter of the maximum health, and a capped hit that leaves the player standing spends no charge on either.
    IncomingContext held = Hit(1.0, 2000.0, 900.0, 1000.0);
    held.held = true;
    const IncomingResult heldThere = ApplyIncomingProfile(profile, held, eco);
    const IncomingResult heldHere = h.rc.ComputeIncoming(held);
    CHECK(heldThere.held_cut);
    CHECK(heldHere.held_cut);
    CHECK(heldThere.multiplier == Catch::Approx(heldHere.multiplier));
    CHECK(2000.0 * heldHere.multiplier == Catch::Approx(250.0));
    CHECK_FALSE(heldThere.prevent_death);
    CHECK_FALSE(heldHere.prevent_death);
    CHECK(h.rc.MakeIncomingProfile().cheat_deaths_left == 1);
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

TEST_CASE("A hit on a player held in an enemy's grab takes at most the held share of the maximum health", "[combat]") {
    // Discord "grab from behind deal a lot damage" (2026-12-21): a Majini held Mew's Midnight Wesker (700 health) from behind
    // in arena 6 at Ascension 6 and one hit 68 ms in, about 252 at x2.23, took 561 of 700.
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    EconomyConfig eco = r.content->economy();
    CHECK(eco.damage.held_hit_max_fraction == Catch::Approx(0.25));  // the shipped share: a quarter

    IncomingProfile profile;
    profile.active = true;
    profile.base = 2.2275;  // that arena's x2.23
    // The whole points the game takes: the hit times the multiplier and a blast's cut, as the adapter rounds it.
    const auto taken = [&](const IncomingContext& hit, const IncomingProfile* other = nullptr) {
        const IncomingProfile& p = other ? *other : profile;
        const IncomingResult out = ApplyIncomingProfile(p, hit, eco);
        const double cut = hit.blast && p.explosion < 1.0 ? p.explosion : 1.0;
        return std::round(hit.amount * out.multiplier * cut);
    };

    IncomingContext grab = Hit(1.0, 252.0, 700.0, 700.0, "uEm32");
    CHECK(taken(grab) == Catch::Approx(561.0));  // not held: as it came
    CHECK_FALSE(ApplyIncomingProfile(profile, grab, eco).held_cut);
    grab.held = true;
    CHECK(taken(grab) == Catch::Approx(175.0));  // held: a quarter of 700
    CHECK(ApplyIncomingProfile(profile, grab, eco).held_cut);
    CHECK(ApplyIncomingProfile(profile, grab, eco).raw_multiplier == Catch::Approx(2.2275));  // the run's own numbers kept

    // A hit under the share is the run's own.
    IncomingContext small = Hit(1.0, 42.0, 700.0, 700.0);
    small.held = true;
    CHECK(taken(small) == Catch::Approx(94.0));
    CHECK_FALSE(ApplyIncomingProfile(profile, small, eco).held_cut);

    // Before the cheat death: a capped hit that leaves the player standing spends no charge; one that still kills does.
    IncomingProfile charged = profile;
    charged.cheat_deaths_left = 1;
    charged.leave_fraction = 0.25;
    IncomingContext at300 = Hit(1.0, 252.0, 300.0, 700.0);
    at300.down_at_hp = 2.0;
    CHECK(ApplyIncomingProfile(charged, at300, eco).prevent_death);  // 561 on 300
    at300.held = true;
    CHECK_FALSE(ApplyIncomingProfile(charged, at300, eco).prevent_death);  // 175 on 300
    IncomingContext at150 = at300;
    at150.hp = 150.0;
    CHECK(ApplyIncomingProfile(charged, at150, eco).prevent_death);  // 175 on 150: still a killing blow

    // A blast on a held player whose build halves explosions: the share after the cut.
    IncomingProfile halfBlasts = profile;
    halfBlasts.explosion = 0.5;
    IncomingContext dynamite = Hit(1.0, 600.0, 700.0, 700.0, "uWp6d");
    dynamite.blast = true;
    dynamite.held = true;
    CHECK(taken(dynamite, &halfBlasts) == Catch::Approx(175.0));
    dynamite.amount = 100.0;  // 100 x2.23 x0.5 = 111: under the share
    CHECK(taken(dynamite, &halfBlasts) == Catch::Approx(111.0));

    // 0: no cap.
    eco.damage.held_hit_max_fraction = 0.0;
    CHECK(taken(grab) == Catch::Approx(561.0));

    // The loader keeps it a share: 0 to 1.
    const auto loads = [](double share) {
        return Content::LoadFromStrings(test::EditFixture([share](nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json&, nlohmann::json& economy) {
                   economy["damage"]["held_hit_max_fraction"] = share;
               })).ok();
    };
    CHECK(test::LoadFixture()->economy().damage.held_hit_max_fraction == 0.0);  // left out: optional, no cap
    CHECK(loads(0.0));
    CHECK(loads(0.25));
    CHECK(loads(1.0));
    CHECK_FALSE(loads(1.5));
    CHECK_FALSE(loads(-0.1));
}
