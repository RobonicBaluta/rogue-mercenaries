// Skin builds (ROADMAP M8): weapon filters, category damage, supplies, free shop rerolls,
// uncapped upgrades and a build's starting weapon.

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <set>
#include <string>
#include <string_view>

#include <catch_amalgamated.hpp>

#include "rm/perks.h"
#include "rm/rewards.h"
#include "rm/unlock_all.h"
#include "test_support.h"

using namespace rm;
using nlohmann::json;

namespace {

// Alpha gets a second skin whose build is `build`.
ContentSources BuildSources(const json& build) {
    return test::EditFixture([&build](json&, json& weapons, json& characters, json&, json&) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;  // a game item to hand over
        }
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_build"}, {"name", "Build"}, {"costume_index", 1}, {"build", build}},
        });
    });
}

std::vector<std::string> LoadErrors(const json& build) {
    const auto loaded = Content::LoadFromStrings(BuildSources(build));
    for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
    return loaded.errors;
}

bool HasError(const std::vector<std::string>& errors, std::string_view needle) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(needle) != std::string::npos; });
}

// Alpha's build skin, with more edits to the weapons and the economy.
ContentSources BuildSourcesWith(const json& build, const std::function<void(json& weapons, json& economy)>& more) {
    return test::EditFixture([&build, &more](json&, json& weapons, json& characters, json&, json& economy) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;
        }
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_build"}, {"name", "Build"}, {"costume_index", 1}, {"build", build}},
        });
        more(weapons, economy);
    });
}

// Plays arena `arena` (1-based) to its shop.
void ToShop(RunController& rc, double t) {
    test::ClearArena(rc, t);
    REQUIRE(rc.ContinueToRewards().ok());
    REQUIRE(rc.ChooseReward(0).ok());
    REQUIRE(rc.phase() == Phase::Shop);
}

}  // namespace

TEST_CASE("build blocks are validated", "[builds]") {
    CHECK(LoadErrors(json{{"summary", "ok"}, {"category_damage", {{"shotgun", 0.3}}}}).empty());
    CHECK(HasError(LoadErrors(json{{"offered_weapons", {{"categories", {"lasers"}}}}}), "unknown weapon category"));
    CHECK(HasError(LoadErrors(json{{"usable_weapons", {{"ids", {"bazooka"}}}}}), "unknown weapon"));
    CHECK(HasError(LoadErrors(json{{"category_damage", {{"lasers", 0.1}}}}), "unknown weapon category"));
    CHECK(HasError(LoadErrors(json{{"starting_weapon", "shotgun"}, {"usable_weapons", {{"categories", {"handgun"}}}}}),
                   "not one of the build's usable weapons"));
    CHECK(HasError(LoadErrors(json{{"starting_weapon_rarity", "legendary"}}), "without a starting_weapon"));
    CHECK(HasError(LoadErrors(json{{"starting_weapon_level", 2}}), "without a starting_weapon"));
    CHECK(HasError(LoadErrors(json{{"starting_weapon", "shotgun"}, {"starting_weapon_level", 0}}), "starting_weapon_level"));
    CHECK(HasError(LoadErrors(json{{"starting_items", {{"rounds", 10}}}}), "not a game item id"));
    CHECK(HasError(LoadErrors(json{{"starting_items", {{"0x0202", 0}}}}), "must be an integer"));
    CHECK(HasError(LoadErrors(json{{"wings", true}}), "wings"));
    CHECK(HasError(LoadErrors(json{{"stack_max", {{"mines", 10}}}}), "not a game item id"));
    CHECK(HasError(LoadErrors(json{{"stack_max", {{"0x010A", 0}}}}), "must be an integer"));

    const auto content = test::Load(BuildSources(json{{"stack_max", {{"0x010A", 10}, {"513", 120}}}}));
    const SkinDef* skin = FindSkin(*content->FindCharacter("alpha"), "alpha_build");
    REQUIRE(skin != nullptr);
    REQUIRE(skin->build.stack_max.size() == 2);
    CHECK(std::count(skin->build.stack_max.begin(), skin->build.stack_max.end(), std::pair<std::int64_t, int>{0x010A, 10}) == 1);
    CHECK(std::count(skin->build.stack_max.begin(), skin->build.stack_max.end(), std::pair<std::int64_t, int>{513, 120}) == 1);
}

TEST_CASE("a build's offered weapons limit rewards and the shop", "[builds]") {
    // The rifle (an unlocked handgun-free pool: pistol is held) would be offered without the filter.
    const auto content = test::Load(BuildSources(json{{"offered_weapons", {{"categories", {"shotgun"}}}}}));
    int weapons_seen = 0;
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("alpha", seed, "alpha_build").ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.RewardOffer()) {
            if (c.kind != RewardKind::Weapon) continue;
            CHECK(c.weapon.base_id == "shotgun");
            ++weapons_seen;
        }
        REQUIRE(h.rc.ChooseReward(0).ok());
        for (const ShopOffer& o : h.rc.ShopOffers()) {
            if (o.kind != ShopOfferKind::Weapon) continue;
            CHECK(o.weapon.base_id == "shotgun");
            ++weapons_seen;
        }
    }
    CHECK(weapons_seen > 0);
}

TEST_CASE("weapons outside a build's usable set are shown in the shop but cannot be bought", "[builds]") {
    // Only the pistol is usable; the shotgun may be offered (shown, restricted).
    const auto content = test::Load(BuildSources(json{{"usable_weapons", {{"ids", {"pistol"}}}}}));
    bool saw_restricted = false;
    for (std::uint64_t seed = 1; seed < 40 && !saw_restricted; ++seed) {
        test::Harness run(content);
        REQUIRE(run.rc.StartRun("alpha", seed, "alpha_build").ok());
        test::ClearArena(run.rc, 0.0);
        REQUIRE(run.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : run.rc.RewardOffer()) CHECK(c.kind != RewardKind::Weapon);
        REQUIRE(run.rc.ChooseReward(0).ok());
        REQUIRE(run.rc.phase() == Phase::Shop);
        const auto offers = run.rc.ShopOffers();
        for (std::size_t i = 0; i < offers.size(); ++i) {
            if (offers[i].kind != ShopOfferKind::Weapon) continue;
            CHECK(offers[i].weapon.base_id != "pistol");  // already held
            CHECK(offers[i].restricted);
            REQUIRE(run.rc.AdjustSupplies(1000, "test").ok());
            CHECK(run.rc.Purchase(i).code == ErrorCode::NotEligible);
            CHECK(run.rc.Snapshot(0.0).shop_offers[i].restricted);
            saw_restricted = true;
        }
    }
    CHECK(saw_restricted);
}

TEST_CASE("category damage applies to every gun of the category, never to melee", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"category_damage", {{"shotgun", 0.5}}}})));
    REQUIRE(h.rc.StartRun("alpha", 1, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    HitContext shot;
    shot.now = 1.0;
    shot.weapon_id = "shotgun";
    const OutgoingResult s = h.rc.ComputeOutgoingMultiplier(shot);
    CHECK(s.breakdown.build_bonus == Catch::Approx(0.5));
    CHECK(s.multiplier == Catch::Approx(1.5));
    HitContext pistol = shot;
    pistol.weapon_id = "pistol";
    CHECK(h.rc.ComputeOutgoingMultiplier(pistol).breakdown.build_bonus == 0.0);
    HitContext melee = shot;
    melee.is_melee = true;
    CHECK(h.rc.ComputeOutgoingMultiplier(melee).breakdown.build_bonus == 0.0);
}

TEST_CASE("a build's supplies multiplier scales supplies earned in arenas", "[builds]") {
    auto earned = [](const json& build) {
        test::Harness h(test::Load(BuildSources(build)));
        REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
        const std::int64_t start = h.rc.Snapshot(0.0).supplies;
        test::ClearArena(h.rc, 0.0);
        return h.rc.Snapshot(30.0).supplies - start;
    };
    const std::int64_t plain = earned(json{{"summary", "none"}});
    const std::int64_t doubled = earned(json{{"supplies_mult", 2.0}});
    REQUIRE(plain > 0);
    CHECK(doubled == plain * 2);
}

TEST_CASE("free shop rerolls renew the stock and reset per shop visit", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"free_shop_rerolls", 1}})));
    REQUIRE(h.rc.StartRun("alpha", 4, "alpha_build").ok());
    CHECK(h.rc.RerollShop().code == ErrorCode::WrongPhase);
    ToShop(h.rc, 0.0);
    CHECK(h.rc.Snapshot(0.0).free_shop_rerolls == 1);
    REQUIRE(h.rc.AdjustSupplies(1000, "test").ok());
    // Buy offer 0, reroll, buy offer 0 of the new stock: both purchases go through.
    REQUIRE(h.rc.Purchase(0).ok());
    REQUIRE(h.rc.RerollShop().ok());
    CHECK_FALSE(h.rc.ShopOffers().front().purchased);
    CHECK(h.rc.Snapshot(0.0).free_shop_rerolls == 0);
    CHECK(h.rc.Purchase(0).ok());
    CHECK(h.rc.RerollShop().code == ErrorCode::NotEligible);
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    ToShop(h.rc, 100.0);
    CHECK(h.rc.Snapshot(100.0).free_shop_rerolls == 1);

    test::Harness plain(test::Load(BuildSources(json{{"summary", "none"}})));
    REQUIRE(plain.rc.StartRun("alpha", 4, "alpha_build").ok());
    ToShop(plain.rc, 0.0);
    CHECK(plain.rc.RerollShop().code == ErrorCode::NotEligible);
    CHECK(plain.rc.ShopRestockPrice() == -1);
}

TEST_CASE("the shop's paid new stock comes after the free ones and costs more each time", "[builds]") {
    auto sources = test::EditFixture([](auto&, auto&, auto&, auto&, json& economy) {
        economy["shop"]["restock_price"] = 15;
        economy["shop"]["restock_price_step"] = 10;
    });
    test::Harness h(test::Load(sources));
    REQUIRE(h.rc.StartRun("alpha", 4).ok());
    CHECK(h.rc.ShopRestockPrice() == -1);  // not in the shop
    ToShop(h.rc, 0.0);
    REQUIRE(h.rc.AdjustSupplies(100, "test").ok());
    const std::int64_t before = h.rc.Snapshot(0.0).supplies;
    CHECK(h.rc.ShopRestockPrice() == 15);
    REQUIRE(h.rc.Purchase(0).ok());
    const std::int64_t afterBuy = h.rc.Snapshot(0.0).supplies;
    REQUIRE(h.rc.RerollShop().ok());
    CHECK_FALSE(h.rc.ShopOffers().front().purchased);  // a fresh stock
    CHECK(h.rc.Snapshot(0.0).supplies == afterBuy - 15);
    CHECK(h.rc.Snapshot(0.0).restock_price == 25);
    REQUIRE(h.rc.RerollShop().ok());
    CHECK(h.rc.Snapshot(0.0).supplies == afterBuy - 40);
    REQUIRE(h.rc.AdjustSupplies(-(h.rc.Snapshot(0.0).supplies), "test").ok());
    CHECK(h.rc.RerollShop().code == ErrorCode::InsufficientFunds);
    CHECK(before > afterBuy);
    // A new shop visit starts at the first price again.
    REQUIRE(h.rc.LeaveShop().ok());
    REQUIRE(h.rc.ChooseRoute(0).ok());
    ToShop(h.rc, 100.0);
    CHECK(h.rc.ShopRestockPrice() == 15);
}

TEST_CASE("uncapped weapons keep upgrading past the maximum level", "[builds]") {
    const auto content = test::LoadFixture();
    const EconomyConfig& eco = content->economy();
    const int max = eco.upgrades.max_level;
    REQUIRE_FALSE(UpgradeCost(eco, max).has_value());
    const auto at_max = UpgradeCost(eco, max, true);
    REQUIRE(at_max.has_value());
    const std::int64_t last = eco.upgrades.cost_to_next.back();
    CHECK(*at_max == last + last / 2 * (max - static_cast<int>(eco.upgrades.cost_to_next.size())));
    CHECK(*UpgradeCost(eco, max + 3, true) > *at_max);
    CHECK(UpgradeCost(eco, 1, true) == UpgradeCost(eco, 1));

    // A build with uncapped handguns: the held pistol at the maximum still gets an upgrade offer.
    test::Harness h(test::Load(BuildSources(json{{"uncapped_upgrades", {{"categories", {"handgun"}}}}})));
    REQUIRE(h.rc.StartRun("alpha", 2, "alpha_build").ok());
    WeaponInstance pistol = MakeStartingWeapon("pistol", "max_pistol");
    pistol.level = max;
    REQUIRE(h.rc.DevGrantWeapon(pistol).ok());
    ToShop(h.rc, 0.0);
    const auto offers = h.rc.ShopOffers();
    const auto up = std::find_if(offers.begin(), offers.end(), [](const ShopOffer& o) {
        return o.kind == ShopOfferKind::WeaponUpgrade && o.target_instance_id == "max_pistol";
    });
    REQUIRE(up != offers.end());
    REQUIRE(h.rc.AdjustSupplies(1000, "test").ok());
    REQUIRE(h.rc.Purchase(static_cast<std::size_t>(up - offers.begin())).ok());
    const auto& weapons = h.rc.state().weapons;
    const auto held = std::find_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.instance_id == "max_pistol"; });
    REQUIRE(held != weapons.end());
    CHECK(held->level == max + 1);
}

TEST_CASE("a build's starting weapon starts at its level, with the build's starting items", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"starting_weapon", "shotgun"}, {"starting_weapon_rarity", "uncommon"},
                                                 {"starting_weapon_level", 2}, {"starting_items", {{"0x0203", 20}, {"770", 1}}}})));
    REQUIRE(h.rc.StartRun("alpha", 6, "alpha_build").ok());
    const auto& weapons = h.rc.state().weapons;
    const auto it = std::find_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.base_id == "shotgun"; });
    REQUIRE(it != weapons.end());
    CHECK(it->rarity == Rarity::Uncommon);
    CHECK(it->level == 2);
    const auto grants = h.rc.ConsumeItemGrants();
    const auto has = [&](std::int64_t item, int count) {
        return std::any_of(grants.begin(), grants.end(), [&](const ItemGrant& g) {
            return g.game_item == item && g.count == count && g.source == "build";
        });
    };
    CHECK(has(0x0104, 1));   // the gun
    CHECK(has(0x0203, 20));  // its rounds
    CHECK(has(770, 1));
    // A level past the upgrades' most is held to it (an uncapped one is not).
    test::Harness high(test::Load(BuildSources(json{{"starting_weapon", "shotgun"}, {"starting_weapon_level", 99}})));
    REQUIRE(high.rc.StartRun("alpha", 6, "alpha_build").ok());
    const auto top = std::find_if(high.rc.state().weapons.begin(), high.rc.state().weapons.end(),
                                  [](const WeaponInstance& w) { return w.base_id == "shotgun"; });
    REQUIRE(top != high.rc.state().weapons.end());
    CHECK(top->level == std::max(1, high.rc.content().economy().upgrades.max_level));
}

TEST_CASE("a build's starting weapon is rolled at its rarity", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"starting_weapon", "shotgun"}, {"starting_weapon_rarity", "legendary"}})));
    REQUIRE(h.rc.StartRun("alpha", 6, "alpha_build").ok());
    const auto& weapons = h.rc.state().weapons;
    const auto it = std::find_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.base_id == "shotgun"; });
    REQUIRE(it != weapons.end());
    CHECK(it->rarity == Rarity::Legendary);
    CHECK_FALSE(it->affixes.empty());
    // Queued for the adapter (placed after it trims the game's loadout), not placed at once.
    const auto grants = h.rc.ConsumeItemGrants();
    CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.source == "build"; }));

    // The costume holds the same gun: the adapter swaps the starting weapon to it, and the
    // build's rolled instance stays (one shotgun, still legendary).
    REQUIRE(h.rc.SwapStartingWeapon("shotgun").ok());
    const auto count = std::count_if(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                                     [](const WeaponInstance& w) { return w.base_id == "shotgun"; });
    CHECK(count == 1);
    const auto kept = std::find_if(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                                   [](const WeaponInstance& w) { return w.base_id == "shotgun"; });
    REQUIRE(kept != h.rc.state().weapons.end());
    CHECK(kept->rarity == Rarity::Legendary);
}

TEST_CASE("the second batch of build fields is validated", "[builds]") {
    CHECK(LoadErrors(json{{"name", "Brawler"}, {"icon", "fist"}, {"melee_damage", 2.0}}).empty());
    CHECK(HasError(LoadErrors(json{{"icon", "Fist!"}}), "not a valid name"));
    CHECK(HasError(LoadErrors(json{{"melee_kill_stats", {{"luck", 0.1}}}}), "unknown stat"));
    CHECK(HasError(LoadErrors(json{{"melee_kill_caps", {{"luck", 0.1}}}}), "unknown stat"));
    CHECK(HasError(LoadErrors(json{{"special", {{"kind", "fly"}, {"name", "Fly"}, {"cooldown_seconds", 5}}}}), "unknown special kind"));
    CHECK(HasError(LoadErrors(json{{"special", {{"kind", "dash"}, {"name", "Dash"}}}}), "neither a cooldown"));
    CHECK(HasError(LoadErrors(json{{"extra_weapons", {"shotgun"}}}), "not build_only"));
    CHECK(HasError(LoadErrors(json{{"drops_as", "0x0999"}}), "no loadouts.json equipment"));
    CHECK(LoadErrors(json{{"drops_as", 262}}).empty());  // the fixture's grenade
    CHECK(LoadErrors(json{{"extra_chests", 3}}).empty());
    CHECK_FALSE(LoadErrors(json{{"extra_chests", 9}}).empty());
}

TEST_CASE("a build's extra chests are placed in every arena it plays", "[builds]") {
    // A map with eight chest positions; the economy places 3 per arena (its default).
    auto run = [](const char* skin) {
        ContentSources src = BuildSources(json{{"name", "Locksmith"}, {"chest_keys_exempt", true}, {"extra_chests", 2}});
        src.maps = R"({"schema_version": 1, "maps": [{"id": "m", "name": "M", "stage": 4,
          "points": [[0, 0, 0], [1000, 0, 0]], "roster": [{"class": "uEm10"}],
          "chests": [[1, 0, 0], [2, 0, 0], [3, 0, 0], [4, 0, 0], [5, 0, 0], [6, 0, 0], [7, 0, 0], [8, 0, 0]]}]})";
        test::Harness h(test::Load(src));
        h.rc.SetMapStage(4);
        REQUIRE(h.rc.StartRun("alpha", 3, skin).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        REQUIRE(h.rc.director() != nullptr);
        return h.rc.director()->chests().size();
    };
    CHECK(run("alpha_base") == 3);
    CHECK(run("alpha_build") == 5);
}

TEST_CASE("melee damage applies to melee hits, melee kills add run stats", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"melee_damage", 2.0}, {"melee_kill_stats", {{"damage", 0.1}}}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    HitContext melee;
    melee.now = 1.0;
    melee.is_melee = true;
    CHECK(h.rc.ComputeOutgoingMultiplier(melee).breakdown.build_bonus == Catch::Approx(2.0));
    HitContext shot;
    shot.now = 1.0;
    shot.weapon_id = "pistol";
    CHECK(h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus == 0.0);

    KillEvent bullet;
    bullet.now = 2.0;
    bullet.by_player = true;
    bullet.enemy_id = "e1";
    CHECK(h.rc.OnEnemyKilled(bullet).stat_gained.empty());
    KillEvent punch = bullet;
    punch.enemy_id = "e2";
    punch.was_melee = true;
    const KillOutcome out = h.rc.OnEnemyKilled(punch);
    CHECK(out.stat_gained == "damage");
    CHECK(h.rc.state().stats.damage == Catch::Approx(0.1));
    CHECK(h.rc.state().stats.gains == 1);
    CHECK(h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus == Catch::Approx(0.1));
    CHECK(h.rc.Snapshot(3.0).stats.damage == Catch::Approx(0.1));
}

TEST_CASE("a build's heals are stronger and a big heal starts its buffs", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"heal_mult", 1.5},
                                                 {"heal_buff_fraction", 0.6},
                                                 {"heal_invulnerable_seconds", 5.0},
                                                 {"heal_damage_bonus", 0.3},
                                                 {"heal_damage_seconds", 10.0}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const HealOutcome herb = h.rc.OnPlayerHealed(HealContext{1.0, 200.0, 500.0, 1000.0});
    CHECK(herb.amount == Catch::Approx(300.0));
    CHECK_FALSE(herb.high_tier);
    CHECK_FALSE(h.rc.Invulnerable(1.5));

    const HealOutcome spray = h.rc.OnPlayerHealed(HealContext{2.0, 1000.0, 100.0, 1000.0});
    CHECK(spray.high_tier);
    CHECK(h.rc.Invulnerable(6.9));
    CHECK_FALSE(h.rc.Invulnerable(7.1));
    CHECK(h.rc.ComputeIncoming(IncomingContext{3.0, 200.0, 500.0, 1000.0}).multiplier == 0.0);
    CHECK(h.rc.ComputeIncoming(IncomingContext{8.0, 200.0, 500.0, 1000.0}).multiplier > 0.0);
    HitContext shot;
    shot.now = 5.0;
    CHECK(h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus == Catch::Approx(0.3));
    shot.now = 13.0;
    CHECK(h.rc.ComputeOutgoingMultiplier(shot).breakdown.build_bonus == 0.0);
    CHECK(h.rc.Snapshot(3.0).invulnerable_left == Catch::Approx(4.0));
}

TEST_CASE("keys drop from listed enemies and open chests; a key-exempt build needs none", "[builds]") {
    auto keys = [](json&, json& eco) {
        eco["keys"] = {{"enabled", true}, {"drop_chance", 1.0}, {"classes", {"uEm1"}}, {"max", 3}};
        eco["chests"] = {{"item_chance", 0.0}, {"weapon_chance", 0.0}};
    };
    test::Harness h(test::Load(BuildSourcesWith(json{{"summary", "none"}}, keys)));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto locked = h.rc.OpenChest(1.0);
    REQUIRE(locked.ok());
    CHECK(locked->locked);
    CHECK(locked->supplies == 0);
    CHECK(h.rc.Snapshot(1.0).keys_needed);

    KillEvent dog;
    dog.now = 2.0;
    dog.by_player = true;
    dog.enemy_id = "d";
    dog.enemy_class = "uEm20";
    CHECK_FALSE(h.rc.OnEnemyKilled(dog).key_dropped);
    KillEvent majini = dog;
    majini.enemy_id = "m";
    majini.enemy_class = "uEm10";
    CHECK(h.rc.OnEnemyKilled(majini).key_dropped);
    CHECK(h.rc.state().keys == 1);
    const auto opened = h.rc.OpenChest(3.0);
    REQUIRE(opened.ok());
    CHECK_FALSE(opened->locked);
    CHECK(opened->key_used);
    CHECK(h.rc.state().keys == 0);

    test::Harness jill(test::Load(BuildSourcesWith(json{{"chest_keys_exempt", true}}, keys)));
    REQUIRE(jill.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(jill.rc.BeginArena(0.0).ok());
    const auto free = jill.rc.OpenChest(1.0);
    REQUIRE(free.ok());
    CHECK_FALSE(free->locked);
    CHECK_FALSE(free->key_used);
    CHECK_FALSE(jill.rc.Snapshot(1.0).keys_needed);
}

TEST_CASE("a build's drops_as item comes out of every chest", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"drops_as", 262}})));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    for (int i = 0; i < 5; ++i) {
        const auto chest = h.rc.OpenChest(1.0 + i);
        REQUIRE(chest.ok());
        CHECK(chest->item_id == "grenade");
        CHECK(chest->weapon_id.empty());
    }
}

TEST_CASE("build-only weapons are offered only to the builds that list them", "[builds]") {
    auto gun = [](json& weapons, json&) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "shotgun") w["build_only"] = true;
        }
    };
    const auto content = test::Load(BuildSourcesWith(json{{"extra_weapons", {"shotgun"}}}, gun));
    const CharacterDef* alpha = content->FindCharacter("alpha");
    REQUIRE(alpha != nullptr);
    const CharacterDef with = ApplySkin(*alpha, *FindSkin(*alpha, "alpha_build"));
    const CharacterDef without = ApplySkin(*alpha, *FindSkin(*alpha, "alpha_base"));
    auto offered = [&content](const CharacterDef& character) {
        OfferContext ctx;
        ctx.content = content.get();
        ctx.character = &character;
        std::vector<std::string> ids;
        for (const WeaponBaseDef* w : OfferableWeapons(ctx)) ids.push_back(w->id);
        return ids;
    };
    const auto a = offered(with);
    const auto b = offered(without);
    CHECK(std::count(a.begin(), a.end(), "shotgun") == 1);
    CHECK(std::count(b.begin(), b.end(), "shotgun") == 0);
}

TEST_CASE("a special keeps its cooldown, its arena limit and a dash's invulnerability", "[builds]") {
    const json dash = {{"special", {{"kind", "dash"}, {"name", "Dash"}, {"cooldown_seconds", 3.0}, {"duration_seconds", 0.5}}}};
    test::Harness h(test::Load(BuildSources(dash)));
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    CHECK(h.rc.UseSpecial(0.0).code == ErrorCode::WrongPhase);
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.Special(1.0).ready);
    REQUIRE(h.rc.UseSpecial(1.0).ok());
    CHECK(h.rc.Invulnerable(1.4));
    CHECK_FALSE(h.rc.Invulnerable(1.6));
    CHECK(h.rc.UseSpecial(2.0).code == ErrorCode::NotEligible);
    CHECK(h.rc.Special(2.0).cooldown_left == Catch::Approx(2.0));
    CHECK_FALSE(h.rc.Special(2.0).ready);
    CHECK(h.rc.UseSpecial(4.1).ok());
    // A stronger move recovers longer, and the HUD's total follows it.
    CHECK(h.rc.UseSpecial(7.2, 2.0).ok());
    CHECK(h.rc.Special(8.2).cooldown_total == Catch::Approx(6.0));
    CHECK(h.rc.Special(8.2).cooldown_left == Catch::Approx(5.0));
    CHECK(h.rc.UseSpecial(13.1).code == ErrorCode::NotEligible);
    CHECK(h.rc.UseSpecial(13.3).ok());
    CHECK(h.rc.Special(13.3).cooldown_total == Catch::Approx(3.0));
    CHECK(h.rc.UseSpecial(20.0, 0.0).code == ErrorCode::InvalidArgument);

    // A second special has its own button and cooldown.
    const json two = {{"special", {{"kind", "dash"}, {"name", "Dash"}, {"cooldown_seconds", 3.0}}},
                      {"special_2", {{"kind", "burst"}, {"name", "Burst"}, {"cooldown_seconds", 6.0}, {"duration_seconds", 0.4}}}};
    test::Harness w(test::Load(BuildSources(two)));
    REQUIRE(w.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(w.rc.BeginArena(0.0).ok());
    CHECK(w.rc.Special(1.0, 1).kind == "burst");
    REQUIRE(w.rc.UseSpecial(1.0).ok());
    CHECK(w.rc.Special(1.5, 1).ready);  // the dash's cooldown leaves the burst alone
    REQUIRE(w.rc.UseSpecial(1.5, 1.0, 1).ok());
    CHECK(w.rc.Invulnerable(1.8));
    CHECK(w.rc.Special(4.5).ready);
    CHECK_FALSE(w.rc.Special(4.5, 1).ready);
    CHECK(w.rc.Special(4.5, 1).cooldown_left == Catch::Approx(3.0));
    // A third button is a charm's transformation's own (none here); past the form's seven there is none.
    CHECK(w.rc.UseSpecial(4.5, 1.0, 2).code == ErrorCode::NotEligible);
    CHECK(w.rc.Special(4.5, 2).kind.empty());
    CHECK(w.rc.UseSpecial(4.5, 1.0, kFormSlots).code == ErrorCode::InvalidArgument);

    const json backup = {{"special", {{"kind", "backup"}, {"name", "Backup"}, {"every_arenas", 2}}}};
    test::Harness josh(test::Load(BuildSources(backup)));
    REQUIRE(josh.rc.StartRun("alpha", 5, "alpha_build").ok());
    REQUIRE(josh.rc.BeginArena(0.0).ok());
    CHECK(josh.rc.GiveBackSpecial(0.5).code == ErrorCode::NotEligible);  // nothing used yet
    REQUIRE(josh.rc.UseSpecial(1.0).ok());
    CHECK(josh.rc.UseSpecial(2.0).code == ErrorCode::NotEligible);
    CHECK(josh.rc.Special(2.0).arenas_left == 2);
    double t = 0.0;
    for (int arena = 2; arena <= 3; ++arena) {
        test::KillN(josh.rc, josh.rc.RemainingEnemies(), t + 1.0);
        REQUIRE(josh.rc.CompleteArena(t + 30.0).ok());
        REQUIRE(josh.rc.ContinueToRewards().ok());
        REQUIRE(josh.rc.ChooseReward(0).ok());
        REQUIRE(josh.rc.LeaveShop().ok());
        REQUIRE(josh.rc.ChooseRoute(0).ok());
        t += 100.0;
        REQUIRE(josh.rc.BeginArena(t).ok());
        if (arena == 2) CHECK(josh.rc.UseSpecial(t + 1.0).code == ErrorCode::NotEligible);
    }
    CHECK(josh.rc.Special(t + 1.0).ready);  // arena 3: two arenas after its use
    CHECK(josh.rc.UseSpecial(t + 1.0).ok());
    // The Two Joshes workshop (2026-12-23, "keep his charge"): a call nobody can answer gives its charge back, ready again at
    // once; once only, and a use after it counts as before.
    CHECK(josh.rc.GiveBackSpecial(t + 2.0).ok());
    CHECK(josh.rc.Special(t + 2.0).ready);
    CHECK(josh.rc.Special(t + 2.0).arenas_left == 0);
    CHECK(josh.rc.GiveBackSpecial(t + 2.5).code == ErrorCode::NotEligible);
    CHECK(josh.rc.UseSpecial(t + 3.0).ok());
    CHECK(josh.rc.Special(t + 3.0).arenas_left == 2);
    CHECK(josh.rc.GiveBackSpecial(t + 3.0, 7).code == ErrorCode::InvalidArgument);
}

// MrPatriot's report "Claire Biker Charge Problem" (2026-12-08): "The cooldown keeps ticking even when the game is paused"; the
// user: every ability. The game's pause (RunController::PauseClocks, the adapter's every paused tick) stops each player's
// timers: a recharge, a move still playing, an untouchable window, a heal's damage buff, the kill-streak and after-melee
// windows. One already over stays over (a ready special stays ready). Outside an arena it does nothing.
TEST_CASE("the game's pause stops every player's specials, moves and windows", "[builds]") {
    const json charge = {{"kind", "charge"}, {"name", "Biker Charge"}, {"cooldown_seconds", 10}, {"power", 300}, {"duration_seconds", 0.6}};
    const json build = {{"special", charge},
                        {"special_2", {{"kind", "burst"}, {"name", "Burst"}, {"cooldown_seconds", 6.0}}},
                        {"heal_buff_fraction", 0.3}, {"heal_damage_bonus", 0.5}, {"heal_damage_seconds", 8.0}};
    test::Harness h(test::Load(BuildSources(build)));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.AddSeat("alpha", "alpha_build").ok());  // split screen: player 2's stop too
    h.rc.PauseClocks(0.5, 0.5);                           // no arena yet: nothing
    REQUIRE(h.rc.BeginArena(0.0).ok());
    // Its move plays 0.4 s (until 1.4), its 10 s after that (ready at 11.4); untouchable until 1.6.
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 0.4).ok());
    HealContext heal;
    heal.now = 1.0;
    heal.amount = 500.0;
    heal.hp_max = 1000.0;
    REQUIRE(h.rc.OnPlayerHealed(heal).high_tier);  // the damage buff until 9.0
    KillEvent kill;
    kill.by_player = true;
    kill.was_melee = true;
    kill.now = 1.1;
    h.rc.OnEnemyKilled(kill);
    REQUIRE_FALSE(h.rc.state().kill_records.empty());
    REQUIRE(h.rc.state().last_melee_time.has_value());
    {
        SeatScope two(h.rc, 1);
        REQUIRE(two.ok());
        REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0, 0.4).ok());
    }
    // Paused from 1.2 to 31.2, tick by tick as the adapter tells it (a 60th of a second each).
    double t = 1.2;
    for (int i = 0; i < 1800; ++i) {
        t += 1.0 / 60.0;
        h.rc.PauseClocks(t, 1.0 / 60.0);
    }
    REQUIRE(t == Catch::Approx(31.2));
    const SpecialState playing = h.rc.Special(31.3, 0);
    CHECK(playing.active);  // the move still plays: 0.2 s of it were left
    CHECK(playing.cooldown_left == Catch::Approx(10.0));
    CHECK(h.rc.Special(31.5, 0).cooldown_left == Catch::Approx(9.9).margin(0.01));
    CHECK(h.rc.Invulnerable(31.5));
    CHECK_FALSE(h.rc.Invulnerable(31.7));
    CHECK_FALSE(h.rc.Special(41.3, 0).ready);
    CHECK(h.rc.Special(41.5, 0).ready);
    CHECK(h.rc.Special(31.3, 1).ready);  // never used: ready all along
    CHECK(h.rc.state().damage_buff_until == Catch::Approx(39.0).margin(0.01));
    CHECK(h.rc.state().kill_records.back().time == Catch::Approx(31.1).margin(0.01));
    CHECK(*h.rc.state().last_melee_time == Catch::Approx(31.1).margin(0.01));
    {
        SeatScope two(h.rc, 1);
        REQUIRE(two.ok());
        CHECK_FALSE(h.rc.Special(41.3, 0).ready);
        CHECK(h.rc.Special(41.5, 0).ready);
        CHECK(h.rc.Invulnerable(31.5));
    }
    // Paused once it is ready: still ready, its next use on its own 10 s from then.
    h.rc.PauseClocks(60.0, 5.0);
    CHECK(h.rc.Special(60.0, 0).ready);
    CHECK_FALSE(h.rc.Invulnerable(60.0));  // over before that pause: stays over
    // Out of range: nothing.
    h.rc.PauseClocks(70.0, -1.0);
    h.rc.PauseClocks(7270.0, 7200.0);
    CHECK(h.rc.Special(60.0, 0).ready);
}

TEST_CASE("melee kills raise run stats up to their caps, and the new stats work", "[builds]") {
    // Five melee kills (the fixture arena's budget) for each build.
    auto meleeKills = [](test::Harness& h) {
        REQUIRE(h.rc.StartRun("alpha", 4, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        for (int i = 0; h.rc.RemainingEnemies() > 0 && i < 20; ++i) {
            KillEvent k;
            k.now = 1.0 + i;
            k.by_player = true;
            k.was_melee = true;
            k.enemy_id = "melee" + std::to_string(i);
            h.rc.OnEnemyKilled(k);
        }
    };
    // Speed alone: 0.1, 0.2, then 0.25 (its cap), then no more gains.
    test::Harness speed(test::Load(BuildSources(json{{"melee_kill_stats", {{"move_speed", 0.1}}},
                                                     {"melee_kill_caps", {{"move_speed", 0.25}}}})));
    meleeKills(speed);
    CHECK(speed.rc.state().stats.move_speed == Catch::Approx(0.25));
    CHECK(speed.rc.state().stats.gains == 3);
    // Healing: +20 percent on every heal.
    test::Harness heal(test::Load(BuildSources(json{{"melee_kill_stats", {{"heal", 0.2}}}, {"melee_kill_caps", {{"heal", 0.2}}}})));
    meleeKills(heal);
    CHECK(heal.rc.state().stats.heal == Catch::Approx(0.2));
    HealContext ctx;
    ctx.now = 50.0;
    ctx.amount = 100.0;
    ctx.hp = 100.0;
    ctx.hp_max = 1000.0;
    CHECK(heal.rc.OnPlayerHealed(ctx).amount == Catch::Approx(120.0));
    // Supplies: every gain stays within its cap.
    test::Harness supplies(test::Load(BuildSources(json{{"melee_kill_stats", {{"supplies", 0.25}}},
                                                        {"melee_kill_caps", {{"supplies", 0.5}}}})));
    meleeKills(supplies);
    CHECK(supplies.rc.state().stats.supplies == Catch::Approx(0.5));
    // A stat that reached its cap is never rolled again, even when its steps add up to a hair
    // under it (0.15 three times is 0.44999999999999996): a cap of 0.45 takes three gains, not a
    // fourth of nothing (Excella's healing, 0.05 ten times, rolled once more for +0.00, user
    // playtest 2026-11-07).
    test::Harness exact(test::Load(BuildSources(json{{"melee_kill_stats", {{"defense", 0.15}}},
                                                     {"melee_kill_caps", {{"defense", 0.45}}}})));
    meleeKills(exact);
    CHECK(exact.rc.state().stats.defense == Catch::Approx(0.45));
    CHECK(exact.rc.state().stats.gains == 3);
}

namespace {

// Alpha's build skin (`build`) plus a free style perk for Alpha (`perk`, its id "trait").
ContentSources PerkBuildSources(const json& build, const json& perk) {
    return test::EditFixture([&build, &perk](json& perks, json& weapons, json& characters, json&, json&) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "shotgun") w["game_item"] = 0x0104;
        }
        json p = perk;
        p["id"] = "trait";
        p["name"] = "Trait";
        p["category"] = "style";
        p["rarity"] = "common";
        p["characters"] = json::array({"alpha"});
        if (!p.contains("effects")) p["effects"] = json::array();
        perks["perks"].push_back(p);
        characters["characters"][0]["skins"] = json::array({
            json{{"id", "alpha_base"}, {"name", "Base"}, {"costume_index", 0}},
            json{{"id", "alpha_build"}, {"name", "Build"}, {"costume_index", 1}, {"build", build}},
        });
    });
}

}  // namespace

TEST_CASE("a style perk's build adds to the skin's (a rule with its cost)", "[builds]") {
    const json build = {{"category_damage", {{"handgun", 0.1}}}, {"max_health_mult", 1.5}, {"drops_as", 262}};
    const json perk = {{"build", {{"melee_damage", 1.5}, {"category_damage", {{"handgun", -0.25}}}, {"max_health_mult", 1.2},
                                   {"heal_mult", 0.75}, {"supplies_mult", 0.8}, {"stack_mult", {{"0x0204", 2}}},
                                   {"never_offered", {{"categories", {"shotgun"}}}}, {"drops_as_held_ammo", true},
                                   {"pickup_as", {{"0x0301", "0x0309"}}}, {"break_grabs", true}}}};
    const auto content = test::Load(PerkBuildSources(build, perk));
    int weapons_seen = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.EquipPerk("alpha", "trait").ok());
        REQUIRE(h.rc.StartRun("alpha", seed, "alpha_build").ok());
        const SkinBuild& b = h.rc.state().character.build;
        CHECK(b.melee_damage == Catch::Approx(1.5));
        CHECK(b.category_damage.at("handgun") == Catch::Approx(-0.15));
        CHECK(b.max_health_mult == Catch::Approx(1.8));
        CHECK(b.heal_mult == Catch::Approx(0.75));
        CHECK(b.supplies_mult == Catch::Approx(0.8));
        REQUIRE(b.stack_mult.size() == 1);
        CHECK(b.stack_mult[0] == std::pair<std::int64_t, double>{0x0204, 2.0});
        CHECK_FALSE(b.drops_as_held_ammo);  // the skin's own drops (mines) win
        REQUIRE(b.pickup_as.size() == 1);
        CHECK(b.pickup_as[0] == std::pair<std::int64_t, std::int64_t>{0x0301, 0x0309});
        CHECK(b.break_grabs);
        // Never offered: rewards and the shop leave the shotgun out.
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.RewardOffer()) {
            if (c.kind != RewardKind::Weapon) continue;
            CHECK(c.weapon.base_id != "shotgun");
            ++weapons_seen;
        }
        REQUIRE(h.rc.ChooseReward(0).ok());
        for (const ShopOffer& o : h.rc.ShopOffers()) {
            if (o.kind == ShopOfferKind::Weapon) CHECK(o.weapon.base_id != "shotgun");
        }
    }
    CHECK(weapons_seen == 0);  // the rifle is locked and the pistol held: nothing else to offer
    // Without the perk the skin's build is as it was, and the shotgun is offered.
    test::Harness plain(content);
    REQUIRE(plain.rc.StartRun("alpha", 1, "alpha_build").ok());
    CHECK(plain.rc.state().character.build.max_health_mult == Catch::Approx(1.5));
    CHECK(plain.rc.state().character.build.melee_damage == Catch::Approx(0.0));
    CHECK_FALSE(plain.rc.state().character.build.break_grabs);
    int shotguns = 0;
    for (std::uint64_t seed = 1; seed <= 30; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("alpha", seed, "alpha_build").ok());
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.RewardOffer()) shotguns += c.kind == RewardKind::Weapon && c.weapon.base_id == "shotgun";
    }
    CHECK(shotguns > 0);
}

TEST_CASE("a perk's build is limited to what adds into a run's", "[builds]") {
    const auto errors = [](const json& perk) {
        const auto loaded = Content::LoadFromStrings(PerkBuildSources(json{{"summary", "ok"}}, perk));
        for (const std::string& e : loaded.errors) UNSCOPED_INFO("got: " << e);
        return loaded.errors;
    };
    CHECK(errors(json{{"build", {{"melee_damage", 1.0}}}}).empty());
    CHECK(HasError(errors(json{{"build", {{"special", {{"kind", "dash"}}}}}}), "special"));
    CHECK(HasError(errors(json{{"build", {{"never_offered", {{"ids", {"bazooka"}}}}}}}), "unknown weapon"));
    CHECK(HasError(errors(json{{"build", {{"stack_mult", {{"0x0204", 0.5}}}}}}), "stack_mult"));
    CHECK(HasError(errors(json{{"build", {{"pickup_as", {{"0x0301", "0x0301"}}}}}}), "pickup_as"));
    CHECK(HasError(errors(json{{"effects", json::array()}}), "non-empty"));
}

TEST_CASE("a melee-only kill effect pays for melee kills alone", "[builds]") {
    const json perk = {{"effects", {{{"kind", "supplies_on_kill"}, {"amount", 15}, {"melee_only", true}}}}};
    const auto content = test::Load(PerkBuildSources(json{{"summary", "ok"}}, perk));
    test::Harness h(content);
    REQUIRE(h.rc.EquipPerk("alpha", "trait").ok());
    REQUIRE(h.rc.StartRun("alpha", 3, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    auto kill = [&](std::optional<bool> melee, double t) {
        KillEvent k;
        k.now = t;
        k.by_player = true;
        k.weapon_id = std::string("pistol");
        k.was_melee = melee;
        return h.rc.OnEnemyKilled(k).supplies_awarded;
    };
    const std::int64_t shot = kill(false, 1.0);
    const std::int64_t unknown = kill(std::nullopt, 2.0);
    const std::int64_t melee = kill(true, 3.0);
    CHECK(shot == unknown);
    CHECK(melee == shot + 15);
}

TEST_CASE("a launcher's rounds are offered only while the run holds the launcher", "[builds]") {
    // Rounds for the shotgun only: the run holds the pistol, so no offer has them, and the
    // starting loadout never rolls them.
    ContentSources src = test::FixtureSources();
    json loadouts = json::parse(src.loadouts);
    loadouts["equipment"].push_back(json{{"id", "rounds"}, {"name", "Rounds"}, {"cost", 1}, {"max", 3}, {"game_item", 0x0206},
                                         {"price", 1}, {"bundle", 2}, {"for_weapons", {"shotgun"}}});
    src.loadouts = loadouts.dump();
    const auto content = test::Load(src);
    for (std::uint64_t seed = 1; seed <= 40; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("beta", seed).ok());
        for (const LoadoutItem& item : h.rc.state().loadout.items) CHECK(item.id != "rounds");
        test::ClearArena(h.rc, 0.0);
        REQUIRE(h.rc.ContinueToRewards().ok());
        for (const RewardChoice& c : h.rc.RewardOffer()) CHECK(c.item_id != "rounds");
    }
    json bad = loadouts;
    bad["equipment"].back()["for_weapons"] = json::array({"bazooka"});
    src.loadouts = bad.dump();
    const auto loaded = Content::LoadFromStrings(src);
    CHECK(HasError(loaded.errors, "for_weapons references unknown weapon"));
}

TEST_CASE("a build's shop weapon is in every shop, with no unlock, until the run holds it", "[builds]") {
    // Heavy Metal's Gatling (user playtest 2026-11-04: never seen without its CREDITS unlock).
    // The fixture's rifle needs an unlock: the build's shop sells it anyway, at the build's price.
    const auto content = test::Load(BuildSources(json{{"shop_weapon", "rifle"}, {"shop_weapon_price", 70}}));
    for (std::uint64_t seed = 1; seed <= 20; ++seed) {
        test::Harness h(content);
        REQUIRE(h.rc.StartRun("alpha", seed, "alpha_build").ok());
        ToShop(h.rc, 0.0);
        int rifles = 0;
        std::size_t at = 0;
        for (std::size_t i = 0; i < h.rc.ShopOffers().size(); ++i) {
            const ShopOffer& o = h.rc.ShopOffers()[i];
            if (o.kind != ShopOfferKind::Weapon || o.weapon.base_id != "rifle") continue;
            ++rifles;
            at = i;
            CHECK(o.price == 70);
        }
        REQUIRE(rifles == 1);
        // Bought, it is not offered again.
        REQUIRE(h.rc.AdjustSupplies(200, "test").ok());
        REQUIRE(h.rc.Purchase(at).ok());
        REQUIRE(h.rc.LeaveShop().ok());
        REQUIRE(h.rc.ChooseRoute(0).ok());
        ToShop(h.rc, 200.0);
        for (const ShopOffer& o : h.rc.ShopOffers()) CHECK_FALSE((o.kind == ShopOfferKind::Weapon && o.weapon.base_id == "rifle"));
    }
    CHECK(Content::LoadFromStrings(BuildSources(json{{"shop_weapon", "bazooka"}})).errors.size() > 0);
}

namespace {

// The fewest enemies arena `arena` (1-based) of a run of `length` can field: none on a boss arena (a
// ladder length's last, its own or a shorter one's), the starting route on the first, else the
// smallest budget of the lower tier the run map offers there (routes.cpp: layer d's tiers are the
// d-th and (d+1)-th lowest), with the ladder's growth.
int FewestEnemies(const Content& c, const EconomyConfig::Ladder::Length& length, int arena) {
    const EconomyConfig& eco = c.economy();
    for (const auto* tier : eco.ladder.BossTiers(length.id)) {
        if (tier->arenas == arena) return 0;
    }
    const auto playable = [](const RouteDef& r) { return r.enabled && r.enemy_budget > 0; };
    int budget = 0;
    if (arena == 1) {
        budget = c.FindRoute(eco.run.starting_route)->enemy_budget;
    } else {
        std::set<int> tierSet;
        for (const RouteDef& r : c.routes()) {
            if (playable(r)) tierSet.insert(r.difficulty_tier);
        }
        const std::vector<int> tiers(tierSet.begin(), tierSet.end());
        const int low = tiers[static_cast<std::size_t>(std::min<int>(arena - 2, static_cast<int>(tiers.size()) - 1))];
        budget = 1 << 30;
        for (const RouteDef& r : c.routes()) {
            if (playable(r) && r.difficulty_tier == low) budget = std::min(budget, r.enemy_budget);
        }
    }
    return budget + eco.ladder.budget_per_arena * eco.ladder.Steps(arena);
}

const SkinBuild* ExcellaAmbition(const Content& c) {
    const CharacterDef* excella = c.FindCharacter("excella");
    if (excella == nullptr) return nullptr;
    for (const SkinDef& s : excella->skins) {
        if (s.id == "excella_dress") return &s.build;
    }
    return nullptr;
}

}  // namespace

// Excella's pace (the user, 2026-11-11: "excella is too powerful"): killing every enemy by melee on the
// smallest arenas a run can draw, every stat is full by mid arena 3 of a short run, the start of arena
// 7 of a long one and mid arena 10 of a marathon. Her gains for each length add up to those kills.
TEST_CASE("Excella's stats fill by mid arena 3, the start of arena 7 and mid arena 10", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const SkinBuild* ambition = ExcellaAmbition(c);
    REQUIRE(ambition != nullptr);
    const SkinBuild& build = *ambition;
    const std::vector<std::pair<std::string, double>> fullAt = {{"short", 2.5}, {"long", 6.0}, {"marathon", 9.5}};
    for (const auto& [id, arenas] : fullAt) {
        INFO(id);
        const auto* length = c.economy().ladder.Find(id);
        REQUIRE(length != nullptr);
        const int whole = static_cast<int>(arenas);
        int kills = 0;
        for (int a = 1; a <= whole; ++a) kills += FewestEnemies(c, *length, a);
        if (arenas > whole) kills += FewestEnemies(c, *length, whole + 1) / 2;
        const auto pace = build.melee_kill_gains_by_length.find(id);
        REQUIRE(pace != build.melee_kill_gains_by_length.end());
        int gains = 0;
        for (const auto& [stat, n] : pace->second) gains += n;
        CHECK(gains == kills);
        // Every stat that rises has its gains here, so none fills later or never.
        for (const auto& [stat, step] : build.melee_kill_stats) CHECK(pace->second.count(stat) == 1);
    }
    // The caps: 10 percent under those of 2026-11-07.
    CHECK(build.melee_kill_caps.at("damage") == Catch::Approx(0.9));
    CHECK(build.melee_kill_caps.at("max_health") == Catch::Approx(0.9));
    CHECK(build.melee_kill_caps.at("crit") == Catch::Approx(0.27));
}

// Sheva in Hound Wolf Squad gear (Scorched Earth) starts with a rare flamethrower and a pistol in
// hand (2026-11-11, the user: "get sheva's mod skin a better flamethrower, make it be rare from the
// beggining", "she also starts with an M3, make her start with a pistol").
TEST_CASE("Hound Wolf Sheva starts with a rare flamethrower and a pistol in hand", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    h.rc.SetInstalledModSkins({"sheva_hound_wolf"});
    REQUIRE(h.rc.StartRun("sheva", 3, "sheva_hound_wolf").ok());
    const auto& weapons = h.rc.state().weapons;
    const auto it = std::find_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.base_id == "flamethrower"; });
    REQUIRE(it != weapons.end());
    CHECK(it->rarity == Rarity::Rare);
    CHECK(it->affixes.size() == 2);  // the rare tier's affix count
    // The adapter turns her costume's M3 in hand into its handgun; the run's starting gun is a handgun.
    CHECK(h.rc.state().character.build.pistol_in_hand);
    const WeaponBaseDef* start = r.content->FindWeapon(h.rc.state().loadout.weapon_id);
    REQUIRE(start != nullptr);
    CHECK(start->category == WeaponCategory::Handgun);
    // Fairy Tale Sheva, whose M3 it is, keeps hers.
    test::Harness fairy(r.content, open);
    REQUIRE(fairy.rc.StartRun("sheva", 3, "sheva_fairy_tale").ok());
    CHECK_FALSE(fairy.rc.state().character.build.pistol_in_hand);
    // Business Sheva's costume holds a gun that is not hers (the user, 2026-11-28: "Sheva business take out bow"): the
    // hands take her pistol and the costume's gun goes with the rest of its loadout.
    test::Harness business(r.content, open);
    REQUIRE(business.rc.StartRun("sheva", 3, "sheva_business").ok());
    CHECK(business.rc.state().character.build.pistol_in_hand);
    const WeaponBaseDef* businessStart = r.content->FindWeapon(business.rc.state().loadout.weapon_id);
    REQUIRE(businessStart != nullptr);
    CHECK(businessStart->category == WeaponCategory::Handgun);
    // ...and her own VZ61 beside it, the submachine gun her build is about (the user, 2026-11-28: "shouldn't she start with an smg?").
    const auto& held = business.rc.state().weapons;
    CHECK(std::any_of(held.begin(), held.end(), [](const WeaponInstance& w) { return w.base_id == "vz61"; }));
    // Since 2026-11-30 (the user: "she should only start with the SMG by default, but an upgraded one for starters, maybe a
    // uncomon lv2 VZ", "more ammo for the smg"): the VZ61 alone (the pistol and its rounds go: only_build_weapons), Uncommon
    // at level 2, with 80 rounds of Machine Gun Ammo.
    const SkinBuild& kit = business.rc.state().character.build;
    CHECK(kit.only_build_weapons);
    const auto vz = std::find_if(held.begin(), held.end(), [](const WeaponInstance& w) { return w.base_id == "vz61"; });
    REQUIRE(vz != held.end());
    CHECK(vz->rarity == Rarity::Uncommon);
    CHECK(vz->level == 2);
    const auto grants = business.rc.ConsumeItemGrants();
    CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x0103 && g.source == "build"; }));
    CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x0202 && g.count == 80; }));
}

// Wesker in his RE4 clothes (2026-11-17): a mod skin in S.T.A.R.S. Wesker's slot, his build Mastermind.
TEST_CASE("RE4 Wesker wears S.T.A.R.S. Wesker's slot and starts with a rare Lightning Hawk", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const CharacterDef* wesker = r.content->FindCharacter("wesker");
    REQUIRE(wesker != nullptr);
    const SkinDef* re4 = nullptr;
    const SkinDef* stars = nullptr;
    for (const SkinDef& s : wesker->skins) {
        if (s.id == "wesker_re4") re4 = &s;
        if (s.id == "wesker_stars") stars = &s;
    }
    REQUIRE(re4 != nullptr);
    REQUIRE(stars != nullptr);
    REQUIRE(re4->mod.has_value());
    CHECK(re4->costume_index == stars->costume_index);
    CHECK(re4->build.name == "Mastermind");
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    h.rc.SetInstalledModSkins({"wesker_re4"});
    REQUIRE(h.rc.StartRun("wesker", 5, "wesker_re4").ok());
    const auto& weapons = h.rc.state().weapons;
    const auto hawk = std::find_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.base_id == "l_hawk"; });
    REQUIRE(hawk != weapons.end());
    CHECK(hawk->rarity == Rarity::Rare);
    // Without the mod he cannot wear it.
    test::Harness without(r.content, open);
    CHECK_FALSE(without.rc.StartRun("wesker", 5, "wesker_re4").ok());
}

// Ada Wong (2026-11-17): a character of her own in Sheva's Default, Clubbin and Tribal outfits.
TEST_CASE("Ada Wong wears Sheva's three outfits, each skin with its build", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const CharacterDef* ada = r.content->FindCharacter("ada");
    const CharacterDef* sheva = r.content->FindCharacter("sheva");
    REQUIRE(ada != nullptr);
    REQUIRE(sheva != nullptr);
    CHECK(ada->starting_passive == "ada_butterfly");
    // Each skin on the slot whose archive its mod replaces: the bundle's Cos1 is Assignment, its
    // Cos2 the red dress, and slot 4 (Clubbin') loads Cos2, slot 5 (Tribal) Cos1 (seen in game
    // 2026-11-21: Assignment on slot 4 was the game's Clubbin' Sheva).
    const std::vector<std::pair<std::string, std::string>> slots = {
        {"ada_agent", "sheva_bsaa"}, {"ada_assignment", "sheva_tribal"}, {"ada_red_dress", "sheva_clubbin"}};
    for (const auto& [mine, base] : slots) {
        INFO(mine);
        const SkinDef* a = FindSkin(*ada, mine);
        const SkinDef* b = FindSkin(*sheva, base);
        REQUIRE(a != nullptr);
        REQUIRE(b != nullptr);
        REQUIRE(a->mod.has_value());
        CHECK(a->costume_index == b->costume_index);
        CHECK_FALSE(a->build.name.empty());
    }
    Profile open;
    UnlockEverything(open, *r.content);
    const auto has = [](const RunState& s, const char* base) {
        return std::find_if(s.weapons.begin(), s.weapons.end(), [base](const WeaponInstance& w) { return w.base_id == base; });
    };
    {
        test::Harness h(r.content, open);
        h.rc.SetInstalledModSkins({"ada_agent"});
        REQUIRE(h.rc.StartRun("ada", 7, "ada_agent").ok());
        CHECK(has(h.rc.state(), "px4") != h.rc.state().weapons.end());  // her own gun, a gun of its own
        CHECK(h.rc.state().character.build.pistol_in_hand);
        // ...and it is her pistol, no M92F beside it (MrPatriot, 2026-12-09: "she also has an extra handgun there (M92F)").
        CHECK(h.rc.state().loadout.weapon_id == "px4");
        CHECK(has(h.rc.state(), "m92f") == h.rc.state().weapons.end());
        CHECK(std::count_if(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                            [](const WeaponInstance& w) { return w.base_id == "px4"; }) == 1);
    }
    {
        // A build's gun of another kind leaves the pistol: Assignment's MP5 beside her M92F.
        test::Harness h(r.content, open);
        h.rc.SetInstalledModSkins({"ada_assignment"});
        REQUIRE(h.rc.StartRun("ada", 7, "ada_assignment").ok());
        CHECK(h.rc.state().loadout.weapon_id == "m92f");
        CHECK(has(h.rc.state(), "h_and_k_mp5") != h.rc.state().weapons.end());
    }
    {
        test::Harness h(r.content, open);
        h.rc.SetInstalledModSkins({"ada_red_dress"});
        REQUIRE(h.rc.StartRun("ada", 7, "ada_red_dress").ok());
        const auto rifle = has(h.rc.state(), "psg1");  // RE4's semi-auto rifle, no bow (2026-11-23)
        REQUIRE(rifle != h.rc.state().weapons.end());
        CHECK(rifle->rarity == Rarity::Rare);
        CHECK(has(h.rc.state(), "longbow") == h.rc.state().weapons.end());
        // Her pickups stay what they are; a rifle headshot gives its round back (2026-11-24).
        CHECK_FALSE(h.rc.state().character.build.drops_as_held_ammo);
        CHECK(h.rc.state().character.build.headshot_refund.at("rifle") == Catch::Approx(1.0));
    }
    test::Harness without(r.content, open);
    CHECK_FALSE(without.rc.StartRun("ada", 7, "ada_agent").ok());
}

TEST_CASE("a run length's pace fills every stat on its last gain, never before", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const SkinBuild* ambition = ExcellaAmbition(c);
    REQUIRE(ambition != nullptr);
    const SkinBuild& build = *ambition;
    Profile open;
    UnlockEverything(open, c);
    for (const auto& [id, pace] : build.melee_kill_gains_by_length) {
        INFO(id);
        int total = 0;
        for (const auto& [stat, n] : pace) total += n;
        test::Harness h(r.content, open);
        REQUIRE(h.rc.StartRun("excella", 11, "excella_dress", id).ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        const auto allFull = [&h, &build] {
            for (const auto& [stat, cap] : build.melee_kill_caps) {
                if (h.rc.state().stats.Get(stat) < cap - 1e-9) return false;
            }
            return true;
        };
        for (int i = 0; i <= total; ++i) {
            if (i == total - 1) CHECK_FALSE(allFull());
            KillEvent k;
            k.now = 1.0 + i * 0.01;
            k.by_player = true;
            k.was_melee = true;
            k.enemy_id = "melee" + std::to_string(i);
            h.rc.OnEnemyKilled(k);
        }
        CHECK(allFull());
        CHECK(h.rc.state().stats.gains == total);  // the kill after the last gain raised nothing
        for (const auto& [stat, cap] : build.melee_kill_caps) CHECK(h.rc.state().stats.Get(stat) == Catch::Approx(cap));
    }
    // A pace's stat needs a cap, and its gains are whole numbers.
    CHECK(HasError(LoadErrors(json{{"melee_kill_stats", {{"heal", 0.1}}}, {"melee_kill_gains_by_length", {{"short", {{"heal", 4}}}}}}),
                   "needs a cap"));
    CHECK(HasError(LoadErrors(json{{"melee_kill_stats", {{"heal", 0.1}}},
                                   {"melee_kill_caps", {{"heal", 0.4}}},
                                   {"melee_kill_gains_by_length", {{"short", {{"heal", 2.5}}}}}}),
                   "whole number"));
}

// The tester (the user, 2026-11-22: "can you give me a character just for me, who has infinite rocket
// launcher and infinite machinegun to test bosses and stuff myself"): more starting guns, guns that
// never run out, and a character only an install that asks for it lists.
TEST_CASE("a build's more starting weapons are handed over and its infinite guns are named", "[builds]") {
    CHECK(LoadErrors(json{{"more_starting_weapons", {"shotgun", "rifle"}}, {"infinite_ammo", {{"ids", {"rifle"}}}}}).empty());
    CHECK(HasError(LoadErrors(json{{"more_starting_weapons", {"bazooka"}}}), "more_starting_weapons references unknown weapon"));
    CHECK(HasError(LoadErrors(json{{"infinite_ammo", {{"ids", {"bazooka"}}}}}), "references unknown weapon"));
    CHECK(HasError(LoadErrors(json{{"more_starting_weapons", {"rifle"}}, {"usable_weapons", {{"categories", {"handgun", "shotgun"}}}}}),
                   "not one of the build's usable weapons"));
    auto buildOnly = [](json& weapons, json&) {
        for (json& w : weapons["weapons"]) {
            if (w["id"] == "rifle") w["build_only"] = true;
        }
    };
    const auto missing = Content::LoadFromStrings(BuildSourcesWith(json{{"more_starting_weapons", {"rifle"}}}, buildOnly));
    CHECK(HasError(missing.errors, "build_only and not in the build's extra_weapons"));
    const auto listed = Content::LoadFromStrings(
        BuildSourcesWith(json{{"more_starting_weapons", {"rifle"}}, {"extra_weapons", {"rifle"}}}, buildOnly));
    for (const std::string& e : listed.errors) UNSCOPED_INFO("got: " << e);
    CHECK(listed.errors.empty());

    test::Harness h(test::Load(BuildSources(json{{"more_starting_weapons", {"shotgun", "rifle"}}, {"infinite_ammo", {{"ids", {"rifle"}}}}})));
    REQUIRE(h.rc.StartRun("alpha", 6, "alpha_build").ok());
    const auto& weapons = h.rc.state().weapons;
    auto count = [&weapons](const char* id) { return std::count_if(weapons.begin(), weapons.end(), [id](const WeaponInstance& w) { return w.base_id == id; }); };
    CHECK(count("rifle") == 1);
    CHECK(count("shotgun") == 1);  // once, whether the roll's own gun was the shotgun or not
    if (h.rc.state().loadout.weapon_id != "shotgun") {
        // The shotgun has a game item: queued for the adapter like a build's starting weapon.
        const auto grants = h.rc.ConsumeItemGrants();
        CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.source == "build" && g.game_item == 0x0104; }));
    }
    const SkinBuild& build = h.rc.state().character.build;
    CHECK(build.infinite_ammo.Allows("rifle", "rifle"));
    CHECK_FALSE(build.infinite_ammo.Allows("shotgun", "shotgun"));
    // An empty filter allows every weapon, so an adapter asks whether it lists any first.
    CHECK(SkinBuild{}.infinite_ammo.Empty());
}

TEST_CASE("a tester_only character is listed and playable only when the install asks for it", "[builds]") {
    const auto content = test::Load(test::EditFixture([](json&, json&, json& characters, json&, json&) {
        characters["characters"].push_back(json{{"id", "tester"}, {"name", "Tester"}, {"tester_only", true}, {"starting_weapons", {"pistol"}}});
    }));
    auto listed = [](const RunController& rc) {
        const auto all = rc.Characters();
        return std::any_of(all.begin(), all.end(), [](const CharacterAvailability& a) { return a.id == "tester"; });
    };
    test::Harness off(content);
    CHECK_FALSE(listed(off.rc));
    CHECK_FALSE(off.rc.StartRun("tester", 1).ok());
    test::Harness on(content);
    on.rc.SetTesterCharacters(true);
    CHECK(listed(on.rc));
    CHECK(on.rc.StartRun("tester", 1).ok());
    // A tester's character is never the one a player starts with.
    const auto alone = Content::LoadFromStrings(test::EditFixture([](json&, json&, json& characters, json&, json&) {
        characters["characters"] = json::array({json{{"id", "tester"}, {"name", "Tester"}, {"tester_only", true}, {"starting_weapons", {"pistol"}}}});
    }));
    CHECK(HasError(alone.errors, "no enabled character is unlocked by default"));
}

TEST_CASE("the shipped tester starts with the flamethrower only and picks its gun's element", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const CharacterDef* tester = r.content->FindCharacter("tester");
    REQUIRE(tester != nullptr);
    CHECK(tester->tester_only);
    test::Harness hidden(r.content);
    CHECK_FALSE(hidden.rc.StartRun("tester", 2).ok());
    test::Harness h(r.content);
    h.rc.SetTesterCharacters(true);
    REQUIRE(h.rc.StartRun("tester", 2).ok());
    const SkinBuild& build = h.rc.state().character.build;
    // 2026-11-22, the user: "make my tester character have only the flamethrower".
    CHECK(build.more_starting_weapons == std::vector<std::string>{"flamethrower"});
    CHECK(build.only_build_weapons);
    const auto& weapons = h.rc.state().weapons;
    CHECK(std::count_if(weapons.begin(), weapons.end(), [](const WeaponInstance& w) { return w.base_id == "flamethrower"; }) == 1);
    // Its fuel is never made infinite: the adapter tells the flame is firing by the fuel going down.
    // (An empty filter is "no infinite guns" to the adapter: InfiniteForBuild.)
    CHECK(build.infinite_ammo.Empty());
    // "let me select what element my gun has from the special menu".
    CHECK(build.Special(0).kind == "element_pick");
    REQUIRE(h.rc.TesterSetElement("flamethrower", Element::Shock, true).ok());
    const auto gun = [&]() -> const WeaponInstance& {
        return *std::find_if(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                             [](const WeaponInstance& w) { return w.base_id == "flamethrower"; });
    };
    CHECK(gun().elements == std::vector<Element>{Element::Shock});
    CHECK(gun().element_evolved);
    const auto procs = h.rc.ElementsOf("flamethrower");
    REQUIRE(procs.size() == 1);
    CHECK(procs[0].first == Element::Shock);
    CHECK(procs[0].second);  // Storm
    REQUIRE(h.rc.TesterSetElement("flamethrower", Element::Cryo, false).ok());
    CHECK(gun().elements == std::vector<Element>{Element::Cryo});
    CHECK_FALSE(gun().element_evolved);
    REQUIRE(h.rc.TesterSetElement("flamethrower", std::nullopt, true).ok());
    CHECK(gun().elements.empty());
    CHECK_FALSE(gun().element_evolved);
    CHECK_FALSE(h.rc.TesterSetElement("rocket_launcher", Element::Toxic, false).ok());  // no such gun in the run
    // Anyone else: refused.
    test::Harness other(r.content);
    REQUIRE(other.rc.StartRun("chris", 2).ok());
    CHECK_FALSE(other.rc.TesterSetElement(other.rc.state().weapons.front().base_id, Element::Shock, false).ok());
}

TEST_CASE("the tester picks the gun it holds and its level", "[builds]") {
    // 2026-11-22, the user: "add dev command and something to select what weapon I have so I can test everything".
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    test::Harness h(r.content);
    h.rc.SetTesterCharacters(true);
    REQUIRE(h.rc.StartRun("tester", 2).ok());
    REQUIRE(h.rc.TesterSetElement("flamethrower", Element::Shock, false).ok());
    REQUIRE(h.rc.TesterSetWeapon("grenade_launcher").ok());
    REQUIRE(h.rc.state().weapons.size() == 1);  // that one alone
    CHECK(h.rc.state().weapons.front().base_id == "grenade_launcher");
    CHECK(h.rc.state().weapons.front().level == 1);
    REQUIRE(h.rc.DevSetWeaponLevel("grenade_launcher", 5).ok());
    CHECK(h.rc.state().weapons.front().level == 5);
    CHECK_FALSE(h.rc.DevSetWeaponLevel("grenade_launcher", 6).ok());  // past the economy's maximum
    CHECK_FALSE(h.rc.DevSetWeaponLevel("grenade_launcher", 0).ok());
    CHECK_FALSE(h.rc.DevSetWeaponLevel("flamethrower", 3).ok());      // no longer the run's
    // The same gun picked again keeps its level; a gun that is no game weapon is refused.
    REQUIRE(h.rc.TesterSetWeapon("grenade_launcher").ok());
    CHECK(h.rc.state().weapons.front().level == 5);
    CHECK_FALSE(h.rc.TesterSetWeapon("no_such_gun").ok());
    CHECK(h.rc.state().weapons.front().base_id == "grenade_launcher");
    // Anyone else: no pick (the level is a dev command, any run).
    test::Harness other(r.content);
    REQUIRE(other.rc.StartRun("chris", 2).ok());
    CHECK_FALSE(other.rc.TesterSetWeapon("gatling").ok());
    const std::string pistol = other.rc.state().weapons.front().base_id;
    REQUIRE(other.rc.DevSetWeaponLevel(pistol, 3).ok());
    CHECK(other.rc.state().weapons.front().level == 3);
}

// Safari Chris (the user, 2026-11-23: "safari chris should pick only change mines from grenades and stuff, also
// when bought from shop or given by chest, but should get ammo"): grenades become bombs wherever they come from,
// and nothing else does.
TEST_CASE("Safari Chris's grenades are bombs wherever they come from, and nothing else is", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const CharacterDef* chris = r.content->FindCharacter("chris");
    REQUIRE(chris != nullptr);
    const SkinDef* safari = FindSkin(*chris, "chris_safari");
    REQUIRE(safari != nullptr);
    const SkinBuild& b = safari->build;
    CHECK(b.drops_as < 0);  // ammo and the rest stay what they are
    CHECK(b.items_as.size() == 3);
    CHECK(b.mine_damage > 0.0);
    CHECK(b.mine_blast_m > 0.0);
    CHECK(std::count(b.stack_max.begin(), b.stack_max.end(), std::pair<std::int64_t, int>{0x010A, 10}) == 1);

    // The shop, rewards and chests take their items from OfferableItems: bombs in the grenades' place.
    const Capabilities caps = Capabilities::All();
    OfferContext ctx;
    ctx.content = r.content.get();
    ctx.capabilities = &caps;
    const auto has = [](const std::vector<const EquipmentDef*>& items, std::int64_t item) {
        return std::any_of(items.begin(), items.end(), [item](const EquipmentDef* e) { return e->game_item == item; });
    };
    const auto plain = OfferableItems(ctx);
    CHECK(has(plain, 0x0106));
    ctx.build = &b;
    const auto items = OfferableItems(ctx);
    CHECK_FALSE(has(items, 0x0106));
    CHECK_FALSE(has(items, 0x0107));
    CHECK_FALSE(has(items, 0x0108));
    CHECK(has(items, 0x010A));
    CHECK(std::count_if(items.begin(), items.end(), [](const EquipmentDef* e) { return e->game_item == 0x010A; }) == 1);
    CHECK(has(items, 0x0201));  // handgun rounds stay rounds
    CHECK(items.size() + 3 >= plain.size());

    // A perk's grenades too (Grenade Pouch: two at the run's start).
    Profile open;
    UnlockEverything(open, *r.content);
    test::Harness h(r.content, open);
    REQUIRE(h.rc.EquipPerk("chris", "supply_grenades").ok());
    REQUIRE(h.rc.StartRun("chris", 5, "chris_safari").ok());
    const auto& grants = h.rc.state().item_grants;
    CHECK(std::none_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x0106; }));
    CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x010A && g.count == 2; }));
}

TEST_CASE("items_as is checked when loaded", "[builds]") {
    CHECK(HasError(LoadErrors(json{{"items_as", {{"263", "0x0999"}}}}), "items_as gives a game item no loadouts.json equipment"));
    CHECK(HasError(LoadErrors(json{{"items_as", {{"263", 263}}}}), "must name another game item id"));
    CHECK(HasError(LoadErrors(json{{"mine_blast_fraction", 2.0}}), "mine_blast_fraction"));
    CHECK(LoadErrors(json{{"items_as", {{"263", 262}}}, {"mine_damage", 0.5}, {"mine_blast_m", 2.5}, {"mine_blast_fraction", 0.6}}).empty());
}

// Safari Chris's own bombs, his guns weaker, explosions on him halved (the user, 2026-11-23: "he should also get
// less damage from explosions and some way to generate mines, also he should deal less damage from other weapon types").
TEST_CASE("Safari Chris makes a bomb every 8 kills, takes half from explosions, and his guns are weaker", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const SkinDef* safari = FindSkin(*r.content->FindCharacter("chris"), "chris_safari");
    REQUIRE(safari != nullptr);
    const SkinBuild& b = safari->build;
    CHECK(b.kill_item == 0x010A);
    CHECK(b.kill_item_every == 8);
    CHECK(b.explosion_damage_mult == Catch::Approx(0.5));
    for (const char* gun : {"handgun", "shotgun", "smg", "machine_gun", "rifle", "magnum", "bow", "launcher", "flamethrower"}) {
        INFO(gun);
        const auto it = b.category_damage.find(gun);
        REQUIRE(it != b.category_damage.end());
        CHECK(it->second == Catch::Approx(-0.25));
    }
    CHECK(b.category_damage.find("melee") == b.category_damage.end());  // kicks and the knife as they were
}

TEST_CASE("a build's kill_item comes every so many of the player's kills", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"kill_item", 262}, {"kill_item_every", 2}, {"kill_item_amount", 3}})));
    REQUIRE(h.rc.StartRun("alpha", 4, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    const auto given = [&h] {
        const auto& grants = h.rc.state().item_grants;
        return std::count_if(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 262 && g.count == 3 && g.source == "build"; });
    };
    for (int i = 0; i < 4; ++i) {
        KillEvent k;
        k.now = 1.0 + i;
        k.by_player = true;
        k.enemy_id = "kill" + std::to_string(i);
        h.rc.OnEnemyKilled(k);
        CHECK(given() == (i + 1) / 2);
    }
    KillEvent other;  // a kill that is no player's counts for nothing
    other.now = 9.0;
    other.by_player = false;
    other.enemy_id = "other";
    h.rc.OnEnemyKilled(other);
    CHECK(given() == 2);
    CHECK(HasError(LoadErrors(json{{"kill_item", 262}}), "kill_item and kill_item_every go together"));
    CHECK(HasError(LoadErrors(json{{"kill_item", "0x0999"}, {"kill_item_every", 3}}), "kill_item names a game item no loadouts.json equipment"));
    CHECK(HasError(LoadErrors(json{{"explosion_damage_mult", 1.5}}), "explosion_damage_mult"));
}

// The user's better starts (the Character Workshop page, 2026-11-30): twelve skins start with their build's gun upgraded or
// alone, with rounds, healing items or Naira.
TEST_CASE("the better starts as shipped: guns, rounds, items and Naira from the first arena", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    const auto start = [&](const char* character, const char* skin, std::uint64_t seed = 3) {
        auto h = std::make_unique<test::Harness>(r.content, open);
        REQUIRE(h->rc.StartRun(character, seed, skin).ok());
        return h;
    };
    const auto weapon = [](const RunState& s, std::string_view id) -> const WeaponInstance* {
        const auto it = std::find_if(s.weapons.begin(), s.weapons.end(), [&](const WeaponInstance& w) { return w.base_id == id; });
        return it == s.weapons.end() ? nullptr : &*it;
    };
    const auto granted = [](RunController& rc, std::int64_t item, int count) {
        const auto grants = rc.ConsumeItemGrants();
        return std::any_of(grants.begin(), grants.end(), [&](const ItemGrant& g) { return g.game_item == item && g.count == count; });
    };
    {
        auto warrior = start("chris", "chris_warrior");
        const auto* ithaca = weapon(warrior->rc.state(), "ithaca_m37");
        REQUIRE(ithaca != nullptr);
        CHECK(ithaca->rarity == Rarity::Uncommon);
        CHECK(warrior->rc.state().character.build.only_build_weapons);
        CHECK(granted(warrior->rc, 0x0203, 20));
    }
    {
        // 200 Naira more than BSAA Sheva starts with.
        auto bsaa = start("sheva", "sheva_bsaa");
        auto clubbin = start("sheva", "sheva_clubbin");
        CHECK(clubbin->rc.state().supplies.balance() - bsaa->rc.state().supplies.balance() == 200);
    }
    {
        auto tribal = start("sheva", "sheva_tribal");
        const auto* bow = weapon(tribal->rc.state(), "longbow");
        REQUIRE(bow != nullptr);
        CHECK(bow->level == 2);
        CHECK(tribal->rc.state().character.build.only_build_weapons);
    }
    {
        // Midnight Wesker's P8 is level 2 whichever gun his loadout rolls (the P8 itself, or another beside it).
        for (std::uint64_t seed = 1; seed <= 6; ++seed) {
            auto wesker = start("wesker", "wesker_midnight", seed);
            const auto* p8 = weapon(wesker->rc.state(), "h_and_k_p8");
            REQUIRE(p8 != nullptr);
            CHECK(p8->level == 2);
            CHECK(granted(wesker->rc, 0x0201, 50));
        }
    }
    {
        auto rebecca = start("rebecca", "rebecca_stars");
        const auto grants = rebecca->rc.ConsumeItemGrants();
        CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x0304 && g.count == 1; }));
        CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x0305 && g.count == 2; }));
    }
    {
        auto josh = start("josh", "josh_bsaa");
        const auto* sig = weapon(josh->rc.state(), "sig556");
        REQUIRE(sig != nullptr);
        CHECK(sig->rarity == Rarity::Uncommon);
        CHECK(sig->level == 2);
    }
    CHECK(HasError(LoadErrors(json{{"starting_supplies", -5}}), "starting_supplies"));
}

// ---- The skins round of 2026-11-30 (the user's Skin Workshop picks) ----
TEST_CASE("the skins round's build rules are validated", "[builds]") {
    CHECK(LoadErrors(json{{"melee_execute_below", 0.5}, {"melee_kill_heal", 0.05}, {"clear_items", {{"0x0106", 1}}},
                          {"kill_supplies", 50}, {"shop_price_mult", 0.8},
                          {"chain_items", json::array({json{{"at", 10}, {"item", "0x0106"}, {"amount", 1}}})},
                          {"overcharge", {{"every", 10}, {"damage", 600}, {"width_m", 1.2}, {"range_m", 30}}}})
              .empty());
    CHECK(HasError(LoadErrors(json{{"melee_execute_below", 1.5}}), "melee_execute_below"));
    CHECK(HasError(LoadErrors(json{{"melee_kill_heal", -0.1}}), "melee_kill_heal"));
    CHECK(HasError(LoadErrors(json{{"clear_items", {{"grenade", 1}}}}), "clear_items"));
    CHECK(HasError(LoadErrors(json{{"kill_supplies", -5}}), "kill_supplies"));
    CHECK(HasError(LoadErrors(json{{"shop_price_mult", 0.0}}), "shop_price_mult"));
    CHECK(HasError(LoadErrors(json{{"chain_items", json::array({json{{"at", 1}, {"item", "0x0106"}}})}}), "at"));
    CHECK(HasError(LoadErrors(json{{"chain_items", json::array({json{{"at", 5}, {"item", "none"}}})}}), "chain_items"));
    CHECK(HasError(LoadErrors(json{{"overcharge", {{"every", 0}, {"damage", 600}}}}), "every"));
    CHECK(HasError(LoadErrors(json{{"overcharge", {{"every", 10}}}}), "damage"));
}

namespace {
// The score climb on (its chain), for Mr. Death's chain items.
ContentSources ScoreBuildSources(const json& build) {
    return BuildSourcesWith(build, [](json&, json& economy) { economy["rating"]["score"] = {{"enabled", true}, {"chain_seconds", 3.5}}; });
}
int Granted(const RunController& rc, std::int64_t item) {
    int n = 0;
    for (const ItemGrant& g : rc.state().item_grants) n += g.game_item == item ? g.count : 0;
    return n;
}
}  // namespace

TEST_CASE("Mr. Death's kill chains pay their steps, once a chain", "[builds]") {
    // The fixture's first arena has 5 kills.
    test::Harness h(test::Load(ScoreBuildSources(
        json{{"chain_items", json::array({json{{"at", 2}, {"item", "0x0106"}, {"amount", 2}}, json{{"at", 3}, {"item", "0x0304"}}})}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    test::KillN(h.rc, 1, 1.0);
    CHECK(Granted(h.rc, 0x0106) == 0);
    test::KillN(h.rc, 1, 1.1);  // the chain's second kill
    CHECK(Granted(h.rc, 0x0106) == 2);
    test::KillN(h.rc, 1, 1.2);  // its third
    CHECK(Granted(h.rc, 0x0304) == 1);
    test::KillN(h.rc, 2, 20.0);  // a new chain: its second pays again
    CHECK(Granted(h.rc, 0x0106) == 4);
    CHECK(Granted(h.rc, 0x0304) == 1);
    // Without the score climb there is no chain, and nothing.
    test::Harness off(test::Load(BuildSourcesWith(json{{"chain_items", json::array({json{{"at", 2}, {"item", "0x0106"}}})}},
                                                  [](json&, json& economy) { economy["rating"]["score"] = {{"enabled", false}}; })));
    REQUIRE(off.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(off.rc.BeginArena(0.0).ok());
    test::KillN(off.rc, 4, 1.0);
    CHECK(Granted(off.rc, 0x0106) == 0);
}

TEST_CASE("Piers's Overcharge charges every so many kills and is spent by the next gun hit", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"overcharge", {{"every", 3}, {"damage", 500}}}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    test::KillN(h.rc, 2, 1.0);
    CHECK_FALSE(h.rc.Overcharged());
    test::KillN(h.rc, 1, 2.0);
    CHECK(h.rc.Overcharged());
    test::KillN(h.rc, 5, 3.0);  // charged: kills meanwhile do not count toward the next
    CHECK(h.rc.Overcharged());
    CHECK(h.rc.UseOvercharge(4.0));
    CHECK_FALSE(h.rc.Overcharged());
    CHECK_FALSE(h.rc.UseOvercharge(4.1));
    test::KillN(h.rc, 3, 5.0);
    CHECK(h.rc.Overcharged());
}

TEST_CASE("a melee kill heals Femme Fatale's share; Soldier of Fortune pays Naira a kill", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"melee_kill_heal", 0.05}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    KillEvent melee;
    melee.now = 1.0;
    melee.by_player = true;
    melee.was_melee = true;
    CHECK(h.rc.OnEnemyKilled(melee).heal_fraction_queued == Catch::Approx(0.05));
    KillEvent gun = melee;
    gun.now = 2.0;
    gun.was_melee = false;
    CHECK(h.rc.OnEnemyKilled(gun).heal_fraction_queued == 0.0);

    auto paid = [](const json& build) {
        test::Harness k(test::Load(BuildSources(build)));
        REQUIRE(k.rc.StartRun("alpha", 9, "alpha_build").ok());
        REQUIRE(k.rc.BeginArena(0.0).ok());
        return test::KillN(k.rc, 1, 1.0).supplies_awarded;
    };
    CHECK(paid(json{{"kill_supplies", 50}}) == paid(json{{"summary", "none"}}) + 50);
}

TEST_CASE("RE6 Chris's clear items come on every arena clear", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"clear_items", {{"0x0106", 1}}}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    test::ClearArena(h.rc, 0.0);
    CHECK(Granted(h.rc, 0x0106) == 1);
}

TEST_CASE("the shop's prices follow the build's shop_price_mult", "[builds]") {
    auto prices = [](const json& build) {
        test::Harness h(test::Load(BuildSources(build)));
        REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
        ToShop(h.rc, 0.0);
        std::vector<std::int64_t> out;
        for (const ShopOffer& o : h.rc.state().shop_offers) out.push_back(o.price);
        return out;
    };
    const auto plain = prices(json{{"summary", "none"}});
    const auto cheap = prices(json{{"shop_price_mult", 0.5}});
    REQUIRE(plain.size() == cheap.size());
    REQUIRE_FALSE(plain.empty());
    for (std::size_t i = 0; i < plain.size(); ++i) {
        if (plain[i] <= 0) continue;
        CHECK(cheap[i] == std::max<std::int64_t>(1, std::llround(static_cast<double>(plain[i]) * 0.5)));
    }
}

TEST_CASE("a style perk's new rules join the run's build, its special on the first free button", "[builds]") {
    SkinBuild run;
    SkinBuild perk;
    perk.melee_execute_below = 0.5;
    perk.melee_kill_heal = 0.05;
    perk.kill_supplies = 50;
    perk.shop_price_mult = 0.8;
    perk.clear_items = {{0x0106, 1}};
    perk.chain_items = {SkinBuild::ChainItem{10, 0x0106, 1}};
    perk.overcharge.every = 10;
    perk.overcharge.damage = 600;
    perk.special.kind = "arm_sweep";
    ApplyPerkBuild(run, perk);
    CHECK(run.melee_execute_below == 0.5);
    CHECK(run.melee_kill_heal == Catch::Approx(0.05));
    CHECK(run.kill_supplies == 50);
    CHECK(run.shop_price_mult == Catch::Approx(0.8));
    CHECK(run.clear_items.size() == 1);
    CHECK(run.chain_items.size() == 1);
    CHECK(run.overcharge.every == 10);
    CHECK(run.special.kind == "arm_sweep");
    // A skin with its own special: the perk's goes on the second button; with both taken, nowhere.
    SkinBuild dasher;
    dasher.special.kind = "dash";
    ApplyPerkBuild(dasher, perk);
    CHECK(dasher.special.kind == "dash");
    CHECK(dasher.special_2.kind == "arm_sweep");
    SkinBuild full = dasher;
    SkinBuild other;
    other.special.kind = "burst";
    ApplyPerkBuild(full, other);
    CHECK(full.special_2.kind == "arm_sweep");
}

// ---- Skins round 1, its characters and skins (the user's Skin Workshop answers, 2026-11-30) ----

TEST_CASE("Krauser's arrows come back by melee kills and arena clears, not by gun kills", "[builds]") {
    test::Harness h(test::Load(BuildSources(json{{"bow_arrows", {{"start", 30}, {"max", 60}, {"per_melee_kill", 2}, {"per_clear", 10}}}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    CHECK(h.rc.state().character.build.bow_arrows.start == 30);
    KillEvent melee;
    melee.now = 1.0;
    melee.by_player = true;
    melee.was_melee = true;
    CHECK(h.rc.OnEnemyKilled(melee).arrows == 2);
    KillEvent gun = melee;
    gun.now = 2.0;
    gun.was_melee = false;
    CHECK(h.rc.OnEnemyKilled(gun).arrows == 0);
    KillEvent theirs = melee;  // the partner's or the arena's own: none
    theirs.now = 3.0;
    theirs.by_player = false;
    CHECK(h.rc.OnEnemyKilled(theirs).arrows == 0);
    CHECK(h.rc.ConsumeArrows() == 2);
    CHECK(h.rc.ConsumeArrows() == 0);
    // A clear (its kills by gun): the clear's arrows only.
    test::Harness clear(test::Load(BuildSources(json{{"bow_arrows", {{"start", 30}, {"max", 60}, {"per_melee_kill", 2}, {"per_clear", 10}}}})));
    REQUIRE(clear.rc.StartRun("alpha", 9, "alpha_build").ok());
    test::ClearArena(clear.rc, 0.0);
    CHECK(clear.rc.ConsumeArrows() == 10);
    // A build without arrows earns none.
    test::Harness plain(test::Load(BuildSources(json{{"summary", "none"}})));
    REQUIRE(plain.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(plain.rc.BeginArena(0.0).ok());
    CHECK(plain.rc.OnEnemyKilled(melee).arrows == 0);
    test::Harness plainClear(test::Load(BuildSources(json{{"summary", "none"}})));
    REQUIRE(plainClear.rc.StartRun("alpha", 9, "alpha_build").ok());
    test::ClearArena(plainClear.rc, 0.0);
    CHECK(plainClear.rc.ConsumeArrows() == 0);
}

TEST_CASE("a kill refill with categories comes only from those guns' kills", "[builds]") {
    auto refill = [](const json& categories) {
        json kr = {{"chance", 1.0}, {"fraction", 0.05}};
        if (!categories.is_null()) kr["categories"] = categories;
        test::Harness h(test::Load(BuildSources(json{{"kill_refill", kr}})));
        REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
        REQUIRE(h.rc.BeginArena(0.0).ok());
        KillEvent kill;
        kill.now = 1.0;
        kill.by_player = true;
        kill.was_melee = false;
        kill.weapon_id = "pistol";  // every run's first gun, a handgun
        return h.rc.OnEnemyKilled(kill).refill_fraction;
    };
    CHECK(refill(json()) == Catch::Approx(0.05));
    CHECK(refill(json::array({"handgun"})) == Catch::Approx(0.05));
    CHECK(refill(json::array({"shotgun"})) == 0.0);
}

TEST_CASE("Regeneration heals after the quiet time, never past its cap", "[builds]") {
    SkinBuild::Regen r;
    r.after_seconds = 5.0;
    r.per_second = 0.02;
    r.cap = 0.8;
    CHECK(RegenHeal(r, 4.9, 1.0, 0.5) == 0.0);                   // hurt too lately
    CHECK(RegenHeal(r, 5.0, 1.0, 0.5) == Catch::Approx(0.02));   // 2 percent a second
    CHECK(RegenHeal(r, 9.0, 0.5, 0.5) == Catch::Approx(0.01));
    CHECK(RegenHeal(r, 9.0, 1.0, 0.79) == Catch::Approx(0.01));  // up to the cap only
    CHECK(RegenHeal(r, 9.0, 1.0, 0.8) == 0.0);
    CHECK(RegenHeal(r, 9.0, 1.0, 0.95) == 0.0);  // above it (a herb): nothing taken away
    SkinBuild::Regen none;
    CHECK(RegenHeal(none, 60.0, 1.0, 0.1) == 0.0);
}

TEST_CASE("the round's arrows, regeneration and refill guns are validated", "[builds]") {
    CHECK(LoadErrors(json{{"bow_arrows", {{"start", 30}, {"max", 60}, {"per_melee_kill", 2}, {"per_clear", 10}}},
                          {"regen", {{"after_seconds", 5}, {"per_second", 0.02}, {"cap", 0.8}}},
                          {"kill_refill", {{"chance", 0.5}, {"fraction", 0.05}, {"categories", {"shotgun"}}}}})
              .empty());
    CHECK(HasError(LoadErrors(json{{"bow_arrows", {{"start", 30}, {"max", 10}}}}), "at least its start"));
    CHECK(HasError(LoadErrors(json{{"bow_arrows", {{"start", -1}}}}), "start"));
    CHECK(HasError(LoadErrors(json{{"bow_arrows", {{"max", 20}}}}), "a way to get arrows"));
    CHECK(HasError(LoadErrors(json{{"bow_arrows", {{"quiver", 3}}}}), "quiver"));
    CHECK(HasError(LoadErrors(json{{"regen", {{"after_seconds", 5}}}}), "per_second"));
    CHECK(HasError(LoadErrors(json{{"regen", {{"per_second", 0.02}, {"cap", 1.5}}}}), "regen cap"));
    CHECK(HasError(LoadErrors(json{{"kill_refill", {{"chance", 0.5}, {"fraction", 0.05}, {"categories", {"lasers"}}}}}),
                   "unknown weapon category"));
}

TEST_CASE("a mod's page is a Nexus Mods page or a thread of the RE5 modding forum, nothing else", "[builds]") {
    CHECK(AllowedModPage("https://www.nexusmods.com/residentevil5goldedition/mods/24"));
    CHECK(AllowedModPage("https://residentevilmodding.boards.net/thread/11134/completed-sherry-asia-edonia-monitor"));
    CHECK_FALSE(AllowedModPage("https://www.nexusmods.com/"));  // a page, not the site
    CHECK_FALSE(AllowedModPage("http://www.nexusmods.com/residentevil5goldedition/mods/24"));
    CHECK_FALSE(AllowedModPage("https://residentevilmodding.boards.net.example.com/thread/1"));
    CHECK_FALSE(AllowedModPage("https://drive.google.com/file/d/1"));
    CHECK_FALSE(AllowedModPage("file:///C:/Windows/System32/calc.exe"));
}

TEST_CASE("a perk's arrows and chest keys join the run's build", "[builds]") {
    SkinBuild run;
    run.bow_arrows = {30, 60, 2, 10};
    SkinBuild knife;
    knife.bow_arrows.per_melee_kill = 2;
    knife.chest_keys_exempt = true;
    knife.regen.per_second = 0.02;
    knife.regen.cap = 0.8;
    ApplyPerkBuild(run, knife);
    CHECK(run.bow_arrows.start == 30);
    CHECK(run.bow_arrows.max == 60);
    CHECK(run.bow_arrows.per_melee_kill == 4);
    CHECK(run.bow_arrows.per_clear == 10);
    CHECK(run.chest_keys_exempt);
    CHECK(run.regen.per_second == Catch::Approx(0.02));  // Sherry's trait is a perk
    CHECK(run.regen.cap == Catch::Approx(0.8));
}

TEST_CASE("skins round 1 as shipped: HUNK, Claire, Krauser, Piers and four more skins", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const auto character = [&](std::string_view id) -> const CharacterDef* {
        for (const CharacterDef& c : r.content->characters()) {
            if (c.id == id) return &c;
        }
        return nullptr;
    };
    const auto skin = [&](std::string_view cid, std::string_view sid) -> const SkinDef* {
        const CharacterDef* c = character(cid);
        if (c == nullptr) return nullptr;
        for (const SkinDef& s : c->skins) {
            if (s.id == sid) return &s;
        }
        return nullptr;
    };
    // Each skin: its costume slot, its build's name, its mod's archive and size.
    struct Want {
        const char* character;
        const char* skin;
        int costume;
        const char* build;
        const char* file;
        std::int64_t size;
    };
    const Want wants[] = {
        {"hunk", "hunk_re2r", 2, "Fourth Survivor", "uPl00ChrisCos2.arc", 12244277},
        {"hunk", "hunk_death", 14, "Grim Reaper", "uPl00ChrisCos3.arc", 10141543},
        {"claire", "claire_degeneration", 3, "Harvardville", "uPl01ShebaNormal.arc", 30732563},
        {"claire", "claire_ultimate", 6, "Rockfort Island", "uPl02JillCos1.arc", 30230715},
        {"claire", "claire_ultimate_two", 7, "Shotgun Rush", "uPl02JillCos2.arc", 28805647},
        {"krauser", "krauser_face_paint", 5, "Soldier of Fortune", "uPl01ShebaCos1.arc", 52204007},
        {"piers", "piers_asia", 16, "Anti-Materiel", "uPl06BarryNormal.arc", 17070682},  // the Piers Nivans Pack over Barry (2026-12-02)
        {"ada", "ada_damnation", 11, "Femme Fatale", "uPl01ShebaCos4.arc", 78571440},
        {"chris", "chris_gunslinger", 1, "High Noon", "uPl00ChrisCos1.arc", 10267411},
        {"chris", "chris_re6", 2, "Alpha Team", "uPl00ChrisCos2.arc", 31573734},
        {"sheva", "sheva_andf", 3, "Home Guard", "uPl01ShebaNormal.arc", 9321471},
        // Sherry's three looks (the user added the forum's downloads, 2026-11-30).
        {"sherry", "sherry_asia", 6, "Field Agent", "uPl02JillCos1.arc", 15533987},
        {"sherry", "sherry_edonia", 7, "Edonia Breakout", "uPl02JillCos2.arc", 17840725},
        {"sherry", "sherry_monitor", 6, "Under Watch", "uPl02JillCos1.arc", 20139390},
        {"sherry", "sherry_schoolgirl", 7, "Hall Pass", "uPl02JillCos2.arc", 13569666},
    };
    for (const Want& w : wants) {
        INFO(w.skin);
        const SkinDef* s = skin(w.character, w.skin);
        REQUIRE(s != nullptr);
        CHECK(s->costume_index == w.costume);
        CHECK(s->build.name == w.build);
        REQUIRE(s->mod);
        REQUIRE_FALSE(s->mod->files.empty());
        CHECK(s->mod->files.front().name == w.file);
        CHECK(s->mod->files.front().Accepts(w.size));
    }
    // The variants each mod page offers.
    CHECK(skin("hunk", "hunk_death")->mod->files.front().Accepts(19558000));
    CHECK(skin("hunk", "hunk_death")->mod->files.front().Accepts(10269463));
    CHECK(skin("chris", "chris_gunslinger")->mod->files.front().Accepts(10267413));
    CHECK(skin("krauser", "krauser_face_paint")->mod->files.front().Accepts(52203751));
    CHECK(skin("krauser", "krauser_face_paint")->mod->files.size() == 3);  // his knife and bow too
    // The voices each brings, read from its own folder.
    CHECK(skin("krauser", "krauser_face_paint")->mod->folders == std::vector<std::string>{"sound\\dlc_characters\\krauser"});
    CHECK(skin("claire", "claire_ultimate")->mod->folders == std::vector<std::string>{"sound\\dlc_characters\\clredfield"});
    CHECK(skin("ada", "ada_damnation")->mod->folders == std::vector<std::string>{"sound\\dlc_characters\\adawong"});
    CHECK(skin("hunk", "hunk_death")->mod->folders == std::vector<std::string>{"sound\\bgm\\oto\\emo_voice"});
    // How each is earned (the user's picks; Claire's Ultimate and Mr. Death's runs were left to me).
    CHECK(character("hunk")->unlock.kind == ChallengeKind::TotalKills);
    CHECK(character("hunk")->unlock.count == 1000);
    CHECK(character("claire")->unlock.kind == ChallengeKind::RunsCompletedAs);
    CHECK(character("claire")->unlock.character == "chris");
    CHECK(character("claire")->unlock.count == 3);
    CHECK(character("krauser")->unlock.kind == ChallengeKind::BossBeaten);
    CHECK(character("krauser")->unlock.boss == "boss:uEm42");
    CHECK(character("piers")->unlock.character == "chris");
    CHECK(character("piers")->unlock.count == 5);
    CHECK(skin("chris", "chris_gunslinger")->unlock.count == 4);
    CHECK(skin("chris", "chris_re6")->unlock.count == 5);
    CHECK(skin("hunk", "hunk_death")->unlock.character == "hunk");
    CHECK(skin("sheva", "sheva_andf")->unlock.kind == ChallengeKind::None);
    CHECK(skin("ada", "ada_damnation")->unlock.kind == ChallengeKind::None);
    // Their style traits and perks.
    CHECK(character("hunk")->starting_passive == "hunk_neck_snap");
    CHECK(character("claire")->starting_passive == "claire_biker");  // her rework (2026-11-30)
    CHECK(character("krauser")->starting_passive == "krauser_mutated_arm");
    CHECK(character("piers")->starting_passive == "piers_overcharge");
    CHECK(character("sherry")->starting_passive == "sherry_regeneration");
    CHECK(character("sherry")->unlock.kind == ChallengeKind::TotalKills);
    CHECK(character("sherry")->unlock.count == 1000);
    for (const char* id : {"hunk", "krauser", "piers", "sherry"}) {
        INFO(id);
        CHECK(character(id)->skill_pool.size() == 3);
    }
    // Claire's: Redfield Grit, her first trait, joined the three.
    CHECK(character("claire")->skill_pool.size() == 4);
    CHECK(character("claire")->skill_pool.front() == "claire_redfield_grit");
    // Their rules, as the picks say.
    const SkinBuild& fourth = skin("hunk", "hunk_re2r")->build;
    CHECK(fourth.starting_weapon == "h_and_k_mp5");
    CHECK(fourth.only_build_weapons);
    CHECK(fourth.kill_refill_chance == Catch::Approx(0.25));
    const SkinBuild& reaper = skin("hunk", "hunk_death")->build;
    CHECK(reaper.melee_kill_stats.size() == 4);
    CHECK(reaper.chain_items.size() >= 3);
    const SkinBuild& fortune = skin("krauser", "krauser_face_paint")->build;
    CHECK(fortune.starting_weapon == "longbow");
    CHECK(fortune.bow_arrows.start == 20);  // the user's tighter numbers
    CHECK(fortune.bow_arrows.max == 40);
    CHECK(fortune.bow_arrows.per_melee_kill == 1);
    CHECK(fortune.bow_arrows.per_clear == 6);
    CHECK(fortune.bow_arrows.per_melee_kill > 0);
    CHECK(fortune.kill_supplies == 50);
    CHECK(fortune.shop_price_mult == Catch::Approx(0.8));
    const SkinBuild& rush = skin("claire", "claire_ultimate_two")->build;
    CHECK(rush.kill_refill_categories == std::vector<std::string>{"shotgun"});
    const SkinBuild& noon = skin("chris", "chris_gunslinger")->build;
    CHECK(noon.headshot_refund.count("magnum") == 1);
    CHECK(noon.usable_weapons.Allows("m29", "magnum"));
    CHECK_FALSE(noon.usable_weapons.Allows("ithaca_m37", "shotgun"));
    // His Overcharge on the button is his skill (configs/skills.json, 2026-12-10): his Dash moved to LB+R3.
    CHECK(skin("piers", "piers_asia")->build.special.kind == "overcharge");
    CHECK(skin("piers", "piers_asia")->build.special_2.kind == "dash");
    // Krauser's trait is his Mutated Arm, a special on the first free button.
    const PerkDef* arm = r.content->FindPerk("krauser_mutated_arm");
    REQUIRE(arm != nullptr);
    REQUIRE(arm->build);
    CHECK(arm->build->special.kind == "arm_sweep");
    CHECK(arm->build->special.cooldown_seconds == Catch::Approx(30.0));
    // Sherry's Regeneration: up to 60 percent (the user's "heals cap at 80%", then the surge rework's 60, 2026-12-27), heals half.
    const PerkDef* regen = r.content->FindPerk("sherry_regeneration");
    REQUIRE(regen != nullptr);
    REQUIRE(regen->build);
    CHECK(regen->build->regen.per_second == Catch::Approx(0.02));
    CHECK(regen->build->regen.cap == Catch::Approx(0.6));
    CHECK(regen->build->heal_mult == Catch::Approx(0.5));
    // Their pictures: MrPatriot's (2026-12-07), shipped whole, in place of the crops of their downloads' screenshots.
    for (const char* id : {"hunk_re2r", "hunk_death", "piers_asia", "chris_gunslinger"}) {
        INFO(id);
        const SkinDef* s = nullptr;
        for (const CharacterDef& c : r.content->characters()) {
            for (const SkinDef& k : c.skins) s = k.id == id ? &k : s;
        }
        REQUIRE(s != nullptr);
        REQUIRE(s->mod->portrait);
        CHECK(s->mod->portrait->file == std::string(id) + ".png");
        CHECK(s->mod->portrait->crop.empty());
    }
}

// The user, 2026-11-30: "Ada Damnation doesn't have portrait": every mod skin has a picture, its download's or a shipped one.
TEST_CASE("every mod skin has a picture", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    int skins = 0;
    for (const CharacterDef& c : r.content->characters()) {
        for (const SkinDef& s : c.skins) {
            if (!s.mod) continue;
            INFO(s.id);
            CHECK(s.mod->portrait.has_value());
            ++skins;
        }
    }
    CHECK(skins >= 20);
}

namespace {
// A PNG's size from its header (the IHDR chunk, first: width and height big-endian at bytes 16 and 20); 0 x 0 if not a PNG.
std::pair<int, int> PngSize(const std::filesystem::path& file) {
    const std::string bytes = test::ReadText(file);
    if (bytes.size() < 24 || bytes.compare(1, 3, "PNG") != 0 || bytes.compare(12, 4, "IHDR") != 0) return {0, 0};
    const auto be = [&](std::size_t at) {
        int v = 0;
        for (std::size_t k = 0; k < 4; ++k) v = (v << 8) | static_cast<unsigned char>(bytes[at + k]);
        return v;
    };
    return {be(16), be(20)};
}
}  // namespace

// The user, 2026-12-07: "you have portraits made by MrPatriot (credit him for the portraits from now on)": a square bust
// on transparency, 512 a side, for every mod skin but Ada's Agent and Claire's Degeneration (the user's render and a cut
// from its mod's preview, as before), each shipped as <skin id>.png.
TEST_CASE("each mod outfit has a portrait, including MrPatriot's 28 and two temporary emblems",
          "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const std::set<std::string> notHis = {"ada_agent", "claire_degeneration", "lady_hunk_v3", "jill_fairytale"};
    std::set<std::string> named;
    int his = 0;
    for (const CharacterDef& c : r.content->characters()) {
        for (const SkinDef& s : c.skins) {
            if (!s.mod) continue;
            INFO(s.id);
            REQUIRE(s.mod->portrait);
            CHECK(s.mod->portrait->file == s.id + ".png");
            CHECK(s.mod->portrait->entry.empty());
            CHECK(s.mod->portrait->crop.empty());
            named.insert(s.mod->portrait->file);
            const auto file = test::ConfigDir() / "portraits" / s.mod->portrait->file;
            REQUIRE(std::filesystem::is_regular_file(file));
            const auto [w, h] = PngSize(file);
            CHECK(w == h);  // square busts
            if (!notHis.count(s.id)) {
                CHECK(w == 512);
                ++his;
            }
        }
    }
    CHECK(his == 28);
    // Every picture shipped is a skin's (none left over), but the RANDOM tile's on CHARACTERS (the Random Character and Skin
    // workshop, 2026-12-22: Men10doh_Mike's picture, the gold one its backup).
    named.insert("random.png");
    named.insert("random_gold.png");
    for (const auto& e : std::filesystem::directory_iterator(test::ConfigDir() / "portraits")) {
        INFO(e.path().filename().string());
        CHECK(named.count(e.path().filename().string()) == 1);
    }
}

// ---- Claire's rework, the Raccoon City Biker (the user's pick on the Skin Workshop, 2026-11-30) ----

TEST_CASE("Claire's charge and its twists are validated and join from a perk", "[builds]") {
    CHECK(LoadErrors(json{{"special", {{"kind", "charge"}, {"name", "Biker Charge"}, {"cooldown_seconds", 10}, {"power", 300},
                                       {"duration_seconds", 0.6}}},
                          {"knockback", {{"shotgun", 0.5}}}, {"special_refund_per_kill", 1.0}, {"special_burns", true},
                          {"special_sure_crits", 3}})
              .empty());
    CHECK(HasError(LoadErrors(json{{"knockback", {{"lasers", 0.5}}}}), "unknown weapon category"));
    CHECK(HasError(LoadErrors(json{{"knockback", {{"shotgun", 0.0}}}}), "knockback"));
    CHECK(HasError(LoadErrors(json{{"knockback", {{"shotgun", 1.5}}}}), "knockback"));
    CHECK(HasError(LoadErrors(json{{"special_refund_per_kill", 20.0}}), "special_refund_per_kill"));
    CHECK(HasError(LoadErrors(json{{"special_sure_crits", 50}}), "special_sure_crits"));
    CHECK(HasError(LoadErrors(json{{"special", {{"kind", "bike"}, {"name", "Bike"}}}}), "unknown special kind"));
    SkinBuild run;
    run.knockback["shotgun"] = 0.3;
    SkinBuild biker;
    biker.knockback["shotgun"] = 0.5;
    biker.special_refund_per_kill = 1.0;
    biker.special_burns = true;
    biker.special_sure_crits = 3;
    ApplyPerkBuild(run, biker);
    CHECK(run.knockback["shotgun"] == Catch::Approx(0.5));
    CHECK(run.special_refund_per_kill == Catch::Approx(1.0));
    CHECK(run.special_burns);
    CHECK(run.special_sure_crits == 3);
}

TEST_CASE("Claire's charge keeps her untouchable, grants Shotgun Rush's crits and recharges faster by kills", "[builds]") {
    const json charge = {{"kind", "charge"}, {"name", "Biker Charge"}, {"cooldown_seconds", 10}, {"power", 300}, {"duration_seconds", 0.6}};
    test::Harness h(test::Load(BuildSources(json{{"special", charge}, {"special_sure_crits", 3}, {"special_refund_per_kill", 1.0}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0).ok());
    CHECK(h.rc.Invulnerable(1.5));
    CHECK_FALSE(h.rc.Invulnerable(1.7));
    CHECK(h.rc.SureCrits() == 3);
    CHECK_FALSE(h.rc.Special(10.9, 0).ready);  // 10 s from 1.0
    KillEvent kill;
    kill.by_player = true;
    kill.was_melee = false;
    for (int i = 0; i < 3; ++i) {
        kill.now = 2.0 + i;
        h.rc.OnEnemyKilled(kill);
    }
    CHECK(h.rc.Special(8.1, 0).ready);  // three kills, three seconds sooner
    CHECK_FALSE(h.rc.Special(7.9, 0).ready);
    // Without the twists: neither crits nor a sooner charge.
    test::Harness plain(test::Load(BuildSources(json{{"special", charge}})));
    REQUIRE(plain.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(plain.rc.BeginArena(0.0).ok());
    REQUIRE(plain.rc.UseSpecial(1.0, 1.0, 0).ok());
    CHECK(plain.rc.SureCrits() == 0);
    kill.now = 2.0;
    plain.rc.OnEnemyKilled(kill);
    CHECK_FALSE(plain.rc.Special(10.5, 0).ready);
}

TEST_CASE("Claire as shipped: the Raccoon City Biker and her builds' twists", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const PerkDef* biker = r.content->FindPerk("claire_biker");
    REQUIRE(biker != nullptr);
    REQUIRE(biker->build);
    CHECK(biker->build->special.kind == "charge");
    CHECK(biker->build->special.duration_seconds > 0.0);
    CHECK(biker->build->knockback.at("shotgun") == Catch::Approx(0.5));
    const CharacterDef* claire = r.content->FindCharacter("claire");
    REQUIRE(claire != nullptr);
    const auto build = [&](std::string_view id) -> const SkinBuild* {
        for (const SkinDef& s : claire->skins) {
            if (s.id == id) return &s.build;
        }
        return nullptr;
    };
    REQUIRE(build("claire_degeneration") != nullptr);
    CHECK(build("claire_degeneration")->special_refund_per_kill == Catch::Approx(1.0));
    CHECK(build("claire_ultimate")->special_burns);
    CHECK(build("claire_ultimate_two")->special_sure_crits == 3);
}

// Krauser's and HUNK's supplies (the user, 2026-11-30: "krauser supply skill is dumb, he gets grenades, without the pouch
// extra and it doesn't go with his way of gameplay, I suggest him getting extra arrows, for hunk supply, also get something
// more special"), and his arm ("make a lot of damage").
TEST_CASE("Krauser's supply is arrows, HUNK's a rocket launcher back at every arena, the arm hits hard", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const PerkDef* arm = r.content->FindPerk("krauser_mutated_arm");
    REQUIRE(arm != nullptr);
    REQUIRE(arm->build);
    CHECK(arm->build->special.kind == "arm_sweep");
    CHECK(arm->build->special.power >= 2500.0);
    // His quiver over Soldier of Fortune's arrows: more to start, a bigger quiver, more a clear; no grenades.
    const PerkDef* quiver = r.content->FindPerk("krauser_quiver");
    REQUIRE(quiver != nullptr);
    CHECK(quiver->category == PerkCategory::Supply);
    CHECK(quiver->effects.empty());
    CHECK(r.content->FindPerk("krauser_flash") == nullptr);
    const CharacterDef* krauser = r.content->FindCharacter("krauser");
    REQUIRE(krauser != nullptr);
    CHECK(std::count(krauser->skill_pool.begin(), krauser->skill_pool.end(), "krauser_quiver") == 1);
    SkinBuild fortune = FindSkin(*krauser, "krauser_face_paint")->build;
    REQUIRE(quiver->build);
    ApplyPerkBuild(fortune, *quiver->build);
    CHECK(fortune.bow_arrows.start == 35);
    CHECK(fortune.bow_arrows.max == 60);
    CHECK(fortune.bow_arrows.per_clear == 10);
    CHECK(fortune.bow_arrows.per_melee_kill == 1);
    // HUNK's Umbrella Ordnance: the rocket launcher as one of the run's guns, so it is back at every arena.
    const PerkDef* ordnance = r.content->FindPerk("hunk_rocket");
    REQUIRE(ordnance != nullptr);
    CHECK(ordnance->category == PerkCategory::Supply);
    CHECK(r.content->FindPerk("hunk_grenades") == nullptr);
    const CharacterDef* hunk = r.content->FindCharacter("hunk");
    REQUIRE(hunk != nullptr);
    CHECK(std::count(hunk->skill_pool.begin(), hunk->skill_pool.end(), "hunk_rocket") == 1);
    const WeaponBaseDef* launcher = r.content->FindWeapon("rocket_launcher");
    REQUIRE(launcher != nullptr);
    REQUIRE(launcher->restocks);
    Profile open;
    UnlockEverything(open, *r.content);
    for (const char* skin : {"hunk_re2r", "hunk_death"}) {
        INFO(skin);
        test::Harness h(r.content, open);
        h.rc.SetInstalledModSkins({skin});
        REQUIRE(h.rc.EquipPerk("hunk", "hunk_rocket").ok());
        const Status started = h.rc.StartRun("hunk", 5, skin);
        INFO(started.message);
        REQUIRE(started.ok());
        const auto& grants = h.rc.state().item_grants;
        CHECK(std::any_of(grants.begin(), grants.end(), [&](const ItemGrant& g) { return g.game_item == launcher->game_item; }));
        CHECK(h.rc.RestockWeaponItems() == std::vector<std::int64_t>{launcher->game_item});
    }
}

// Krauser's arm rides him 8 m and thrusts (the user, 2026-11-30: "Krauser doesn't dash enough, he just dashes a bit forward
// and that's it"): untouchable and unflinching while it plays, so a hit no longer cuts it; and his bow's laser ("make his bow
// have a laser"): a build flag a perk can bring too.
TEST_CASE("Krauser's arm keeps him untouchable and unflinching through its ride, and his bow has a laser", "[builds]") {
    const json arm = {{"kind", "arm_sweep"}, {"name", "Mutated Arm"}, {"cooldown_seconds", 30}, {"power", 2500}, {"duration_seconds", 1.3}};
    test::Harness h(test::Load(BuildSources(json{{"special", arm}})));
    REQUIRE(h.rc.StartRun("alpha", 9, "alpha_build").ok());
    REQUIRE(h.rc.BeginArena(0.0).ok());
    REQUIRE(h.rc.UseSpecial(1.0, 1.0, 0).ok());
    CHECK(h.rc.Invulnerable(2.2));
    CHECK_FALSE(h.rc.Invulnerable(2.4));
    CHECK(h.rc.state().no_reaction_until == Catch::Approx(2.3));
    // The laser: on a skin's build, from a perk's, never by itself.
    SkinBuild plain;
    CHECK_FALSE(plain.bow_laser);
    SkinBuild laser;
    laser.bow_laser = true;
    ApplyPerkBuild(plain, laser);
    CHECK(plain.bow_laser);
    CHECK(LoadErrors(json{{"bow_laser", true}}).empty());
    CHECK_FALSE(LoadErrors(json{{"bow_laser", "yes"}}).empty());
    // As shipped: Soldier of Fortune has it, the arm lasts its ride and thrust.
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const CharacterDef* krauser = r.content->FindCharacter("krauser");
    REQUIRE(krauser != nullptr);
    CHECK(FindSkin(*krauser, "krauser_face_paint")->build.bow_laser);
    const PerkDef* trait = r.content->FindPerk("krauser_mutated_arm");
    REQUIRE(trait != nullptr);
    REQUIRE(trait->build);
    CHECK(trait->build->special.duration_seconds >= 1.0);
    for (const CharacterDef& c : r.content->characters()) {
        if (c.id == "krauser") continue;
        for (const SkinDef& s : c.skins) {
            INFO(s.id);
            CHECK_FALSE(s.build.bow_laser);  // his alone
        }
    }
}

// MrPatriot's report "Wesker's Hand Cannon Doesn't Work Properly" (2026-12-08): "The only Albert Wesker for which the perk
// "Hand Cannon" works, is Midnight. Both S.T.A.R.S. and RE4 Weskers are given no magnum." Their model holds only their own
// three guns, so the perk's M500 comes as a Lightning Hawk; RE4 Wesker's build starts with a rare one already, which was the
// perk's too (6 rounds alone): it becomes the better one, epic (magnums are his kind). The hands' Samurai Edge stays theirs.
TEST_CASE("Hand Cannon gives every Wesker a magnum he can hold", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    Profile open;
    UnlockEverything(open, *r.content);
    const auto gun = [](const RunState& s, std::string_view id) -> const WeaponInstance* {
        const auto it = std::find_if(s.weapons.begin(), s.weapons.end(), [&](const WeaponInstance& w) { return w.base_id == id; });
        return it == s.weapons.end() ? nullptr : &*it;
    };
    const auto perkGrant = [](const RunState& s, std::int64_t item, int count) {
        return std::any_of(s.item_grants.begin(), s.item_grants.end(),
                           [&](const ItemGrant& g) { return g.source == "wesker_magnum" && g.game_item == item && g.count == count; });
    };
    for (std::uint64_t seed = 1; seed <= 6; ++seed) {
        INFO("seed " << seed);
        {
            // Midnight: the M500 itself, beside his P8 in the hands.
            test::Harness h(r.content, open);
            REQUIRE(h.rc.EquipPerk("wesker", "wesker_magnum").ok());
            REQUIRE(h.rc.StartRun("wesker", seed, "wesker_midnight").ok());
            CHECK(perkGrant(h.rc.state(), 0x011B, 1));
            REQUIRE(h.rc.SwapStartingWeapon("h_and_k_p8").ok());
            CHECK(gun(h.rc.state(), "m500") != nullptr);
            CHECK(gun(h.rc.state(), "h_and_k_p8") != nullptr);
        }
        for (const char* skin : {"wesker_stars", "wesker_re4"}) {
            INFO(skin);
            const bool re4 = std::string_view(skin) == "wesker_re4";
            test::Harness plain(r.content, open);
            plain.rc.SetInstalledModSkins({"wesker_re4"});  // his mod in the mods folder
            const Status started = plain.rc.StartRun("wesker", seed, skin);
            INFO(started.message);
            REQUIRE(started.ok());
            test::Harness h(r.content, open);
            h.rc.SetInstalledModSkins({"wesker_re4"});
            REQUIRE(h.rc.EquipPerk("wesker", "wesker_magnum").ok());
            REQUIRE(h.rc.StartRun("wesker", seed, skin).ok());
            // A Lightning Hawk and the rounds, never the M500 his model cannot hold.
            CHECK(perkGrant(h.rc.state(), 0x011A, 1));
            CHECK(perkGrant(h.rc.state(), 0x0209, 6));
            CHECK_FALSE(std::any_of(h.rc.state().item_grants.begin(), h.rc.state().item_grants.end(),
                                    [](const ItemGrant& g) { return g.game_item == 0x011B; }));
            // The first arena: the hands hold slot 9's Samurai Edge (adapter.log 2026-11-22 16:44:14, "stripped to the pistol
            // 0129 (in hand 0129 ...)"); it stays the starting gun, the Lightning Hawk beside it.
            REQUIRE(h.rc.SwapStartingWeapon("samurai_edge").ok());
            CHECK(h.rc.state().loadout.weapon_id == "samurai_edge");
            CHECK(h.rc.StartingGunReplacedBy().empty());
            CHECK(gun(h.rc.state(), "samurai_edge") != nullptr);
            CHECK(gun(h.rc.state(), "m500") == nullptr);
            const WeaponInstance* hawk = gun(h.rc.state(), "l_hawk");
            REQUIRE(hawk != nullptr);
            CHECK(std::count_if(h.rc.state().weapons.begin(), h.rc.state().weapons.end(),
                                [](const WeaponInstance& w) { return w.base_id == "l_hawk"; }) == 1);
            if (re4) {
                // His own rare one without the perk; with it, the same gun made epic.
                const WeaponInstance* own = gun(plain.rc.state(), "l_hawk");
                REQUIRE(own != nullptr);
                CHECK(own->rarity == Rarity::Rare);
                CHECK(hawk->rarity == Rarity::Epic);
                CHECK(hawk->instance_id == own->instance_id);
            } else {
                CHECK(gun(plain.rc.state(), "l_hawk") == nullptr);
            }
        }
    }
}

// The user's question (desk question-for-the-mod-creator, 2026-12-18): "midnight wesker has 0.7x max health, but his
// predator perk gives 0.85x max health. which value does the game use? its a multiple, or should be". The run multiplies
// them (ApplyPerkBuild), and the PERKS and SHOP rows say the result where two meet.
TEST_CASE("Midnight Wesker's health and Predator's multiply, and the rows say so", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    const CharacterDef* wesker = c.FindCharacter("wesker");
    const PerkDef* predator = c.FindPerk("wesker_predator");
    REQUIRE(wesker != nullptr);
    REQUIRE(predator != nullptr);
    const SkinDef* midnight = FindSkin(*wesker, "wesker_midnight");
    const SkinDef* stars = FindSkin(*wesker, "wesker_stars");
    REQUIRE(midnight != nullptr);
    REQUIRE(stars != nullptr);
    CHECK(midnight->build.max_health_mult == Catch::Approx(0.7));
    CHECK(PerkHealthMult(*predator) == Catch::Approx(0.85));

    // The run: x0.7 alone, x0.595 with Predator worn.
    Profile open;
    UnlockEverything(open, c);
    const auto runMult = [&](bool wearPredator) {
        test::Harness h(r.content, open);
        if (wearPredator) REQUIRE(h.rc.EquipPerk("wesker", "wesker_predator").ok());
        REQUIRE(h.rc.StartRun("wesker", 1, "wesker_midnight").ok());
        return h.rc.state().character.build.max_health_mult;
    };
    CHECK(runMult(false) == Catch::Approx(0.7));
    CHECK(runMult(true) == Catch::Approx(0.595));

    // The rows: points, what is left without it and with it.
    using Rows = std::vector<HealthRow>;
    CHECK(PerkHealthRows(*predator, *midnight, {}) == Rows{{"Without it", 700}, {"With it", 595}});
    CHECK(SkinHealthRows(*midnight, {predator}) == Rows{{"Health", 700}, {"With Predator", 595}});
    CHECK(SkinHealthRows(*midnight, {}) == Rows{{"Health", 700}});
    // STARS Wesker's health is the game's.
    CHECK(PerkHealthRows(*predator, *stars, {}) == Rows{{"Without it", 1000}, {"With it", 850}});
    CHECK(SkinHealthRows(*stars, {predator}) == Rows{{"Health", 1000}, {"With Predator", 850}});
    // A perk worn in its own slot is not counted twice.
    CHECK(PerkHealthRows(*predator, *midnight, {predator}) == Rows{{"Without it", 700}, {"With it", 595}});
}

TEST_CASE("A perk's health row counts the other slots' health perks", "[builds]") {
    PerkDef own;
    own.id = "own";
    own.name = "Own";
    own.build = SkinBuild{};
    own.build->max_health_mult = 0.85;
    PerkDef other = own;
    other.id = "other";
    other.name = "Other";
    other.category = PerkCategory::Support;
    other.build->max_health_mult = 0.8;
    PerkDef third = other;
    third.id = "third";
    third.name = "Third";
    third.build->max_health_mult = 1.5;
    PerkDef plain;
    plain.id = "plain";
    plain.name = "Plain";
    SkinDef skin;
    skin.name = "Midnight";
    skin.build.max_health_mult = 0.7;
    SkinDef game;
    game.name = "STARS";
    using Rows = std::vector<HealthRow>;
    CHECK(PerkHealthRows(own, skin, {&other, &plain, nullptr}) == Rows{{"Without it", 560}, {"With it", 476}});
    CHECK(PerkHealthRows(own, game, {&other}) == Rows{{"Without it", 800}, {"With it", 680}});
    CHECK(PerkHealthRows(own, game, {&other, &third}) == Rows{{"Without it", 1200}, {"With it", 1020}});
    CHECK(PerkHealthRows(own, game, {&plain}) == Rows{{"Without it", 1000}, {"With it", 850}});
    CHECK(PerkHealthRows(plain, skin, {&other}).empty());  // Plain leaves health alone
    CHECK(SkinHealthRows(skin, {&own, &other, &third}) == Rows{{"Health", 700}, {"With Own, Other and Third", 714}});
    CHECK(SkinHealthRows(game, {&plain}) == Rows{{"Health", 1000}});
}

// Every perk with a health build, worn alone on every skin of every character who may wear it: the health the row says is
// the health the run starts with, in the menu font.
TEST_CASE("Every health perk's row says the health its run starts with", "[builds]") {
    const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    const Content& c = *r.content;
    Profile open;
    UnlockEverything(open, c);
    StringSet modSkins;
    for (const CharacterDef& ch : c.characters()) {
        for (const SkinDef& s : ch.skins) {
            if (s.mod) modSkins.insert(s.id);
        }
    }
    const auto menuFont = [](const std::string& text) {
        return std::all_of(text.begin(), text.end(), [](char ch) {
            return std::isalnum(static_cast<unsigned char>(ch)) || std::string_view(" ,.-").find(ch) != std::string_view::npos;
        });
    };
    int perks = 0, rows = 0;
    for (const PerkDef& perk : c.perks()) {
        if (!perk.enabled || std::fabs(PerkHealthMult(perk) - 1.0) < 1e-9) continue;
        ++perks;
        for (const CharacterDef& ch : c.characters()) {
            if (!ch.enabled || ch.tester_only || !CharacterMayUsePerk(perk, ch)) continue;
            for (const SkinDef& skin : ch.skins) {
                INFO(perk.id << " on " << skin.id);
                test::Harness h(r.content, open);
                h.rc.SetInstalledModSkins(modSkins);
                REQUIRE(h.rc.EquipPerk(ch.id, perk.id).ok());
                REQUIRE(h.rc.StartRun(ch.id, 1, skin.id).ok());
                const double run = h.rc.state().character.build.max_health_mult;
                CHECK(run == Catch::Approx(skin.build.max_health_mult * PerkHealthMult(perk)));
                ++rows;
                const auto points = [](double mult) { return static_cast<int>(std::lround(mult * kUsualHealth)); };
                const std::vector<HealthRow> perkRows = PerkHealthRows(perk, skin, {});
                REQUIRE(perkRows.size() == 2);
                CHECK(perkRows[0].points == points(skin.build.max_health_mult));
                CHECK(perkRows[1].points == points(run));
                const std::vector<HealthRow> skinRows = SkinHealthRows(skin, {&perk});
                REQUIRE(skinRows.size() == 2);
                CHECK(skinRows[0].points == points(skin.build.max_health_mult));
                CHECK(skinRows[1].points == points(run));
                CHECK(menuFont(skinRows[1].label));
            }
        }
    }
    CHECK(perks >= 3);  // Predator, Assassin, G-Virus
    CHECK(rows >= 4);   // Midnight Wesker; Ada's Assignment and Damnation; Sherry's Asia and Monitor
}

TEST_CASE("Lady Death, Gas Grenade and 5th Survivor are separate counters", "[builds][gift]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    Profile p;
    const auto* lady = content->FindCharacter("ladyhunk");
    REQUIRE(lady);
    p.achievements.counters["splus_as:chris"] = 4;
    p.achievements.counters["splus_as:wesker"] = 5;
    p.stats.s_rank_arenas = 99;
    CHECK(CheckChallenge(lady->unlock, p.stats, &p.achievements).current == 9);
    CHECK_FALSE(CheckChallenge(lady->unlock, p.stats, &p.achievements).met());
    ++p.achievements.counters["splus_as:wesker"];
    // A shared-screen game now has one clear counter, even when two masteries progress.
    p.achievements.counters["splus_arenas"] = 9;
    CHECK_FALSE(CheckChallenge(lady->unlock, p.stats, &p.achievements).met());
    ++p.achievements.counters["splus_arenas"];
    REQUIRE(CheckChallenge(lady->unlock, p.stats, &p.achievements).met());
    test::Harness h(content, p);
    auto& run = h.rc;
    run.SetInstalledModSkins({"lady_hunk_v3"});
    REQUIRE(run.StartRun("ladyhunk", 12, "lady_hunk_v3").ok());
    REQUIRE(run.BeginArena(0).ok());
    REQUIRE(run.TriggerFifthSurvivor());
    CHECK_FALSE(run.TriggerFifthSurvivor());
    REQUIRE(run.Special(0, 0).kind == "gas_grenade");
    const int n = run.RemainingEnemies();
    REQUIRE(n >= 14);
    test::KillN(run, n - 14, 0.0);
    run.OnPlayerDamaged({4, 10, 1000, 990, 1000});
    CHECK(run.state().unhurt_kills == 0);
    test::KillN(run, 14, 5.0);
    REQUIRE(run.CompleteArena(10).ok());
    REQUIRE(run.ContinueToRewards().ok());
    REQUIRE(run.ChooseReward(0).ok());
    REQUIRE(run.LeaveShop().ok());
    REQUIRE(run.ChooseRoute(0).ok());
    REQUIRE(run.BeginArena(15).ok());
    CHECK(run.TriggerFifthSurvivor());
    CHECK(run.LadyDeathClock(15) == 14);
    test::KillN(run, 6, 16);
    CHECK(run.Special(17, 0).charges == 2);
    REQUIRE(run.UseSpecial(17, 1, 0).ok());
    CHECK(run.Special(18, 0).charges == 1);
    HitContext hit;
    hit.now = 18;
    hit.is_melee = true;
    const auto melee = run.ComputeOutgoingMultiplier(hit);
    CHECK(melee.crit);
    CHECK(melee.breakdown.crit_multiplier == Catch::Approx(2));
    hit.is_melee = false;
    hit.weapon_id = "m92f";
    CHECK(run.ComputeOutgoingMultiplier(hit).crit);
    CHECK(run.LadyDeathClock(36.6) == 0);
    REQUIRE(run.DevGrantPerk("curse_shaky_hands").ok());
    CHECK_FALSE(run.ComputeOutgoingMultiplier(hit).crit);
}

TEST_CASE("Fairytale earns a hidden outfit, eggs stack through five and do not sell", "[builds][gift]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    const auto* jill = content->FindCharacter("jill");
    REQUIRE(jill);
    const auto* skin = FindSkin(*jill, "jill_fairytale");
    REQUIRE(skin);
    Profile p;
    p.unlocked_characters.insert("jill");
    p.stats.bosses_beaten.insert("boss:uEm84");
    CHECK_FALSE(CheckChallenge(skin->unlock, p.stats, &p.achievements).met());
    p.achievements.earned["sec-fairytale"].tier = 1;
    test::Harness h(content, p);
    auto& run = h.rc;
    run.SetInstalledModSkins({"jill_fairytale"});
    REQUIRE(run.StartRun("jill", 5, "jill_fairytale").ok());
    CHECK(run.state().character.build.special.kind == "sweep_flip");
    const auto& grants = run.state().item_grants;
    CHECK(std::any_of(grants.begin(), grants.end(), [](const ItemGrant& g) { return g.game_item == 0x013E && g.count == 5; }));
    CHECK(run.SaleValue(0x013E, 5) == 0);
    run.ConsumeItemGrants();
    REQUIRE(run.BeginArena(0).ok());
    HitContext hit;
    hit.now = 1;
    hit.is_melee = true;
    const double base = run.ComputeOutgoingMultiplier(hit).multiplier;
    for (int i = 1; i <= 6; ++i) {
        REQUIRE(run.EatGoldenEgg());
        CHECK(run.SkillPower(0) == Catch::Approx(1 + std::min(i, 5) * 0.2));
        CHECK(run.ComputeOutgoingMultiplier(hit).multiplier == Catch::Approx(base * (1 + std::min(i, 5) * 0.2)));
    }
    test::KillN(run, run.RemainingEnemies(), 2.0);
    REQUIRE(run.CompleteArena(10).ok());
    CHECK_FALSE(run.EatGoldenEgg());
    REQUIRE(run.state().results.back().rating == Rating::S);
    const auto bonus = run.ConsumeItemGrants();
    CHECK(std::count_if(bonus.begin(), bonus.end(), [](const ItemGrant& g) { return g.game_item == 0x013E && g.count == 1; }) == 1);
    REQUIRE(run.ContinueToRewards().ok());
    REQUIRE(run.ChooseReward(0).ok());
    REQUIRE(run.LeaveShop().ok());
    REQUIRE(run.ChooseRoute(0).ok());
    REQUIRE(run.BeginArena(15).ok());
    CHECK(run.state().basket_stacks == 0);
}

TEST_CASE("Umbrella's Funding pays once per gun, including a magnum, even with a reroll", "[builds][gift]") {
    const auto content = test::Load(ReadContentSources(test::ConfigDir()));
    Profile open;
    UnlockEverything(open, *content);
    open.equipped_perks["ladyhunk"] = {"lady_funding", "lady_breaker"};
    test::Harness h(content, open);
    auto& run = h.rc;
    run.SetInstalledModSkins({"lady_hunk_v3"});
    REQUIRE(run.StartRun("ladyhunk", 5, "lady_hunk_v3").ok());
    CHECK(run.state().character.build.funded_ammo);
    REQUIRE(run.DevGrantWeapon(MakeStartingWeapon("l_hawk", "")).ok());
    ToShop(run, 0);
    REQUIRE(run.AdjustSupplies(50000, "test").ok());
    SECTION("sell a gun before taking its ammunition") {
        REQUIRE(run.DropWeapon(0x0117, "sold").ok());
        for (const auto& o : run.ShopOffers()) CHECK(o.item_id != "shotgun_shells");
        return;
    }
    SECTION("claim the bundles") { CHECK(run.state().character.build.funded_ammo); }
    std::set<std::string> bundles;
    for (std::size_t n = 0; n < run.ShopOffers().size(); ++n) {
        const auto o = run.ShopOffers()[n];
        CHECK(o.kind != ShopOfferKind::Heal);
        if (o.kind != ShopOfferKind::Item) continue;
        const auto* def = content->loadouts().FindEquipment(o.item_id);
        REQUIRE(def);
        CHECK((def->game_item >> 8) != 3);
        if ((def->game_item >> 8) != 2) continue;
        CHECK(o.price == 0);
        bundles.insert(o.item_id);
        REQUIRE(run.Purchase(n).ok());
        CHECK(run.Purchase(n).code == ErrorCode::AlreadyBought);
    }
    CHECK(bundles.count("handgun_ammo"));
    CHECK(bundles.count("shotgun_shells"));
    CHECK(bundles.count("magnum_ammo"));
    REQUIRE(run.RerollShop().ok());
    for (const auto& o : run.ShopOffers()) {
        if (o.kind == ShopOfferKind::Item && !o.price) CHECK(o.purchased);
    }
}
