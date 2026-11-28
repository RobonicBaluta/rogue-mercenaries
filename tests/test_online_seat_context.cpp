#include <catch_amalgamated.hpp>

#include "rm/run_controller.h"
#include "test_support.h"

using namespace rm;

TEST_CASE("Online sandbox gives identical characters independent equipped perks", "[online_seats]") {
    Profile hostProfile;
    hostProfile.equipped_perks["alpha"] = {"berserk"};
    test::Harness h(test::LoadFixture(), hostProfile);
    OnlineSeatContext host;
    host.equipped = {"dmg_up", "scav", ""};
    host.placeable_weapons = {"pistol"};
    OnlineSeatContext guest;
    guest.equipped = {"alpha_only", "stocker", "armor"};
    guest.unlocked_perks = {"jackpot"};
    guest.unlocked_weapons = {"rifle"};
    guest.placeable_weapons = {"rifle"};
    REQUIRE(h.rc.SetOnlineSeatContext(0, host).ok());
    REQUIRE(h.rc.SetOnlineSeatContext(1, guest).ok());
    REQUIRE(h.rc.StartRun("alpha", 7).ok());
    REQUIRE(h.rc.AddSeat("alpha", "").ok());
    CHECK(h.rc.state().perks.count("dmg_up") == 1);
    CHECK(h.rc.state().perks.count("scav") == 1);
    CHECK(h.rc.state().perks.count("alpha_only") == 0);
    CHECK(h.rc.state().perks.count("berserk") == 0);
    {
        SeatScope scope(h.rc, 1);
        REQUIRE(scope.ok());
        CHECK(h.rc.state().perks.count("alpha_only") == 1);
        CHECK(h.rc.state().perks.count("stocker") == 1);
        CHECK(h.rc.state().perks.count("armor") == 1);
        CHECK(h.rc.state().perks.count("dmg_up") == 0);
        CHECK(h.rc.state().perks.count("berserk") == 0);
    }
    CHECK(h.rc.profile().equipped_perks.at("alpha") == std::vector<std::string>{"berserk"});
    CHECK(h.rc.profile().unlocked_perks.empty());
    CHECK(h.rc.profile().unlocked_weapons.empty());
    CHECK_FALSE(h.rc.SetOnlineSeatContext(1, host).ok());
}

TEST_CASE("Online seat context rejects invalid or locked selections", "[online_seats]") {
    SECTION("unknown unlocks and placeable weapons") {
        test::Harness h;
        OnlineSeatContext ctx;
        ctx.unlocked_perks.insert("missing");
        CHECK_FALSE(h.rc.SetOnlineSeatContext(0, ctx).ok());
        ctx.unlocked_perks.clear(); ctx.placeable_weapons.insert("missing");
        CHECK_FALSE(h.rc.SetOnlineSeatContext(0, ctx).ok());
        CHECK_FALSE(h.rc.SetOnlineSeatContext(-1, {}).ok());
        CHECK_FALSE(h.rc.SetOnlineSeatContext(4, {}).ok());
    }
    SECTION("wrong slot") {
        test::Harness h;
        OnlineSeatContext ctx;
        ctx.equipped[0] = "armor"; // support, not style
        REQUIRE(h.rc.SetOnlineSeatContext(0, ctx).ok());
        CHECK_FALSE(h.rc.StartRun("alpha", 1).ok());
    }
    SECTION("locked paid perk cannot be selected") {
        test::Harness h;
        OnlineSeatContext ctx;
        ctx.equipped[0] = "jackpot";
        REQUIRE(h.rc.SetOnlineSeatContext(0, ctx).ok());
        CHECK_FALSE(h.rc.StartRun("alpha", 1).ok());
    }
    SECTION("mutually exclusive equipped perks") {
        test::Harness h;
        OnlineSeatContext ctx;
        ctx.equipped = {"berserk", "", "turtle"};
        REQUIRE(h.rc.SetOnlineSeatContext(0, ctx).ok());
        CHECK_FALSE(h.rc.StartRun("alpha", 1).ok());
    }
    SECTION("persistent controller cannot take peer context") {
        test::TempDir dir("online-context");
        ProfileStore store(dir.path() / "profile.json");
        test::Harness h(test::LoadFixture(), {}, Capabilities::All(), &store);
        CHECK_FALSE(h.rc.SetOnlineSeatContext(0, {}).ok());
    }
}

TEST_CASE("Online seat unlocks and placeable weapons govern that seat's offers", "[online_seats]") {
    // Across deterministic seeds, the host never receives the guest-only paid
    // perk or its placeable gun. The guest eventually receives and can choose
    // each, proving both generation and actual GrantPerk use its own unlocks.
    bool sawGuestPerk = false;
    bool sawGuestRifle = false;
    const auto content = test::LoadFixture();
    for (std::uint64_t seed = 1; seed <= 600 && (!sawGuestPerk || !sawGuestRifle); ++seed) {
        test::Harness h(content);
        OnlineSeatContext host;
        host.placeable_weapons = {"pistol"};
        OnlineSeatContext guest;
        guest.unlocked_perks = {"jackpot"};
        guest.unlocked_weapons = {"rifle"};
        guest.placeable_weapons = {"rifle"};
        REQUIRE(h.rc.SetOnlineSeatContext(0, host).ok());
        REQUIRE(h.rc.SetOnlineSeatContext(1, guest).ok());
        REQUIRE(h.rc.StartRun("alpha", seed).ok());
        REQUIRE(h.rc.AddSeat("alpha", "").ok());
        test::ClearArena(h.rc, 1.0);
        for (const auto& offer : h.rc.state().reward_offer) {
            CHECK_FALSE((offer.kind == RewardKind::Perk && offer.perk_id == "jackpot"));
            CHECK_FALSE((offer.kind == RewardKind::Weapon && offer.weapon.base_id == "rifle"));
        }
        REQUIRE(h.rc.ContinueToRewards().ok());
        SeatScope guestSeat(h.rc, 1);
        REQUIRE(guestSeat.ok());
        const auto& offers = h.rc.state().reward_offer;
        for (std::size_t i = 0; i < offers.size(); ++i) {
            if (offers[i].kind == RewardKind::Perk && offers[i].perk_id == "jackpot") {
                REQUIRE(h.rc.ChooseReward(i).ok());
                sawGuestPerk = true;
                break;
            }
            if (offers[i].kind == RewardKind::Weapon && offers[i].weapon.base_id == "rifle") sawGuestRifle = true;
        }
    }
    CHECK(sawGuestPerk);
    CHECK(sawGuestRifle);
}
