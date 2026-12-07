// The shop's upgrade and refine lines (the user's Shop Upgrade workshop, 2026-12-07: "weapon upgrades should tell you what
// statistics upgadre you get so basically now -> after"; a refine's new bonus secret until it is bought).

#include <catch_amalgamated.hpp>

#include <algorithm>

#include "rm/capabilities.h"
#include "rm/content.h"
#include "rm/economy.h"
#include "rm/rng.h"
#include "rm/upgrade_stats.h"
#include "test_support.h"

using namespace rm;

namespace {

// The M92F's and the M500's rows of the game's tables (research/re5-engine-map.md "Gun stat tables"), the M92F with the run's
// fire curve (ApplyFireCurves) and a piercing row.
GunLevelTables M92F() {
    GunLevelTables t{{10, 13, 16, 20, 25, 30, 33, 37, 40, 45, 50, 60, 70, 100}, {1, .95f, .9f, .8f, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}};
    t.fire = {10.0f, 9.2f, 8.5f, 7.8f, 7.2f, 6.6f};
    t.pierce = {1, 1, 2, 2, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    return t;
}
GunLevelTables M500() { return {{5, 6, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, {1, .9f, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1}}; }

const StatChange* Line(const std::vector<StatChange>& lines, const std::string& label) {
    const auto it = std::find_if(lines.begin(), lines.end(), [&](const StatChange& c) { return c.label == label; });
    return it != lines.end() ? &*it : nullptr;
}

const Content& Configs() {
    static const ContentLoadResult r = Content::LoadFromDirectory(test::ConfigDir());
    REQUIRE(r.ok());
    return *r.content;
}

}  // namespace

TEST_CASE("an upgrade's game table lines: each stat it moves, now -> after", "[upgrade-stats]") {
    const GunLevelTables t = M92F();
    const GunStatLevels now{1, 1, 1, 1, 0};
    const GunStatLevels after = RaiseGunLevels(t, now, 1);
    const auto lines = GunTableChanges(t, now, after);
    REQUIRE(Line(lines, "ROUNDS") != nullptr);
    CHECK(*Line(lines, "ROUNDS") == StatChange{"ROUNDS", "13", "16"});
    REQUIRE(Line(lines, "RELOAD TIME") != nullptr);
    CHECK(*Line(lines, "RELOAD TIME") == StatChange{"RELOAD TIME", "-5%", "-10%"});
    REQUIRE(Line(lines, "FIRE RATE") != nullptr);
    CHECK(*Line(lines, "FIRE RATE") == StatChange{"FIRE RATE", "+9%", "+18%"});
    REQUIRE(Line(lines, "PIERCING") != nullptr);
    CHECK(*Line(lines, "PIERCING") == StatChange{"PIERCING", "1", "2"});
    CHECK(Line(lines, "CRITICAL") == nullptr);  // not an uncapped gun: its row reads 0
}

TEST_CASE("a stat at its gun's top is left out", "[upgrade-stats]") {
    // The M500's one step taken: nothing of its table moves any more.
    const GunLevelTables t = M500();
    const GunStatLevels top{1, 1, 0, 0, 0};
    CHECK(GunTableChanges(t, top, RaiseGunLevels(t, top, 1)).empty());
    // Levels outside the tables give no line.
    CHECK(GunTableChanges(t, {-1, -1, -1, -1, -1}, {20, 20, 20, 20, 20}).empty());
}

TEST_CASE("an upgrade's damage line is its level's, in percent from the gun's start", "[upgrade-stats]") {
    const Content& c = Configs();
    WeaponInstance gun = MakeStartingWeapon("m92f", "w1");
    const double per = c.economy().upgrades.damage_pct_per_level;
    const auto lines = UpgradeStats(c, gun, 2);
    REQUIRE(Line(lines, "DAMAGE") != nullptr);
    CHECK(Line(lines, "DAMAGE")->now == "+" + std::to_string(static_cast<int>(per)) + "%");
    CHECK(Line(lines, "DAMAGE")->after == "+" + std::to_string(static_cast<int>(per * 2)) + "%");
    CHECK(lines.size() == 1);  // the M92F has no per_level extras
}

TEST_CASE("a special gun's level extras are lines too", "[upgrade-stats]") {
    const Content& c = Configs();
    const WeaponInstance flame = MakeStartingWeapon("flamethrower", "w2");
    const auto lines = UpgradeStats(c, flame, 1);
    REQUIRE(Line(lines, "FUEL") != nullptr);
    CHECK(Line(lines, "FUEL")->now == "+0%");
    REQUIRE(Line(lines, "REACH") != nullptr);
    CHECK(Line(lines, "REACH")->after.find(" m") != std::string::npos);
    CHECK(Line(lines, "REFILL") != nullptr);
    // The bow's exploding hit starts at level 2.
    WeaponLevelPerks bow;
    bow.explode_every = 6;
    const auto first = LevelPerkChanges(bow, 0, 1);
    REQUIRE(first.size() == 1);
    CHECK(first[0] == StatChange{"HIT EXPLODES", "NONE", "1 IN 6"});
    CHECK(LevelPerkChanges(bow, 9, 10).empty());  // one in 2 already
    // The content's numbers as they are: a reach of 1.25 m a level is not "+1 m".
    WeaponLevelPerks reach;
    reach.reach_m = 1.25;
    reach.crit_pct = 2.5;
    const auto exact = LevelPerkChanges(reach, 1, 2);
    REQUIRE(Line(exact, "REACH") != nullptr);
    CHECK(*Line(exact, "REACH") == StatChange{"REACH", "+1.25 m", "+2.5 m"});
    REQUIRE(Line(exact, "CRIT CHANCE") != nullptr);
    CHECK(*Line(exact, "CRIT CHANCE") == StatChange{"CRIT CHANCE", "+2.5%", "+5%"});
}

TEST_CASE("a refine's sure parts show and its new bonus stays secret until it is bought", "[upgrade-stats]") {
    const Content& c = Configs();
    WeaponInstance gun = MakeStartingWeapon("m92f", "w1");
    gun.rarity = Rarity::Rare;
    gun.affixes.push_back(Affix{AffixKind::DamagePct, 12.0, 0.0, ""});
    Rng rng(7);
    const WeaponInstance refined = RefineWeapon(rng, c, Capabilities::All(), gun);
    REQUIRE(refined.rarity == Rarity::Epic);
    const RefineSummary r = DescribeRefine(&gun, refined, c);
    CHECK(r.from == Rarity::Rare);
    CHECK(r.to == Rarity::Epic);
    REQUIRE(Line(r.grow, "DAMAGE") != nullptr);
    CHECK(Line(r.grow, "DAMAGE")->now == "+12%");
    CHECK(Line(r.grow, "DAMAGE")->after != "+12%");
    REQUIRE_FALSE(r.gains.empty());  // Epic adds a bonus
    CHECK(r.element_choice);
    CHECK(r.element.rfind("Choose its element: ", 0) == 0);

    const std::string secret = RefineText(r, c, false, "revealed when you buy it");
    CHECK(secret.rfind("Becomes Epic.", 0) == 0);
    CHECK(secret.find("revealed when you buy it") != std::string::npos);
    CHECK(secret.find("damage +12% to ") != std::string::npos);
    CHECK(secret.find("Choose its element: ") != std::string::npos);
    const std::string shown = RefineText(r, c, true, "revealed when you buy it");
    for (const auto& g : r.gains) {
        CHECK(secret.find(g.text) == std::string::npos);
        CHECK(shown.find(g.text) != std::string::npos);
    }
    CHECK(shown.find("revealed") == std::string::npos);
}

TEST_CASE("a refine to Legendary evolves its element as a sure part and its effect is the secret", "[upgrade-stats]") {
    const Content& c = Configs();
    WeaponInstance gun = MakeStartingWeapon("m92f", "w1");
    gun.rarity = Rarity::Epic;
    gun.elements = {Element::Incendiary};
    Rng rng(3);
    const WeaponInstance refined = RefineWeapon(rng, c, Capabilities::All(), gun);
    REQUIRE(refined.rarity == Rarity::Legendary);
    const RefineSummary r = DescribeRefine(&gun, refined, c);
    CHECK(r.element.find(" evolves into ") != std::string::npos);
    CHECK_FALSE(r.element_choice);
    const bool effect = std::any_of(r.gains.begin(), r.gains.end(), [](const RefineSummary::Gain& g) { return g.effect; });
    CHECK(effect == (c.economy().weapon_rarity[RarityIndex(Rarity::Legendary)].unique_count > 0));
    if (effect) CHECK(RefineText(r, c, false, "revealed when you buy it").find("legendary effect") != std::string::npos);
}
