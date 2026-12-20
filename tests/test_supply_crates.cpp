// Supply crates (adapters/re5/src/supply_crates.h; the Ammo on Bosses workshop, 2026-12-10): when a player runs dry on a boss,
// a crate drops at a free chest spot; breaking it and standing still take_seconds gives rounds for a gun they carry, drawn at
// random, by Scavenger's amounts per gun class.
#include <catch_amalgamated.hpp>

#include <map>
#include <string>

#include "../adapters/re5/src/supply_crates.h"
#include "rm/content.h"
#include "rm/perks.h"
#include "rm/stops.h"
#include "test_support.h"

using namespace rmre5::supply;
using rm::Content;
using rm::ContentLoadResult;

namespace {
constexpr std::uint32_t kM92F = 0x0102, kIthaca = 0x0104, kM29 = 0x010A, kRocket = 0x010D, kKnife = 0x0101;
constexpr std::uint32_t kHandgunAmmo = 0x0201, kShells = 0x0203, kMagnumAmmo = 0x0209, kSpray = 0x0304;

std::uint32_t AmmoOf(std::uint32_t gun) {
    switch (gun) {
        case kM92F: return kHandgunAmmo;
        case kIthaca: return kShells;
        case kM29: return kMagnumAmmo;
        default: return 0;  // the rocket launcher, the knife
    }
}

const std::map<std::string, int> kScavenger = {{"handgun", 10}, {"smg", 30}, {"machine_gun", 20}, {"shotgun", 4},
                                               {"rifle", 3},    {"magnum", 2}, {"launcher", 1}};
}  // namespace

TEST_CASE("dry: every gun that takes rounds is empty and none of their rounds are in the case", "[economy][supply]") {
    // Every gun empty, a spray beside them: dry.
    CHECK(IsDry({{kM92F, 0}, {kIthaca, 0}, {kM29, 0}, {kSpray, 1}}, AmmoOf));
    // One round left in a magazine: not dry.
    CHECK_FALSE(IsDry({{kM92F, 0}, {kIthaca, 1}, {kM29, 0}}, AmmoOf));
    // Rounds in the case for one of the guns: not dry.
    CHECK_FALSE(IsDry({{kM92F, 0}, {kM29, 0}, {kMagnumAmmo, 6}}, AmmoOf));
    // Rounds no gun of theirs takes don't help: dry.
    CHECK(IsDry({{kM92F, 0}, {kShells, 12}}, AmmoOf));
    // An empty stack of rounds counts for nothing.
    CHECK(IsDry({{kM92F, 0}, {kHandgunAmmo, 0}}, AmmoOf));
    // The rocket launcher (one rocket, never reloaded) and the knife are no guns to be dry of, loaded or not.
    CHECK(IsDry({{kM92F, 0}, {kRocket, 1}, {kKnife, 1}}, AmmoOf));
    CHECK_FALSE(IsDry({{kRocket, 0}, {kKnife, 1}}, AmmoOf));
    CHECK_FALSE(IsDry({}, AmmoOf));
}

TEST_CASE("a crate's rounds: a gun drawn at random, its class's count, Scavenger's amounts", "[economy][supply]") {
    const std::vector<Gun> guns = {{kHandgunAmmo, "handgun"}, {kShells, "shotgun"}, {kMagnumAmmo, "magnum"}};
    // Each gun as likely: the roll's thirds.
    const auto first = PickGift(guns, kScavenger, 0.0);
    REQUIRE(first);
    CHECK(first->ammo == kHandgunAmmo);
    CHECK(first->count == 10);
    const auto second = PickGift(guns, kScavenger, 0.5);
    REQUIRE(second);
    CHECK(second->ammo == kShells);
    CHECK(second->count == 4);
    const auto third = PickGift(guns, kScavenger, 0.99);
    REQUIRE(third);
    CHECK(third->ammo == kMagnumAmmo);
    CHECK(third->count == 2);  // the magnum stays special (the user's 4 Dec worry, answered by the draw and the count)
    CHECK(PickGift(guns, kScavenger, 1.0)->ammo == kMagnumAmmo);
    // A class with no count is never drawn; nothing left to draw: none.
    const std::map<std::string, int> handgunOnly = {{"handgun", 10}};
    CHECK(PickGift(guns, handgunOnly, 0.99)->ammo == kHandgunAmmo);
    CHECK_FALSE(PickGift({{kShells, "shotgun"}}, handgunOnly, 0.0));
    CHECK_FALSE(PickGift({}, kScavenger, 0.0));
}

TEST_CASE("a crate's spot: a free chest spot a walk away, never the arena's chests or another crate", "[economy][supply]") {
    // Spots in a line, 0 m, 5 m, 10 m, 30 m, 60 m from the player.
    const std::vector<Point> spots = {{0, 0, 0}, {500, 0, 0}, {1000, 0, 0}, {3000, 0, 0}, {6000, 0, 0}};
    const Point player = {0, 0, 0};
    // Between 6 m and 40 m: 10 m or 30 m, by the roll.
    CHECK(PickSpot(spots, {}, player, 600, 4000, 0.0) == 2u);
    CHECK(PickSpot(spots, {}, player, 600, 4000, 0.9) == 3u);
    // 10 m taken (a chest of the arena): 30 m.
    CHECK(PickSpot(spots, {false, false, true, false, false}, player, 600, 4000, 0.0) == 3u);
    // Nothing in the band: the nearest past the least distance.
    CHECK(PickSpot(spots, {false, false, true, true, false}, player, 600, 4000, 0.5) == 4u);
    // Nothing past the least distance: the farthest free spot.
    CHECK(PickSpot(spots, {false, false, true, true, true}, player, 600, 4000, 0.5) == 1u);
    // Every spot taken: none.
    CHECK_FALSE(PickSpot(spots, std::vector<bool>(5, true), player, 600, 4000, 0.5));
    CHECK_FALSE(PickSpot({}, {}, player, 600, 4000, 0.5));
}

TEST_CASE("the take: stand still take_seconds; a step away, a hit or going down cancels it", "[economy][supply]") {
    const Take t{10.0, 3.0, {100, 0, 100}, 800};
    CHECK(StepTake(t, 11.0, {100, 0, 100}, 800, 120) == Step::Running);
    CHECK(TakeShare(t, 11.5) == Catch::Approx(0.5));
    CHECK(StepTake(t, 13.0, {150, 40, 100}, 800, 120) == Step::Done);  // a small shuffle (and up or down) is standing still
    CHECK(StepTake(t, 12.0, {300, 0, 100}, 800, 120) == Step::Moved);
    CHECK(StepTake(t, 12.0, {100, 0, 100}, 790, 120) == Step::Hit);
    CHECK(StepTake(t, 12.0, {100, 0, 100}, 900, 120) == Step::Running);  // healed meanwhile: still taking
    CHECK(StepTake(t, 12.0, {100, 0, 100}, 0, 120) == Step::Down);
    CHECK(TakeShare(t, 20.0) == Catch::Approx(1.0));
}

TEST_CASE("where crates drop: boss arenas, every arena with Supply Line, never online", "[economy][supply]") {
    CHECK(CratesHere(true, true, false, false));
    CHECK_FALSE(CratesHere(true, false, false, false));
    CHECK(CratesHere(true, false, true, false));
    CHECK_FALSE(CratesHere(true, true, true, true));  // online: left out
    CHECK_FALSE(CratesHere(false, true, true, false));
    // Sheva's Scavenger: twice as fast; never under a quarter second.
    CHECK(TakeSeconds(3.0, 0.5) == Catch::Approx(1.5));
    CHECK(TakeSeconds(3.0, 1.0) == Catch::Approx(3.0));
    CHECK(TakeSeconds(3.0, 0.01) == Catch::Approx(0.25));
}

TEST_CASE("the shipped supply crates: on, Scavenger's amounts, Supply Line rare and run-only, Scavenger twice as fast", "[economy][supply]") {
    const ContentLoadResult r = Content::LoadFromDirectory(rm::test::ConfigDir());
    for (const std::string& e : r.errors) UNSCOPED_INFO(e);
    REQUIRE(r.ok());
    const auto& s = r.content->economy().supply_crates;
    CHECK(s.enabled);
    CHECK(s.take_seconds == Catch::Approx(3.0));
    CHECK(s.wait_seconds >= 0.0);
    CHECK(s.min_distance < s.max_distance);
    // Scavenger's own amounts (perks.json sheva_scavenger's empty_ammo_regen), class by class.
    const rm::PerkDef* scavenger = r.content->FindPerk("sheva_scavenger");
    REQUIRE(scavenger != nullptr);
    REQUIRE(scavenger->build);
    REQUIRE(s.rounds.size() == scavenger->build->empty_ammo_regen.size());
    for (const auto& [category, regen] : scavenger->build->empty_ammo_regen) {
        INFO(category);
        REQUIRE(s.rounds.count(category) == 1);
        CHECK(s.rounds.at(category) == regen.rounds);
    }
    CHECK(scavenger->build->supply_take_mult == Catch::Approx(0.5));
    // Supply Line: a rare run-only perk (a stop's), crates in every arena; solo only.
    const rm::PerkDef* line = r.content->FindPerk("stop_supply_line");
    REQUIRE(line != nullptr);
    CHECK(line->run_only);
    CHECK(line->rarity == rm::Rarity::Rare);
    REQUIRE(line->effects.size() == 1);
    CHECK(line->effects[0].kind == rm::EffectKind::SupplyCratesEverywhere);
    CHECK(rm::PerkWorksOnline(*line));  // crates are online since 31ab404c: Supply Line joins the online stops' perks (2026-12-20)
}
